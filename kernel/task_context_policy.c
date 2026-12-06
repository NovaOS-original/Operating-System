#include <stddef.h>
#include <stdint.h>
#include "nova/task_context.h"
#include "nova/gdt.h"
#include "nova/vmm.h"

#define NOVA_TASK_PAGE_SIZE UINT64_C(4096)
#define NOVA_TASK_KERNEL_CANONICAL_BASE UINT64_C(0xffff800000000000)
#define NOVA_TASK_CR3_ADDRESS_MASK UINT64_C(0x000ffffffffff000)

#define NOVA_RFLAGS_FIXED    (UINT64_C(1) << 1)
#define NOVA_RFLAGS_IF       (UINT64_C(1) << 9)
#define NOVA_RFLAGS_DF       (UINT64_C(1) << 10)
#define NOVA_RFLAGS_IOPL     (UINT64_C(3) << 12)
#define NOVA_RFLAGS_NT       (UINT64_C(1) << 14)
#define NOVA_RFLAGS_VM       (UINT64_C(1) << 17)
#define NOVA_RFLAGS_RESERVED ((UINT64_C(1) << 3) | (UINT64_C(1) << 5))
#define NOVA_RFLAGS_FORBIDDEN \
    (NOVA_RFLAGS_DF | NOVA_RFLAGS_IOPL | NOVA_RFLAGS_NT | \
     NOVA_RFLAGS_VM | NOVA_RFLAGS_RESERVED)

_Static_assert(sizeof(struct nova_interrupt_frame) == 22u * sizeof(uint64_t),
               "Ring-3 interrupt return frame layout changed");

static int root_valid(uint64_t root) {
    return root != 0u &&
           (root & (NOVA_TASK_PAGE_SIZE - 1u)) == 0u &&
           (root & ~NOVA_TASK_CR3_ADDRESS_MASK) == 0u;
}

static int context_empty(const struct nova_task_context *context) {
    return context != NULL &&
           context->saved_frame == NULL &&
           context->address_space_root == 0u &&
           context->kernel_stack_bottom == 0u &&
           context->kernel_stack_top == 0u &&
           context->generation == 0u &&
           context->state == NOVA_PROCESS_FREE &&
           context->ready == 0u;
}

int nova_task_context_validate_at(
    const struct nova_task_context *context, uint64_t frame_address) {
    if (context == NULL || context->ready == 0u ||
        context->saved_frame == NULL || context->generation == 0u ||
        (context->state != NOVA_PROCESS_READY &&
         context->state != NOVA_PROCESS_RUNNING) ||
        !root_valid(context->address_space_root))
        return 0;

    const uint64_t bottom = context->kernel_stack_bottom;
    const uint64_t top = context->kernel_stack_top;
    const uint64_t frame_size = sizeof(struct nova_interrupt_frame);

    if (bottom < NOVA_TASK_KERNEL_CANONICAL_BASE ||
        top < NOVA_TASK_KERNEL_CANONICAL_BASE ||
        bottom >= top ||
        (bottom & (NOVA_TASK_PAGE_SIZE - 1u)) != 0u ||
        (top & (NOVA_TASK_PAGE_SIZE - 1u)) != 0u ||
        (top & 0x0fu) != 0u ||
        top - bottom < frame_size ||
        (frame_address & 0x0fu) != 0u ||
        frame_address < bottom ||
        frame_address > top - frame_size)
        return 0;

    const struct nova_interrupt_frame *frame = context->saved_frame;
    if (frame->vector > 255u ||
        frame->cs != NOVA_GDT_USER_CODE_SELECTOR ||
        frame->user_ss != NOVA_GDT_USER_DATA_SELECTOR ||
        frame->rip < NOVA_VMM_USER_BASE ||
        frame->rip >= NOVA_VMM_USER_LIMIT ||
        frame->user_rsp <= NOVA_VMM_USER_BASE ||
        frame->user_rsp > NOVA_VMM_USER_LIMIT)
        return 0;

    if ((frame->rflags & NOVA_RFLAGS_FIXED) == 0u ||
        (frame->rflags & NOVA_RFLAGS_IF) == 0u ||
        (frame->rflags & NOVA_RFLAGS_FORBIDDEN) != 0u)
        return 0;

    return 1;
}

int nova_task_context_validate(const struct nova_task_context *context) {
    if (context == NULL || context->saved_frame == NULL)
        return 0;
    return nova_task_context_validate_at(
        context, (uint64_t)(uintptr_t)context->saved_frame);
}

