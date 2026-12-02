#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "nova/vmm.h"

int main(void) {
    assert(nova_vmm_is_canonical(0x0000000000000000ull));
    assert(nova_vmm_is_canonical(0x00007fffffffffffull));
    assert(nova_vmm_is_canonical(0xffff800000000000ull));
    assert(nova_vmm_is_canonical(0xffffffffffffffffull));
    assert(!nova_vmm_is_canonical(0x0000800000000000ull));
    assert(!nova_vmm_is_canonical(0xffff7fffffffffffULL));

    assert(nova_vmm_validate_flags(0));
    assert(nova_vmm_validate_flags(NOVA_VMM_WRITE));
    assert(nova_vmm_validate_flags(NOVA_VMM_USER));
    assert(nova_vmm_validate_flags(NOVA_VMM_EXECUTE));
    assert(nova_vmm_validate_flags(NOVA_VMM_USER | NOVA_VMM_WRITE));
    assert(nova_vmm_validate_flags(NOVA_VMM_USER | NOVA_VMM_EXECUTE));
    assert(!nova_vmm_validate_flags(NOVA_VMM_WRITE | NOVA_VMM_EXECUTE));
    assert(!nova_vmm_validate_flags(1ull << 20));

    puts("Virtual-memory canonical-address and W^X policy tests passed.");
    return 0;
}
