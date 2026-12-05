#include <assert.h>
#include <stdint.h>
#include "nova/elf64_policy.h"

int main(void) {
    uint64_t base = 0u;
    uint32_t pages = 0u;

    assert(nova_elf64_policy_file_span_valid(0u, 16u, 16u));
    assert(nova_elf64_policy_file_span_valid(8u, 8u, 16u));
    assert(!nova_elf64_policy_file_span_valid(17u, 0u, 16u));
    assert(!nova_elf64_policy_file_span_valid(UINT64_MAX - 3u, 8u, UINT64_MAX));

    assert(nova_elf64_policy_memory_span_valid(
        0x700000001000ull, 4096u, 0x700000000000ull, 0x700080000000ull));
    assert(!nova_elf64_policy_memory_span_valid(
        0x700080000000ull, 1u, 0x700000000000ull, 0x700080000000ull));
    assert(!nova_elf64_policy_memory_span_valid(
        0x700000001000ull, 0u, 0x700000000000ull, 0x700080000000ull));
    assert(!nova_elf64_policy_memory_span_valid(
        UINT64_MAX - 4u, 16u, 0x700000000000ull, UINT64_MAX));

    assert(nova_elf64_policy_permissions_valid(
        NOVA_ELF64_PF_R | NOVA_ELF64_PF_X));
    assert(nova_elf64_policy_permissions_valid(
        NOVA_ELF64_PF_R | NOVA_ELF64_PF_W));
    assert(!nova_elf64_policy_permissions_valid(
        NOVA_ELF64_PF_R | NOVA_ELF64_PF_W | NOVA_ELF64_PF_X));
    assert(!nova_elf64_policy_permissions_valid(NOVA_ELF64_PF_X));
    assert(!nova_elf64_policy_permissions_valid(0x80u));

    assert(nova_elf64_policy_alignment_valid(0x1000u, 0x700000000000ull, 4096u));
    assert(nova_elf64_policy_alignment_valid(0x1010u, 0x700000000010ull, 16u));
    assert(nova_elf64_policy_alignment_valid(0u, 1u, 0u));
    assert(!nova_elf64_policy_alignment_valid(0x1000u, 0x700000000001ull, 4096u));
    assert(!nova_elf64_policy_alignment_valid(0u, 0u, 24u));
    assert(!nova_elf64_policy_alignment_valid(0u, 0u, 0x400000u));

    assert(nova_elf64_policy_page_range(
        0x700000001234ull, 5000u, 0x700000000000ull,
        0x700080000000ull, &base, &pages));
    assert(base == 0x700000001000ull && pages == 2u);
    assert(!nova_elf64_policy_page_range(
        0x700080000000ull, 1u, 0x700000000000ull,
        0x700080000000ull, &base, &pages));
    assert(!nova_elf64_policy_page_range(
        0x700000001000ull, UINT64_MAX, 0x700000000000ull,
        0x700080000000ull, &base, &pages));

    assert(nova_elf64_policy_page_ranges_overlap(
        0x1000u, 2u, 0x2000u, 1u));
    assert(!nova_elf64_policy_page_ranges_overlap(
        0x1000u, 1u, 0x2000u, 1u));
    assert(nova_elf64_policy_page_ranges_overlap(
        UINT64_MAX - 0xfffu, 2u, 0u, 1u));

    return 0;
}
