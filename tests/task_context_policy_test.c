#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "nova/gdt.h"
#include "nova/task_context.h"
#include "nova/vmm.h"

#define TEST_STACK_BOTTOM UINT64_C(0xfffffe0000001000)
#define TEST_STACK_TOP    UINT64_C(0xfffffe0000003000)
#define TEST_FRAME_ADDRESS (TEST_STACK_TOP - sizeof(struct nova_interrupt_frame))
#define TEST_CR3 UINT64_C(0x12345000)
#define TEST_ENTRY (NOVA_VMM_USER_BASE + 0x2000u)
#define TEST_USER_STACK (NOVA_VMM_USER_BASE + 0x6000u)

static void make_valid(struct nova_task_context *context,
                       struct nova_interrupt_frame *frame) {
    *frame = (struct nova_interrupt_frame){
        .vector = 128u,
        .rip = TEST_ENTRY,
        .cs = NOVA_GDT_USER_CODE_SELECTOR,
        .rflags = 0x202u,
        .user_rsp = TEST_USER_STACK,
        .user_ss = NOVA_GDT_USER_DATA_SELECTOR
    };
    *context = (struct nova_task_context){
        .saved_frame = frame,
        .address_space_root = TEST_CR3,
        .kernel_stack_bottom = TEST_STACK_BOTTOM,
        .kernel_stack_top = TEST_STACK_TOP,
        .generation = 7u,
        .state = NOVA_PROCESS_READY,
        .ready = 1u
    };
}

static void test_initial_frame(void) {
    _Alignas(16) struct nova_interrupt_frame frame;
    struct nova_task_context context = {0};

    assert(nova_task_context_initialize(
        &context, &frame, TEST_FRAME_ADDRESS, TEST_CR3,
        TEST_STACK_BOTTOM, TEST_STACK_TOP, 9u, TEST_ENTRY, TEST_USER_STACK));
    assert(context.ready == 1u);
    assert(context.state == NOVA_PROCESS_READY);
    assert(context.generation == 9u);
    assert(context.saved_frame == &frame);
    assert(context.address_space_root == TEST_CR3);
    assert(context.kernel_stack_bottom == TEST_STACK_BOTTOM);
    assert(context.kernel_stack_top == TEST_STACK_TOP);
    assert(nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));

    assert(frame.r15 == 0u && frame.r14 == 0u && frame.r13 == 0u);
    assert(frame.r12 == 0u && frame.r11 == 0u && frame.r10 == 0u);
    assert(frame.r9 == 0u && frame.r8 == 0u && frame.rsi == 0u);
    assert(frame.rdi == 0u && frame.rbp == 0u && frame.rdx == 0u);
    assert(frame.rcx == 0u && frame.rbx == 0u && frame.rax == 0u);
    assert(frame.vector == 0u && frame.error_code == 0u);
    assert(frame.rip == TEST_ENTRY);
    assert(frame.cs == NOVA_GDT_USER_CODE_SELECTOR);
    assert(frame.rflags == 0x202u);
    assert(frame.user_rsp == TEST_USER_STACK);
    assert(frame.user_ss == NOVA_GDT_USER_DATA_SELECTOR);

    struct nova_task_context not_empty = context;
    assert(!nova_task_context_initialize(
        &not_empty, &frame, TEST_FRAME_ADDRESS, TEST_CR3,
        TEST_STACK_BOTTOM, TEST_STACK_TOP, 10u, TEST_ENTRY, TEST_USER_STACK));
}

