#ifndef NOVA_KSTACK_H
#define NOVA_KSTACK_H

#include <stdint.h>

#define NOVA_KSTACK_PAGE_SIZE 4096u
#define NOVA_KSTACK_MAX_PAGES 16u
#define NOVA_KSTACK_CAPACITY 16u
#define NOVA_KSTACK_SLOT_PAGES (NOVA_KSTACK_MAX_PAGES + 2u)
#define NOVA_KSTACK_VIRTUAL_BASE UINT64_C(0xfffffe0000000000)

struct nova_kstack_layout {
    uint64_t low_guard;
    uint64_t bottom;
    uint64_t top;
    uint64_t high_guard;
};

struct nova_kernel_stack {
    uint64_t bottom;
    uint64_t top;
    uint64_t low_guard;
    uint64_t high_guard;
    uint64_t generation;
    uint32_t page_count;
    uint32_t slot;
    uint8_t ready;
};

/* Pure, overflow-safe virtual layout helper shared with host tests. */
int nova_kstack_compute_layout(uint32_t slot, uint32_t page_count,
                               struct nova_kstack_layout *layout);

/* Initializes the single-address-space stack arena after PMM and VMM setup. */
int nova_kstack_init(uint64_t hhdm_offset);

/*
 * Allocates a supervisor-only, writable/NX stack with unmapped guards on both
 * sides. The stack grows down from the page-aligned, exclusive top address.
 * Callers must pass a zero-initialized descriptor.
 */
int nova_kstack_alloc(uint32_t page_count, struct nova_kernel_stack *stack);

/*
 * Switches to an allocated stack and calls entry(context) using the x86_64
 * SysV ABI. The stack must remain allocated for the entire call.
 */
void nova_kstack_call_on_stack(uint64_t stack_top, void (*entry)(void *),
                               void *context);

/* Unmaps the stack, releases its frames and guards, and clears the descriptor. */
int nova_kstack_free(struct nova_kernel_stack *stack);

#endif
