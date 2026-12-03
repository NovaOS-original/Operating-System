#include <stddef.h>
#include <stdint.h>
#include "nova/acpi.h"
#include "nova/vmm.h"

#define NOVA_ACPI_SCRATCH_BASE UINT64_C(0xffff900000000000)
#define NOVA_ACPI_SCRATCH_SLOTS 1024u
#define NOVA_ACPI_PAGE_SIZE 4096u
#define NOVA_ACPI_ROOT_HEADER_SIZE 36u
#define NOVA_ACPI_MADT_FIXED_SIZE 44u
#define NOVA_ACPI_MAX_MADT_LENGTH 4096u

struct __attribute__((packed)) madt_header {
    struct nova_acpi_sdt_header sdt;
    uint32_t local_apic_address;
    uint32_t flags;
};

static struct nova_acpi_summary acpi_summary;
static uint64_t scratch_virtual_address;
static uint8_t scratch_ready;
static uint8_t rsdp_buffer[NOVA_ACPI_PAGE_SIZE];
static uint8_t table_buffer[NOVA_ACPI_MAX_MADT_LENGTH];

static int find_scratch_page(void) {
    if (scratch_ready) return 1;
    for (uint32_t i = 0; i < NOVA_ACPI_SCRATCH_SLOTS; ++i) {
        const uint64_t candidate = NOVA_ACPI_SCRATCH_BASE +
            (uint64_t)i * NOVA_ACPI_PAGE_SIZE;
        uint64_t existing_physical = 0;
        if (nova_vmm_is_canonical(candidate) &&
            !nova_vmm_translate(candidate, &existing_physical, NULL)) {
            scratch_virtual_address = candidate;
            scratch_ready = 1;
            return 1;
        }
    }
    return 0;
}

/* Limine base revision 3 supplies the RSDP as a physical address and does
   not promise that ACPI table memory is present in the HHDM. Map each source
   page temporarily, read it, then remove that mapping. */
static int copy_physical(uint64_t physical_address, void *destination,
                         size_t length) {
    if (destination == NULL || length == 0u || !find_scratch_page()) return 0;
    uint8_t *output = (uint8_t *)destination;
    size_t remaining = length;

    while (remaining != 0u) {
        const uint64_t page_physical =
            physical_address & ~((uint64_t)NOVA_ACPI_PAGE_SIZE - 1u);
        const size_t page_offset =
            (size_t)(physical_address & (NOVA_ACPI_PAGE_SIZE - 1u));
        const size_t available = NOVA_ACPI_PAGE_SIZE - page_offset;
        const size_t chunk = remaining < available ? remaining : available;

        if (!nova_vmm_map(scratch_virtual_address, page_physical, 0u))
            return 0;

        const volatile uint8_t *mapped =
            (const volatile uint8_t *)(uintptr_t)scratch_virtual_address;
        for (size_t i = 0; i < chunk; ++i)
            output[i] = mapped[page_offset + i];

        uint64_t removed_physical = 0;
        if (!nova_vmm_unmap(scratch_virtual_address, &removed_physical) ||
            removed_physical != page_physical)
            return 0;

        if (physical_address > UINT64_MAX - chunk) return 0;
        physical_address += chunk;
        output += chunk;
        remaining -= chunk;
    }
    return 1;
}

static int checksum_physical(uint64_t physical_address, uint32_t length) {
    uint8_t sum = 0;
    uint8_t block[NOVA_ACPI_PAGE_SIZE];
    uint32_t remaining = length;

    while (remaining != 0u) {
        const size_t chunk = remaining > sizeof(block) ? sizeof(block) : remaining;
        if (!copy_physical(physical_address, block, chunk)) return 0;
        for (size_t i = 0; i < chunk; ++i)
            sum = (uint8_t)(sum + block[i]);
        if (physical_address > UINT64_MAX - chunk) return 0;
        physical_address += chunk;
        remaining -= (uint32_t)chunk;
    }
    return sum == 0u;
}

static int read_sdt_header(uint64_t physical_address,
                          struct nova_acpi_sdt_header *header) {
    if (physical_address == 0u || header == NULL ||
        !copy_physical(physical_address, header, sizeof(*header)))
        return 0;
    if (header->length < sizeof(*header) ||
        header->length > NOVA_ACPI_MAX_TABLE_LENGTH)
        return 0;
    return checksum_physical(physical_address, header->length);
}

