#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "nova/pmm.h"

static void expect_range(uint64_t base, uint64_t length,
                         uint64_t expected_start, uint64_t expected_end) {
    uint64_t start = 0, end = 0;
    assert(nova_pmm_normalize_usable_range(base, length, &start, &end) == 1);
    assert(start == expected_start);
    assert(end == expected_end);
}

int main(void) {
    expect_range(0x1003u, 0x5000u, 0x2000u, 0x6000u);
    expect_range(0u, 0x2000u, 0x1000u, 0x2000u);
    expect_range(0x2000u, 0x2000u, 0x2000u, 0x4000u);

    uint64_t start = 0, end = 0;
    assert(nova_pmm_normalize_usable_range(0x2000u, 4095u, &start, &end) == 0);
    assert(nova_pmm_normalize_usable_range(UINT64_MAX - 100u, 4096u, &start, &end) == 0);
    assert(nova_pmm_normalize_usable_range(0x1000u, 0x1000u, NULL, &end) == 0);
    assert(nova_pmm_normalize_usable_range(0x1000u, 0u, &start, &end) == 0);

    /* Five usable frames reserve one for the bitmap and expose four data frames. */
    _Alignas(NOVA_PAGE_SIZE) static uint8_t simulated_ram[5u * NOVA_PAGE_SIZE];
    for (size_t i = 0; i < sizeof(simulated_ram); ++i) simulated_ram[i] = 0xa5u;

    const struct limine_memmap_entry usable = {
        .base = 0x1000u, .length = sizeof(simulated_ram),
        .type = LIMINE_MEMMAP_USABLE
    };
    const struct limine_memmap_entry reserved = {
        .base = 0x6000u, .length = 4u * NOVA_PAGE_SIZE,
        .type = LIMINE_MEMMAP_RESERVED
    };
    const struct limine_memmap_entry *entries[] = {&usable, &reserved};
    const struct limine_memmap_response map = {
        .revision = 0, .entry_count = 2,
        .entries = (struct limine_memmap_entry **)entries
    };
    const uint64_t hhdm_offset =
        (uint64_t)(uintptr_t)simulated_ram - usable.base;

    assert(nova_pmm_init(&map, hhdm_offset) == 1);

    struct nova_pmm_stats stats;
    nova_pmm_get_stats(&stats);
    assert(stats.ready == 1);
    assert(stats.total_usable_pages == 5);
    assert(stats.metadata_pages == 1);
    assert(stats.region_count == 1);
    assert(stats.free_pages == 4);
    assert(stats.allocated_pages == 0);

    void *pages[4] = {0};
    for (size_t i = 0; i < 4; ++i) {
        pages[i] = nova_pmm_alloc_page();
        assert(pages[i] != NULL);
        assert((uintptr_t)pages[i] >= (uintptr_t)simulated_ram + NOVA_PAGE_SIZE);
        assert((uintptr_t)pages[i] < (uintptr_t)simulated_ram + sizeof(simulated_ram));
        for (size_t j = 0; j < i; ++j) assert(pages[i] != pages[j]);

        const uint8_t *bytes = (const uint8_t *)pages[i];
        for (size_t j = 0; j < NOVA_PAGE_SIZE; ++j) assert(bytes[j] == 0);
    }

    assert(nova_pmm_alloc_page() == NULL);
    assert(nova_pmm_free_page(simulated_ram) == 0); /* metadata cannot be freed */
    assert(nova_pmm_free_page(pages[0]) == 1);
    assert(nova_pmm_free_page(pages[0]) == 0); /* double-free rejected */

    void *reused = nova_pmm_alloc_page();
    assert(reused == pages[0]);
    for (size_t i = 0; i < NOVA_PAGE_SIZE; ++i)
        assert(((const uint8_t *)reused)[i] == 0);

    nova_pmm_get_stats(&stats);
    assert(stats.total_usable_pages == 5);
    assert(stats.metadata_pages == 1);
    assert(stats.free_pages == 0);
    assert(stats.allocated_pages == 4);

    puts("Physical-memory range, ownership, free and double-free tests passed.");
    return 0;
}