static void test_initial_frame_rejections(void) {
    _Alignas(16) struct nova_interrupt_frame frame;
    struct nova_task_context context;

    context = (struct nova_task_context){0};
    assert(!nova_task_context_initialize(
        &context, NULL, TEST_FRAME_ADDRESS, TEST_CR3,
        TEST_STACK_BOTTOM, TEST_STACK_TOP, 1u, TEST_ENTRY, TEST_USER_STACK));
    assert(!context.ready);

    assert(!nova_task_context_initialize(
        &context, &frame, TEST_FRAME_ADDRESS + 16u, TEST_CR3,
        TEST_STACK_BOTTOM, TEST_STACK_TOP, 1u, TEST_ENTRY, TEST_USER_STACK));
    assert(!context.ready);

    assert(!nova_task_context_initialize(
        &context, &frame, TEST_FRAME_ADDRESS, 0u,
        TEST_STACK_BOTTOM, TEST_STACK_TOP, 1u, TEST_ENTRY, TEST_USER_STACK));
    assert(!context.ready);

    assert(!nova_task_context_initialize(
        &context, &frame, TEST_FRAME_ADDRESS, TEST_CR3,
        TEST_STACK_BOTTOM, TEST_STACK_TOP, 0u, TEST_ENTRY, TEST_USER_STACK));
    assert(!context.ready);

    assert(!nova_task_context_initialize(
        &context, &frame, TEST_FRAME_ADDRESS, TEST_CR3,
        TEST_STACK_BOTTOM + 1u, TEST_STACK_TOP, 1u, TEST_ENTRY, TEST_USER_STACK));
    assert(!context.ready);

    assert(!nova_task_context_initialize(
        &context, &frame, TEST_FRAME_ADDRESS, TEST_CR3,
        TEST_STACK_BOTTOM, TEST_STACK_BOTTOM + 128u, 1u,
        TEST_ENTRY, TEST_USER_STACK));
    assert(!context.ready);

    assert(!nova_task_context_initialize(
        &context, &frame, TEST_FRAME_ADDRESS, TEST_CR3,
        TEST_STACK_BOTTOM, TEST_STACK_TOP, 1u,
        NOVA_VMM_USER_BASE - 1u, TEST_USER_STACK));
    assert(!context.ready);

    assert(!nova_task_context_initialize(
        &context, &frame, TEST_FRAME_ADDRESS, TEST_CR3,
        TEST_STACK_BOTTOM, TEST_STACK_TOP, 1u,
        NOVA_VMM_USER_LIMIT, TEST_USER_STACK));
    assert(!context.ready);

    assert(!nova_task_context_initialize(
        &context, &frame, TEST_FRAME_ADDRESS, TEST_CR3,
        TEST_STACK_BOTTOM, TEST_STACK_TOP, 1u,
        TEST_ENTRY, NOVA_VMM_USER_BASE));
    assert(!context.ready);

    assert(!nova_task_context_initialize(
        &context, &frame, TEST_FRAME_ADDRESS, TEST_CR3,
        TEST_STACK_BOTTOM, TEST_STACK_TOP, 1u,
        TEST_ENTRY, NOVA_VMM_USER_LIMIT + 1u));
    assert(!context.ready);

    assert(!nova_task_context_initialize(
        &context, &frame, TEST_FRAME_ADDRESS, TEST_CR3,
        TEST_STACK_BOTTOM, TEST_STACK_TOP, 1u,
        TEST_ENTRY, TEST_USER_STACK + 8u));
    assert(!context.ready);
}


