#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "nova/acpi.h"

static void set_checksum(uint8_t *bytes, size_t length, size_t checksum_offset) {
    bytes[checksum_offset] = 0;
    const uint8_t sum = nova_acpi_checksum(bytes, length);
    bytes[checksum_offset] = (uint8_t)(0u - sum);
}

static void write_le16(uint8_t *bytes, uint16_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
}

static void write_le32(uint8_t *bytes, uint32_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
    bytes[2] = (uint8_t)(value >> 16);
    bytes[3] = (uint8_t)(value >> 24);
}

static void write_le64(uint8_t *bytes, uint64_t value) {
    write_le32(bytes, (uint32_t)value);
    write_le32(bytes + 4u, (uint32_t)(value >> 32));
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

    uint8_t madt[44u + 12u + 10u + 8u + 12u] = {0};
    memcpy(madt, "APIC", 4u);
    write_le32(madt + 4u, sizeof(madt));
    madt[8] = 5u;
    write_le32(madt + 36u, 0xfee00000u);
    write_le32(madt + 40u, 1u);
    size_t offset = 44u;

    /* IOAPIC: ID 2, MMIO at 0xFEC00000, GSI base 0. */
    madt[offset] = 1u;
    madt[offset + 1u] = 12u;
    madt[offset + 2u] = 2u;
    write_le32(madt + offset + 4u, 0xfec00000u);
    write_le32(madt + offset + 8u, 0u);
    offset += 12u;

    /* ISA IRQ1 is routed to GSI1 with conforming polarity/trigger. */
    madt[offset] = 2u;
    madt[offset + 1u] = 10u;
    madt[offset + 2u] = 0u;
    madt[offset + 3u] = 1u;
    write_le32(madt + offset + 4u, 1u);
    write_le16(madt + offset + 8u, 0u);
    offset += 10u;

    /* Enabled local APIC processor entry. */
    madt[offset] = 0u;
    madt[offset + 1u] = 8u;
    madt[offset + 2u] = 0u;
    madt[offset + 3u] = 0u;
    write_le32(madt + offset + 4u, 1u);
    offset += 8u;

    /* 64-bit local APIC address override. */
    madt[offset] = 5u;
    madt[offset + 1u] = 12u;
    write_le64(madt + offset + 4u, 0xfee00000u);
    set_checksum(madt, sizeof(madt), 9u);

    struct nova_acpi_madt_data decoded;
    assert(nova_acpi_decode_madt(madt, sizeof(madt), &decoded));
    assert(decoded.local_apic_physical_address == 0xfee00000u);
    assert(decoded.enabled_local_apic_count == 1u);
    assert(decoded.io_apic_count == 1u && decoded.io_apics_stored == 1u);
    assert(decoded.io_apics[0].id == 2u);
    assert(decoded.io_apics[0].physical_address == 0xfec00000u);
    assert(decoded.io_apics[0].gsi_base == 0u);
    assert(decoded.interrupt_source_override_count == 1u);
    assert(decoded.irq_overrides_stored == 1u);
    assert(decoded.irq_overrides[0].bus == 0u);
    assert(decoded.irq_overrides[0].source_irq == 1u);
    assert(decoded.irq_overrides[0].gsi == 1u);
    assert(decoded.irq_overrides[0].flags == 0u);
    assert(!nova_acpi_decode_madt(madt, sizeof(madt) - 1u, &decoded));

    madt[44u + 1u] = 1u; /* Invalid IOAPIC record length. */
    set_checksum(madt, sizeof(madt), 9u);
    assert(!nova_acpi_decode_madt(madt, sizeof(madt), &decoded));
    madt[44u + 1u] = 12u;
    madt[9] ^= 1u; /* Invalid table checksum. */
    assert(!nova_acpi_decode_madt(madt, sizeof(madt), &decoded));

    puts("ACPI checksum, bounds and MADT topology tests passed.");
    return 0;
}
