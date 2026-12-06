#include <stddef.h>
#include <stdint.h>
#include "nova/acpi.h"
#include "nova/ioapic.h"
#include "nova/lapic.h"
#include "nova/vmm.h"

#define IOAPIC_REGSEL_OFFSET 0x00u
#define IOAPIC_IOWIN_OFFSET  0x10u
#define IOAPIC_REG_ID        0x00u
#define IOAPIC_REG_VERSION   0x01u
#define IOAPIC_REG_REDIR     0x10u
#define IOAPIC_REDIR_MASKED  (1u << 16)
#define IOAPIC_PAGE_SIZE     4096u
#define IOAPIC_VIRTUAL_BASE  UINT64_C(0xffff900300000000)
#define IOAPIC_VIRTUAL_SLOTS 1024u

struct ioapic_runtime {
    volatile uint32_t *regsel;
    volatile uint32_t *window;
    struct nova_ioapic_controller_summary report;
    uint8_t route_configured[120];
    uint8_t route_unmasked[120];
};

static struct ioapic_runtime ioapics[NOVA_IOAPIC_MAX_CONTROLLERS];
static struct nova_ioapic_summary ioapic_summary;

static uint64_t irq_save(void) {
    uint64_t flags;
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    return flags;
}

static void irq_restore(uint64_t flags) {
    if ((flags & (UINT64_C(1) << 9)) != 0u)
        __asm__ volatile ("sti" : : : "memory");
}

static uint32_t ioapic_read(struct ioapic_runtime *controller, uint8_t reg) {
    const uint64_t flags = irq_save();
    *controller->regsel = reg;
    __asm__ volatile ("" : : : "memory");
    const uint32_t value = *controller->window;
    __asm__ volatile ("" : : : "memory");
    irq_restore(flags);
    return value;
}

static void ioapic_write(struct ioapic_runtime *controller, uint8_t reg,
                         uint32_t value) {
    const uint64_t flags = irq_save();
    *controller->regsel = reg;
    __asm__ volatile ("" : : : "memory");
    *controller->window = value;
    __asm__ volatile ("" : : : "memory");
    irq_restore(flags);
}

static int find_virtual_page(uint32_t slot, uint64_t *virtual_address) {
    if (virtual_address == NULL || slot >= IOAPIC_VIRTUAL_SLOTS) return 0;
    const uint64_t candidate = IOAPIC_VIRTUAL_BASE +
        (uint64_t)slot * IOAPIC_PAGE_SIZE;
    uint64_t existing = 0;
    if (!nova_vmm_is_canonical(candidate) ||
        nova_vmm_translate(candidate, &existing, NULL))
        return 0;
    *virtual_address = candidate;
    return 1;
}

static void release_mappings(void) {
    for (uint8_t i = 0; i < ioapic_summary.controller_count; ++i) {
        const uint64_t virtual_address =
            ioapics[i].report.virtual_address;
        if (virtual_address != 0u) {
            uint64_t removed = 0;
            (void)nova_vmm_unmap(virtual_address, &removed);
        }
        ioapics[i].regsel = NULL;
        ioapics[i].window = NULL;
    }
    ioapic_summary.controller_count = 0u;
}

static int fail(enum nova_ioapic_status status, int release) {
    if (release) {
        release_mappings();
        ioapic_summary.total_redirection_entries = 0u;
        ioapic_summary.total_masked_entries = 0u;
    }
    ioapic_summary.status = (uint8_t)status;
    ioapic_summary.ready = 0u;
    return 0;
}

static int validate_isa_overrides(const struct nova_acpi_summary *acpi) {
    if (acpi->irq_overrides_stored != acpi->interrupt_source_override_count)
        return 0;
    for (uint8_t i = 0; i < acpi->irq_overrides_stored; ++i) {
        const struct nova_acpi_irq_override_record *override =
            &acpi->irq_overrides[i];
        uint8_t active_low = 0, level_trigger = 0;
        if (!nova_ioapic_decode_isa_override(override->bus,
                override->source_irq, override->flags,
                &active_low, &level_trigger))
            return 0;
        (void)active_low;
        (void)level_trigger;
    }
    return 1;
}