static void test_task_context_transitions(void) {
    _Alignas(16) struct nova_interrupt_frame initial_frame;
    _Alignas(16) struct nova_interrupt_frame yielded_frame;
    _Alignas(16) struct nova_interrupt_frame invalid_frame;
    struct nova_task_context context = {0};

    assert(nova_task_context_initialize(
        &context, &initial_frame, TEST_FRAME_ADDRESS, TEST_CR3,
        TEST_STACK_BOTTOM, TEST_STACK_TOP, 21u, TEST_ENTRY, TEST_USER_STACK));
    assert(context.state == NOVA_PROCESS_READY);
    assert(nova_task_context_mark_running_at(&context, TEST_FRAME_ADDRESS));
    assert(context.state == NOVA_PROCESS_RUNNING);
    assert(!nova_task_context_mark_running_at(&context, TEST_FRAME_ADDRESS));

    yielded_frame = initial_frame;
    yielded_frame.vector = 128u;
    yielded_frame.rax = 0u; /* The yield syscall returns zero to the caller. */
    assert(nova_task_context_capture_yield(
        &context, &yielded_frame, TEST_FRAME_ADDRESS));
    assert(context.state == NOVA_PROCESS_READY);
    assert(context.saved_frame == &yielded_frame);

    assert(nova_task_context_mark_running_at(&context, TEST_FRAME_ADDRESS));
    invalid_frame = yielded_frame;
    invalid_frame.vector = 65u; /* Device IRQs are not voluntary yield points. */
    assert(!nova_task_context_capture_yield(
        &context, &invalid_frame, TEST_FRAME_ADDRESS));
    assert(context.state == NOVA_PROCESS_RUNNING);
    assert(context.saved_frame == &yielded_frame);

    invalid_frame = yielded_frame;
    invalid_frame.cs = 0x08u;
    assert(!nova_task_context_capture_yield(
        &context, &invalid_frame, TEST_FRAME_ADDRESS));
    assert(context.state == NOVA_PROCESS_RUNNING);
    assert(context.saved_frame == &yielded_frame);

    assert(!nova_task_context_mark_terminal_at(
        &context, TEST_FRAME_ADDRESS, NOVA_PROCESS_READY));
    assert(!nova_task_context_mark_terminal_at(
        &context, TEST_FRAME_ADDRESS + 8u, NOVA_PROCESS_EXITED));
    assert(nova_task_context_mark_terminal_at(
        &context, TEST_FRAME_ADDRESS, NOVA_PROCESS_EXITED));
    assert(context.state == NOVA_PROCESS_EXITED);
    assert(context.saved_frame == NULL);
    assert(!nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));
    assert(!nova_task_context_mark_running_at(&context, TEST_FRAME_ADDRESS));

    struct nova_task_context faulted = {0};
    assert(nova_task_context_initialize(
        &faulted, &initial_frame, TEST_FRAME_ADDRESS, TEST_CR3,
        TEST_STACK_BOTTOM, TEST_STACK_TOP, 22u, TEST_ENTRY, TEST_USER_STACK));
    assert(nova_task_context_mark_running_at(
        &faulted, TEST_FRAME_ADDRESS));
    assert(nova_task_context_mark_terminal_at(
        &faulted, TEST_FRAME_ADDRESS, NOVA_PROCESS_FAULTED));
    assert(faulted.state == NOVA_PROCESS_FAULTED);
    assert(faulted.saved_frame == NULL);
}