int nova_task_context_initialize(
    struct nova_task_context *context,
    struct nova_interrupt_frame *frame,
    uint64_t frame_address,
    uint64_t address_space_root,
    uint64_t kernel_stack_bottom,
    uint64_t kernel_stack_top,
    uint64_t generation,
    uint64_t user_entry,
    uint64_t user_stack) {
    if (!context_empty(context) || frame == NULL ||
        ((uintptr_t)frame & 0x0fu) != 0u ||
        !root_valid(address_space_root) ||
        generation == 0u ||
        user_entry < NOVA_VMM_USER_BASE ||
        user_entry >= NOVA_VMM_USER_LIMIT ||
        user_stack <= NOVA_VMM_USER_BASE ||
        user_stack > NOVA_VMM_USER_LIMIT ||
        (user_stack & 0x0fu) != 0u ||
        kernel_stack_top < kernel_stack_bottom ||
        kernel_stack_top - kernel_stack_bottom <
            sizeof(struct nova_interrupt_frame) ||
        kernel_stack_top < sizeof(struct nova_interrupt_frame) ||
        frame_address !=
            kernel_stack_top - sizeof(struct nova_interrupt_frame))
        return 0;

    struct nova_interrupt_frame prepared = {
        .rip = user_entry,
        .cs = NOVA_GDT_USER_CODE_SELECTOR,
        .rflags = NOVA_RFLAGS_FIXED | NOVA_RFLAGS_IF,
        .user_rsp = user_stack,
        .user_ss = NOVA_GDT_USER_DATA_SELECTOR
    };
    struct nova_task_context candidate = {
        .saved_frame = &prepared,
        .address_space_root = address_space_root,
        .kernel_stack_bottom = kernel_stack_bottom,
        .kernel_stack_top = kernel_stack_top,
        .generation = generation,
        .state = NOVA_PROCESS_READY,
        .ready = 1u
    };

    if (!nova_task_context_validate_at(&candidate, frame_address))
        return 0;

    *frame = prepared;
    candidate.saved_frame = frame;
    *context = candidate;
    return 1;
}

int nova_task_context_mark_running_at(
    struct nova_task_context *context, uint64_t frame_address) {
    if (context == NULL || context->state != NOVA_PROCESS_READY ||
        !nova_task_context_validate_at(context, frame_address))
        return 0;

    context->state = NOVA_PROCESS_RUNNING;
    return 1;
}

int nova_task_context_capture_yield(
    struct nova_task_context *context,
    struct nova_interrupt_frame *frame,
    uint64_t frame_address) {
    if (context == NULL || frame == NULL ||
        ((uintptr_t)frame & 0x0fu) != 0u ||
        context->state != NOVA_PROCESS_RUNNING ||
        frame->vector != 128u)
        return 0;

    struct nova_task_context candidate = *context;
    candidate.saved_frame = frame;
    candidate.state = NOVA_PROCESS_READY;
    if (!nova_task_context_validate_at(&candidate, frame_address))
        return 0;

    context->saved_frame = frame;
    context->state = NOVA_PROCESS_READY;
    return 1;
}

int nova_task_context_mark_terminal_at(
    struct nova_task_context *context, uint64_t frame_address,
    enum nova_process_policy_state terminal_state) {
    if (context == NULL || context->state != NOVA_PROCESS_RUNNING ||
        (terminal_state != NOVA_PROCESS_EXITED &&
         terminal_state != NOVA_PROCESS_FAULTED) ||
        !nova_task_context_validate_at(context, frame_address))
        return 0;

    /* Terminal contexts must never be accidentally selected for IRETQ. */
    context->saved_frame = NULL;
    context->state = terminal_state;
    return 1;
}

/*
 * Pick a single validated READY context. This policy deliberately does not
 * load CR3, update TSS.RSP0, or change the CPU stack; the interrupt path must
 * perform those operations as one serialized handoff before returning a
 * selected frame. Keeping selection separate makes its invariants host-testable.
 */
int nova_task_context_schedule_next(
    struct nova_task_context *contexts, uint32_t capacity,
    uint32_t *cursor, struct nova_task_context **selected_context) {
    if (selected_context != NULL)
        *selected_context = NULL;

    if (contexts == NULL || cursor == NULL || selected_context == NULL ||
        capacity == 0u || capacity > NOVA_PROCESS_POLICY_CAPACITY ||
        *cursor >= capacity)
        return 0;

    /* A second RUNNING descriptor means the caller did not complete the
       previous yield/terminal transition. Fail closed rather than overlap. */
    for (uint32_t i = 0u; i < capacity; ++i) {
        if (contexts[i].state == NOVA_PROCESS_RUNNING)
            return 0;
    }

    for (uint32_t offset = 1u; offset <= capacity; ++offset) {
        uint32_t index = *cursor + offset;
        if (index >= capacity)
            index -= capacity;

        struct nova_task_context *candidate = &contexts[index];
        if (candidate->state != NOVA_PROCESS_READY ||
            candidate->kernel_stack_top <
                sizeof(struct nova_interrupt_frame))
            continue;

        const uint64_t frame_address =
            candidate->kernel_stack_top -
            sizeof(struct nova_interrupt_frame);
        if (!nova_task_context_validate_at(candidate, frame_address) ||
            !nova_task_context_mark_running_at(candidate, frame_address))
            continue;

        *cursor = index;
        *selected_context = candidate;
        return 1;
    }

    return 0;
}
