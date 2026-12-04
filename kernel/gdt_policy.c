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


static int canonical_48(uint64_t address) {
    const uint64_t upper = address >> 48;
    const uint64_t sign = (address >> 47) & 1u;
    return sign ? upper == 0xffffu : upper == 0u;
}

int nova_gdt_validate_ist_stack_tops(uint64_t ist1_top, uint64_t ist2_top,
                                     uint64_t ist3_top) {
    if (ist1_top == 0u || ist2_top == 0u || ist3_top == 0u ||
        (ist1_top & 15u) != 0u || (ist2_top & 15u) != 0u ||
        (ist3_top & 15u) != 0u ||
        ist1_top == ist2_top || ist1_top == ist3_top ||
        ist2_top == ist3_top ||
        !canonical_48(ist1_top) || !canonical_48(ist2_top) ||
        !canonical_48(ist3_top))
        return 0;
    return 1;
}


int nova_gdt_validate_rsp0_stack_top(uint64_t rsp0_top) {
    return rsp0_top != 0u &&
           (rsp0_top & 15u) == 0u &&
           canonical_48(rsp0_top);
}


int nova_gdt_validate_runtime_stack_tops(uint64_t rsp0_top,
                                         uint64_t ist1_top, uint64_t ist2_top,
                                         uint64_t ist3_top) {
    if (!nova_gdt_validate_rsp0_stack_top(rsp0_top) ||
        !nova_gdt_validate_ist_stack_tops(ist1_top, ist2_top, ist3_top))
        return 0;
    return rsp0_top != ist1_top && rsp0_top != ist2_top &&
           rsp0_top != ist3_top;
}


int nova_gdt_validate_stack_roles(uint64_t rsp0_top, uint64_t execution_top,
                                  uint64_t ist1_top, uint64_t ist2_top,
                                  uint64_t ist3_top) {
    if (!nova_gdt_validate_runtime_stack_tops(
            rsp0_top, ist1_top, ist2_top, ist3_top) ||
        !nova_gdt_validate_rsp0_stack_top(execution_top))
        return 0;

    return rsp0_top != execution_top &&
           execution_top != ist1_top &&
           execution_top != ist2_top &&
           execution_top != ist3_top;
}
