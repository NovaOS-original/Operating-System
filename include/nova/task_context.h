#ifndef NOVA_TASK_CONTEXT_H
#define NOVA_TASK_CONTEXT_H

#include <stdint.h>
#include "nova/interrupts.h"
#include "nova/process_policy.h"

/* A cooperative task resumes from an interrupt/IRET frame on its own guarded
   kernel stack. The root and stack bounds belong to that task generation. */
struct nova_task_context {
    struct nova_interrupt_frame *saved_frame;
    uint64_t address_space_root;
    uint64_t kernel_stack_bottom;
    uint64_t kernel_stack_top;
    uint64_t generation;
    enum nova_process_policy_state state;
    uint8_t ready;
};

/* frame_address is explicit so the policy can be host-tested with a synthetic
   kernel virtual address while saved_frame points to ordinary host memory. */
int nova_task_context_validate_at(
    const struct nova_task_context *context, uint64_t frame_address);

/* Runtime wrapper using the actual saved-frame pointer. */
int nova_task_context_validate(const struct nova_task_context *context);

#endif
