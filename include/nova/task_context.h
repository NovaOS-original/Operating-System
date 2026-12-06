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

/* Prepare a first CPL3 return frame at the top of a task's private kernel
   stack. frame_address is the kernel virtual address represented by frame;
   callers must ensure that frame points to that writable mapped location. */
int nova_task_context_initialize(
    struct nova_task_context *context,
    struct nova_interrupt_frame *frame,
    uint64_t frame_address,
    uint64_t address_space_root,
    uint64_t kernel_stack_bottom,
    uint64_t kernel_stack_top,
    uint64_t generation,
    uint64_t user_entry,
    uint64_t user_stack);

/* frame_address is explicit so the policy can be host-tested with a synthetic
   kernel virtual address while saved_frame points to ordinary host memory. */
int nova_task_context_validate_at(
    const struct nova_task_context *context, uint64_t frame_address);

/* Runtime wrapper using the actual saved-frame pointer. */
int nova_task_context_validate(const struct nova_task_context *context);

/* Transition a validated READY frame to RUNNING before returning to Ring 3. */
int nova_task_context_mark_running_at(
    struct nova_task_context *context, uint64_t frame_address);

/* Save a voluntary int 0x80 yield frame and return the task to READY. */
int nova_task_context_capture_yield(
    struct nova_task_context *context,
    struct nova_interrupt_frame *frame,
    uint64_t frame_address);

/* Mark the current RUNNING task terminal after validating its final frame. */
int nova_task_context_mark_terminal_at(
    struct nova_task_context *context, uint64_t frame_address,
    enum nova_process_policy_state terminal_state);

/* Select the next valid READY context in bounded round-robin order.
   The caller must serialize scheduler state (currently with interrupts off).
   A RUNNING context anywhere in the table prevents a second task selection. */
int nova_task_context_schedule_next(
    struct nova_task_context *contexts, uint32_t capacity,
    uint32_t *cursor, struct nova_task_context **selected_context);

#endif
