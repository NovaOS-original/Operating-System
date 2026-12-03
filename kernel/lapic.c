#include <stddef.h>
#include <stdint.h>
#include "nova/acpi.h"
#include "nova/lapic.h"
#include "nova/vmm.h"
#include "nova/interrupts.h"

#define IA32_APIC_BASE_MSR 0x1bu
#define IA32_APIC_BASE_ENABLE (UINT64_C(1) << 11)
#define IA32_APIC_BASE_X2APIC (UINT64_C(1) << 10)
#define APIC_ID_REGISTER 0x020u
#define APIC_VERSION_REGISTER 0x030u
#define APIC_EOI_REGISTER 0x0b0u
#define APIC_LVT_TIMER_REGISTER 0x320u
#define APIC_TIMER_INITIAL_COUNT_REGISTER 0x380u
#define APIC_TIMER_CURRENT_COUNT_REGISTER 0x390u
#define APIC_TIMER_DIVIDE_CONFIG_REGISTER 0x3e0u
#define APIC_TIMER_VECTOR 0x40u
#define APIC_TIMER_MASKED (1u << 16)
#define APIC_TIMER_PERIODIC (1u << 17)
#define APIC_TIMER_DIVIDE_BY_16 0x03u
#define APIC_TIMER_REFERENCE_TICKS 5u
#define APIC_TIMER_REFERENCE_HZ 100u
#define APIC_SPURIOUS_REGISTER 0x0f0u
#define APIC_SW_ENABLE (1u << 8)
#define APIC_SPURIOUS_VECTOR 0xffu
#define APIC_MMIO_PAGE_SIZE 4096u
#define APIC_MMIO_SEARCH_BASE UINT64_C(0xffff900200000000)
#define APIC_MMIO_SEARCH_SLOTS 1024u

static volatile uint32_t *lapic_registers;
static struct nova_lapic_summary lapic_summary;

static int lapic_fail(enum nova_lapic_status status) {
    lapic_summary.status = (uint8_t)status;
    return 0;
}

static uint64_t read_msr(uint32_t index) {
    uint32_t low, high;
    __asm__ volatile ("rdmsr" : "=a"(low), "=d"(high) : "c"(index));
    return ((uint64_t)high << 32) | low;
}

static void write_msr(uint32_t index, uint64_t value) {
    const uint32_t low = (uint32_t)value;
    const uint32_t high = (uint32_t)(value >> 32);
    __asm__ volatile ("wrmsr" : : "c"(index), "a"(low), "d"(high) : "memory");
}


static int find_free_mmio_virtual(uint64_t *virtual_address) {
    if (virtual_address == NULL) return 0;
    for (uint32_t i = 0; i < APIC_MMIO_SEARCH_SLOTS; ++i) {
        const uint64_t candidate = APIC_MMIO_SEARCH_BASE +
            (uint64_t)i * APIC_MMIO_PAGE_SIZE;
        uint64_t existing = 0;
        if (nova_vmm_is_canonical(candidate) &&
            !nova_vmm_translate(candidate, &existing, NULL)) {
            *virtual_address = candidate;
            return 1;
        }
    }
    return 0;
}

static volatile uint32_t *lapic_reg(uint32_t offset) {
    if (lapic_registers == NULL || (offset & 0x0fu) != 0u ||
        offset >= APIC_MMIO_PAGE_SIZE)
        return NULL;
    return &lapic_registers[offset / sizeof(uint32_t)];
}

static void lapic_rollback(uint64_t virtual_base, int mapping_installed,
                            uint64_t original_apic_base, int enabled_by_nova,
                            volatile uint32_t *spurious_register,
                            uint32_t original_svr, int restore_svr) {
    if (restore_svr && spurious_register != NULL)
        *spurious_register = original_svr;

    lapic_registers = NULL;
    if (mapping_installed) {
        uint64_t removed_physical = 0;
        (void)nova_vmm_unmap(virtual_base, &removed_physical);
    }
    if (enabled_by_nova)
        write_msr(IA32_APIC_BASE_MSR, original_apic_base);
}

