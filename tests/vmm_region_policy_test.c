#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "nova/vmm_region_policy.h"

#define PAGE 4096u
#define USER_BASE UINT64_C(0x0000700000000000)
#define USER_LIMIT UINT64_C(0x0000708000000000)

int main(void) {
    assert(nova_vmm_region_policy_range_valid(
        USER_BASE, 1u, USER_BASE, USER_LIMIT, PAGE, 256u));
    assert(nova_vmm_region_policy_range_valid(
        USER_LIMIT - 4u * PAGE, 4u, USER_BASE, USER_LIMIT, PAGE, 256u));
    assert(!nova_vmm_region_policy_range_valid(
        USER_LIMIT - PAGE, 2u, USER_BASE, USER_LIMIT, PAGE, 256u));
    assert(!nova_vmm_region_policy_range_valid(
        USER_BASE + 1u, 1u, USER_BASE, USER_LIMIT, PAGE, 256u));
    assert(!nova_vmm_region_policy_range_valid(
        USER_BASE, 0u, USER_BASE, USER_LIMIT, PAGE, 256u));
    assert(!nova_vmm_region_policy_range_valid(
        USER_BASE, 257u, USER_BASE, USER_LIMIT, PAGE, 256u));
    assert(!nova_vmm_region_policy_range_valid(
        USER_BASE, 1u, USER_BASE, USER_LIMIT, 0u, 256u));
    assert(!nova_vmm_region_policy_range_valid(
        USER_BASE - PAGE, 1u, USER_BASE, USER_LIMIT, PAGE, 256u));

    assert(nova_vmm_region_policy_overlaps(USER_BASE, 4u,
                                            USER_BASE + 3u * PAGE, 2u, PAGE));
    assert(nova_vmm_region_policy_overlaps(USER_BASE, 4u,
                                            USER_BASE, 1u, PAGE));
    assert(!nova_vmm_region_policy_overlaps(USER_BASE, 4u,
                                             USER_BASE + 4u * PAGE, 2u, PAGE));
    assert(!nova_vmm_region_policy_overlaps(USER_BASE, 2u,
                                             USER_BASE + 4u * PAGE, 2u, PAGE));
    assert(nova_vmm_region_policy_overlaps(UINT64_MAX - PAGE, 2u,
                                            USER_BASE, 1u, PAGE));

    assert(nova_vmm_region_policy_capacity_valid(0u, 256u, 256u));
    assert(nova_vmm_region_policy_capacity_valid(128u, 128u, 256u));
    assert(!nova_vmm_region_policy_capacity_valid(250u, 7u, 256u));
    assert(!nova_vmm_region_policy_capacity_valid(257u, 0u, 256u));

    assert(nova_vmm_region_policy_copy_range_valid(
        USER_BASE, 1u, USER_BASE, USER_LIMIT, 1024u));
    assert(nova_vmm_region_policy_copy_range_valid(
        USER_LIMIT - 16u, 16u, USER_BASE, USER_LIMIT, 1024u));
    assert(!nova_vmm_region_policy_copy_range_valid(
        USER_LIMIT - 8u, 16u, USER_BASE, USER_LIMIT, 1024u));
    assert(!nova_vmm_region_policy_copy_range_valid(
        USER_BASE - 1u, 1u, USER_BASE, USER_LIMIT, 1024u));
    assert(!nova_vmm_region_policy_copy_range_valid(
        USER_BASE, 0u, USER_BASE, USER_LIMIT, 1024u));
    assert(!nova_vmm_region_policy_copy_range_valid(
        USER_BASE, 1025u, USER_BASE, USER_LIMIT, 1024u));
    assert(!nova_vmm_region_policy_copy_range_valid(
        UINT64_MAX - 4u, 16u, USER_BASE, UINT64_MAX, 1024u));
    assert(!nova_vmm_region_policy_copy_range_valid(
        USER_BASE, 1u, USER_BASE, USER_BASE, 1024u));

    puts("NOVA multi-page user-region and copy-range policy tests passed.");
    return 0;
}
