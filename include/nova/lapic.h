#ifndef NOVA_LAPIC_H
#define NOVA_LAPIC_H

#include <stdint.h>

#define NOVA_LAPIC_XAPIC_ADDRESS_MASK UINT64_C(0x0000000ffffff000)

enum nova_lapic_status {
    NOVA_LAPIC_NOT_ATTEMPTED = 0,
    NOVA_LAPIC_READY = 1,
    NOVA_LAPIC_NO_CPU_SUPPORT = 2,
    NOVA_LAPIC_BAD_MADT_BASE = 3,
    NOVA_LAPIC_VMM_NOT_READY = 4,
    NOVA_LAPIC_NO_UC_MEMORY_TYPE = 5,
    NOVA_LAPIC_INVALID_BASE_MSR = 6,
    NOVA_LAPIC_ALIAS_CONFLICT = 7,
    NOVA_LAPIC_NO_VIRTUAL_SLOT = 8,
    NOVA_LAPIC_MAP_FAILED = 9,
    NOVA_LAPIC_MAPPING_CHECK_FAILED = 10,
    NOVA_LAPIC_GLOBAL_ENABLE_FAILED = 11,
    NOVA_LAPIC_REGISTER_ACCESS_FAILED = 12,
    NOVA_LAPIC_BAD_VERSION = 13,
    NOVA_LAPIC_SPURIOUS_VECTOR_FAILED = 14
};

enum nova_lapic_timer_status {
    NOVA_LAPIC_TIMER_NOT_ATTEMPTED = 0,
    NOVA_LAPIC_TIMER_READY = 1,
    NOVA_LAPIC_TIMER_BAD_FREQUENCY = 2,
    NOVA_LAPIC_TIMER_INTERRUPTS_DISABLED = 3,
    NOVA_LAPIC_TIMER_COUNTER_INVALID = 4,
    NOVA_LAPIC_TIMER_CALIBRATION_FAILED = 5,
    NOVA_LAPIC_TIMER_DELIVERY_FAILED = 6
};

struct nova_lapic_summary {
    uint64_t physical_base;
    uint64_t virtual_base;
    uint32_t apic_id;
    uint32_t version;
    uint8_t enabled;
    uint8_t x2apic_mode;
    uint8_t status;
    uint8_t timer_ready;
    uint8_t timer_status;
    uint32_t timer_frequency_hz;
    uint32_t timer_initial_count;
};

/* Pure helpers for validation and SVR setup, covered by host tests. */
int nova_lapic_validate_base(uint64_t madt_base,
                             uint64_t apic_base_msr,
                             uint64_t physical_address_mask,
                             uint8_t has_apic,
                             uint64_t *validated_base);
uint32_t nova_lapic_enable_svr(uint32_t current_value,
                               uint8_t spurious_vector);
int nova_lapic_timer_calibrate_count(uint32_t elapsed_count,
                                     uint32_t reference_ticks,
                                     uint32_t reference_hz,
                                     uint32_t target_hz,
                                     uint32_t *initial_count);

int nova_lapic_init(uint8_t cpu_has_apic, uint64_t madt_local_apic_base);
int nova_lapic_timer_init(uint32_t frequency_hz);
void nova_lapic_timer_stop(void);
void nova_lapic_eoi(void);
void nova_lapic_get_summary(struct nova_lapic_summary *summary);

#endif
