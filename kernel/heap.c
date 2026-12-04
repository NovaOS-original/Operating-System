#include <stddef.h>
#include <stdint.h>
#include "nova/heap.h"
#include "nova/pmm.h"
#include "nova/vmm.h"

#define NOVA_HEAP_BASE NOVA_HEAP_VIRTUAL_BASE
#define NOVA_HEAP_CAPACITY NOVA_HEAP_MAX_BYTES
#define NOVA_HEAP_BLOCK_MAGIC 0x4e4f564148454150ull
#define NOVA_HEAP_ALIGNMENT 16ull
#define NOVA_HEAP_MIN_SPLIT 16ull

struct nova_heap_block {
    uint64_t magic;
    uint64_t size;
    struct nova_heap_block *previous;
    struct nova_heap_block *next;
    uint64_t is_free;
} __attribute__((aligned(16)));

_Static_assert(sizeof(struct nova_heap_block) % NOVA_HEAP_ALIGNMENT == 0,
               "Heap block header must preserve 16-byte alignment");

static uint64_t heap_hhdm_offset;
static uint64_t heap_committed_bytes;
static uint64_t heap_allocated_blocks;
static struct nova_heap_block *heap_first_block;
static struct nova_heap_block *heap_last_block;
static uint8_t heap_ready;
static uint8_t heap_guard_pages_ready;

_Static_assert((NOVA_HEAP_BASE & (NOVA_PAGE_SIZE - 1u)) == 0u,
               "Heap base must be page aligned");
_Static_assert((NOVA_HEAP_CAPACITY & (NOVA_PAGE_SIZE - 1u)) == 0u,
               "Heap capacity must be page aligned");
_Static_assert(NOVA_HEAP_GUARD_LOW_ADDRESS + NOVA_PAGE_SIZE == NOVA_HEAP_BASE,
               "Low heap guard must immediately precede the heap");
_Static_assert(NOVA_HEAP_GUARD_HIGH_ADDRESS ==
                   NOVA_HEAP_BASE + NOVA_HEAP_CAPACITY,
               "High heap guard must immediately follow the heap");

static uint64_t irq_save(void) {
    uint64_t flags;
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    return flags;
}

static void irq_restore(uint64_t flags) {
    if ((flags & (1ull << 9)) != 0)
        __asm__ volatile ("sti" : : : "memory");
}

static void *heap_virtual_pointer(uint64_t offset) {
    return (void *)(uintptr_t)(NOVA_HEAP_BASE + offset);
}

static void release_mapped_pages(uint64_t virtual_start, uint64_t mapped_pages) {
    for (uint64_t i = 0; i < mapped_pages; ++i) {
        const uint64_t address = virtual_start + i * (uint64_t)NOVA_PAGE_SIZE;
        uint64_t physical = 0;
        if (nova_vmm_unmap(address, &physical) &&
            physical <= UINT64_MAX - heap_hhdm_offset) {
            void *hhdm_page = (void *)(uintptr_t)(heap_hhdm_offset + physical);
            (void)nova_pmm_free_page(hhdm_page);
        }
    }
}

