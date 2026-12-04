#include <stddef.h>
#include <stdint.h>
#include "nova/kstack.h"
#include "nova/pmm.h"
#include "nova/vmm.h"

#define NOVA_KSTACK_RECORD_FREE 0u
#define NOVA_KSTACK_RECORD_ACTIVE 1u
#define NOVA_KSTACK_RECORD_QUARANTINED 2u

struct nova_kstack_record {
    uint64_t bottom;
    uint64_t top;
    uint64_t low_guard;
    uint64_t high_guard;
    uint64_t generation;
    uint64_t physical_pages[NOVA_KSTACK_MAX_PAGES];
    uint32_t page_count;
    uint8_t state;
};

static struct nova_kstack_record records[NOVA_KSTACK_CAPACITY];
static uint64_t kstack_hhdm_offset;
static uint64_t next_generation = 1u;
static uint8_t kstack_ready;

static uint64_t irq_save(void) {
    uint64_t flags;
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    return flags;
}

static void irq_restore(uint64_t flags) {
    if ((flags & (1ull << 9)) != 0)
        __asm__ volatile ("sti" : : : "memory");
}

static int physical_from_page(const void *page, uint64_t *physical_out) {
    if (page == NULL || physical_out == NULL) return 0;
    const uint64_t address = (uint64_t)(uintptr_t)page;
    if (address < kstack_hhdm_offset) return 0;
    const uint64_t physical = address - kstack_hhdm_offset;
    if ((physical & (NOVA_KSTACK_PAGE_SIZE - 1u)) != 0u)
        return 0;
    *physical_out = physical;
    return 1;
}

static void *page_from_physical(uint64_t physical) {
    if (physical > UINT64_MAX - kstack_hhdm_offset) return NULL;
    return (void *)(uintptr_t)(kstack_hhdm_offset + physical);
}

static void clear_record(struct nova_kstack_record *record) {
    if (record == NULL) return;
    record->bottom = 0;
    record->top = 0;
    record->low_guard = 0;
    record->high_guard = 0;
    record->generation = 0;
    record->page_count = 0;
    record->state = NOVA_KSTACK_RECORD_FREE;
    for (size_t i = 0; i < NOVA_KSTACK_MAX_PAGES; ++i)
        record->physical_pages[i] = 0;
}

/*
 * Failed construction is rolled back in reverse ownership order. If any
 * unmap/free/release operation fails, the slot is quarantined and never reused.
 */
static void rollback_allocation(struct nova_kstack_record *record,
                                uint32_t mapped_pages,
                                uint8_t low_guard_reserved,
                                uint8_t high_guard_reserved,
                                uint8_t prior_cleanup_ok) {
    if (record == NULL) return;
    int cleanup_ok = prior_cleanup_ok != 0u;

    while (mapped_pages > 0u) {
        --mapped_pages;
        const uint64_t virtual_address =
            record->bottom + (uint64_t)mapped_pages * NOVA_KSTACK_PAGE_SIZE;
        uint64_t removed_physical = 0;
        if (!nova_vmm_unmap(virtual_address, &removed_physical) ||
            removed_physical != record->physical_pages[mapped_pages]) {
            cleanup_ok = 0;
            continue;
        }

        void *page = page_from_physical(removed_physical);
        if (page == NULL || !nova_pmm_free_page(page))
            cleanup_ok = 0;
    }

    if (high_guard_reserved) {
        if (nova_vmm_guard_release(record->high_guard))
            high_guard_reserved = 0u;
        else {
            cleanup_ok = 0;
            high_guard_reserved =
                (uint8_t)nova_vmm_guard_reserve(record->high_guard);
        }
    }
    if (low_guard_reserved) {
        if (nova_vmm_guard_release(record->low_guard))
            low_guard_reserved = 0u;
        else {
            cleanup_ok = 0;
            low_guard_reserved =
                (uint8_t)nova_vmm_guard_reserve(record->low_guard);
        }
    }

    /* Preserve both boundaries if a partial cleanup left this slot unusable. */
    if (!cleanup_ok) {
        if (!high_guard_reserved)
            high_guard_reserved =
                (uint8_t)nova_vmm_guard_reserve(record->high_guard);
        if (!low_guard_reserved)
            low_guard_reserved =
                (uint8_t)nova_vmm_guard_reserve(record->low_guard);
        record->state = NOVA_KSTACK_RECORD_QUARANTINED;
    } else {
        clear_record(record);
    }
}

