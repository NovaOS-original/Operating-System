#ifndef NOVA_PMM_H
#define NOVA_PMM_H

#include <stdint.h>
#include "limine.h"

#define NOVA_PAGE_SIZE 4096u

struct nova_pmm_stats {
    uint64_t total_usable_pages;
    uint64_t free_pages;
    uint64_t allocated_pages;
    uint64_t metadata_pages;
    uint64_t region_count;
    uint8_t ready;
};

/* Pure range normalizer, shared with host-side unit tests. */
int nova_pmm_normalize_usable_range(uint64_t base, uint64_t length,
                                   uint64_t *aligned_start, uint64_t *aligned_end);

/* Initializes a bitmap-backed free list only from Limine USABLE entries. */
int nova_pmm_init(const struct limine_memmap_response *memory_map,
                  uint64_t hhdm_offset);

/* Returns a zero-filled 4 KiB HHDM pointer, or NULL when exhausted. */
void *nova_pmm_alloc_page(void);

/* Releases a page returned by nova_pmm_alloc_page; rejects invalid/double frees. */
int nova_pmm_free_page(void *page);

void nova_pmm_get_stats(struct nova_pmm_stats *stats);

#endif
