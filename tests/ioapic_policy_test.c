#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "nova/ioapic.h"

int main(void) {
    uint16_t entries = 0;
    assert(nova_ioapic_validate_version(0x00170020u, &entries));
    assert(entries == 24u);
    assert(!nova_ioapic_validate_version(0x00170000u, &entries));
    assert(!nova_ioapic_validate_version(0x001700ffu, &entries));
    assert(nova_ioapic_validate_version(0x00770020u, &entries) && entries == 120u);
    assert(!nova_ioapic_validate_version(0x00780020u, &entries));
    assert(!nova_ioapic_validate_version(0x00170020u, NULL));

    assert(nova_ioapic_validate_gsi_range(0u, 24u));
    assert(nova_ioapic_validate_gsi_range(UINT32_MAX, 1u));
    assert(!nova_ioapic_validate_gsi_range(UINT32_MAX, 2u));
    assert(!nova_ioapic_validate_gsi_range(0u, 0u));

    assert(!nova_ioapic_ranges_overlap(0u, 24u, 24u, 24u));
    assert(nova_ioapic_ranges_overlap(0u, 24u, 23u, 24u));
    assert(nova_ioapic_ranges_overlap(UINT32_MAX, 2u, 0u, 1u));

    uint16_t index = 0;
    assert(nova_ioapic_gsi_to_index(32u, 24u, 32u, &index) && index == 0u);
    assert(nova_ioapic_gsi_to_index(32u, 24u, 55u, &index) && index == 23u);
    assert(!nova_ioapic_gsi_to_index(32u, 24u, 56u, &index));
    assert(!nova_ioapic_gsi_to_index(32u, 24u, 31u, &index));
    assert(!nova_ioapic_gsi_to_index(32u, 24u, 32u, NULL));

    assert(nova_ioapic_mask_low_word(0u) == (1u << 16));
    assert(nova_ioapic_mask_low_word(0x0000a055u) == (0x0000a055u | (1u << 16)));

    uint8_t active_low = 0, level = 0;
    assert(nova_ioapic_decode_isa_override(0u, 1u, 0u, &active_low, &level));
    assert(!active_low && !level);
    assert(nova_ioapic_decode_isa_override(0u, 1u, 0x0fu, &active_low, &level));
    assert(active_low && level);
    assert(!nova_ioapic_decode_isa_override(1u, 1u, 0u, &active_low, &level));
    assert(!nova_ioapic_decode_isa_override(0u, 16u, 0u, &active_low, &level));
    assert(!nova_ioapic_decode_isa_override(0u, 1u, 0x02u, &active_low, &level));
    assert(!nova_ioapic_decode_isa_override(0u, 1u, 0x08u, &active_low, &level));
    assert(!nova_ioapic_decode_isa_override(0u, 1u, 0x10u, &active_low, &level));

    puts("IOAPIC version, GSI-range, override and mask policy tests passed.");
    return 0;
}