static int restore_unmapped_pages(struct nova_kstack_record *record,
                                  uint32_t unmapped_pages) {
    if (record == NULL) return 0;
    for (uint32_t i = 0; i < unmapped_pages; ++i) {
        const uint64_t virtual_address =
            record->bottom + (uint64_t)i * NOVA_KSTACK_PAGE_SIZE;
        if (!nova_vmm_map(virtual_address, record->physical_pages[i],
                          NOVA_VMM_WRITE))
            return 0;
    }
    return 1;
}

int nova_kstack_init(uint64_t hhdm_offset) {
    if (kstack_ready || hhdm_offset == 0u) return 0;

    struct nova_pmm_stats pmm_stats;
    struct nova_vmm_stats vmm_stats;
    nova_pmm_get_stats(&pmm_stats);
    nova_vmm_get_stats(&vmm_stats);
    if (!pmm_stats.ready || !vmm_stats.ready) return 0;

    kstack_hhdm_offset = hhdm_offset;
    for (size_t i = 0; i < NOVA_KSTACK_CAPACITY; ++i)
        clear_record(&records[i]);
    next_generation = 1u;
    kstack_ready = 1u;
    return 1;
}

int nova_kstack_alloc(uint32_t page_count, struct nova_kernel_stack *stack) {
    if (!kstack_ready || stack == NULL || stack->ready != 0u ||
        page_count == 0u || page_count > NOVA_KSTACK_MAX_PAGES ||
        next_generation == 0u || next_generation == UINT64_MAX)
        return 0;

    const uint64_t saved_flags = irq_save();
    size_t slot = NOVA_KSTACK_CAPACITY;
    for (size_t i = 0; i < NOVA_KSTACK_CAPACITY; ++i) {
        if (records[i].state == NOVA_KSTACK_RECORD_FREE) {
            slot = i;
            break;
        }
    }
    if (slot == NOVA_KSTACK_CAPACITY) {
        irq_restore(saved_flags);
        return 0;
    }

    struct nova_kstack_layout layout;
    if (!nova_kstack_compute_layout((uint32_t)slot, page_count, &layout)) {
        irq_restore(saved_flags);
        return 0;
    }

    struct nova_kstack_record *record = &records[slot];
    clear_record(record);
    record->bottom = layout.bottom;
    record->top = layout.top;
    record->low_guard = layout.low_guard;
    record->high_guard = layout.high_guard;
    record->page_count = page_count;
    record->state = NOVA_KSTACK_RECORD_QUARANTINED; /* Reserved while constructing. */

    if (!nova_vmm_guard_reserve(record->low_guard)) {
        clear_record(record);
        irq_restore(saved_flags);
        return 0;
    }
    uint8_t low_guard_reserved = 1u;
    uint8_t high_guard_reserved = 0u;

    if (!nova_vmm_guard_reserve(record->high_guard)) {
        rollback_allocation(record, 0u, low_guard_reserved, high_guard_reserved, 1u);
        irq_restore(saved_flags);
        return 0;
    }
    high_guard_reserved = 1u;

    uint32_t mapped_pages = 0u;
    while (mapped_pages < page_count) {
        void *page = nova_pmm_alloc_page();
        uint64_t physical = 0;
        if (page == NULL || !physical_from_page(page, &physical)) {
            const uint8_t current_frame_released =
                (uint8_t)(page == NULL || nova_pmm_free_page(page));
            rollback_allocation(record, mapped_pages,
                                low_guard_reserved, high_guard_reserved,
                                current_frame_released);
            irq_restore(saved_flags);
            return 0;
        }

        const uint64_t virtual_address =
            record->bottom + (uint64_t)mapped_pages * NOVA_KSTACK_PAGE_SIZE;
        if (!nova_vmm_map(virtual_address, physical, NOVA_VMM_WRITE)) {
            const uint8_t current_frame_released =
                (uint8_t)nova_pmm_free_page(page);
            rollback_allocation(record, mapped_pages,
                                low_guard_reserved, high_guard_reserved,
                                current_frame_released);
            irq_restore(saved_flags);
            return 0;
        }

        record->physical_pages[mapped_pages] = physical;
        ++mapped_pages;
    }

    record->generation = next_generation++;
    record->state = NOVA_KSTACK_RECORD_ACTIVE;
    stack->bottom = record->bottom;
    stack->top = record->top;
    stack->low_guard = record->low_guard;
    stack->high_guard = record->high_guard;
    stack->generation = record->generation;
    stack->page_count = record->page_count;
    stack->slot = (uint32_t)slot;
    stack->ready = 1u;
    irq_restore(saved_flags);
    return 1;
}