static int signature_is(const char signature[4], const char expected[4]) {
    for (size_t i = 0; i < 4u; ++i)
        if (signature[i] != expected[i]) return 0;
    return 1;
}

static void parse_madt(uint64_t physical_address,
                       const struct nova_acpi_sdt_header *header) {
    if (header->length < NOVA_ACPI_MADT_FIXED_SIZE ||
        header->length > NOVA_ACPI_MAX_MADT_LENGTH)
        return;
    if (!copy_physical(physical_address, table_buffer, header->length))
        return;

    const struct madt_header *madt = (const struct madt_header *)table_buffer;
    uint64_t local_apic_address = madt->local_apic_address;
    uint32_t enabled_local_apic_count = 0;
    uint32_t io_apic_count = 0;
    uint32_t interrupt_source_override_count = 0;

    size_t offset = NOVA_ACPI_MADT_FIXED_SIZE;
    while (offset + 2u <= header->length) {
        const uint8_t type = table_buffer[offset];
        const uint8_t entry_length = table_buffer[offset + 1u];
        if (entry_length < 2u ||
            (size_t)entry_length > (size_t)header->length - offset)
            return;

        if (type == 0u && entry_length >= 8u) {
            const uint32_t flags =
                (uint32_t)table_buffer[offset + 4u] |
                ((uint32_t)table_buffer[offset + 5u] << 8) |
                ((uint32_t)table_buffer[offset + 6u] << 16) |
                ((uint32_t)table_buffer[offset + 7u] << 24);
            if ((flags & 0x03u) != 0u)
                ++enabled_local_apic_count;
        } else if (type == 1u && entry_length >= 12u) {
            ++io_apic_count;
        } else if (type == 2u && entry_length >= 10u) {
            ++interrupt_source_override_count;
        } else if (type == 5u && entry_length >= 12u) {
            const uint32_t low =
                (uint32_t)table_buffer[offset + 4u] |
                ((uint32_t)table_buffer[offset + 5u] << 8) |
                ((uint32_t)table_buffer[offset + 6u] << 16) |
                ((uint32_t)table_buffer[offset + 7u] << 24);
            const uint32_t high =
                (uint32_t)table_buffer[offset + 8u] |
                ((uint32_t)table_buffer[offset + 9u] << 8) |
                ((uint32_t)table_buffer[offset + 10u] << 16) |
                ((uint32_t)table_buffer[offset + 11u] << 24);
            local_apic_address = ((uint64_t)high << 32) | low;
        }
        offset += entry_length;
    }
    if (offset != header->length) return;

    acpi_summary.found_madt = 1u;
    acpi_summary.local_apic_physical_address = local_apic_address;
    acpi_summary.enabled_local_apic_count = enabled_local_apic_count;
    acpi_summary.io_apic_count = io_apic_count;
    acpi_summary.interrupt_source_override_count = interrupt_source_override_count;
}

static int read_root_entry(uint64_t root_address, uint32_t index,
                           uint8_t is_xsdt, uint64_t *table_address) {
    const uint32_t entry_size = is_xsdt ? 8u : 4u;
    const uint64_t offset = NOVA_ACPI_ROOT_HEADER_SIZE +
        (uint64_t)index * entry_size;
    uint8_t raw[8] = {0};
    if (table_address == NULL || root_address > UINT64_MAX - offset ||
        !copy_physical(root_address + offset, raw, entry_size))
        return 0;

    uint64_t value = 0;
    for (uint32_t i = 0; i < entry_size; ++i)
        value |= (uint64_t)raw[i] << (i * 8u);
    *table_address = value;
    return 1;
}

