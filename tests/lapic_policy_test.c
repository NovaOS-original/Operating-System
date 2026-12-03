#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "nova/lapic.h"

#define PHYSICAL_MASK NOVA_LAPIC_XAPIC_ADDRESS_MASK
#define APIC_ENABLE (UINT64_C(1) << 11)
#define X2APIC_ENABLE (UINT64_C(1) << 10)

int main(void) {
    uint64_t base = 0;
    uint32_t reload = 0;
    assert(nova_lapic_timer_calibrate_count(312500u, 5u, 100u, 100u, &reload));
    assert(reload == 62500u);
    assert(nova_lapic_timer_calibrate_count(625000u, 5u, 100u, 50u, &reload));
    assert(reload == 250000u);
    assert(!nova_lapic_timer_calibrate_count(0u, 5u, 100u, 100u, &reload));
    assert(!nova_lapic_timer_calibrate_count(312500u, 0u, 100u, 100u, &reload));
    assert(!nova_lapic_timer_calibrate_count(312500u, 5u, 0u, 100u, &reload));
    assert(!nova_lapic_timer_calibrate_count(312500u, 5u, 100u, 0u, &reload));
    assert(!nova_lapic_timer_calibrate_count(UINT32_MAX, 1u, UINT32_MAX, 1u, &reload));
    assert(!nova_lapic_timer_calibrate_count(312500u, 5u, 100u, 100u, NULL));

    assert(nova_lapic_validate_base(0xfee00000u,
        0xfee00000u | APIC_ENABLE, PHYSICAL_MASK, 1u, &base));
    assert(base == 0xfee00000u);

    assert(!nova_lapic_validate_base(0xfee00000u,
        0xfee00000u | X2APIC_ENABLE, PHYSICAL_MASK, 1u, &base));
    assert(!nova_lapic_validate_base(0xfee01000u,
        0xfee00000u, PHYSICAL_MASK, 1u, &base));
    assert(!nova_lapic_validate_base(0xfee00001u,
        0xfee00000u, PHYSICAL_MASK, 1u, &base));
    assert(!nova_lapic_validate_base(0u,
        0xfee00000u, PHYSICAL_MASK, 1u, &base));
    assert(!nova_lapic_validate_base(0xfee00000u,
        0xfee00000u, PHYSICAL_MASK, 0u, &base));
    assert(!nova_lapic_validate_base(0x100fee00000ull,
        0x100fee00000ull, PHYSICAL_MASK, 1u, &base));
    assert(!nova_lapic_validate_base(0x1000000000000000ull,
        0x1000000000000000ull, PHYSICAL_MASK, 1u, &base));

    const uint32_t old_svr = 0x12345678u;
    const uint32_t new_svr = nova_lapic_enable_svr(old_svr, 0xffu);
    assert((new_svr & 0xffu) == 0xffu);
    assert((new_svr & (1u << 8)) != 0u);
    assert((new_svr & ~0x1ffu) == (old_svr & ~0x1ffu));

    puts("Local APIC base-validation and SVR policy tests passed.");
    return 0;
}
