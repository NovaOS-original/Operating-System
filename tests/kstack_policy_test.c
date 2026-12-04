#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "nova/kstack.h"

static void test_rejects_invalid_inputs(void) {
    struct nova_kstack_layout layout = {1u, 2u, 3u, 4u};
    const struct nova_kstack_layout before = layout;

    assert(!nova_kstack_compute_layout(0u, 1u, NULL));
    assert(!nova_kstack_compute_layout(NOVA_KSTACK_CAPACITY, 1u, &layout));
    assert(!nova_kstack_compute_layout(0u, 0u, &layout));
    assert(!nova_kstack_compute_layout(0u, NOVA_KSTACK_MAX_PAGES + 1u, &layout));
    assert(layout.low_guard == before.low_guard);
    assert(layout.bottom == before.bottom);
    assert(layout.top == before.top);
    assert(layout.high_guard == before.high_guard);
}

static void test_layout_boundaries(void) {
    struct nova_kstack_layout layout;
    assert(nova_kstack_compute_layout(0u, 4u, &layout));
    assert(layout.low_guard == NOVA_KSTACK_VIRTUAL_BASE);
    assert(layout.bottom == layout.low_guard + NOVA_KSTACK_PAGE_SIZE);
    assert(layout.top == layout.bottom + 4u * NOVA_KSTACK_PAGE_SIZE);
    assert(layout.high_guard == layout.top);
    assert((layout.low_guard & (NOVA_KSTACK_PAGE_SIZE - 1u)) == 0u);
    assert((layout.bottom & (NOVA_KSTACK_PAGE_SIZE - 1u)) == 0u);
    assert((layout.top & (NOVA_KSTACK_PAGE_SIZE - 1u)) == 0u);
    assert((layout.high_guard & (NOVA_KSTACK_PAGE_SIZE - 1u)) == 0u);

    assert(nova_kstack_compute_layout(0u, NOVA_KSTACK_MAX_PAGES, &layout));
    assert(layout.high_guard + NOVA_KSTACK_PAGE_SIZE ==
           NOVA_KSTACK_VIRTUAL_BASE +
               (uint64_t)NOVA_KSTACK_SLOT_PAGES * NOVA_KSTACK_PAGE_SIZE);
}

static void test_slots_do_not_overlap(void) {
    struct nova_kstack_layout previous;
    assert(nova_kstack_compute_layout(0u, NOVA_KSTACK_MAX_PAGES, &previous));

    for (uint32_t slot = 1u; slot < NOVA_KSTACK_CAPACITY; ++slot) {
        struct nova_kstack_layout current;
        assert(nova_kstack_compute_layout(slot, 1u, &current));
        assert(current.low_guard >=
               previous.high_guard + NOVA_KSTACK_PAGE_SIZE);
        assert(current.bottom > current.low_guard);
        assert(current.top > current.bottom);
        assert(current.high_guard == current.top);
        previous = current;
    }
}

static void test_every_slot_accepts_maximum_stack(void) {
    for (uint32_t slot = 0u; slot < NOVA_KSTACK_CAPACITY; ++slot) {
        struct nova_kstack_layout layout;
        assert(nova_kstack_compute_layout(
            slot, NOVA_KSTACK_MAX_PAGES, &layout));
        assert(layout.high_guard + NOVA_KSTACK_PAGE_SIZE ==
               layout.low_guard +
                   (uint64_t)NOVA_KSTACK_SLOT_PAGES * NOVA_KSTACK_PAGE_SIZE);
    }
}

int main(void) {
    test_rejects_invalid_inputs();
    test_layout_boundaries();
    test_slots_do_not_overlap();
    test_every_slot_accepts_maximum_stack();
    puts("Guarded kernel stack layout validation, bounds and slot-isolation tests passed.");
    return 0;
}