static struct ioapic_runtime *find_controller_for_gsi(uint32_t gsi,
                                                       uint16_t *index) {
    if (!ioapic_summary.ready || index == NULL) return NULL;
    for (uint8_t i = 0; i < ioapic_summary.controller_count; ++i) {
        struct ioapic_runtime *runtime = &ioapics[i];
        if (nova_ioapic_gsi_to_index(runtime->report.gsi_base,
                runtime->report.redirection_entries, gsi, index))
            return runtime;
    }
    return NULL;
}

int nova_ioapic_init(const struct nova_acpi_summary *acpi) {
    if (ioapic_summary.ready) return 1;
    for (size_t i = 0; i < sizeof(ioapic_summary); ++i)
        ((uint8_t *)&ioapic_summary)[i] = 0;
    for (size_t i = 0; i < sizeof(ioapics); ++i)
        ((uint8_t *)ioapics)[i] = 0;

    if (acpi == NULL || !acpi->ready || !acpi->found_madt ||
        acpi->io_apic_count == 0u || acpi->io_apics_stored == 0u)
        return fail(NOVA_IOAPIC_NO_MADT_DATA, 0);
    if (acpi->io_apics_stored != acpi->io_apic_count ||
        acpi->io_apics_stored > NOVA_IOAPIC_MAX_CONTROLLERS ||
        !validate_isa_overrides(acpi))
        return fail(NOVA_IOAPIC_MADT_TRUNCATED, 0);

    struct nova_lapic_summary local_apic;
    nova_lapic_get_summary(&local_apic);
    if (!local_apic.enabled || local_apic.status != NOVA_LAPIC_READY)
        return fail(NOVA_IOAPIC_LAPIC_NOT_READY, 0);

    struct nova_vmm_stats vmm;
    nova_vmm_get_stats(&vmm);
    if (!vmm.ready || !vmm.uncached_mapping_supported)
        return fail(NOVA_IOAPIC_VMM_NOT_READY, 0);

    const uint8_t count = acpi->io_apics_stored;
    for (uint8_t i = 0; i < count; ++i) {
        const struct nova_acpi_ioapic_record *record = &acpi->io_apics[i];
        if (record->physical_address == 0u ||
            (record->physical_address & (IOAPIC_PAGE_SIZE - 1u)) != 0u)
            return fail(NOVA_IOAPIC_INVALID_RECORD, 1);
        if (!nova_vmm_uncached_alias_safe(record->physical_address))
            return fail(NOVA_IOAPIC_ALIAS_CONFLICT, 1);

        uint64_t virtual_address = 0;
        uint8_t found_slot = 0u;
        for (uint32_t slot = i; slot < IOAPIC_VIRTUAL_SLOTS; ++slot) {
            if (find_virtual_page(slot, &virtual_address)) {
                found_slot = 1u;
                break;
            }
        }
        if (!found_slot) return fail(NOVA_IOAPIC_NO_VIRTUAL_SLOT, 1);

        if (!nova_vmm_map(virtual_address, record->physical_address,
                          NOVA_VMM_WRITE | NOVA_VMM_CACHE_DISABLE))
            return fail(NOVA_IOAPIC_MAP_FAILED, 1);

        uint64_t translated = 0, effective_flags = 0;
        if (!nova_vmm_translate(virtual_address, &translated, &effective_flags) ||
            translated != record->physical_address ||
            (effective_flags & (NOVA_VMM_WRITE | NOVA_VMM_CACHE_DISABLE)) !=
                (NOVA_VMM_WRITE | NOVA_VMM_CACHE_DISABLE) ||
            (effective_flags & (NOVA_VMM_EXECUTE | NOVA_VMM_USER)) != 0u) {
            uint64_t removed = 0;
            (void)nova_vmm_unmap(virtual_address, &removed);
            return fail(NOVA_IOAPIC_MAPPING_CHECK_FAILED, 1);
        }

        struct ioapic_runtime *runtime = &ioapics[i];
        runtime->regsel = (volatile uint32_t *)(uintptr_t)virtual_address;
        runtime->window = (volatile uint32_t *)(uintptr_t)
            (virtual_address + IOAPIC_IOWIN_OFFSET);
        runtime->report.physical_address = record->physical_address;
        runtime->report.virtual_address = virtual_address;
        runtime->report.gsi_base = record->gsi_base;
        runtime->report.id = record->id;

        ioapic_summary.controller_count = (uint8_t)(i + 1u);

        const uint32_t hardware_id_register =
            ioapic_read(runtime, IOAPIC_REG_ID);
        const uint8_t hardware_id = (uint8_t)((hardware_id_register >> 24) & 0x0fu);
        ioapic_summary.expected_id = (uint8_t)(record->id & 0x0fu);
        ioapic_summary.observed_id = hardware_id;
        ioapic_summary.id_mismatch_valid = 1u;
        if (hardware_id != ioapic_summary.expected_id)
            return fail(NOVA_IOAPIC_ID_MISMATCH, 1);

        const uint32_t version = ioapic_read(runtime, IOAPIC_REG_VERSION);
        uint16_t redirection_entries = 0;
        if (!nova_ioapic_validate_version(version, &redirection_entries) ||
            !nova_ioapic_validate_gsi_range(record->gsi_base,
                                             redirection_entries))
            return fail(NOVA_IOAPIC_BAD_VERSION, 1);

        runtime->report.version = (uint8_t)(version & 0xffu);
        runtime->report.redirection_entries = redirection_entries;
        ioapic_summary.total_redirection_entries += redirection_entries;

        for (uint8_t j = 0; j < i; ++j) {
            const struct nova_ioapic_controller_summary *other =
                &ioapics[j].report;
            if (nova_ioapic_ranges_overlap(other->gsi_base,
                    other->redirection_entries, record->gsi_base,
                    redirection_entries))
                return fail(NOVA_IOAPIC_GSI_OVERLAP, 1);
        }
    }

    /* All controllers have been validated. Mask all routes before exposing
       the initialized state; this milestone deliberately enables no device IRQ. */
    for (uint8_t i = 0; i < ioapic_summary.controller_count; ++i) {
        struct ioapic_runtime *runtime = &ioapics[i];
        const uint16_t count_entries = runtime->report.redirection_entries;
        for (uint16_t pin = 0; pin < count_entries; ++pin) {
            const uint8_t low_register =
                (uint8_t)(IOAPIC_REG_REDIR + (uint32_t)pin * 2u);
            const uint8_t high_register = (uint8_t)(low_register + 1u);

            const uint64_t saved_flags = irq_save();
            const uint32_t old_low = ioapic_read(runtime, low_register);
            const uint32_t old_high = ioapic_read(runtime, high_register);
            ioapic_write(runtime, low_register,
                         nova_ioapic_mask_low_word(old_low));

            const uint32_t verify_low = ioapic_read(runtime, low_register);
            const uint32_t verify_high = ioapic_read(runtime, high_register);
            irq_restore(saved_flags);
            if ((verify_low & IOAPIC_REDIR_MASKED) == 0u ||
                verify_high != old_high)
                return fail(NOVA_IOAPIC_MASK_VERIFY_FAILED, 0);

            ++runtime->report.masked_entries;
            ++ioapic_summary.total_masked_entries;
        }
    }

    for (uint8_t i = 0; i < ioapic_summary.controller_count; ++i)
        ioapic_summary.controllers[i] = ioapics[i].report;

    ioapic_summary.ready = 1u;
    ioapic_summary.status = NOVA_IOAPIC_READY;
    return 1;
}

