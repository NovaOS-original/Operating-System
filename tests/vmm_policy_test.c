#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "nova/vmm.h"

int main(void) {
    const uint64_t default_pat = 0x0007040600070406ull;
    uint8_t pat_index = 0xffu;
    assert(nova_vmm_find_pat_index(default_pat, 0u, &pat_index));
    assert(pat_index == 3u);
    assert(nova_vmm_find_pat_index(default_pat, 4u, &pat_index));
    assert(pat_index == 1u);
    assert(!nova_vmm_find_pat_index(default_pat, 2u, &pat_index));
    assert(!nova_vmm_find_pat_index(UINT64_C(0x8080808080808080), 0u, &pat_index));
    assert(!nova_vmm_find_pat_index(UINT64_C(0x8484848484848484), 4u, &pat_index));
    assert(!nova_vmm_find_pat_index(default_pat, 0u, NULL));
    assert(nova_vmm_is_canonical(0x0000000000000000ull));
    assert(nova_vmm_is_canonical(0x00007fffffffffffull));
    assert(nova_vmm_is_canonical(0xffff800000000000ull));
    assert(nova_vmm_is_canonical(0xffffffffffffffffull));
    assert(!nova_vmm_is_canonical(0x0000800000000000ull));
    assert(!nova_vmm_is_canonical(0xffff7fffffffffffULL));
    assert(nova_vmm_validate_virtual_page(0x1000u));
    assert(nova_vmm_validate_virtual_page(0x00007ffffffff000ull));
    assert(!nova_vmm_validate_virtual_page(0x00007fffffffffffULL));
    assert(nova_vmm_validate_virtual_page(0xffff800000000000ull));
    assert(!nova_vmm_validate_virtual_page(0u));
    assert(!nova_vmm_validate_virtual_page(0x1001u));
    assert(!nova_vmm_validate_virtual_page(0x0000800000000000ull));

    assert(nova_vmm_validate_flags(0));
    assert(nova_vmm_validate_flags(NOVA_VMM_WRITE));
    assert(nova_vmm_validate_flags(NOVA_VMM_USER));
    assert(nova_vmm_validate_flags(NOVA_VMM_EXECUTE));
    assert(nova_vmm_validate_flags(NOVA_VMM_USER | NOVA_VMM_WRITE));
    assert(nova_vmm_validate_flags(NOVA_VMM_USER | NOVA_VMM_EXECUTE));
    assert(!nova_vmm_validate_flags(NOVA_VMM_WRITE | NOVA_VMM_EXECUTE));
    assert(nova_vmm_validate_flags(NOVA_VMM_CACHE_DISABLE));
    assert(nova_vmm_validate_flags(NOVA_VMM_WRITE_THROUGH));
    assert(nova_vmm_validate_flags(NOVA_VMM_WRITE | NOVA_VMM_CACHE_DISABLE));
    assert(!nova_vmm_validate_flags(NOVA_VMM_CACHE_DISABLE | NOVA_VMM_WRITE_THROUGH));
    assert(nova_vmm_validate_uncached_alias(0, 0u, 0xfee00000u, 0u));
    assert(nova_vmm_validate_uncached_alias(1, 0xfee00000u, 0xfee00000u,
                                             NOVA_VMM_CACHE_DISABLE));
    assert(!nova_vmm_validate_uncached_alias(1, 0xfee00000u, 0xfee00000u, 0u));
    assert(!nova_vmm_validate_uncached_alias(1, 0xfee01000u, 0xfee00000u,
                                              NOVA_VMM_CACHE_DISABLE));
    assert(!nova_vmm_validate_flags(1ull << 20));

    assert(((NOVA_VMM_USER_BASE >> 39) & 0x1ffu) ==
           NOVA_VMM_USER_PML4_INDEX);
    assert((((NOVA_VMM_USER_LIMIT - 1u) >> 39) & 0x1ffu) ==
           NOVA_VMM_USER_PML4_INDEX);
    assert(NOVA_VMM_USER_LIMIT - NOVA_VMM_USER_BASE ==
           UINT64_C(0x8000000000));
    assert(nova_vmm_is_user_aperture_address(NOVA_VMM_USER_BASE));
    assert(nova_vmm_is_user_aperture_address(NOVA_VMM_USER_LIMIT - 1u));
    assert(!nova_vmm_is_user_aperture_address(NOVA_VMM_USER_BASE - 0x1000u));
    assert(!nova_vmm_is_user_aperture_address(NOVA_VMM_USER_LIMIT));
    assert(nova_vmm_validate_user_mapping(
        NOVA_VMM_USER_BASE, NOVA_VMM_USER | NOVA_VMM_EXECUTE));
    assert(nova_vmm_validate_user_mapping(
        NOVA_VMM_USER_BASE + 0x1000u,
        NOVA_VMM_USER | NOVA_VMM_WRITE));
    assert(nova_vmm_validate_user_mapping(
        NOVA_VMM_USER_LIMIT - 0x1000u,
        NOVA_VMM_USER));
    assert(!nova_vmm_validate_user_mapping(
        NOVA_VMM_USER_BASE, NOVA_VMM_EXECUTE));
    assert(!nova_vmm_validate_user_mapping(
        NOVA_VMM_USER_BASE, NOVA_VMM_USER | NOVA_VMM_WRITE | NOVA_VMM_EXECUTE));
    assert(!nova_vmm_validate_user_mapping(
        NOVA_VMM_USER_BASE + 1u, NOVA_VMM_USER | NOVA_VMM_WRITE));
    assert(!nova_vmm_validate_user_mapping(
        NOVA_VMM_USER_BASE - 0x1000u, NOVA_VMM_USER | NOVA_VMM_WRITE));
    assert(!nova_vmm_validate_user_mapping(
        NOVA_VMM_USER_LIMIT, NOVA_VMM_USER | NOVA_VMM_WRITE));
    assert(!nova_vmm_validate_user_mapping(
        NOVA_VMM_USER_LIMIT - (0x1000u / 2u),
        NOVA_VMM_USER | NOVA_VMM_WRITE));
    assert(nova_vmm_validate_kernel_mapping(
        0x0000500000000000ull, NOVA_VMM_WRITE));
    assert(nova_vmm_validate_kernel_mapping(
        0xfffffe0000037000ull, NOVA_VMM_WRITE));
    assert(!nova_vmm_validate_kernel_mapping(
        NOVA_VMM_USER_BASE, NOVA_VMM_WRITE));
    assert(!nova_vmm_validate_kernel_mapping(
        0x0000500000000000ull, NOVA_VMM_USER | NOVA_VMM_WRITE));

    puts("Virtual-memory canonical-address, W^X and user-aperture policy tests passed.");
    return 0;
}
