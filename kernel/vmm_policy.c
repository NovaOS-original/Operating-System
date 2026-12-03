#include <stddef.h>
#include <stdint.h>
#include "nova/vmm.h"

int nova_vmm_is_canonical(uint64_t address) {
    const uint64_t upper = address >> 48;
    const uint64_t sign = (address >> 47) & 1u;
    return sign ? upper == 0xffffu : upper == 0u;
}

int nova_vmm_find_pat_index(uint64_t pat_value, uint8_t memory_type,
                            uint8_t *index_out) {
    if (index_out == NULL) return 0;
    for (uint8_t index = 0; index < 8u; ++index) {
        const uint8_t entry = (uint8_t)((pat_value >> ((uint32_t)index * 8u)) & 0xffu);
        if (entry == memory_type) {
            *index_out = index;
            return 1;
        }
    }
    return 0;
}

int nova_vmm_validate_flags(uint64_t flags) {
    const uint64_t valid = NOVA_VMM_WRITE | NOVA_VMM_USER | NOVA_VMM_EXECUTE |
                           NOVA_VMM_CACHE_DISABLE | NOVA_VMM_WRITE_THROUGH;
    if ((flags & ~valid) != 0) return 0;
    if ((flags & NOVA_VMM_WRITE) && (flags & NOVA_VMM_EXECUTE)) return 0;
    if ((flags & NOVA_VMM_CACHE_DISABLE) &&
        (flags & NOVA_VMM_WRITE_THROUGH)) return 0;
    return 1;
}
