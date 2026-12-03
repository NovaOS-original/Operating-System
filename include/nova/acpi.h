#ifndef NOVA_ACPI_H
#define NOVA_ACPI_H

#include <stddef.h>
#include <stdint.h>

#define NOVA_ACPI_MAX_TABLE_LENGTH (1024u * 1024u)
#define NOVA_ACPI_MAX_ROOT_ENTRIES 256u
#define NOVA_ACPI_MAX_IO_APICS 8u
#define NOVA_ACPI_MAX_IRQ_OVERRIDES 16u
#define NOVA_ACPI_MAX_MADT_LENGTH 4096u

struct __attribute__((packed)) nova_acpi_rsdp_v1 {
    char signature[8];
    uint8_t checksum;
    char oem_id[6];
    uint8_t revision;
    uint32_t rsdt_physical_address;
};

struct __attribute__((packed)) nova_acpi_rsdp_v2 {
    struct nova_acpi_rsdp_v1 first;
    uint32_t length;
    uint64_t xsdt_physical_address;
    uint8_t extended_checksum;
    uint8_t reserved[3];
};

struct __attribute__((packed)) nova_acpi_sdt_header {
    char signature[4];
    uint32_t length;
    uint8_t revision;
    uint8_t checksum;
    char oem_id[6];
    char oem_table_id[8];
    uint32_t oem_revision;
    uint32_t creator_id;
    uint32_t creator_revision;
};

struct nova_acpi_ioapic_record {
    uint8_t id;
    uint8_t reserved;
    uint32_t physical_address;
    uint32_t gsi_base;
};

struct nova_acpi_irq_override_record {
    uint8_t bus;
    uint8_t source_irq;
    uint32_t gsi;
    uint16_t flags;
};

struct nova_acpi_madt_data {
    uint64_t local_apic_physical_address;
    uint32_t enabled_local_apic_count;
    uint32_t io_apic_count;
    uint32_t interrupt_source_override_count;
    uint8_t io_apics_stored;
    uint8_t irq_overrides_stored;
    struct nova_acpi_ioapic_record io_apics[NOVA_ACPI_MAX_IO_APICS];
    struct nova_acpi_irq_override_record irq_overrides[NOVA_ACPI_MAX_IRQ_OVERRIDES];
};

struct nova_acpi_summary {
    uint64_t rsdp_physical_address;
    uint64_t root_physical_address;
    uint64_t local_apic_physical_address;
    uint32_t table_count;
    uint32_t enabled_local_apic_count;
    uint32_t io_apic_count;
    uint32_t interrupt_source_override_count;
    uint8_t io_apics_stored;
    uint8_t irq_overrides_stored;
    struct nova_acpi_ioapic_record io_apics[NOVA_ACPI_MAX_IO_APICS];
    struct nova_acpi_irq_override_record irq_overrides[NOVA_ACPI_MAX_IRQ_OVERRIDES];
    uint8_t revision;
    uint8_t root_is_xsdt;
    uint8_t found_madt;
    uint8_t found_fadt;
    uint8_t found_hpet;
    uint8_t found_mcfg;
    uint8_t ready;
};

/* Pure validators and decoders are shared with host-side tests. */
uint8_t nova_acpi_checksum(const void *data, size_t length);
int nova_acpi_validate_rsdp_v1(const struct nova_acpi_rsdp_v1 *rsdp);
int nova_acpi_validate_rsdp_v2(const struct nova_acpi_rsdp_v2 *rsdp,
                               size_t available, uint32_t *validated_length);
int nova_acpi_validate_sdt(const struct nova_acpi_sdt_header *header,
                           size_t available);
int nova_acpi_decode_madt(const void *table, size_t available,
                          struct nova_acpi_madt_data *decoded);

int nova_acpi_init(uint64_t rsdp_physical_address);
void nova_acpi_get_summary(struct nova_acpi_summary *summary);

#endif
