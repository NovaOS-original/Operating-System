#include <stddef.h>
#include <stdint.h>
#include "nova/vmm.h"
#include "nova/vmm_guard_policy.h"

size_t nova_vmm_guard_registry_find(const uint64_t *slots, size_t capacity,
                                   uint64_t virtual_page) {
    if (slots == NULL || capacity == 0u ||
        !nova_vmm_validate_virtual_page(virtual_page))
        return capacity;

    for (size_t i = 0; i < capacity; ++i) {
        if (slots[i] == virtual_page) return i;
    }
    return capacity;
}

int nova_vmm_guard_registry_contains(const uint64_t *slots, size_t capacity,
                                     uint64_t virtual_page) {
    return nova_vmm_guard_registry_find(slots, capacity, virtual_page) != capacity;
}

int nova_vmm_guard_registry_reserve(uint64_t *slots, size_t capacity,
                                    uint64_t virtual_page) {
    if (slots == NULL || capacity == 0u ||
        !nova_vmm_validate_virtual_page(virtual_page) ||
        nova_vmm_guard_registry_contains(slots, capacity, virtual_page))
        return 0;

    for (size_t i = 0; i < capacity; ++i) {
        if (slots[i] == 0u) {
            slots[i] = virtual_page;
            return 1;
        }
    }
    return 0;
}

int nova_vmm_guard_registry_release(uint64_t *slots, size_t capacity,
                                    uint64_t virtual_page) {
    if (slots == NULL || capacity == 0u ||
        !nova_vmm_validate_virtual_page(virtual_page))
        return 0;

    const size_t index =
        nova_vmm_guard_registry_find(slots, capacity, virtual_page);
    if (index == capacity) return 0;

    slots[index] = 0u;
    return 1;
}

size_t nova_vmm_guard_registry_count(const uint64_t *slots, size_t capacity) {
    if (slots == NULL || capacity == 0u) return 0u;

    size_t count = 0;
    for (size_t i = 0; i < capacity; ++i) {
        if (slots[i] != 0u) ++count;
    }
    return count;
}
