#include <stddef.h>
#include <stdint.h>
#include "nova/ioapic.h"

#define IOAPIC_VERSION_MASK 0xffu
#define IOAPIC_MAX_REDIR_MASK 0x00ff0000u
#define IOAPIC_MASK_BIT (1u << 16)

int nova_ioapic_validate_version(uint32_t version, uint16_t *entry_count) {
    const uint8_t version_id = (uint8_t)(version & IOAPIC_VERSION_MASK);
    const uint16_t max_redirection = (uint16_t)((version & IOAPIC_MAX_REDIR_MASK) >> 16);
    if (entry_count == NULL || version_id == 0u || version_id == 0xffu)
        return 0;
    if (max_redirection > 119u) return 0; /* IOREGSEL is an 8-bit index. */
    *entry_count = (uint16_t)(max_redirection + 1u);
    return *entry_count != 0u;
}

int nova_ioapic_validate_gsi_range(uint32_t gsi_base, uint16_t entry_count) {
    if (entry_count == 0u) return 0;
    return (uint64_t)gsi_base + (uint64_t)entry_count <=
           (uint64_t)UINT32_MAX + 1u;
}

int nova_ioapic_ranges_overlap(uint32_t first_base, uint16_t first_count,
                               uint32_t second_base, uint16_t second_count) {
    if (!nova_ioapic_validate_gsi_range(first_base, first_count) ||
        !nova_ioapic_validate_gsi_range(second_base, second_count))
        return 1;
    const uint64_t first_end = (uint64_t)first_base + first_count;
    const uint64_t second_end = (uint64_t)second_base + second_count;
    return (uint64_t)first_base < second_end &&
           (uint64_t)second_base < first_end;
}

int nova_ioapic_gsi_to_index(uint32_t gsi_base, uint16_t entry_count,
                             uint32_t gsi, uint16_t *index) {
    if (index == NULL || !nova_ioapic_validate_gsi_range(gsi_base, entry_count) ||
        gsi < gsi_base)
        return 0;
    const uint64_t delta = (uint64_t)gsi - gsi_base;
    if (delta >= entry_count) return 0;
    *index = (uint16_t)delta;
    return 1;
}

uint32_t nova_ioapic_mask_low_word(uint32_t current_low) {
    return current_low | IOAPIC_MASK_BIT;
}

int nova_ioapic_decode_isa_override(uint8_t bus, uint8_t source_irq,
                                    uint16_t flags, uint8_t *active_low,
                                    uint8_t *level_trigger) {
    if (bus != 0u || source_irq >= 16u ||
        (flags & 0xfff0u) != 0u || active_low == NULL ||
        level_trigger == NULL)
        return 0;

    const uint8_t polarity = (uint8_t)(flags & 0x03u);
    const uint8_t trigger = (uint8_t)((flags >> 2) & 0x03u);
    if (polarity == 2u || trigger == 2u) return 0;

    /* Conforming ISA defaults are active-high, edge-triggered. */
    *active_low = (uint8_t)(polarity == 3u);
    *level_trigger = (uint8_t)(trigger == 3u);
    return 1;
}
