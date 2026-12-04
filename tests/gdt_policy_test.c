#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "nova/gdt.h"

int main(void) {
    const uint64_t base = 0xffffffff81234567ull;
    const uint32_t limit = 103u;
    uint64_t low = 0, high = 0;

    assert(nova_gdt_pack_tss_descriptor(base, limit, &low, &high));
    assert((low & 0xffffu) == limit);
    assert(((low >> 40) & 0xffu) == 0x89u);
    assert(((low >> 48) & 0x0fu) == 0u);
    assert(((low >> 16) & 0xffffffu) == (base & 0xffffffu));
    assert(((low >> 56) & 0xffu) == ((base >> 24) & 0xffu));
    assert(high == (base >> 32));

    assert(!nova_gdt_pack_tss_descriptor(base, 0x100000u, &low, &high));
    assert(!nova_gdt_pack_tss_descriptor(base, limit, NULL, &high));
    assert(!nova_gdt_pack_tss_descriptor(base, limit, &low, NULL));

    assert(nova_gdt_ist_for_vector(8u) == 1u);
    assert(nova_gdt_ist_for_vector(2u) == 2u);
    assert(nova_gdt_ist_for_vector(14u) == 3u);
    assert(nova_gdt_ist_for_vector(0u) == 0u);
    assert(nova_gdt_ist_for_vector(32u) == 0u);
    assert(nova_gdt_ist_for_vector(255u) == 0u);

    assert(nova_gdt_validate_ist_stack_tops(
        0xfffffe0000005000ull, 0xfffffe0000017000ull,
        0xfffffe0000029000ull));
    assert(!nova_gdt_validate_ist_stack_tops(0u,
        0xfffffe0000017000ull, 0xfffffe0000029000ull));
    assert(!nova_gdt_validate_ist_stack_tops(
        0xfffffe0000005001ull, 0xfffffe0000017000ull,
        0xfffffe0000029000ull));
    assert(!nova_gdt_validate_ist_stack_tops(
        0xfffffe0000005000ull, 0xfffffe0000005000ull,
        0xfffffe0000029000ull));
    assert(!nova_gdt_validate_ist_stack_tops(
        0xfffffe0000005000ull, 0xfffffe0000017000ull,
        0x0000800000000000ull));

    assert(nova_gdt_validate_rsp0_stack_top(0xfffffe000003f000ull));
    assert(!nova_gdt_validate_rsp0_stack_top(0u));
    assert(!nova_gdt_validate_rsp0_stack_top(0xfffffe000003f001ull));
    assert(!nova_gdt_validate_rsp0_stack_top(0x0000800000000000ull));

    assert(nova_gdt_validate_runtime_stack_tops(
        0xfffffe000003f000ull, 0xfffffe0000005000ull,
        0xfffffe0000017000ull, 0xfffffe0000029000ull));
    assert(!nova_gdt_validate_runtime_stack_tops(
        0xfffffe0000005000ull, 0xfffffe0000005000ull,
        0xfffffe0000017000ull, 0xfffffe0000029000ull));
    assert(!nova_gdt_validate_runtime_stack_tops(
        0xfffffe000003f001ull, 0xfffffe0000005000ull,
        0xfffffe0000017000ull, 0xfffffe0000029000ull));

    assert(nova_gdt_validate_stack_roles(
        0xfffffe0000051000ull, 0xfffffe000003f000ull,
        0xfffffe0000005000ull, 0xfffffe0000017000ull,
        0xfffffe0000029000ull));
    assert(!nova_gdt_validate_stack_roles(
        0xfffffe000003f000ull, 0xfffffe000003f000ull,
        0xfffffe0000005000ull, 0xfffffe0000017000ull,
        0xfffffe0000029000ull));
    assert(!nova_gdt_validate_stack_roles(
        0xfffffe0000051000ull, 0xfffffe0000005000ull,
        0xfffffe0000005000ull, 0xfffffe0000017000ull,
        0xfffffe0000029000ull));

    puts("GDT/TSS descriptor, IST/RSP0 and isolated stack-role policy tests passed.");
    return 0;
}
