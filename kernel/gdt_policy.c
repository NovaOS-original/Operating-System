#include <stdint.h>
#include "nova/gdt.h"

int nova_gdt_pack_tss_descriptor(uint64_t base, uint32_t limit,
                                 uint64_t *low, uint64_t *high) {
    if (low == 0 || high == 0 || limit > 0xfffffu) return 0;

    *low = ((uint64_t)limit & 0xffffu) |
           ((base & 0xffffffu) << 16) |
           (0x89ull << 40) |
           ((((uint64_t)limit >> 16) & 0x0fu) << 48) |
           (((base >> 24) & 0xffu) << 56);
    *high = base >> 32;
    return 1;
}

uint8_t nova_gdt_ist_for_vector(uint8_t vector) {
    if (vector == 8u) return 1u;  /* Double fault. */
    if (vector == 2u) return 2u;  /* Non-maskable interrupt. */
    if (vector == 14u) return 3u; /* Page fault. */
    return 0u;
}