int nova_lapic_init(uint8_t cpu_has_apic, uint64_t madt_local_apic_base) {
    if (lapic_summary.enabled) return 1;
    if (!cpu_has_apic) return lapic_fail(NOVA_LAPIC_NO_CPU_SUPPORT);
    if (madt_local_apic_base == 0u)
        return lapic_fail(NOVA_LAPIC_BAD_MADT_BASE);

    struct nova_vmm_stats vmm;
    nova_vmm_get_stats(&vmm);
    if (!vmm.ready || !vmm.nx_enabled || !vmm.write_protect_enabled)
        return lapic_fail(NOVA_LAPIC_VMM_NOT_READY);
    if (!vmm.uncached_mapping_supported)
        return lapic_fail(NOVA_LAPIC_NO_UC_MEMORY_TYPE);

    const uint64_t physical_mask = NOVA_LAPIC_XAPIC_ADDRESS_MASK;
    const uint64_t original_apic_base = read_msr(IA32_APIC_BASE_MSR);
    uint64_t validated_base = 0;
    if (!nova_lapic_validate_base(madt_local_apic_base, original_apic_base,
                                  physical_mask, cpu_has_apic,
                                  &validated_base))
        return lapic_fail(NOVA_LAPIC_INVALID_BASE_MSR);

    if (!nova_vmm_uncached_alias_safe(validated_base))
        return lapic_fail(NOVA_LAPIC_ALIAS_CONFLICT);

    uint64_t virtual_base = 0;
    if (!find_free_mmio_virtual(&virtual_base))
        return lapic_fail(NOVA_LAPIC_NO_VIRTUAL_SLOT);

    if (!nova_vmm_map(virtual_base, validated_base,
                      NOVA_VMM_WRITE | NOVA_VMM_CACHE_DISABLE))
        return lapic_fail(NOVA_LAPIC_MAP_FAILED);

    uint64_t translated_physical = 0;
    uint64_t effective_flags = 0;
    if (!nova_vmm_translate(virtual_base, &translated_physical, &effective_flags) ||
        translated_physical != validated_base ||
        (effective_flags & (NOVA_VMM_WRITE | NOVA_VMM_CACHE_DISABLE)) !=
            (NOVA_VMM_WRITE | NOVA_VMM_CACHE_DISABLE) ||
        (effective_flags & (NOVA_VMM_EXECUTE | NOVA_VMM_USER)) != 0u) {
        lapic_rollback(virtual_base, 1, original_apic_base, 0, NULL, 0, 0);
        return lapic_fail(NOVA_LAPIC_MAPPING_CHECK_FAILED);
    }

    int enabled_by_nova = 0;
    uint64_t apic_base_msr = original_apic_base;
    if ((apic_base_msr & IA32_APIC_BASE_ENABLE) == 0u) {
        enabled_by_nova = 1;
        apic_base_msr |= IA32_APIC_BASE_ENABLE;
        write_msr(IA32_APIC_BASE_MSR, apic_base_msr);
        apic_base_msr = read_msr(IA32_APIC_BASE_MSR);
    }

    if ((apic_base_msr & IA32_APIC_BASE_ENABLE) == 0u ||
        !nova_lapic_validate_base(madt_local_apic_base, apic_base_msr,
                                  physical_mask, cpu_has_apic,
                                  &validated_base)) {
        lapic_rollback(virtual_base, 1, original_apic_base,
                       enabled_by_nova, NULL, 0, 0);
        return lapic_fail(NOVA_LAPIC_GLOBAL_ENABLE_FAILED);
    }

    lapic_registers = (volatile uint32_t *)(uintptr_t)virtual_base;
    volatile uint32_t *version_register = lapic_reg(APIC_VERSION_REGISTER);
    volatile uint32_t *id_register = lapic_reg(APIC_ID_REGISTER);
    volatile uint32_t *spurious_register = lapic_reg(APIC_SPURIOUS_REGISTER);
    if (version_register == NULL || id_register == NULL ||
        spurious_register == NULL) {
        lapic_rollback(virtual_base, 1, original_apic_base,
                       enabled_by_nova, NULL, 0, 0);
        return lapic_fail(NOVA_LAPIC_REGISTER_ACCESS_FAILED);
    }

    const uint32_t version = *version_register;
    const uint8_t version_id = (uint8_t)(version & 0xffu);
    if (version_id == 0u || version_id == 0xffu) {
        lapic_rollback(virtual_base, 1, original_apic_base,
                       enabled_by_nova, NULL, 0, 0);
        return lapic_fail(NOVA_LAPIC_BAD_VERSION);
    }

    const uint32_t original_svr = *spurious_register;
    *spurious_register = nova_lapic_enable_svr(original_svr,
                                                APIC_SPURIOUS_VECTOR);
    const uint32_t verified_svr = *spurious_register;
    if ((verified_svr & APIC_SW_ENABLE) == 0u ||
        (verified_svr & 0xffu) != APIC_SPURIOUS_VECTOR) {
        lapic_rollback(virtual_base, 1, original_apic_base,
                       enabled_by_nova, spurious_register,
                       original_svr, 1);
        return lapic_fail(NOVA_LAPIC_SPURIOUS_VECTOR_FAILED);
    }

    lapic_summary.physical_base = validated_base;
    lapic_summary.virtual_base = virtual_base;
    lapic_summary.apic_id = (*id_register >> 24) & 0xffu;
    lapic_summary.version = version;
    lapic_summary.enabled = 1u;
    lapic_summary.x2apic_mode = 0u;
    lapic_summary.status = NOVA_LAPIC_READY;
    return 1;
}