static void test_context_round_robin_selection(void) {
    _Alignas(16) struct nova_interrupt_frame frames[2];
    struct nova_task_context contexts[2] = {{0}, {0}};
    const uint64_t bottoms[2] = {
        UINT64_C(0xfffffe0000001000),
        UINT64_C(0xfffffe0000005000)
    };
    const uint64_t tops[2] = {
        UINT64_C(0xfffffe0000003000),
        UINT64_C(0xfffffe0000007000)
    };
    const uint64_t entries[2] = {
        TEST_ENTRY, TEST_ENTRY + UINT64_C(0x1000)
    };
    const uint64_t user_stacks[2] = {
        TEST_USER_STACK, TEST_USER_STACK + UINT64_C(0x1000)
    };
    const uint64_t roots[2] = {
        TEST_CR3, UINT64_C(0x22345000)
    };

    for (uint32_t i = 0u; i < 2u; ++i) {
        assert(nova_task_context_initialize(
            &contexts[i], &frames[i],
            tops[i] - sizeof(struct nova_interrupt_frame),
            roots[i], bottoms[i], tops[i], 100u + i,
            entries[i], user_stacks[i]));
    }

    uint32_t cursor = 1u;
    struct nova_task_context *selected = NULL;
    assert(nova_task_context_schedule_next(
        contexts, 2u, &cursor, &selected));
    assert(selected == &contexts[0]);
    assert(selected->state == NOVA_PROCESS_RUNNING);
    assert(cursor == 0u);
    assert(selected->saved_frame == &frames[0]);
    assert(selected->address_space_root == roots[0]);
    assert(selected->kernel_stack_top == tops[0]);

    /* Do not allow a second RUNNING task if yield capture was skipped. */
    struct nova_task_context *rejected = NULL;
    assert(!nova_task_context_schedule_next(
        contexts, 2u, &cursor, &rejected));
    assert(rejected == NULL);
    assert(contexts[0].state == NOVA_PROCESS_RUNNING);
    assert(contexts[1].state == NOVA_PROCESS_READY);

    /* Yielding task 0 allows task 1 to be selected next. */
    frames[0].vector = 128u;
    assert(nova_task_context_capture_yield(
        &contexts[0], &frames[0],
        tops[0] - sizeof(struct nova_interrupt_frame)));
    assert(nova_task_context_schedule_next(
        contexts, 2u, &cursor, &selected));
    assert(selected == &contexts[1]);
    assert(cursor == 1u);

    /* The second yield wraps selection back to task 0. */
    frames[1].vector = 128u;
    assert(nova_task_context_capture_yield(
        &contexts[1], &frames[1],
        tops[1] - sizeof(struct nova_interrupt_frame)));
    assert(nova_task_context_schedule_next(
        contexts, 2u, &cursor, &selected));
    assert(selected == &contexts[0]);
    assert(cursor == 0u);

    /* Invalid READY frames are skipped without mutating their descriptors. */
    frames[0].vector = 128u;
    assert(nova_task_context_capture_yield(
        &contexts[0], &frames[0],
        tops[0] - sizeof(struct nova_interrupt_frame)));
    frames[1].rip = NOVA_VMM_USER_LIMIT;
    const uint64_t unchanged_generation = contexts[1].generation;
    assert(nova_task_context_schedule_next(
        contexts, 2u, &cursor, &selected));
    assert(selected == &contexts[0]);
    assert(contexts[1].state == NOVA_PROCESS_READY);
    assert(contexts[1].generation == unchanged_generation);

    /* Terminal descriptors cannot be selected; no READY valid frame remains. */
    frames[0].vector = 128u;
    assert(nova_task_context_capture_yield(
        &contexts[0], &frames[0],
        tops[0] - sizeof(struct nova_interrupt_frame)));
    assert(nova_task_context_mark_running_at(
        &contexts[0], tops[0] - sizeof(struct nova_interrupt_frame)));
    assert(nova_task_context_mark_terminal_at(
        &contexts[0], tops[0] - sizeof(struct nova_interrupt_frame),
        NOVA_PROCESS_EXITED));
    const uint32_t cursor_before_empty = cursor;
    selected = &contexts[0];
    assert(!nova_task_context_schedule_next(
        contexts, 2u, &cursor, &selected));
    assert(selected == NULL);
    assert(cursor == cursor_before_empty);
    assert(contexts[0].state == NOVA_PROCESS_EXITED);
    assert(contexts[1].state == NOVA_PROCESS_READY);

    /* Invalid table inputs fail closed and clear the output pointer. */
    selected = &contexts[0];
    assert(!nova_task_context_schedule_next(
        NULL, 2u, &cursor, &selected));
    assert(selected == NULL);
    cursor = 2u;
    assert(!nova_task_context_schedule_next(
        contexts, 2u, &cursor, &selected));
    assert(selected == NULL);
}

int main(void) {
    test_initial_frame();
    test_initial_frame_rejections();
    test_task_context_transitions();
    test_context_round_robin_selection();

    struct nova_interrupt_frame frame;
    struct nova_task_context context;
    make_valid(&context, &frame);

    assert(TEST_FRAME_ADDRESS % 16u == 0u);
    assert(nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));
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
    context.address_space_root = TEST_CR3;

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
    frame.rip = TEST_ENTRY;

    frame.user_rsp = NOVA_VMM_USER_BASE;
    assert(!nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));
    frame.user_rsp = NOVA_VMM_USER_LIMIT + 1u;
    assert(!nova_task_context_validate_at(&context, TEST_FRAME_ADDRESS));
    frame.user_rsp = TEST_USER_STACK;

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
