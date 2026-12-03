#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "nova/acpi.h"

static void set_checksum(uint8_t *bytes, size_t length, size_t checksum_offset) {
    bytes[checksum_offset] = 0;
    const uint8_t sum = nova_acpi_checksum(bytes, length);
    bytes[checksum_offset] = (uint8_t)(0u - sum);
}

int main(void) {
    struct nova_acpi_rsdp_v2 rsdp = {0};
    memcpy(rsdp.first.signature, "RSD PTR ", 8);
    memcpy(rsdp.first.oem_id, "NOVAOS", 6);
    rsdp.first.revision = 2;
    rsdp.first.rsdt_physical_address = 0x12340000u;
    rsdp.length = sizeof(rsdp);
    rsdp.xsdt_physical_address = 0x0000000123456000ull;
    set_checksum((uint8_t *)&rsdp, 20u, 8u);
    set_checksum((uint8_t *)&rsdp, sizeof(rsdp), 32u);

    assert(nova_acpi_validate_rsdp_v1(&rsdp.first));
    uint32_t validated = 0;
    assert(nova_acpi_validate_rsdp_v2(&rsdp, sizeof(rsdp), &validated));
    assert(validated == sizeof(rsdp));
    assert(!nova_acpi_validate_rsdp_v2(&rsdp, sizeof(rsdp) - 1u, NULL));

    rsdp.first.signature[0] = 'X';
    assert(!nova_acpi_validate_rsdp_v1(&rsdp.first));
    rsdp.first.signature[0] = 'R';
    set_checksum((uint8_t *)&rsdp, 20u, 8u);
    set_checksum((uint8_t *)&rsdp, sizeof(rsdp), 32u);

    struct {
        struct nova_acpi_sdt_header header;
        uint8_t body[8];
    } __attribute__((packed)) table = {0};
    memcpy(table.header.signature, "TEST", 4);
    table.header.length = sizeof(table);
    table.body[2] = 0x5au;
    set_checksum((uint8_t *)&table, sizeof(table),
                 offsetof(struct nova_acpi_sdt_header, checksum));
    assert(nova_acpi_validate_sdt(&table.header, sizeof(table)));

    table.body[2] ^= 0x01u;
    assert(!nova_acpi_validate_sdt(&table.header, sizeof(table)));
    table.header.length = sizeof(table) + 1u;
    assert(!nova_acpi_validate_sdt(&table.header, sizeof(table)));

    puts("ACPI checksum and bounds tests passed.");
    return 0;
}
