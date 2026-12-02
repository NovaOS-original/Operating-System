#include <stddef.h>
#include <stdint.h>
#include "nova/pmm.h"

#define NOVA_PMM_MAX_REGIONS 128u

struct nova_free_page {
    struct nova_free_page *next;
};

struct nova_pmm_region {
    uint64_t physical_base;
    uint64_t page_count;
    uint64_t metadata_pages;
    volatile uint8_t *bitmap;
};

static struct nova_pmm_region regions[NOVA_PMM_MAX_REGIONS];
static uint64_t region_count;
static struct nova_free_page *free_list;
static uint64_t direct_map_offset;
static uint64_t total_pages;
static uint64_t available_pages;
static uint64_t allocated_pages;
static uint64_t reserved_metadata_pages;
static uint8_t allocator_ready;

static void bitmap_set(volatile uint8_t *bitmap, uint64_t index) {
    bitmap[index >> 3] |= (uint8_t)(1u << (index & 7u));
}

static void bitmap_clear(volatile uint8_t *bitmap, uint64_t index) {
    bitmap[index >> 3] &= (uint8_t)~(1u << (index & 7u));
}

static int bitmap_test(const volatile uint8_t *bitmap, uint64_t index) {
    return (bitmap[index >> 3] & (uint8_t)(1u << (index & 7u))) != 0;
}

int nova_pmm_normalize_usable_range(uint64_t base, uint64_t length,
                                    uint64_t *aligned_start, uint64_t *aligned_end) {
    const uint64_t mask = (uint64_t)NOVA_PAGE_SIZE - 1u;
    if (aligned_start == NULL || aligned_end == NULL || length == 0) return 0;
    if (base > UINT64_MAX - length) return 0;
    if (base > UINT64_MAX - mask) return 0;

    uint64_t start = (base + mask) & ~mask;
    const uint64_t end = (base + length) & ~mask;
    if (start < NOVA_PAGE_SIZE) start = NOVA_PAGE_SIZE;
    if (start >= end) return 0;

    *aligned_start = start;
    *aligned_end = end;
    return 1;
}

static void zero_memory(volatile uint8_t *memory, uint64_t length) {
    for (uint64_t i = 0; i < length; ++i) memory[i] = 0;
}

static void zero_page(void *page) {
    volatile uint64_t *words = (volatile uint64_t *)page;
    for (size_t i = 0; i < NOVA_PAGE_SIZE / sizeof(uint64_t); ++i)
        words[i] = 0;
}

static struct nova_pmm_region *find_region(uint64_t physical, uint64_t *page_index) {
    for (uint64_t i = 0; i < region_count; ++i) {
        struct nova_pmm_region *region = &regions[i];
        const uint64_t bytes = region->page_count * (uint64_t)NOVA_PAGE_SIZE;
        const uint64_t end = region->physical_base + bytes;
        if (physical >= region->physical_base && physical < end) {
            const uint64_t index = (physical - region->physical_base) / NOVA_PAGE_SIZE;
            if (page_index != NULL) *page_index = index;
            return region;
        }
    }
    return NULL;
}

static int hhdm_pointer_to_physical(const void *pointer, uint64_t *physical) {
    if (pointer == NULL || physical == NULL) return 0;
    const uint64_t virtual_address = (uint64_t)(uintptr_t)pointer;
    if (virtual_address < direct_map_offset) return 0;
    const uint64_t address = virtual_address - direct_map_offset;
    if ((address & ((uint64_t)NOVA_PAGE_SIZE - 1u)) != 0) return 0;
    *physical = address;
    return 1;
}