int nova_ioapic_route_gsi(uint32_t gsi, uint8_t vector,
                          uint8_t destination_apic_id,
                          uint8_t active_low, uint8_t level_trigger) {
    uint16_t index = 0;
    struct ioapic_runtime *runtime = find_controller_for_gsi(gsi, &index);
    if (runtime == NULL) {
        ioapic_summary.status = NOVA_IOAPIC_GSI_NOT_FOUND;
        return 0;
    }

    const uint8_t low_register =
        (uint8_t)(IOAPIC_REG_REDIR + (uint32_t)index * 2u);
    const uint8_t high_register = (uint8_t)(low_register + 1u);
    const uint64_t flags = irq_save();
    const uint32_t old_low = ioapic_read(runtime, low_register);
    uint32_t new_low = 0, new_high = 0;
    if (!nova_ioapic_encode_route(vector, destination_apic_id,
            active_low, level_trigger, old_low, &new_low, &new_high)) {
        irq_restore(flags);
        ioapic_summary.status = NOVA_IOAPIC_ROUTE_INVALID;
        return 0;
    }

    /* Mask first, then set destination, then write the final masked route. */
    ioapic_write(runtime, low_register,
                 nova_ioapic_mask_low_word(old_low));
    ioapic_write(runtime, high_register, new_high);
    ioapic_write(runtime, low_register, new_low);

    const uint32_t verify_low = ioapic_read(runtime, low_register);
    const uint32_t verify_high = ioapic_read(runtime, high_register);
    irq_restore(flags);
    if ((verify_low & 0x0000ffffu) != (new_low & 0x0000ffffu) ||
        (verify_low & IOAPIC_REDIR_MASKED) == 0u ||
        verify_high != new_high) {
        ioapic_summary.status = NOVA_IOAPIC_ROUTE_VERIFY_FAILED;
        return 0;
    }
    if (runtime->route_unmasked[index] != 0u) {
        runtime->route_unmasked[index] = 0u;
        if (runtime->report.masked_entries < runtime->report.redirection_entries)
            ++runtime->report.masked_entries;
        if (ioapic_summary.total_masked_entries <
            ioapic_summary.total_redirection_entries)
            ++ioapic_summary.total_masked_entries;
        if (ioapic_summary.unmasked_routes > 0u)
            --ioapic_summary.unmasked_routes;
    }
    if (runtime->route_configured[index] == 0u) {
        runtime->route_configured[index] = 1u;
        ++runtime->report.configured_routes;
        ++ioapic_summary.configured_routes;
    }
    ioapic_summary.controllers[(size_t)(runtime - ioapics)] = runtime->report;
    return 1;
}