int nova_lapic_timer_init(uint32_t frequency_hz) {
    if (!lapic_summary.enabled || lapic_summary.status != NOVA_LAPIC_READY)
        return 0;
    if (frequency_hz == 0u || frequency_hz > 10000u) {
        lapic_summary.timer_status = NOVA_LAPIC_TIMER_BAD_FREQUENCY;
        return 0;
    }
    uint64_t flags = 0;
    __asm__ volatile ("pushfq; popq %0" : "=r"(flags));
    if ((flags & (UINT64_C(1) << 9)) == 0u) {
        lapic_summary.timer_status = NOVA_LAPIC_TIMER_INTERRUPTS_DISABLED;
        return 0;
    }

    volatile uint32_t *lvt = lapic_reg(APIC_LVT_TIMER_REGISTER);
    volatile uint32_t *initial = lapic_reg(APIC_TIMER_INITIAL_COUNT_REGISTER);
    volatile uint32_t *current = lapic_reg(APIC_TIMER_CURRENT_COUNT_REGISTER);
    volatile uint32_t *divide = lapic_reg(APIC_TIMER_DIVIDE_CONFIG_REGISTER);
    if (lvt == NULL || initial == NULL || current == NULL || divide == NULL) {
        lapic_summary.timer_status = NOVA_LAPIC_TIMER_COUNTER_INVALID;
        return 0;
    }

    /* Keep the local timer masked while measuring its decrement rate. */
    *lvt = APIC_TIMER_VECTOR | APIC_TIMER_MASKED;
    *divide = APIC_TIMER_DIVIDE_BY_16;
    *initial = 0u;

    /* Synchronize the start of the APIC measurement to a PIT tick edge. */
    const uint64_t sync_tick = nova_timer_ticks();
    while (nova_timer_ticks() == sync_tick)
        __asm__ volatile ("hlt");
    *initial = UINT32_MAX;
    const uint64_t pit_start = nova_timer_ticks();
    while ((nova_timer_ticks() - pit_start) < APIC_TIMER_REFERENCE_TICKS)
        __asm__ volatile ("hlt");

    const uint32_t remaining = *current;
    *initial = 0u;
    if (remaining == UINT32_MAX || remaining == 0u) {
        lapic_summary.timer_status = NOVA_LAPIC_TIMER_COUNTER_INVALID;
        return 0;
    }

    const uint32_t elapsed = UINT32_MAX - remaining;
    uint32_t calibrated_count = 0;
    if (!nova_lapic_timer_calibrate_count(elapsed,
            APIC_TIMER_REFERENCE_TICKS, APIC_TIMER_REFERENCE_HZ,
            frequency_hz, &calibrated_count)) {
        lapic_summary.timer_status = NOVA_LAPIC_TIMER_CALIBRATION_FAILED;
        return 0;
    }

    /* Unmask only the local APIC timer vector; IOAPIC device routes stay masked. */
    *lvt = APIC_TIMER_VECTOR | APIC_TIMER_PERIODIC;
    *initial = calibrated_count;
    lapic_summary.timer_ready = 1u;
    lapic_summary.timer_frequency_hz = frequency_hz;
    lapic_summary.timer_initial_count = calibrated_count;
    lapic_summary.timer_status = NOVA_LAPIC_TIMER_READY;
    return 1;
}

void nova_lapic_timer_stop(void) {
    if (lapic_registers == NULL) return;
    volatile uint32_t *lvt = lapic_reg(APIC_LVT_TIMER_REGISTER);
    volatile uint32_t *initial = lapic_reg(APIC_TIMER_INITIAL_COUNT_REGISTER);
    if (lvt != NULL) *lvt = APIC_TIMER_VECTOR | APIC_TIMER_MASKED;
    if (initial != NULL) *initial = 0u;
    if (lapic_summary.timer_ready)
        lapic_summary.timer_status = NOVA_LAPIC_TIMER_DELIVERY_FAILED;
    lapic_summary.timer_ready = 0u;
}

void nova_lapic_eoi(void) {
    volatile uint32_t *eoi = lapic_reg(APIC_EOI_REGISTER);
    if (eoi != NULL) *eoi = 0u;
}

void nova_lapic_get_summary(struct nova_lapic_summary *summary) {
    if (summary == NULL) return;
    for (size_t i = 0; i < sizeof(*summary); ++i)
        ((uint8_t *)summary)[i] = ((const uint8_t *)&lapic_summary)[i];
}
