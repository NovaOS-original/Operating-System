#include <stddef.h>
#include <stdint.h>
#include "nova/acpi.h"

static uint16_t read_le16(const uint8_t *bytes) {
    return (uint16_t)((uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8));
}

static uint32_t read_le32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] |
           ((uint32_t)bytes[1] << 8) |
           ((uint32_t)bytes[2] << 16) |
           ((uint32_t)bytes[3] << 24);
}

static uint64_t read_le64(const uint8_t *bytes) {
    return (uint64_t)read_le32(bytes) |
           ((uint64_t)read_le32(bytes + 4u) << 32);
}

uint8_t nova_acpi_checksum(const void *data, size_t length) {
    if (data == NULL) return 1u;
    const uint8_t *bytes = (const uint8_t *)data;
    uint8_t sum = 0;
    for (size_t i = 0; i < length; ++i)
        sum = (uint8_t)(sum + bytes[i]);
    return sum;
}

int nova_acpi_validate_rsdp_v1(const struct nova_acpi_rsdp_v1 *rsdp) {
    static const char signature[8] = {'R','S','D',' ','P','T','R',' '};
    if (rsdp == NULL) return 0;
    for (size_t i = 0; i < sizeof(signature); ++i)
        if (rsdp->signature[i] != signature[i]) return 0;
    return nova_acpi_checksum(rsdp, sizeof(*rsdp)) == 0u;
}

int nova_acpi_validate_rsdp_v2(const struct nova_acpi_rsdp_v2 *rsdp,
                               size_t available, uint32_t *validated_length) {
    if (rsdp == NULL || available < sizeof(struct nova_acpi_rsdp_v2) ||
        !nova_acpi_validate_rsdp_v1(&rsdp->first) ||
        rsdp->first.revision < 2u)
        return 0;

    const uint32_t length = rsdp->length;
    if (length < sizeof(struct nova_acpi_rsdp_v2) ||
        length > NOVA_ACPI_MAX_TABLE_LENGTH ||
        (size_t)length > available)
        return 0;

    if (nova_acpi_checksum(rsdp, length) != 0u) return 0;
    if (validated_length != NULL) *validated_length = length;
    return 1;
}

int nova_acpi_validate_sdt(const struct nova_acpi_sdt_header *header,
                           size_t available) {
    if (header == NULL || available < sizeof(*header)) return 0;
    if (header->length < sizeof(*header) ||
        header->length > NOVA_ACPI_MAX_TABLE_LENGTH ||
        (size_t)header->length > available)
        return 0;
    return nova_acpi_checksum(header, header->length) == 0u;
}

int nova_acpi_decode_madt(const void *table, size_t available,
                          struct nova_acpi_madt_data *decoded) {
    if (table == NULL || decoded == NULL ||
        available < 44u)
        return 0;

    const uint8_t *bytes = (const uint8_t *)table;
    const struct nova_acpi_sdt_header *header =
        (const struct nova_acpi_sdt_header *)table;
    if (header->signature[0] != 'A' || header->signature[1] != 'P' ||
        header->signature[2] != 'I' || header->signature[3] != 'C' ||
        header->length < 44u || header->length > available ||
        header->length > NOVA_ACPI_MAX_MADT_LENGTH ||
        nova_acpi_checksum(table, header->length) != 0u)
        return 0;

    struct nova_acpi_madt_data result = {0};
    result.local_apic_physical_address = read_le32(bytes + 36u);

    size_t offset = 44u;
    while (offset < header->length) {
        if ((size_t)header->length - offset < 2u) return 0;
        const uint8_t type = bytes[offset];
        const uint8_t entry_length = bytes[offset + 1u];
        if (entry_length < 2u ||
            (size_t)entry_length > (size_t)header->length - offset)
            return 0;

        const uint8_t *entry = bytes + offset;
        if (type == 0u) {
            if (entry_length < 8u) return 0;
            if ((read_le32(entry + 4u) & 0x03u) != 0u)
                ++result.enabled_local_apic_count;
        } else if (type == 1u) {
            if (entry_length < 12u) return 0;
            if (result.io_apics_stored < NOVA_ACPI_MAX_IO_APICS) {
                struct nova_acpi_ioapic_record *record =
                    &result.io_apics[result.io_apics_stored++];
                record->id = entry[2];
                record->physical_address = read_le32(entry + 4u);
                record->gsi_base = read_le32(entry + 8u);
            }
            ++result.io_apic_count;
        } else if (type == 2u) {
            if (entry_length < 10u) return 0;
            if (result.irq_overrides_stored < NOVA_ACPI_MAX_IRQ_OVERRIDES) {
                struct nova_acpi_irq_override_record *record =
                    &result.irq_overrides[result.irq_overrides_stored++];
                record->bus = entry[2];
                record->source_irq = entry[3];
                record->gsi = read_le32(entry + 4u);
                record->flags = read_le16(entry + 8u);
            }
            ++result.interrupt_source_override_count;
        } else if (type == 5u) {
            if (entry_length < 12u) return 0;
            result.local_apic_physical_address = read_le64(entry + 4u);
        } else if (type == 9u) {
            /* ACPI x2APIC processor entry. */
            if (entry_length < 16u) return 0;
            if ((read_le32(entry + 8u) & 0x03u) != 0u)
                ++result.enabled_local_apic_count;
        }
        offset += entry_length;
    }

    if (offset != header->length) return 0;
    *decoded = result;
    return 1;
}
