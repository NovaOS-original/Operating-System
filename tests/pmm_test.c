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

    puts("Physical-memory range normalization tests passed.");
    return 0;
}