static int heap_expand(uint64_t required_payload) {
    if (!heap_guard_pages_ready ||
        required_payload > UINT64_MAX - sizeof(struct nova_heap_block))
        return 0;
    const uint64_t required = required_payload + sizeof(struct nova_heap_block);
    if (heap_committed_bytes > NOVA_HEAP_CAPACITY ||
        required > NOVA_HEAP_CAPACITY - heap_committed_bytes)
        return 0;

    const uint64_t page_size = NOVA_PAGE_SIZE;
    const uint64_t pages = (required + page_size - 1u) / page_size;
    if (pages == 0 || pages > (NOVA_HEAP_CAPACITY - heap_committed_bytes) / page_size)
        return 0;
    const uint64_t added_bytes = pages * page_size;
    const uint64_t virtual_start = NOVA_HEAP_BASE + heap_committed_bytes;
    if (virtual_start >= NOVA_HEAP_GUARD_HIGH_ADDRESS ||
        added_bytes > NOVA_HEAP_GUARD_HIGH_ADDRESS - virtual_start)
        return 0;

    uint64_t mapped_pages = 0;
    while (mapped_pages < pages) {
        void *page = nova_pmm_alloc_page();
        if (page == NULL) {
            release_mapped_pages(virtual_start, mapped_pages);
            return 0;
        }

        const uint64_t page_virtual = (uint64_t)(uintptr_t)page;
        if (page_virtual < heap_hhdm_offset) {
            (void)nova_pmm_free_page(page);
            release_mapped_pages(virtual_start, mapped_pages);
            return 0;
        }
        const uint64_t physical = page_virtual - heap_hhdm_offset;
        const uint64_t target = virtual_start + mapped_pages * page_size;
        if (!nova_vmm_map(target, physical, NOVA_VMM_WRITE)) {
            (void)nova_pmm_free_page(page);
            release_mapped_pages(virtual_start, mapped_pages);
            return 0;
        }
        ++mapped_pages;
    }

    if (heap_first_block == NULL) {
        heap_first_block = (struct nova_heap_block *)heap_virtual_pointer(0);
        heap_first_block->magic = NOVA_HEAP_BLOCK_MAGIC;
        heap_first_block->size = added_bytes - sizeof(struct nova_heap_block);
        heap_first_block->previous = NULL;
        heap_first_block->next = NULL;
        heap_first_block->is_free = 1;
        heap_last_block = heap_first_block;
    } else if (heap_last_block != NULL && heap_last_block->is_free != 0) {
        heap_last_block->size += added_bytes;
    } else {
        struct nova_heap_block *block =
            (struct nova_heap_block *)heap_virtual_pointer(heap_committed_bytes);
        block->magic = NOVA_HEAP_BLOCK_MAGIC;
        block->size = added_bytes - sizeof(struct nova_heap_block);
        block->previous = heap_last_block;
        block->next = NULL;
        block->is_free = 1;
        if (heap_last_block != NULL) heap_last_block->next = block;
        heap_last_block = block;
    }

    heap_committed_bytes += added_bytes;
    return 1;
}

static int block_is_in_list(const struct nova_heap_block *candidate) {
    const uint64_t maximum_blocks =
        heap_committed_bytes / sizeof(struct nova_heap_block) + 1u;
    uint64_t visited = 0;
    for (struct nova_heap_block *block = heap_first_block;
         block != NULL && visited < maximum_blocks;
         block = block->next, ++visited) {
        if (block == candidate) return 1;
    }
    return 0;
}

static void split_block(struct nova_heap_block *block, uint64_t requested) {
    if (block->size < requested ||
        block->size - requested <
            sizeof(struct nova_heap_block) + NOVA_HEAP_MIN_SPLIT)
        return;

    struct nova_heap_block *split = (struct nova_heap_block *)
        ((uint8_t *)(block + 1) + requested);
    split->magic = NOVA_HEAP_BLOCK_MAGIC;
    split->size = block->size - requested - sizeof(struct nova_heap_block);
    split->previous = block;
    split->next = block->next;
    split->is_free = 1;

    if (split->next != NULL) split->next->previous = split;
    else heap_last_block = split;

    block->next = split;
    block->size = requested;
}

int nova_heap_init(uint64_t hhdm_offset) {
    if (heap_ready || hhdm_offset == 0) return 0;
    struct nova_vmm_stats vmm_stats;
    nova_vmm_get_stats(&vmm_stats);
    if (!vmm_stats.ready) return 0;

    /* Keep one unmapped page immediately below and above the heap arena. */
    if (!nova_vmm_guard_reserve(NOVA_HEAP_GUARD_LOW_ADDRESS)) return 0;
    if (!nova_vmm_guard_reserve(NOVA_HEAP_GUARD_HIGH_ADDRESS)) {
        (void)nova_vmm_guard_release(NOVA_HEAP_GUARD_LOW_ADDRESS);
        return 0;
    }

    heap_hhdm_offset = hhdm_offset;
    heap_committed_bytes = 0;
    heap_allocated_blocks = 0;
    heap_first_block = NULL;
    heap_last_block = NULL;
    heap_guard_pages_ready = 1u;
    heap_ready = 1;
    return 1;
}

