#ifndef NOVA_VMM_GUARD_POLICY_H
#define NOVA_VMM_GUARD_POLICY_H

#include <stddef.h>
#include <stdint.h>

#define NOVA_VMM_GUARD_PAGE_CAPACITY 256u

/*
 * Pure helpers for the bounded unmapped-page registry. A zero slot means free;
 * page zero is invalid for reservations, so it cannot collide with the sentinel.
 */
size_t nova_vmm_guard_registry_find(const uint64_t *slots, size_t capacity,
                                   uint64_t virtual_page);
int nova_vmm_guard_registry_contains(const uint64_t *slots, size_t capacity,
                                     uint64_t virtual_page);
int nova_vmm_guard_registry_reserve(uint64_t *slots, size_t capacity,
                                    uint64_t virtual_page);
int nova_vmm_guard_registry_release(uint64_t *slots, size_t capacity,
                                    uint64_t virtual_page);
size_t nova_vmm_guard_registry_count(const uint64_t *slots, size_t capacity);

#endif
