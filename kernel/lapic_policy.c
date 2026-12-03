#include <stddef.h>
#include <stdint.h>
#include "nova/lapic.h"

#define IA32_APIC_BASE_ENABLE (UINT64_C(1) << 11)
#define IA32_APIC_BASE_X2APIC (UINT64_C(1) << 10)

int nova_lapic_validate_base(uint64_t madt_base,
                             uint64_t apic_base_msr,
                             uint64_t physical_address_mask,
                             uint8_t has_apic,
                             uint64_t *validated_base) {
    if (!has_apic || validated_base == NULL || madt_base == 0u ||
        (madt_base & 0xfffu) != 0u ||
        (madt_base & ~physical_address_mask) != 0u ||
        (apic_base_msr & IA32_APIC_BASE_X2APIC) != 0u)
        return 0;

    const uint64_t msr_base = apic_base_msr & physical_address_mask;
    if (msr_base == 0u || (msr_base & 0xfffu) != 0u ||
        msr_base != madt_base)
        return 0;

    *validated_base = msr_base;
    return 1;
}

uint32_t nova_lapic_enable_svr(uint32_t current_value,
                               uint8_t spurious_vector) {
    return (current_value & ~UINT32_C(0x1ff)) |
           (uint32_t)spurious_vector | (UINT32_C(1) << 8);
}
