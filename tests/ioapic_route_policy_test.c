#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "nova/ioapic.h"

int main(void) {
    uint32_t low = 0, high = 0;
    assert(nova_ioapic_encode_route(0x41u, 2u, 0u, 0u,
        0x00005000u, &low, &high));
    assert((low & 0xffu) == 0x41u);
    assert((low & (1u << 13)) == 0u);
    assert((low & (1u << 15)) == 0u);
    assert((low & (1u << 16)) != 0u);
    assert((high >> 24) == 2u);
    assert((low & 0x00005000u) == 0x00005000u);

    assert(nova_ioapic_encode_route(0x42u, 0xffu, 1u, 1u,
        0u, &low, &high));
    assert((low & (1u << 13)) != 0u);
    assert((low & (1u << 15)) != 0u);
    assert((low & (1u << 16)) != 0u);
    assert((high >> 24) == 0xffu);

    assert(!nova_ioapic_encode_route(0x40u, 0u, 0u, 0u, 0u, &low, &high));
    assert(!nova_ioapic_encode_route(0xffu, 0u, 0u, 0u, 0u, &low, &high));
    assert(!nova_ioapic_encode_route(0x41u, 0u, 2u, 0u, 0u, &low, &high));
    assert(!nova_ioapic_encode_route(0x41u, 0u, 0u, 2u, 0u, &low, &high));
    assert(!nova_ioapic_encode_route(0x41u, 0u, 0u, 0u, 0u, NULL, &high));
    assert(!nova_ioapic_encode_route(0x41u, 0u, 0u, 0u, 0u, &low, NULL));

    puts("IOAPIC device-route encoding tests passed.");
    return 0;
}
