#include <stddef.h>
#include <stdint.h>
#include "nova/ioapic.h"

int nova_ioapic_encode_route(uint8_t vector, uint8_t destination_apic_id,
                             uint8_t active_low, uint8_t level_trigger,
                             uint32_t old_low, uint32_t *new_low,
                             uint32_t *new_high) {
    if (new_low == NULL || new_high == NULL ||
        vector < 0x41u || vector > 0xfeu ||
        active_low > 1u || level_trigger > 1u)
        return 0;

    /* Fixed delivery, physical destination, preserve read-only delivery and
       remote-IRR bits, and leave the route masked until explicitly enabled. */
    uint32_t low = old_low & ((1u << 12) | (1u << 14));
    low |= (uint32_t)vector | (1u << 16);
    if (active_low) low |= 1u << 13;
    if (level_trigger) low |= 1u << 15;
    *new_low = low;
    *new_high = (uint32_t)destination_apic_id << 24;
    return 1;
}
