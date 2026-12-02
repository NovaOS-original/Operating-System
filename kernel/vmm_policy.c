#include <stdint.h>
#include "nova/vmm.h"

int nova_vmm_is_canonical(uint64_t address) {
    const uint64_t upper = address >> 48;
    const uint64_t sign = (address >> 47) & 1u;
    return sign ? upper == 0xffffu : upper == 0u;
}

int nova_vmm_validate_flags(uint64_t flags) {
    const uint64_t valid = NOVA_VMM_WRITE | NOVA_VMM_USER | NOVA_VMM_EXECUTE;
    if ((flags & ~valid) != 0) return 0;
    if ((flags & NOVA_VMM_WRITE) && (flags & NOVA_VMM_EXECUTE)) return 0;
    return 1;
}
