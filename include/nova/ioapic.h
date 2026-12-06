#ifndef NOVA_IOAPIC_H
#define NOVA_IOAPIC_H

#include <stdint.h>
#include "nova/acpi.h"

#define NOVA_IOAPIC_MAX_CONTROLLERS NOVA_ACPI_MAX_IO_APICS

enum nova_ioapic_status {
    NOVA_IOAPIC_NOT_ATTEMPTED = 0,
    NOVA_IOAPIC_READY = 1,
    NOVA_IOAPIC_NO_MADT_DATA = 2,
    NOVA_IOAPIC_MADT_TRUNCATED = 3,
    NOVA_IOAPIC_LAPIC_NOT_READY = 4,
    NOVA_IOAPIC_VMM_NOT_READY = 5,
    NOVA_IOAPIC_INVALID_RECORD = 6,
    NOVA_IOAPIC_ALIAS_CONFLICT = 7,
    NOVA_IOAPIC_NO_VIRTUAL_SLOT = 8,
    NOVA_IOAPIC_MAP_FAILED = 9,
    NOVA_IOAPIC_MAPPING_CHECK_FAILED = 10,
    NOVA_IOAPIC_ID_MISMATCH = 11,
    NOVA_IOAPIC_BAD_VERSION = 12,
    NOVA_IOAPIC_GSI_OVERLAP = 13,
    NOVA_IOAPIC_MASK_VERIFY_FAILED = 14,
    NOVA_IOAPIC_ROUTE_INVALID = 15,
    NOVA_IOAPIC_GSI_NOT_FOUND = 16,
    NOVA_IOAPIC_ROUTE_VERIFY_FAILED = 17
};

struct nova_ioapic_controller_summary {
    uint64_t physical_address;
    uint64_t virtual_address;
    uint32_t gsi_base;
    uint16_t redirection_entries;
    uint16_t masked_entries;
    uint16_t configured_routes;
    uint16_t unmasked_routes;
    uint8_t id;
    uint8_t version;
};

struct nova_ioapic_summary {
    struct nova_ioapic_controller_summary controllers[NOVA_IOAPIC_MAX_CONTROLLERS];
    uint32_t total_redirection_entries;
    uint32_t total_masked_entries;
    uint32_t configured_routes;
    uint32_t unmasked_routes;
    uint8_t controller_count;
    uint8_t ready;
    uint8_t status;
    uint8_t expected_id;
    uint8_t observed_id;
    uint8_t id_mismatch_valid;
};

int nova_ioapic_validate_version(uint32_t version, uint16_t *entry_count);
int nova_ioapic_validate_gsi_range(uint32_t gsi_base, uint16_t entry_count);
int nova_ioapic_ranges_overlap(uint32_t first_base, uint16_t first_count,
                               uint32_t second_base, uint16_t second_count);
int nova_ioapic_gsi_to_index(uint32_t gsi_base, uint16_t entry_count,
                             uint32_t gsi, uint16_t *index);
uint32_t nova_ioapic_mask_low_word(uint32_t current_low);
int nova_ioapic_decode_isa_override(uint8_t bus, uint8_t source_irq,
                                    uint16_t flags, uint8_t *active_low,
                                    uint8_t *level_trigger);
int nova_ioapic_encode_route(uint8_t vector, uint8_t destination_apic_id,
                             uint8_t active_low, uint8_t level_trigger,
                             uint32_t old_low, uint32_t *new_low,
                             uint32_t *new_high);

int nova_ioapic_init(const struct nova_acpi_summary *acpi);
int nova_ioapic_route_gsi(uint32_t gsi, uint8_t vector,
                          uint8_t destination_apic_id,
                          uint8_t active_low, uint8_t level_trigger);
int nova_ioapic_set_gsi_mask(uint32_t gsi, uint8_t masked);
void nova_ioapic_get_summary(struct nova_ioapic_summary *summary);

#endif