void *nova_heap_alloc(uint64_t size) {
    if (!heap_ready) return NULL;
    uint64_t aligned = 0;
    if (!nova_heap_align_size(size, &aligned)) return NULL;

    const uint64_t saved_flags = irq_save();
    for (;;) {
        for (struct nova_heap_block *block = heap_first_block;
             block != NULL; block = block->next) {
            if (block->magic != NOVA_HEAP_BLOCK_MAGIC ||
                block->size > heap_committed_bytes ||
                block->size < aligned)
                continue;
            if (block->is_free == 0) continue;

            split_block(block, aligned);
            block->is_free = 0;
            ++heap_allocated_blocks;
            void *result = (void *)(block + 1);
            irq_restore(saved_flags);
            return result;
        }

        if (!heap_expand(aligned)) {
            irq_restore(saved_flags);
            return NULL;
        }
    }
}

int nova_heap_free(void *pointer) {
    if (!heap_ready || pointer == NULL) return 0;

    const uint64_t address = (uint64_t)(uintptr_t)pointer;
    const uint64_t heap_end = NOVA_HEAP_BASE + heap_committed_bytes;
    if (address < NOVA_HEAP_BASE + sizeof(struct nova_heap_block) ||
        address >= heap_end ||
        (address & (NOVA_HEAP_ALIGNMENT - 1u)) != 0)
        return 0;

    const uint64_t saved_flags = irq_save();
    struct nova_heap_block *block = (struct nova_heap_block *)
        (address - sizeof(struct nova_heap_block));
    if (!block_is_in_list(block) ||
        block->magic != NOVA_HEAP_BLOCK_MAGIC ||
        block->is_free != 0 ||
        block->size > heap_end - address) {
        irq_restore(saved_flags);
        return 0;
    }

    block->is_free = 1;
    if (heap_allocated_blocks > 0) --heap_allocated_blocks;

    if (block->previous != NULL &&
        block->previous->magic == NOVA_HEAP_BLOCK_MAGIC &&
        block->previous->is_free != 0) {
        struct nova_heap_block *previous = block->previous;
        previous->size += sizeof(struct nova_heap_block) + block->size;
        previous->next = block->next;
        if (block->next != NULL) block->next->previous = previous;
        else heap_last_block = previous;
        block = previous;
    }

    if (block->next != NULL &&
        block->next->magic == NOVA_HEAP_BLOCK_MAGIC &&
        block->next->is_free != 0) {
        struct nova_heap_block *next = block->next;
        block->size += sizeof(struct nova_heap_block) + next->size;
        block->next = next->next;
        if (next->next != NULL) next->next->previous = block;
        else heap_last_block = block;
    }

    irq_restore(saved_flags);
    return 1;
}

void nova_heap_get_stats(struct nova_heap_stats *stats) {
    if (stats == NULL) return;
    stats->capacity_bytes = NOVA_HEAP_CAPACITY;
    stats->committed_bytes = heap_committed_bytes;
    stats->low_guard_address = NOVA_HEAP_GUARD_LOW_ADDRESS;
    stats->high_guard_address = NOVA_HEAP_GUARD_HIGH_ADDRESS;
    stats->allocated_blocks = heap_allocated_blocks;
    stats->free_blocks = 0;
    stats->free_bytes = 0;
    stats->ready = heap_ready;
    stats->guard_pages_ready = heap_guard_pages_ready;

    if (!heap_ready) return;
    const uint64_t maximum_blocks =
        heap_committed_bytes / sizeof(struct nova_heap_block) + 1u;
    uint64_t visited = 0;
    for (struct nova_heap_block *block = heap_first_block;
         block != NULL && visited < maximum_blocks;
         block = block->next, ++visited) {
        if (block->is_free != 0) {
            ++stats->free_blocks;
            stats->free_bytes += block->size;
        }
    }
}