int nova_kstack_free(struct nova_kernel_stack *stack) {
    if (!kstack_ready || stack == NULL || stack->ready == 0u ||
        stack->slot >= NOVA_KSTACK_CAPACITY)
        return 0;

    const uint64_t saved_flags = irq_save();
    struct nova_kstack_record *record = &records[stack->slot];
    if (record->state != NOVA_KSTACK_RECORD_ACTIVE ||
        record->generation != stack->generation ||
        record->bottom != stack->bottom ||
        record->top != stack->top ||
        record->low_guard != stack->low_guard ||
        record->high_guard != stack->high_guard ||
        record->page_count != stack->page_count ||
        record->page_count == 0u ||
        record->page_count > NOVA_KSTACK_MAX_PAGES) {
        irq_restore(saved_flags);
        return 0;
    }

    /* Validate every mapping before the first destructive operation. */
    for (uint32_t i = 0; i < record->page_count; ++i) {
        const uint64_t virtual_address =
            record->bottom + (uint64_t)i * NOVA_KSTACK_PAGE_SIZE;
        uint64_t physical = 0;
        uint64_t flags = 0;
        if (!nova_vmm_translate(virtual_address, &physical, &flags) ||
            physical != record->physical_pages[i] ||
            (flags & NOVA_VMM_WRITE) == 0u ||
            (flags & (NOVA_VMM_USER | NOVA_VMM_EXECUTE)) != 0u) {
            irq_restore(saved_flags);
            return 0;
        }
    }

    uint32_t unmapped_pages = 0u;
    while (unmapped_pages < record->page_count) {
        const uint64_t virtual_address =
            record->bottom + (uint64_t)unmapped_pages * NOVA_KSTACK_PAGE_SIZE;
        uint64_t removed_physical = 0;
        const int unmapped =
            nova_vmm_unmap(virtual_address, &removed_physical);
        if (!unmapped) {
            if (!restore_unmapped_pages(record, unmapped_pages)) {
                record->state = NOVA_KSTACK_RECORD_QUARANTINED;
                stack->ready = 0u;
            }
            irq_restore(saved_flags);
            return 0;
        }
        if (removed_physical != record->physical_pages[unmapped_pages]) {
            /*
             * The actual removed frame is not the one owned by this handle.
             * Do not attempt to reconstruct ownership or recycle this slot.
             */
            record->state = NOVA_KSTACK_RECORD_QUARANTINED;
            stack->ready = 0u;
            irq_restore(saved_flags);
            return 0;
        }
        ++unmapped_pages;
    }

    if (!nova_vmm_guard_release(record->high_guard)) {
        /* A failed release may mean the reservation was already absent. */
        const int high_restored = nova_vmm_guard_reserve(record->high_guard);
        const int low_restored = nova_vmm_guard_reserve(record->low_guard);
        const int pages_restored =
            high_restored && low_restored &&
            restore_unmapped_pages(record, unmapped_pages);
        if (!pages_restored) {
            record->state = NOVA_KSTACK_RECORD_QUARANTINED;
            stack->ready = 0u;
        }
        irq_restore(saved_flags);
        return 0;
    }

    if (!nova_vmm_guard_release(record->low_guard)) {
        const int high_restored =
            nova_vmm_guard_reserve(record->high_guard);
        const int low_restored =
            nova_vmm_guard_reserve(record->low_guard);
        const int pages_restored =
            high_restored && low_restored &&
            restore_unmapped_pages(record, unmapped_pages);
        if (!pages_restored) {
            record->state = NOVA_KSTACK_RECORD_QUARANTINED;
            stack->ready = 0u;
        }
        irq_restore(saved_flags);
        return 0;
    }

    for (uint32_t i = 0; i < record->page_count; ++i) {
        void *page = page_from_physical(record->physical_pages[i]);
        if (page == NULL || !nova_pmm_free_page(page)) {
            /* Never recycle a partially released slot after ownership failure. */
            record->state = NOVA_KSTACK_RECORD_QUARANTINED;
            (void)nova_vmm_guard_reserve(record->low_guard);
            (void)nova_vmm_guard_reserve(record->high_guard);
            stack->ready = 0u;
            irq_restore(saved_flags);
            return 0;
        }
    }

    clear_record(record);
    *stack = (struct nova_kernel_stack){0};
    irq_restore(saved_flags);
    return 1;
}