static int scan_root_table(uint64_t root_address, uint8_t is_xsdt) {
    struct nova_acpi_sdt_header root_header;
    if (!read_sdt_header(root_address, &root_header)) return 0;
    if (is_xsdt) {
        if (!signature_is(root_header.signature, "XSDT")) return 0;
    } else if (!signature_is(root_header.signature, "RSDT")) {
        return 0;
    }

    const uint32_t entry_size = is_xsdt ? 8u : 4u;
    const uint32_t body_length = root_header.length - NOVA_ACPI_ROOT_HEADER_SIZE;
    if ((body_length % entry_size) != 0u) return 0;

    const uint32_t entry_count = body_length / entry_size;
    if (entry_count > NOVA_ACPI_MAX_ROOT_ENTRIES) return 0;

    acpi_summary.root_physical_address = root_address;
    acpi_summary.root_is_xsdt = is_xsdt;
    for (uint32_t i = 0; i < entry_count; ++i) {
        uint64_t table_address = 0;
        struct nova_acpi_sdt_header header;
        if (!read_root_entry(root_address, i, is_xsdt, &table_address) ||
            table_address == 0u ||
            !read_sdt_header(table_address, &header))
            continue;

        ++acpi_summary.table_count;
        if (signature_is(header.signature, "APIC"))
            parse_madt(table_address, &header);
        else if (signature_is(header.signature, "FACP"))
            acpi_summary.found_fadt = 1u;
        else if (signature_is(header.signature, "HPET"))
            acpi_summary.found_hpet = 1u;
        else if (signature_is(header.signature, "MCFG"))
            acpi_summary.found_mcfg = 1u;
    }
    return acpi_summary.table_count != 0u;
}

int nova_acpi_init(uint64_t rsdp_physical_address) {
    if (acpi_summary.ready || rsdp_physical_address == 0u ||
        !nova_vmm_is_canonical(NOVA_ACPI_SCRATCH_BASE))
        return 0;

    for (size_t i = 0; i < sizeof(acpi_summary); ++i)
        ((uint8_t *)&acpi_summary)[i] = 0;
    acpi_summary.rsdp_physical_address = rsdp_physical_address;

    if (!copy_physical(rsdp_physical_address, rsdp_buffer, 20u))
        return 0;
    const struct nova_acpi_rsdp_v1 *v1 =
        (const struct nova_acpi_rsdp_v1 *)rsdp_buffer;
    if (!nova_acpi_validate_rsdp_v1(v1)) return 0;
    acpi_summary.revision = v1->revision;

    uint64_t root_address = v1->rsdt_physical_address;
    uint8_t use_xsdt = 0u;

    if (v1->revision >= 2u &&
        copy_physical(rsdp_physical_address, rsdp_buffer,
                      sizeof(struct nova_acpi_rsdp_v2))) {
        const struct nova_acpi_rsdp_v2 *partial =
            (const struct nova_acpi_rsdp_v2 *)rsdp_buffer;
        const uint32_t advertised_length = partial->length;
        if (advertised_length >= sizeof(struct nova_acpi_rsdp_v2) &&
            advertised_length <= sizeof(rsdp_buffer) &&
            copy_physical(rsdp_physical_address, rsdp_buffer,
                          advertised_length)) {
            const struct nova_acpi_rsdp_v2 *v2 =
                (const struct nova_acpi_rsdp_v2 *)rsdp_buffer;
            uint32_t validated_length = 0;
            if (nova_acpi_validate_rsdp_v2(v2, advertised_length,
                    &validated_length) &&
                v2->xsdt_physical_address != 0u) {
                root_address = v2->xsdt_physical_address;
                use_xsdt = 1u;
            }
        }
    }

    if (root_address == 0u) return 0;
    if (!scan_root_table(root_address, use_xsdt)) {
        /* A valid RSDT may still be usable when the optional XSDT is corrupt. */
        if (!use_xsdt || v1->rsdt_physical_address == 0u) return 0;
        acpi_summary.root_physical_address = 0;
        acpi_summary.root_is_xsdt = 0;
        acpi_summary.table_count = 0;
        acpi_summary.local_apic_physical_address = 0;
        acpi_summary.enabled_local_apic_count = 0;
        acpi_summary.io_apic_count = 0;
        acpi_summary.interrupt_source_override_count = 0;
        acpi_summary.found_madt = 0;
        acpi_summary.found_fadt = 0;
        acpi_summary.found_hpet = 0;
        acpi_summary.found_mcfg = 0;
        if (!scan_root_table(v1->rsdt_physical_address, 0u)) return 0;
    }

    acpi_summary.ready = 1u;
    return 1;
}

void nova_acpi_get_summary(struct nova_acpi_summary *summary) {
    if (summary == NULL) return;
    for (size_t i = 0; i < sizeof(*summary); ++i)
        ((uint8_t *)summary)[i] = ((const uint8_t *)&acpi_summary)[i];
}
