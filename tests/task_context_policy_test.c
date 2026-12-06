#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "nova/gdt.h"
#include "nova/task_context.h"
#include "nova/vmm.h"

#define TEST_STACK_BOTTOM UINT64_C(0xfffffe0000001000)
#define TEST_STACK_TOP    UINT64_C(0xfffffe0000003000)
#define TEST_FRAME_ADDRESS (TEST_STACK_TOP - sizeof(struct nova_interrupt_frame))

static void make_valid(struct nova_task_context *context,
                       struct nova_interrupt_frame *frame) {
    *frame = (struct nova_interrupt_frame){
        .vector = 128u,
        .rip = NOVA_VMM_USER_BASE + 0x2000u,
        .cs = NOVA_GDT_USER_CODE_SELECTOR,
        .rflags = 0x202u,
        .user_rsp = NOVA_VMM_USER_BASE + 0x6000u,
        .user_ss = NOVA_GDT_USER_DATA_SELECTOR
    };
    *context = (struct nova_task_context){
        .saved_frame = frame,
        .address_space_root = 0x12345000u,
        .kernel_stack_bottom = TEST_STACK_BOTTOM,
        .kernel_stack_top = TEST_STACK_TOP,
        .generation = 7u,
        .state = NOVA_PROCESS_READY,
        .ready = 1u
    };
}

int main(void) {
    struct nova_interrupt_frame frame;
    struct nova_task_context context;
    make_valid(&context, &frame);

    assert(TEST_FRAME_ADDRESS % 16u == 0u);
    assert(nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));
    /* The normal wrapper checks the real pointer, not the synthetic test VA. */
    assert(!nova_task_context_validate(&context));

    context.state = NOVA_PROCESS_RUNNING;
    assert(nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));
    context.state = NOVA_PROCESS_EXITED;
    assert(!nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));
    context.state = NOVA_PROCESS_READY;

    context.ready = 0u;
    assert(!nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));
    context.ready = 1u;
    context.generation = 0u;
    assert(!nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));
    context.generation = 7u;

    context.address_space_root = 0u;
    assert(!nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));
    context.address_space_root = 0x12345001u;
    assert(!nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));
    context.address_space_root = UINT64_C(0x0010000000000000);
    assert(!nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));
    context.address_space_root = 0x12345000u;

    assert(!nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS + 8u));
    assert(!nova_task_context_validate_at(&context, TEST_STACK_BOTTOM - 16u));
    assert(!nova_task_context_validate_at(
        &context, TEST_STACK_TOP - sizeof(struct nova_interrupt_frame) + 16u));

    context.kernel_stack_bottom += 1u;
    assert(!nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));
    context.kernel_stack_bottom = TEST_STACK_BOTTOM;
    context.kernel_stack_top = TEST_STACK_BOTTOM + 128u;
    assert(!nova_task_context_validate_at(&context, TEST_STACK_BOTTOM));
    context.kernel_stack_top = TEST_STACK_TOP + 1u;
    assert(!nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));
    context.kernel_stack_top = TEST_STACK_TOP;
    context.kernel_stack_bottom = 0x00007ffffff00000u;
    assert(!nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));
    context.kernel_stack_bottom = TEST_STACK_BOTTOM;

    frame.cs = 0x08u;
    assert(!nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));
    frame.cs = NOVA_GDT_USER_CODE_SELECTOR;
    frame.user_ss = 0x10u;
    assert(!nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));
    frame.user_ss = NOVA_GDT_USER_DATA_SELECTOR;

    frame.rip = NOVA_VMM_USER_BASE - 1u;
    assert(!nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));
    frame.rip = NOVA_VMM_USER_LIMIT;
    assert(!nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));
    frame.rip = NOVA_VMM_USER_BASE + 0x2000u;

    frame.user_rsp = NOVA_VMM_USER_BASE;
    assert(!nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));
    frame.user_rsp = NOVA_VMM_USER_LIMIT + 1u;
    assert(!nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));
    frame.user_rsp = NOVA_VMM_USER_BASE + 0x6000u;

    frame.rflags = 0x200u;
    assert(!nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));
    frame.rflags = 0x002u;
    assert(!nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));
    frame.rflags = 0x3202u;
    assert(!nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));
    frame.rflags = 0x4202u;
    assert(!nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));
    frame.rflags = 0x202u | (1u << 17);
    assert(!nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));
    frame.rflags = 0x202u | (1u << 10);
    assert(!nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));
    frame.rflags = 0x202u | (1u << 3);
    assert(!nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));
    frame.rflags = 0x202u;

    frame.vector = 256u;
    assert(!nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));
    frame.vector = 128u;

    context.saved_frame = NULL;
    assert(!nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));

    puts("NOVA task-context frame policy tests passed.");
    return 0;
}
