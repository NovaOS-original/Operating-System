#ifndef NOVA_LAPIC_H
#define NOVA_LAPIC_H

#include <stdint.h>

#define NOVA_LAPIC_XAPIC_ADDRESS_MASK UINT64_C(0x0000000ffffff000)

struct nova_lapic_summary {
    uint64_t physical_base;
    uint64_t virtual_base;
    uint32_t apic_id;
    uint32_t version;
    uint8_t enabled;
    uint8_t x2apic_mode;
};

/* Pure helpers for validation and SVR setup, covered by host tests. */
int nova_lapic_validate_base(uint64_t madt_base,
                             uint64_t apic_base_msr,
                             uint64_t physical_address_mask,
                             uint8_t has_apic,
                             uint64_t *validated_base);
uint32_t nova_lapic_enable_svr(uint32_t current_value,
                               uint8_t spurious_vector);

int nova_lapic_init(uint8_t cpu_has_apic, uint64_t madt_local_apic_base);
void nova_lapic_get_summary(struct nova_lapic_summary *summary);

#endif