int nova_pmm_init(const struct limine_memmap_response *memory_map,
                  uint64_t hhdm_offset) {
    if (allocator_ready || memory_map == NULL || memory_map->entries == NULL ||
        memory_map->entry_count == 0 || hhdm_offset == 0)
        return 0;

    region_count = 0;
    free_list = NULL;
    direct_map_offset = hhdm_offset;
    total_pages = 0;
    available_pages = 0;
    allocated_pages = 0;
    reserved_metadata_pages = 0;

    /* Preflight the number of independently usable regions before writing metadata. */
    uint64_t candidate_regions = 0;
    for (uint64_t i = 0; i < memory_map->entry_count; ++i) {
        const struct limine_memmap_entry *entry = memory_map->entries[i];
        if (entry == NULL || entry->type != LIMINE_MEMMAP_USABLE) continue;

        uint64_t start = 0, end = 0;
        if (!nova_pmm_normalize_usable_range(entry->base, entry->length, &start, &end))
            continue;
        const uint64_t pages = (end - start) / NOVA_PAGE_SIZE;
        if (pages <= 1u) continue;
        ++candidate_regions;
    }
    if (candidate_regions > NOVA_PMM_MAX_REGIONS) return 0;

    for (uint64_t i = 0; i < memory_map->entry_count; ++i) {
        const struct limine_memmap_entry *entry = memory_map->entries[i];
        if (entry == NULL || entry->type != LIMINE_MEMMAP_USABLE) continue;

        uint64_t start = 0, end = 0;
        if (!nova_pmm_normalize_usable_range(entry->base, entry->length, &start, &end))
            continue;

        const uint64_t pages = (end - start) / NOVA_PAGE_SIZE;
        if (pages <= 1u) continue;
        const uint64_t bitmap_bytes = (pages + 7u) / 8u;
        const uint64_t bitmap_pages =
            (bitmap_bytes + NOVA_PAGE_SIZE - 1u) / NOVA_PAGE_SIZE;
        if (bitmap_pages == 0 || bitmap_pages >= pages) continue;

        /* HHDM virtual addresses for this full range must not wrap. */
        if (hhdm_offset > UINT64_MAX - (end - 1u)) continue;

        volatile uint8_t *bitmap = (volatile uint8_t *)(uintptr_t)(hhdm_offset + start);
        zero_memory(bitmap, bitmap_pages * NOVA_PAGE_SIZE);

        struct nova_pmm_region *region = &regions[region_count++];
        region->physical_base = start;
        region->page_count = pages;
        region->metadata_pages = bitmap_pages;
        region->bitmap = bitmap;

        /* The bitmap storage pages are owned by the allocator and may never be freed. */
        for (uint64_t page = 0; page < bitmap_pages; ++page)
            bitmap_set(bitmap, page);

        total_pages += pages;
        reserved_metadata_pages += bitmap_pages;
        available_pages += pages - bitmap_pages;

        /* Link only data frames. Metadata remains reserved at the start of each region. */
        for (uint64_t page = bitmap_pages; page < pages; ++page) {
            const uint64_t physical = start + page * (uint64_t)NOVA_PAGE_SIZE;
            struct nova_free_page *node = (struct nova_free_page *)
                (uintptr_t)(hhdm_offset + physical);
            node->next = free_list;
            free_list = node;
        }
    }

    allocator_ready = (uint8_t)(region_count != 0 && available_pages != 0);
    return allocator_ready != 0;
}

void *nova_pmm_alloc_page(void) {
    if (!allocator_ready || free_list == NULL) return NULL;

    struct nova_free_page *node = free_list;
    uint64_t physical = 0;
    if (!hhdm_pointer_to_physical(node, &physical)) return NULL;

    uint64_t index = 0;
    struct nova_pmm_region *region = find_region(physical, &index);
    if (region == NULL || index < region->metadata_pages ||
        bitmap_test(region->bitmap, index))
        return NULL;

    free_list = node->next;
    bitmap_set(region->bitmap, index);
    if (available_pages > 0) --available_pages;
    ++allocated_pages;

    zero_page(node);
    return (void *)node;
}

int nova_pmm_free_page(void *page) {
    if (!allocator_ready || page == NULL) return 0;

    uint64_t physical = 0;
    if (!hhdm_pointer_to_physical(page, &physical)) return 0;

    uint64_t index = 0;
    struct nova_pmm_region *region = find_region(physical, &index);
    if (region == NULL || index < region->metadata_pages ||
        !bitmap_test(region->bitmap, index))
        return 0;

    /* Clear ownership before re-linking; a second free is now rejected. */
    bitmap_clear(region->bitmap, index);
    struct nova_free_page *node = (struct nova_free_page *)page;
    node->next = free_list;
    free_list = node;

    ++available_pages;
    if (allocated_pages > 0) --allocated_pages;
    return 1;
}

void nova_pmm_get_stats(struct nova_pmm_stats *stats) {
    if (stats == NULL) return;
    stats->total_usable_pages = total_pages;
    stats->free_pages = available_pages;
    stats->allocated_pages = allocated_pages;
    stats->metadata_pages = reserved_metadata_pages;
    stats->region_count = region_count;
    stats->ready = allocator_ready;
}
