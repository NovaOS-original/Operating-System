#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "nova/vmm_guard_policy.h"

int main(void) {
    uint64_t slots[4] = {0u, 0u, 0u, 0u};
    const uint64_t first = 0x0000600000000000ull;
    const uint64_t second = first + 0x1000u;
    const uint64_t third = first + 0x2000u;
    const uint64_t fourth = first + 0x3000u;
    const uint64_t fifth = first + 0x4000u;

    assert(nova_vmm_guard_registry_count(slots, 4u) == 0u);
    assert(nova_vmm_guard_registry_find(slots, 4u, first) == 4u);
    assert(!nova_vmm_guard_registry_contains(slots, 4u, first));
    assert(!nova_vmm_guard_registry_reserve(NULL, 4u, first));
    assert(nova_vmm_guard_registry_find(NULL, 4u, first) == 4u);
    assert(!nova_vmm_guard_registry_contains(NULL, 4u, first));
    assert(!nova_vmm_guard_registry_release(NULL, 4u, first));
    assert(nova_vmm_guard_registry_count(NULL, 4u) == 0u);
    assert(!nova_vmm_guard_registry_reserve(slots, 0u, first));
    assert(!nova_vmm_guard_registry_reserve(slots, 4u, 0u));
    assert(!nova_vmm_guard_registry_reserve(slots, 4u, 0x1001u));
    assert(!nova_vmm_guard_registry_reserve(slots, 4u, 0x0000800000000000ull));

    assert(nova_vmm_guard_registry_reserve(slots, 4u, first));
    /* Duplicate detection is tested while spare capacity still exists. */
    assert(!nova_vmm_guard_registry_reserve(slots, 4u, first));
    assert(nova_vmm_guard_registry_count(slots, 4u) == 1u);
    assert(nova_vmm_guard_registry_reserve(slots, 4u, second));
    assert(nova_vmm_guard_registry_reserve(slots, 4u, third));
    assert(nova_vmm_guard_registry_reserve(slots, 4u, fourth));
    assert(nova_vmm_guard_registry_count(slots, 4u) == 4u);

    assert(nova_vmm_guard_registry_contains(slots, 4u, first));
    assert(nova_vmm_guard_registry_contains(slots, 4u, second));
    assert(nova_vmm_guard_registry_contains(slots, 4u, third));
    assert(nova_vmm_guard_registry_contains(slots, 4u, fourth));
    assert(nova_vmm_guard_registry_find(slots, 4u, third) < 4u);

    /* Duplicate requests and capacity exhaustion must fail without mutation. */
    assert(!nova_vmm_guard_registry_reserve(slots, 4u, first));
    assert(!nova_vmm_guard_registry_reserve(slots, 4u, fifth));
    assert(nova_vmm_guard_registry_count(slots, 4u) == 4u);
    assert(!nova_vmm_guard_registry_contains(slots, 4u, fifth));

    /* A missing or invalid release is rejected and leaves the registry intact. */
    assert(!nova_vmm_guard_registry_release(slots, 4u, fifth));
    assert(!nova_vmm_guard_registry_release(slots, 4u, 0x2001u));
    assert(nova_vmm_guard_registry_count(slots, 4u) == 4u);

    /* Releasing a slot makes capacity available for a different page. */
    assert(nova_vmm_guard_registry_release(slots, 4u, second));
    assert(!nova_vmm_guard_registry_contains(slots, 4u, second));
    assert(!nova_vmm_guard_registry_release(slots, 4u, second));
    assert(nova_vmm_guard_registry_count(slots, 4u) == 3u);
    assert(nova_vmm_guard_registry_reserve(slots, 4u, fifth));
    assert(nova_vmm_guard_registry_count(slots, 4u) == 4u);
    assert(nova_vmm_guard_registry_contains(slots, 4u, fifth));

    /* High canonical addresses are valid guard reservations as well. */
    const uint64_t high_canonical = 0xffff800000001000ull;
    assert(nova_vmm_guard_registry_release(slots, 4u, first));
    assert(nova_vmm_guard_registry_reserve(slots, 4u, high_canonical));
    assert(nova_vmm_guard_registry_contains(slots, 4u, high_canonical));

    puts("VMM guard registry duplicate, validation, capacity, release and reuse tests passed.");
    return 0;
}
