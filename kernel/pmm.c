#include <stddef.h>
#include <stdint.h>
#include "nova/pmm.h"

struct nova_free_page {
    struct nova_free_page *next;
};

static struct nova_free_page *free_list;
static const struct limine_memmap_response *active_map;
static uint64_t direct_map_offset;
static uint64_t total_pages;
static uint64_t available_pages;
static uint64_t allocated_pages;
static uint8_t allocator_ready;

int nova_pmm_normalize_usable_range(uint64_t base, uint64_t length,
                                    uint64_t *aligned_start, uint64_t *aligned_end) {
    const uint64_t mask = (uint64_t)NOVA_PAGE_SIZE - 1u;
    if (aligned_start == NULL || aligned_end == NULL || length == 0) return 0;
    if (base > UINT64_MAX - length) return 0;
    if (base > UINT64_MAX - mask) return 0;

    uint64_t start = (base + mask) & ~mask;
    const uint64_t end = (base + length) & ~mask;

    /* Keep physical page zero out of the allocator. */
    if (start < NOVA_PAGE_SIZE) start = NOVA_PAGE_SIZE;
    if (start >= end) return 0;

    *aligned_start = start;
    *aligned_end = end;
    return 1;
}

static void zero_page(void *page) {
    volatile uint64_t *words = (volatile uint64_t *)page;
    for (size_t i = 0; i < NOVA_PAGE_SIZE / sizeof(uint64_t); ++i)
        words[i] = 0;
}

int nova_pmm_init(const struct limine_memmap_response *memory_map,
                  uint64_t hhdm_offset) {
    if (allocator_ready || memory_map == NULL || memory_map->entries == NULL ||
        memory_map->entry_count == 0 || hhdm_offset == 0) return 0;

    free_list = NULL;
    active_map = memory_map;
    direct_map_offset = hhdm_offset;
    total_pages = 0;
    available_pages = 0;
    allocated_pages = 0;

    for (uint64_t i = 0; i < active_map->entry_count; ++i) {
        const struct limine_memmap_entry *entry = active_map->entries[i];
        if (entry == NULL || entry->type != LIMINE_MEMMAP_USABLE) continue;

        uint64_t start = 0;
        uint64_t end = 0;
        if (!nova_pmm_normalize_usable_range(entry->base, entry->length, &start, &end))
            continue;

        /* Ensure the last physical page has a representable HHDM address. */
        if (direct_map_offset > UINT64_MAX - (end - NOVA_PAGE_SIZE)) continue;

        for (uint64_t physical = start; physical < end; physical += NOVA_PAGE_SIZE) {
            if (physical > UINT64_MAX - direct_map_offset) break;
            struct nova_free_page *page = (struct nova_free_page *)
                (uintptr_t)(direct_map_offset + physical);
            page->next = free_list;
            free_list = page;
            ++total_pages;
            ++available_pages;

            if (physical > UINT64_MAX - NOVA_PAGE_SIZE) break;
        }
    }

    allocator_ready = (uint8_t)(available_pages != 0);
    return allocator_ready != 0;
}

void *nova_pmm_alloc_page(void) {
    if (!allocator_ready || free_list == NULL) return NULL;

    struct nova_free_page *page = free_list;
    free_list = page->next;
    if (available_pages > 0) --available_pages;
    ++allocated_pages;

    zero_page(page);
    return (void *)page;
}

void nova_pmm_get_stats(struct nova_pmm_stats *stats) {
    if (stats == NULL) return;
    stats->total_usable_pages = total_pages;
    stats->free_pages = available_pages;
    stats->allocated_pages = allocated_pages;
    stats->ready = allocator_ready;
}
