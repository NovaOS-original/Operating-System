#include <stddef.h>
#include <stdint.h>
#include "nova/kstack.h"

static int canonical_48(uint64_t address) {
    const uint64_t upper = address >> 48;
    const uint64_t sign = (address >> 47) & 1u;
    return sign ? upper == 0xffffu : upper == 0u;
}

int nova_kstack_compute_layout(uint32_t slot, uint32_t page_count,
                               struct nova_kstack_layout *layout) {
    if (layout == NULL || slot >= NOVA_KSTACK_CAPACITY ||
        page_count == 0u || page_count > NOVA_KSTACK_MAX_PAGES)
        return 0;

    const uint64_t page_size = (uint64_t)NOVA_KSTACK_PAGE_SIZE;
    const uint64_t slot_bytes =
        (uint64_t)NOVA_KSTACK_SLOT_PAGES * page_size;
    if ((uint64_t)slot > (UINT64_MAX - NOVA_KSTACK_VIRTUAL_BASE) / slot_bytes)
        return 0;

    const uint64_t slot_base =
        NOVA_KSTACK_VIRTUAL_BASE + (uint64_t)slot * slot_bytes;
    if (slot_base > UINT64_MAX - page_size)
        return 0;

    const uint64_t bottom = slot_base + page_size;
    const uint64_t stack_bytes = (uint64_t)page_count * page_size;
    if (bottom > UINT64_MAX - stack_bytes)
        return 0;

    const uint64_t top = bottom + stack_bytes;
    if (top > UINT64_MAX - page_size)
        return 0;

    const uint64_t high_guard = top;
    const uint64_t slot_end = slot_base + slot_bytes;
    if (high_guard > slot_end - page_size ||
        (slot_base & (page_size - 1u)) != 0u ||
        (bottom & (page_size - 1u)) != 0u ||
        (top & (page_size - 1u)) != 0u ||
        !canonical_48(slot_base) || !canonical_48(bottom) ||
        !canonical_48(top) || !canonical_48(high_guard))
        return 0;

    layout->low_guard = slot_base;
    layout->bottom = bottom;
    layout->top = top;
    layout->high_guard = high_guard;
    return 1;
}