int nova_ioapic_set_gsi_mask(uint32_t gsi, uint8_t masked) {
    if (masked > 1u) {
        ioapic_summary.status = NOVA_IOAPIC_ROUTE_INVALID;
        return 0;
    }
    uint16_t index = 0;
    struct ioapic_runtime *runtime = find_controller_for_gsi(gsi, &index);
    if (runtime == NULL) {
        ioapic_summary.status = NOVA_IOAPIC_GSI_NOT_FOUND;
        return 0;
    }

    const uint8_t low_register =
        (uint8_t)(IOAPIC_REG_REDIR + (uint32_t)index * 2u);
    const uint64_t flags = irq_save();
    if (runtime->route_configured[index] == 0u) {
        irq_restore(flags);
        ioapic_summary.status = NOVA_IOAPIC_ROUTE_INVALID;
        return 0;
    }
    uint32_t low = ioapic_read(runtime, low_register);
    if (masked) low |= IOAPIC_REDIR_MASKED;
    else low &= ~IOAPIC_REDIR_MASKED;
    ioapic_write(runtime, low_register, low);
    const uint32_t verify = ioapic_read(runtime, low_register);
    irq_restore(flags);

    if (((verify & IOAPIC_REDIR_MASKED) != 0u) != (masked != 0u)) {
        ioapic_summary.status = NOVA_IOAPIC_ROUTE_VERIFY_FAILED;
        return 0;
    }
    const uint8_t was_unmasked = runtime->route_unmasked[index];
    const uint8_t is_unmasked = (uint8_t)(masked == 0u);
    if (was_unmasked != is_unmasked) {
        runtime->route_unmasked[index] = is_unmasked;
        if (is_unmasked) {
            if (runtime->report.masked_entries > 0u)
                --runtime->report.masked_entries;
            if (ioapic_summary.total_masked_entries > 0u)
                --ioapic_summary.total_masked_entries;
            ++ioapic_summary.unmasked_routes;
        } else {
            if (runtime->report.masked_entries < runtime->report.redirection_entries)
                ++runtime->report.masked_entries;
            if (ioapic_summary.total_masked_entries <
                ioapic_summary.total_redirection_entries)
                ++ioapic_summary.total_masked_entries;
            if (ioapic_summary.unmasked_routes > 0u)
                --ioapic_summary.unmasked_routes;
        }
        ioapic_summary.controllers[(size_t)(runtime - ioapics)] = runtime->report;
    }
    return 1;
}

void nova_ioapic_get_summary(struct nova_ioapic_summary *summary) {
    if (summary == NULL) return;
    for (size_t i = 0; i < sizeof(*summary); ++i)
        ((uint8_t *)summary)[i] = ((const uint8_t *)&ioapic_summary)[i];
}
