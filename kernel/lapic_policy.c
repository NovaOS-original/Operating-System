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

int nova_lapic_timer_calibrate_count(uint32_t elapsed_count,
                                     uint32_t reference_ticks,
                                     uint32_t reference_hz,
                                     uint32_t target_hz,
                                     uint32_t *initial_count) {
    if (elapsed_count == 0u || reference_ticks == 0u ||
        reference_hz == 0u || target_hz == 0u || initial_count == NULL)
        return 0;

    const uint64_t numerator = (uint64_t)elapsed_count * reference_hz;
    const uint64_t denominator = (uint64_t)reference_ticks * target_hz;
    if (denominator == 0u) return 0;

    const uint64_t reload = numerator / denominator;
    if (reload == 0u || reload > UINT32_MAX) return 0;
    *initial_count = (uint32_t)reload;
    return 1;
}
