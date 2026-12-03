#include <stddef.h>
#include <stdint.h>
#include "nova/acpi.h"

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
