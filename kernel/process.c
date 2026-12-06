#include <stddef.h>
#include <stdint.h>
#include "nova/process.h"
#include "nova/interrupts.h"
#include "nova/gdt.h"
#include "nova/vmm.h"
#include "nova/serial.h"
#include "nova/syscall.h"
#include "nova/keyboard.h"
#include "nova/process_policy.h"
#include "nova/task_context.h"
#include "nova/kstack.h"

#define NOVA_PAGE_SIZE 4096u
#define NOVA_USER_TEST_CODE_BASE (NOVA_VMM_USER_BASE + UINT64_C(0x02000000))
#define NOVA_USER_TEST_STACK_BASE (NOVA_VMM_USER_BASE + UINT64_C(0x02002000))
#define NOVA_USER_TEST_EXIT_STATUS 42u

static volatile uint8_t user_context_active;
static struct nova_vmm_address_space active_user_space;
static struct nova_process_policy_slot
    process_policy_slots[NOVA_PROCESS_POLICY_CAPACITY];
static uint64_t next_process_generation = 1u;
static struct nova_process_policy_handle active_process_handle;
static volatile uint64_t user_last_fault_address;
static volatile uint64_t user_last_fault_error_code;

#define NOVA_COOPERATIVE_TASK_COUNT 2u
#define NOVA_COOPERATIVE_TURN_COUNT 3u
#define NOVA_COOPERATIVE_KERNEL_STACK_PAGES 4u
static struct nova_task_context cooperative_contexts[NOVA_COOPERATIVE_TASK_COUNT];
static struct nova_vmm_address_space cooperative_spaces[NOVA_COOPERATIVE_TASK_COUNT];
static struct nova_vmm_user_region cooperative_code_regions[NOVA_COOPERATIVE_TASK_COUNT];
static struct nova_vmm_user_region cooperative_stack_regions[NOVA_COOPERATIVE_TASK_COUNT];
static struct nova_kernel_stack cooperative_kernel_stacks[NOVA_COOPERATIVE_TASK_COUNT];
static volatile uint8_t cooperative_test_active;
static uint32_t cooperative_active_index, cooperative_schedule_cursor;
static uint32_t cooperative_write_count[NOVA_COOPERATIVE_TASK_COUNT];
static uint32_t cooperative_yield_count[NOVA_COOPERATIVE_TASK_COUNT];
static uint32_t cooperative_exit_count, cooperative_fault_count;
static uint64_t cooperative_exit_status[NOVA_COOPERATIVE_TASK_COUNT];
static uint64_t cooperative_saved_rsp0, cooperative_next_generation = 1u;
static struct nova_interrupt_frame cooperative_kernel_return_frame __attribute__((aligned(16)));
extern void nova_task_context_enter_frame(struct nova_interrupt_frame *frame);
extern void nova_task_context_return_to_kernel(void);
static struct nova_interrupt_frame *handle_cooperative_syscall(struct nova_interrupt_frame *frame);

static int active_process_is_running(void) {
    enum nova_process_policy_state state = NOVA_PROCESS_FREE;
    return active_process_handle.ready &&
           nova_process_policy_query(
               process_policy_slots, NOVA_PROCESS_POLICY_CAPACITY,
               &active_process_handle, &state) &&
           state == NOVA_PROCESS_RUNNING;
}

static const char user_write_message[] =
    "NOVA USER WRITE SYSCALL VERIFIED\n";

#define NOVA_USER_TEST_READ_BUFFER (NOVA_USER_TEST_STACK_BASE + 64u)

static const char user_read_waiting_message[] = "NOVA USER READ BYTE: ";

/* Write a prompt, poll non-blocking read(stdin, buffer, 1), echo one received
   byte, then exit. If no key arrives during the bounded poll window, it exits
   normally so BIOS/UEFI boot smoke tests never wait for interactive input. */
static size_t build_user_read_payload(uint8_t *output, size_t capacity) {
    static const uint8_t prefix[] = {
        0xb8u, 0x02u, 0x00u, 0x00u, 0x00u, /* mov eax, WRITE */
        0xbfu, 0x01u, 0x00u, 0x00u, 0x00u, /* mov edi, stdout */
        0x48u, 0xbeu, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, /* mov rsi, prompt */
        0xbau, 0u, 0u, 0u, 0u,             /* mov edx, prompt length */
        0xcdu, 0x80u,
        0xb9u, 0x00u, 0x00u, 0x01u, 0x00u, /* mov ecx, 65,536 polls */
        0xb8u, 0x03u, 0x00u, 0x00u, 0x00u, /* read_loop: mov eax, READ */
        0xbfu, 0x00u, 0x00u, 0x00u, 0x00u, /* mov edi, stdin */
        0x48u, 0xbeu, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, /* mov rsi, user buffer */
        0xbau, 0x01u, 0x00u, 0x00u, 0x00u, /* mov edx, 1 */
        0xcdu, 0x80u,
        0x48u, 0x85u, 0xc0u,               /* test rax, rax */
        0x75u, 0x12u,                       /* jnz got_byte */
        0xffu, 0xc9u,                       /* dec ecx */
        0x75u, 0xdcu,                       /* jnz read_loop */
        0xb8u, 0x01u, 0x00u, 0x00u, 0x00u, /* no input: exit(42) */
        0xbfu, 0x2au, 0x00u, 0x00u, 0x00u,
        0xcdu, 0x80u,
        0x0fu, 0x0bu,
        0x48u, 0x83u, 0xf8u, 0x01u,        /* got_byte: cmp rax, 1 */
        0x75u, 0x2fu,                       /* jne fault */
        0xb8u, 0x02u, 0x00u, 0x00u, 0x00u, /* write one byte */
        0xbfu, 0x01u, 0x00u, 0x00u, 0x00u,
        0x48u, 0xbeu, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
        0xbau, 0x01u, 0x00u, 0x00u, 0x00u,
        0xcdu, 0x80u,
        0x48u, 0x83u, 0xf8u, 0x01u,
        0x75u, 0x0eu,                       /* jne fault */
        0xb8u, 0x01u, 0x00u, 0x00u, 0x00u, /* exit(42) */
        0xbfu, 0x2au, 0x00u, 0x00u, 0x00u,
        0xcdu, 0x80u,
        0x0fu, 0x0bu,
        0x0fu, 0x0bu                        /* fault: contained #UD */
    };
    const size_t prompt_length = sizeof(user_read_waiting_message) - 1u;
    if (output == NULL || prompt_length == 0u ||
        prompt_length > NOVA_SYSCALL_WRITE_MAX ||
        capacity < sizeof(prefix) + prompt_length)
        return 0u;

    for (size_t i = 0; i < sizeof(prefix); ++i)
        output[i] = prefix[i];

    const uint64_t prompt_address =
        NOVA_USER_TEST_CODE_BASE + sizeof(prefix);
    const uint64_t buffer_address = NOVA_USER_TEST_READ_BUFFER;
    for (size_t i = 0; i < sizeof(prompt_address); ++i) {
        output[12u + i] = (uint8_t)(prompt_address >> (i * 8u));
        output[44u + i] = (uint8_t)(buffer_address >> (i * 8u));
        output[100u + i] = (uint8_t)(buffer_address >> (i * 8u));
    }
    for (size_t i = 0; i < sizeof(uint32_t); ++i)
        output[21u + i] = (uint8_t)(prompt_length >> (i * 8u));
    for (size_t i = 0; i < prompt_length; ++i)
        output[sizeof(prefix) + i] = (uint8_t)user_read_waiting_message[i];

    return sizeof(prefix) + prompt_length;
}

static size_t build_user_write_payload(uint8_t *output, size_t capacity) {
    static const uint8_t prefix[] = {
        0xb8u, 0x02u, 0x00u, 0x00u, 0x00u, /* mov eax, WRITE */
        0xbfu, 0x01u, 0x00u, 0x00u, 0x00u, /* mov edi, stdout */
        0x48u, 0xbeu, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, /* mov rsi, message */
        0xbau, 0u, 0u, 0u, 0u,             /* mov edx, length */
        0xcdu, 0x80u,                       /* int 0x80 */
        0x48u, 0x3du, 0u, 0u, 0u, 0u,       /* cmp rax, length */
        0x74u, 0x02u,                       /* je exit */
        0x0fu, 0x0bu,                       /* ud2 on write failure */
        0xb8u, 0x01u, 0x00u, 0x00u, 0x00u, /* mov eax, EXIT */
        0xbfu, 0x2au, 0x00u, 0x00u, 0x00u, /* mov edi, 42 */
        0xcdu, 0x80u,
        0x0fu, 0x0bu
    };
    const size_t message_length = sizeof(user_write_message) - 1u;
    if (output == NULL || message_length == 0u ||
        message_length > NOVA_SYSCALL_WRITE_MAX ||
        capacity < sizeof(prefix) + message_length)
        return 0u;

    for (size_t i = 0; i < sizeof(prefix); ++i)
        output[i] = prefix[i];

    const uint64_t message_address =
        NOVA_USER_TEST_CODE_BASE + sizeof(prefix);
    for (size_t i = 0; i < sizeof(message_address); ++i)
        output[12u + i] = (uint8_t)(message_address >> (i * 8u));
    for (size_t i = 0; i < sizeof(uint32_t); ++i) {
        const uint8_t byte = (uint8_t)(message_length >> (i * 8u));
        output[21u + i] = byte;
        output[29u + i] = byte;
    }
    for (size_t i = 0; i < message_length; ++i)
        output[sizeof(prefix) + i] = (uint8_t)user_write_message[i];

    return sizeof(prefix) + message_length;
}

/* mov eax,1; mov edi,42; int 0x80; expected scalar exit status 42. */
static const uint8_t user_test_syscall_code[] = {
    0xb8u, 0x01u, 0x00u, 0x00u, 0x00u,
    0xbfu, 0x2au, 0x00u, 0x00u, 0x00u,
    0xcdu, 0x80u
};

/* UD2 is deliberately invalid in ring 3 and must terminate only that task. */
static const uint8_t user_test_fault_code[] = { 0x0fu, 0x0bu };
#define NOVA_USER_TEST_FAULT_STATUS (0x100u | 6u)

/* Read from the first page immediately beyond the two-page user stack region. */
#define NOVA_USER_TEST_UNMAPPED_ADDRESS \
    (NOVA_USER_TEST_STACK_BASE + 2u * NOVA_PAGE_SIZE)
#define NOVA_USER_TEST_PAGEFAULT_STATUS (0x100u | 14u)
static const uint8_t user_test_pagefault_code[] = {
    0x48u, 0xb8u,
    (uint8_t)(NOVA_USER_TEST_UNMAPPED_ADDRESS >> 0),
    (uint8_t)(NOVA_USER_TEST_UNMAPPED_ADDRESS >> 8),
    (uint8_t)(NOVA_USER_TEST_UNMAPPED_ADDRESS >> 16),
    (uint8_t)(NOVA_USER_TEST_UNMAPPED_ADDRESS >> 24),
    (uint8_t)(NOVA_USER_TEST_UNMAPPED_ADDRESS >> 32),
    (uint8_t)(NOVA_USER_TEST_UNMAPPED_ADDRESS >> 40),
    (uint8_t)(NOVA_USER_TEST_UNMAPPED_ADDRESS >> 48),
    (uint8_t)(NOVA_USER_TEST_UNMAPPED_ADDRESS >> 56),
    0x48u, 0x8bu, 0x00u
};

/* Try to write to the RX code page: P=1, W=1 and U=1 in the #PF code. */
static const uint8_t user_test_protection_fault_code[] = {
    0x48u, 0xb8u,
    (uint8_t)(NOVA_USER_TEST_CODE_BASE >> 0),
    (uint8_t)(NOVA_USER_TEST_CODE_BASE >> 8),
    (uint8_t)(NOVA_USER_TEST_CODE_BASE >> 16),
    (uint8_t)(NOVA_USER_TEST_CODE_BASE >> 24),
    (uint8_t)(NOVA_USER_TEST_CODE_BASE >> 32),
    (uint8_t)(NOVA_USER_TEST_CODE_BASE >> 40),
    (uint8_t)(NOVA_USER_TEST_CODE_BASE >> 48),
    (uint8_t)(NOVA_USER_TEST_CODE_BASE >> 56),
    0xc6u, 0x00u, 0x90u
};

extern uint64_t nova_user_context_enter(uint64_t entry, uint64_t stack);
extern __attribute__((noreturn)) void
nova_user_context_exit(uint64_t status);

struct nova_interrupt_frame *nova_process_handle_syscall(struct nova_interrupt_frame *frame) {
    if (frame == NULL)
        for (;;) __asm__ volatile ("cli; hlt");

    if (cooperative_test_active)
        return handle_cooperative_syscall(frame);

    if (!user_context_active || !active_process_is_running() ||
        (frame->cs & 3u) != 3u) {
        frame->rax = nova_syscall_error(NOVA_SYSCALL_ERRNO_ENOSYS);
        return frame;
    }

    if (frame->rax == NOVA_SYSCALL_EXIT) {
        /* Exit accepts a scalar status only; no user pointer is dereferenced. */
        nova_user_context_exit(frame->rdi);
    }

    if (frame->rax == NOVA_SYSCALL_READ) {
        if (frame->rdi != NOVA_SYSCALL_FD_STDIN) {
            frame->rax = nova_syscall_error(NOVA_SYSCALL_ERRNO_EBADF);
            return frame;
        }
        if (frame->rdx > NOVA_SYSCALL_READ_MAX) {
            frame->rax = nova_syscall_error(NOVA_SYSCALL_ERRNO_EINVAL);
            return frame;
        }
        if (frame->rdx == 0u) {
            frame->rax = 0u;
            return frame;
        }

        const size_t requested = (size_t)frame->rdx;
        if (!active_user_space.ready ||
            !nova_vmm_address_space_validate_user_range(
                &active_user_space, frame->rsi, requested, 1)) {
            frame->rax = nova_syscall_error(NOVA_SYSCALL_ERRNO_EFAULT);
            return frame;
        }

        /* Deliberately non-blocking: return whatever is queued right now. */
        uint8_t kernel_buffer[NOVA_SYSCALL_READ_MAX];
        size_t received = 0u;
        while (received < requested) {
            const char key = nova_keyboard_read_char();
            if (key == 0)
                break;
            kernel_buffer[received++] = (uint8_t)key;
        }

        if (received != 0u &&
            !nova_vmm_address_space_copy_to_user(
                &active_user_space, frame->rsi, kernel_buffer, received)) {
            frame->rax = nova_syscall_error(NOVA_SYSCALL_ERRNO_EFAULT);
            return frame;
        }
        frame->rax = received;
        return frame;
    }

    if (frame->rax == NOVA_SYSCALL_WRITE) {
        if (frame->rdi != NOVA_SYSCALL_FD_STDOUT) {
            frame->rax = nova_syscall_error(NOVA_SYSCALL_ERRNO_EBADF);
            return frame;
        }
        if (frame->rdx > NOVA_SYSCALL_WRITE_MAX) {
            frame->rax = nova_syscall_error(NOVA_SYSCALL_ERRNO_EINVAL);
            return frame;
        }
        if (frame->rdx == 0u) {
            frame->rax = 0u;
            return frame;
        }

        uint8_t kernel_buffer[NOVA_SYSCALL_WRITE_MAX + 1u];
        if (!active_user_space.ready ||
            !nova_vmm_address_space_copy_from_user(
                &active_user_space, kernel_buffer, frame->rsi,
                (size_t)frame->rdx)) {
            frame->rax = nova_syscall_error(NOVA_SYSCALL_ERRNO_EFAULT);
            return frame;
        }
        kernel_buffer[frame->rdx] = 0u;
        nova_serial_write((const char *)kernel_buffer);
        frame->rax = frame->rdx;
        return frame;
    }

    frame->rax = nova_syscall_error(NOVA_SYSCALL_ERRNO_ENOSYS);
    return frame;
}

int nova_process_handle_user_exception(
    const struct nova_interrupt_frame *frame) {
    if (!user_context_active || !active_process_is_running() ||
        frame == NULL || (frame->cs & 3u) != 3u)
        return 0;

    if (frame->vector == 6u) {
        /* The controlled invalid-opcode probe is a contained task exception. */
        user_last_fault_address = 0u;
        user_last_fault_error_code = 0u;
        nova_user_context_exit(NOVA_USER_TEST_FAULT_STATUS);
    }

    if (frame->vector == 14u &&
        (frame->error_code & (1u << 2)) != 0u) {
        /* Capture CR2 before doing anything that could itself fault. */
        uint64_t fault_address = 0u;
        __asm__ volatile ("mov %%cr2, %0" : "=r"(fault_address));
        user_last_fault_address = fault_address;
        user_last_fault_error_code = frame->error_code;
        nova_user_context_exit(NOVA_USER_TEST_PAGEFAULT_STATUS);
    }

    /* Kernel-origin faults, supervisor page faults and all other user
       exceptions remain fatal until their own containment paths are tested. */
    return 0;
}

static int run_user_payload(uint64_t hhdm_offset,
                            const uint8_t *payload, size_t payload_size,
                            uint64_t expected_status,
                            uint64_t expected_fault_address,
                            uint64_t expected_fault_error_code,
                            enum nova_process_policy_state expected_terminal_state) {
    struct nova_process_policy_handle task = {0};
    struct nova_vmm_address_space space = {0};
    struct nova_vmm_user_region code_region = {0};
    struct nova_vmm_user_region stack_region = {0};
    uint64_t code_physical = 0u;
    uint64_t stack_physical = 0u;
    uint64_t stack_second_physical = 0u;
    uint64_t code_flags = 0u;
    uint64_t stack_flags = 0u;
    uint64_t stack_second_flags = 0u;
    uint64_t code_status = 0u;
    const uint8_t copy_probe[16] = {
        0x4eu, 0x4fu, 0x56u, 0x41u, 0x2du, 0x55u, 0x53u, 0x45u,
        0x52u, 0x2du, 0x43u, 0x4fu, 0x50u, 0x59u, 0x21u, 0x7fu
    };
    uint8_t copy_back[sizeof(copy_probe)] = {0};
    const uint8_t tail_seed[8] = {
        0xa1u, 0xb2u, 0xc3u, 0xd4u, 0xe5u, 0xf6u, 0x17u, 0x28u
    };
    uint8_t tail_after_rejected_copy[sizeof(tail_seed)] = {0};
    int address_space_active = 0;
    int task_terminal = 0;
    int passed = 0;

    if (hhdm_offset == 0u || payload == NULL || payload_size == 0u ||
        payload_size > NOVA_PAGE_SIZE || user_context_active ||
        (expected_terminal_state != NOVA_PROCESS_EXITED &&
         expected_terminal_state != NOVA_PROCESS_FAULTED))
        return 0;
    if (!nova_process_policy_create(
            process_policy_slots, NOVA_PROCESS_POLICY_CAPACITY,
            &next_process_generation, &task))
        return 0;
    if (!nova_vmm_address_space_create(&space))
        goto cleanup;

    if (!nova_vmm_address_space_alloc_region(
            &space, NOVA_USER_TEST_CODE_BASE, 1u,
            NOVA_VMM_USER | NOVA_VMM_EXECUTE, &code_region) ||
        !nova_vmm_address_space_alloc_region(
            &space, NOVA_USER_TEST_STACK_BASE, 2u,
            NOVA_VMM_USER | NOVA_VMM_WRITE, &stack_region))
        goto cleanup;

    if (!nova_vmm_address_space_translate(
            &space, NOVA_USER_TEST_CODE_BASE, &code_physical, &code_flags) ||
        !nova_vmm_address_space_translate(
            &space, NOVA_USER_TEST_STACK_BASE, &stack_physical,
            &stack_flags) ||
        !nova_vmm_address_space_translate(
            &space, NOVA_USER_TEST_STACK_BASE + NOVA_PAGE_SIZE,
            &stack_second_physical, &stack_second_flags) ||
        code_physical == 0u || stack_physical == 0u ||
        stack_second_physical == 0u ||
        code_physical == stack_physical ||
        code_physical == stack_second_physical ||
        stack_physical == stack_second_physical ||
        code_physical > UINT64_MAX - hhdm_offset ||
        stack_physical > UINT64_MAX - hhdm_offset ||
        stack_second_physical > UINT64_MAX - hhdm_offset ||
        (code_flags & (NOVA_VMM_USER | NOVA_VMM_EXECUTE)) !=
            (NOVA_VMM_USER | NOVA_VMM_EXECUTE) ||
        (code_flags & NOVA_VMM_WRITE) != 0u ||
        (stack_flags & (NOVA_VMM_USER | NOVA_VMM_WRITE)) !=
            (NOVA_VMM_USER | NOVA_VMM_WRITE) ||
        (stack_flags & NOVA_VMM_EXECUTE) != 0u ||
        (stack_second_flags & (NOVA_VMM_USER | NOVA_VMM_WRITE)) !=
            (NOVA_VMM_USER | NOVA_VMM_WRITE) ||
        (stack_second_flags & NOVA_VMM_EXECUTE) != 0u)
        goto cleanup;

    /* Both managed regions must start zero-filled before payload installation. */
    if (*(volatile uint64_t *)(uintptr_t)(hhdm_offset + code_physical) != 0u ||
        *(volatile uint64_t *)(uintptr_t)(hhdm_offset + stack_physical) != 0u ||
        *(volatile uint64_t *)(uintptr_t)(hhdm_offset + stack_second_physical) != 0u)
        goto cleanup;

    /* Exercise a managed copy that crosses from page one into page two. */
    const uint64_t copy_user_address =
        NOVA_USER_TEST_STACK_BASE + NOVA_PAGE_SIZE - 8u;
    if (!nova_vmm_address_space_copy_to_user(
            &space, copy_user_address, copy_probe, sizeof(copy_probe)) ||
        !nova_vmm_address_space_copy_from_user(
            &space, copy_back, copy_user_address, sizeof(copy_back)) ||
        nova_vmm_address_space_copy_to_user(
            &space, NOVA_USER_TEST_CODE_BASE, copy_probe, sizeof(copy_probe)) ||
        nova_vmm_address_space_copy_from_user(
            &space, copy_back, NOVA_USER_TEST_STACK_BASE + 2u * NOVA_PAGE_SIZE,
            sizeof(copy_back)) ||
        nova_vmm_address_space_copy_to_user(
            &space, NOVA_VMM_USER_LIMIT - 4u, copy_probe, sizeof(copy_probe)) ||
        nova_vmm_address_space_copy_to_user(
            &space, copy_user_address, copy_probe,
            NOVA_VMM_MAX_USER_COPY_BYTES + 1u))
        goto cleanup;
    for (size_t i = 0; i < sizeof(copy_probe); ++i) {
        if (copy_back[i] != copy_probe[i])
            goto cleanup;
    }

    /* A rejected cross-page write must not partially alter its valid prefix. */
    const uint64_t tail_address =
        NOVA_USER_TEST_STACK_BASE + 2u * NOVA_PAGE_SIZE - sizeof(tail_seed);
    if (!nova_vmm_address_space_copy_to_user(
            &space, tail_address, tail_seed, sizeof(tail_seed)) ||
        nova_vmm_address_space_copy_to_user(
            &space, tail_address, copy_probe, sizeof(copy_probe)) ||
        !nova_vmm_address_space_copy_from_user(
            &space, tail_after_rejected_copy, tail_address,
            sizeof(tail_after_rejected_copy)))
        goto cleanup;
    for (size_t i = 0; i < sizeof(tail_seed); ++i) {
        if (tail_after_rejected_copy[i] != tail_seed[i])
            goto cleanup;
    }

    volatile uint8_t *destination =
        (volatile uint8_t *)(uintptr_t)(hhdm_offset + code_physical);
    for (size_t i = 0; i < payload_size; ++i)
        destination[i] = payload[i];

    if (!nova_process_policy_transition(
            process_policy_slots, NOVA_PROCESS_POLICY_CAPACITY,
            &task, NOVA_PROCESS_READY) ||
        !nova_vmm_address_space_activate(&space))
        goto cleanup;
    address_space_active = 1;
    if (!nova_process_policy_transition(
            process_policy_slots, NOVA_PROCESS_POLICY_CAPACITY,
            &task, NOVA_PROCESS_RUNNING))
        goto cleanup;

    active_user_space = space;
    active_process_handle = task;
    user_last_fault_address = 0u;
    user_last_fault_error_code = 0u;
    user_context_active = 1u;

    const uint64_t user_stack =
        NOVA_USER_TEST_STACK_BASE + 2u * NOVA_PAGE_SIZE - 16u;
    code_status = nova_user_context_enter(
        NOVA_USER_TEST_CODE_BASE, user_stack);
    user_context_active = 0u;
    active_user_space = (struct nova_vmm_address_space){0};
    active_process_handle = (struct nova_process_policy_handle){0};

    if (!nova_vmm_address_space_activate_kernel())
        goto cleanup;
    address_space_active = 0;

    if (code_status != expected_status ||
        user_last_fault_address != expected_fault_address ||
        user_last_fault_error_code != expected_fault_error_code ||
        !nova_process_policy_transition(
            process_policy_slots, NOVA_PROCESS_POLICY_CAPACITY,
            &task, expected_terminal_state))
        goto cleanup;

    enum nova_process_policy_state terminal_state = NOVA_PROCESS_FREE;
    if (!nova_process_policy_query(
            process_policy_slots, NOVA_PROCESS_POLICY_CAPACITY,
            &task, &terminal_state) ||
        terminal_state != expected_terminal_state)
        goto cleanup;

    task_terminal = 1;
    passed = 1;

cleanup:
    user_context_active = 0u;
    active_user_space = (struct nova_vmm_address_space){0};
    active_process_handle = (struct nova_process_policy_handle){0};
    if (address_space_active &&
        !nova_vmm_address_space_activate_kernel())
        for (;;) __asm__ volatile ("cli; hlt");

    if (task.ready && !task_terminal) {
        enum nova_process_policy_state state = NOVA_PROCESS_FREE;
        if (!nova_process_policy_query(
                process_policy_slots, NOVA_PROCESS_POLICY_CAPACITY,
                &task, &state))
            for (;;) __asm__ volatile ("cli; hlt");
        if (state == NOVA_PROCESS_CREATED ||
            state == NOVA_PROCESS_READY ||
            state == NOVA_PROCESS_RUNNING) {
            if (!nova_process_policy_transition(
                    process_policy_slots, NOVA_PROCESS_POLICY_CAPACITY,
                    &task, NOVA_PROCESS_FAULTED))
                for (;;) __asm__ volatile ("cli; hlt");
        }
        task_terminal = 1;
    }

    if (code_region.ready &&
        !nova_vmm_address_space_free_region(&space, &code_region))
        for (;;) __asm__ volatile ("cli; hlt");
    if (stack_region.ready &&
        !nova_vmm_address_space_free_region(&space, &stack_region))
        for (;;) __asm__ volatile ("cli; hlt");
    if (space.ready && !nova_vmm_address_space_destroy(&space))
        for (;;) __asm__ volatile ("cli; hlt");

    if (task.ready &&
        !nova_process_policy_release(
            process_policy_slots, NOVA_PROCESS_POLICY_CAPACITY, &task))
        for (;;) __asm__ volatile ("cli; hlt");

    return passed;
}


static void cooperative_put_u32(uint8_t *p, size_t *o, uint32_t v) {
    for (size_t i=0;i<sizeof(v);++i) p[(*o)++]=(uint8_t)(v>>(i*8u));
}
static void cooperative_put_u64(uint8_t *p, size_t *o, uint64_t v) {
    for (size_t i=0;i<sizeof(v);++i) p[(*o)++]=(uint8_t)(v>>(i*8u));
}
static size_t build_cooperative_payload(uint8_t *out,size_t cap,uint32_t task) {
    static const char *const a[] = {"NOVA TASK A TURN 1\n"};
    static const char *const b[NOVA_COOPERATIVE_TURN_COUNT] = {
        "NOVA TASK B TURN 1\n", "NOVA TASK B TURN 2\n", "NOVA TASK B TURN 3\n"
    };
    const uint32_t turn_count = task == 0u ? 1u : NOVA_COOPERATIVE_TURN_COUNT;
    const char *const *messages = task == 0u ? a : b;
    const size_t message_len = sizeof("NOVA TASK A TURN 1\n") - 1u;
    const size_t terminal_code_size = task == 0u ? 2u : 14u;
    const size_t code_size = (size_t)turn_count * 34u + terminal_code_size;
    const size_t data_size = (size_t)turn_count * message_len;
    if (out == NULL || task >= NOVA_COOPERATIVE_TASK_COUNT ||
        code_size > cap || data_size > cap - code_size ||
        code_size + data_size > NOVA_PAGE_SIZE)
        return 0u;

    size_t o = 0u, d = 0u;
    for (size_t turn = 0u; turn < turn_count; ++turn) {
        const uint64_t address = NOVA_USER_TEST_CODE_BASE +
            (uint64_t)code_size + (uint64_t)d;
        out[o++] = 0xb8u; cooperative_put_u32(out, &o, NOVA_SYSCALL_WRITE);
        out[o++] = 0xbfu; cooperative_put_u32(out, &o, NOVA_SYSCALL_FD_STDOUT);
        out[o++] = 0x48u; out[o++] = 0xbeu;
        cooperative_put_u64(out, &o, address);
        out[o++] = 0xbau; cooperative_put_u32(out, &o, (uint32_t)message_len);
        out[o++] = 0xcdu; out[o++] = 0x80u;
        out[o++] = 0xb8u; cooperative_put_u32(out, &o, NOVA_SYSCALL_YIELD);
        out[o++] = 0xcdu; out[o++] = 0x80u;
        for (size_t i = 0u; i < message_len; ++i)
            out[code_size + d + i] = (uint8_t)messages[turn][i];
        d += message_len;
    }

    if (task == 0u) {
        /* Task A deliberately faults after yielding once; B must keep running. */
        out[o++] = 0x0fu; out[o++] = 0x0bu; /* UD2 */
    } else {
        out[o++] = 0xb8u; cooperative_put_u32(out, &o, NOVA_SYSCALL_EXIT);
        out[o++] = 0xbfu; cooperative_put_u32(out, &o, NOVA_USER_TEST_EXIT_STATUS);
        out[o++] = 0xcdu; out[o++] = 0x80u;
        out[o++] = 0x0fu; out[o++] = 0x0bu;
    }
    return o == code_size ? code_size + data_size : 0u;
}
static void cooperative_halt(void){for(;;)__asm__ volatile("cli; hlt");}
static int cooperative_switch_to(uint32_t i) {
    if(i>=NOVA_COOPERATIVE_TASK_COUNT||!nova_task_context_validate(&cooperative_contexts[i])||
       !cooperative_spaces[i].ready||!cooperative_kernel_stacks[i].ready) return 0;
    if(!nova_gdt_update_rsp0_stack(cooperative_contexts[i].kernel_stack_top)||
       !nova_vmm_address_space_activate(&cooperative_spaces[i])) return 0;
    cooperative_active_index=i; active_user_space=cooperative_spaces[i]; return 1;
}
static struct nova_interrupt_frame *cooperative_finish_current(
    struct nova_interrupt_frame *frame,enum nova_process_policy_state terminal,uint64_t status) {
    if(!cooperative_test_active||frame==NULL||cooperative_active_index>=NOVA_COOPERATIVE_TASK_COUNT||
       (frame->cs&3u)!=3u) cooperative_halt();
    struct nova_task_context *current=&cooperative_contexts[cooperative_active_index];
    const uint64_t frame_address=(uint64_t)(uintptr_t)frame;
    if(terminal==NOVA_PROCESS_READY) {
        frame->rax=0u;
        if(!nova_task_context_capture_yield(current,frame,frame_address)) cooperative_halt();
        ++cooperative_yield_count[cooperative_active_index];
    } else {
        if(!nova_task_context_mark_terminal_at(current,frame_address,terminal)) cooperative_halt();
        cooperative_exit_status[cooperative_active_index] = status;
        if (terminal == NOVA_PROCESS_EXITED) {
            ++cooperative_exit_count;
        } else if (terminal == NOVA_PROCESS_FAULTED) {
            ++cooperative_fault_count;
            if (cooperative_active_index == 0u &&
                status == NOVA_USER_TEST_FAULT_STATUS)
                nova_serial_write("NOVA TASK A FAULT CONTAINED; SELECTING PEER\\n");
        }
    }
    struct nova_task_context *next=NULL;
    if(!nova_task_context_schedule_next(cooperative_contexts,NOVA_COOPERATIVE_TASK_COUNT,
        &cooperative_schedule_cursor,&next)) {
        cooperative_kernel_return_frame=(struct nova_interrupt_frame){0};
        cooperative_kernel_return_frame.rip=(uint64_t)(uintptr_t)nova_task_context_return_to_kernel;
        cooperative_kernel_return_frame.cs=0x08u;
        cooperative_kernel_return_frame.rflags=0x002u;
        if(!nova_vmm_address_space_activate_kernel()||
           !nova_gdt_update_rsp0_stack(cooperative_saved_rsp0)) cooperative_halt();
        cooperative_active_index=UINT32_MAX;
        active_user_space=(struct nova_vmm_address_space){0};
        return &cooperative_kernel_return_frame;
    }
    const uintptr_t ptr=(uintptr_t)next, begin=(uintptr_t)&cooperative_contexts[0];
    const uintptr_t end=(uintptr_t)&cooperative_contexts[NOVA_COOPERATIVE_TASK_COUNT];
    if(ptr<begin||ptr>=end||(ptr-begin)%sizeof(cooperative_contexts[0])!=0u) cooperative_halt();
    const uint32_t ni=(uint32_t)((ptr-begin)/sizeof(cooperative_contexts[0]));
    if(!cooperative_switch_to(ni)) cooperative_halt();
    return next->saved_frame;
}
static struct nova_interrupt_frame *handle_cooperative_syscall(struct nova_interrupt_frame *frame) {
    if(frame==NULL||!cooperative_test_active||cooperative_active_index>=NOVA_COOPERATIVE_TASK_COUNT||
       (frame->cs&3u)!=3u||cooperative_contexts[cooperative_active_index].state!=NOVA_PROCESS_RUNNING)
        cooperative_halt();
    if(frame->rax==NOVA_SYSCALL_YIELD)
        return cooperative_finish_current(frame,NOVA_PROCESS_READY,0u);
    if(frame->rax==NOVA_SYSCALL_EXIT)
        return cooperative_finish_current(frame,NOVA_PROCESS_EXITED,frame->rdi);
    if(frame->rax==NOVA_SYSCALL_WRITE) {
        if(frame->rdi!=NOVA_SYSCALL_FD_STDOUT) {frame->rax=nova_syscall_error(NOVA_SYSCALL_ERRNO_EBADF);return frame;}
        if(frame->rdx>NOVA_SYSCALL_WRITE_MAX) {frame->rax=nova_syscall_error(NOVA_SYSCALL_ERRNO_EINVAL);return frame;}
        if(frame->rdx==0u){frame->rax=0u;return frame;}
        uint8_t buf[NOVA_SYSCALL_WRITE_MAX+1u];
        if(!active_user_space.ready||!nova_vmm_address_space_copy_from_user(
            &active_user_space,buf,frame->rsi,(size_t)frame->rdx)) {
            frame->rax=nova_syscall_error(NOVA_SYSCALL_ERRNO_EFAULT); return frame;
        }
        buf[frame->rdx]=0u; nova_serial_write((const char *)buf);
        frame->rax=frame->rdx; ++cooperative_write_count[cooperative_active_index]; return frame;
    }
    if(frame->rax==NOVA_SYSCALL_READ) {
        frame->rax=nova_syscall_error(NOVA_SYSCALL_ERRNO_ENOSYS); return frame;
    }
    frame->rax=nova_syscall_error(NOVA_SYSCALL_ERRNO_ENOSYS); return frame;
}
struct nova_interrupt_frame *nova_process_handle_cooperative_exception(
    const struct nova_interrupt_frame *frame) {
    if(!cooperative_test_active||frame==NULL||(frame->cs&3u)!=3u||
       cooperative_active_index>=NOVA_COOPERATIVE_TASK_COUNT) return NULL;
    if(frame->vector==6u)
        return cooperative_finish_current((struct nova_interrupt_frame *)(uintptr_t)frame,
            NOVA_PROCESS_FAULTED,NOVA_USER_TEST_FAULT_STATUS);
    if(frame->vector==14u&&(frame->error_code&(1u<<2))!=0u) {
        uint64_t cr2=0u; __asm__ volatile("mov %%cr2,%0":"=r"(cr2));
        user_last_fault_address=cr2; user_last_fault_error_code=frame->error_code;
        return cooperative_finish_current((struct nova_interrupt_frame *)(uintptr_t)frame,
            NOVA_PROCESS_FAULTED,NOVA_USER_TEST_PAGEFAULT_STATUS);
    }
    return NULL;
}
static void cooperative_release_resources(void) {
    for(uint32_t i=0;i<NOVA_COOPERATIVE_TASK_COUNT;++i) {
        if(cooperative_code_regions[i].ready&&!nova_vmm_address_space_free_region(
            &cooperative_spaces[i],&cooperative_code_regions[i])) cooperative_halt();
        if(cooperative_stack_regions[i].ready&&!nova_vmm_address_space_free_region(
            &cooperative_spaces[i],&cooperative_stack_regions[i])) cooperative_halt();
        if(cooperative_spaces[i].ready&&!nova_vmm_address_space_destroy(&cooperative_spaces[i])) cooperative_halt();
        if(cooperative_kernel_stacks[i].ready&&!nova_kstack_free(&cooperative_kernel_stacks[i])) cooperative_halt();
        cooperative_contexts[i]=(struct nova_task_context){0};
    }
}
static int run_cooperative_two_task_test(uint64_t hhdm_offset) {
    uint8_t payload[NOVA_PAGE_SIZE]; uint64_t saved_flags=0u; int setup_ok=1;
    uint64_t code_phys[NOVA_COOPERATIVE_TASK_COUNT]={0u,0u};
    uint64_t stack_phys[NOVA_COOPERATIVE_TASK_COUNT]={0u,0u};
    if(hhdm_offset==0u||cooperative_test_active||
       !nova_gdt_get_rsp0_stack(&cooperative_saved_rsp0)) return 0;
    __asm__ volatile("pushfq; popq %0; cli":"=r"(saved_flags)::"memory");
    for(uint32_t i=0;i<NOVA_COOPERATIVE_TASK_COUNT;++i) {
        cooperative_contexts[i]=(struct nova_task_context){0};
        cooperative_spaces[i]=(struct nova_vmm_address_space){0};
        cooperative_code_regions[i]=(struct nova_vmm_user_region){0};
        cooperative_stack_regions[i]=(struct nova_vmm_user_region){0};
        cooperative_kernel_stacks[i]=(struct nova_kernel_stack){0};
        cooperative_write_count[i]=0u; cooperative_yield_count[i]=0u;
        cooperative_exit_status[i]=UINT64_MAX;
        const size_t n=build_cooperative_payload(payload,sizeof(payload),i);
        if(n==0u||!nova_vmm_address_space_create(&cooperative_spaces[i])||
           !nova_vmm_address_space_alloc_region(&cooperative_spaces[i],NOVA_USER_TEST_CODE_BASE,1u,
             NOVA_VMM_USER|NOVA_VMM_EXECUTE,&cooperative_code_regions[i])||
           !nova_vmm_address_space_alloc_region(&cooperative_spaces[i],NOVA_USER_TEST_STACK_BASE,2u,
             NOVA_VMM_USER|NOVA_VMM_WRITE,&cooperative_stack_regions[i])||
           !nova_kstack_alloc(NOVA_COOPERATIVE_KERNEL_STACK_PAGES,&cooperative_kernel_stacks[i])) {
            setup_ok=0; break;
        }
        uint64_t code_flags=0u;
        if(!nova_vmm_address_space_translate(&cooperative_spaces[i],NOVA_USER_TEST_CODE_BASE,
             &code_phys[i],&code_flags)||
           !nova_vmm_address_space_translate(&cooperative_spaces[i],NOVA_USER_TEST_STACK_BASE,
             &stack_phys[i],NULL)||code_phys[i]==0u||stack_phys[i]==0u||
           code_phys[i]>UINT64_MAX-hhdm_offset||
           (code_flags&(NOVA_VMM_USER|NOVA_VMM_EXECUTE))!=(NOVA_VMM_USER|NOVA_VMM_EXECUTE)||
           (code_flags&NOVA_VMM_WRITE)!=0u) {setup_ok=0;break;}
        volatile uint8_t *dest=(volatile uint8_t *)(uintptr_t)(hhdm_offset+code_phys[i]);
        for(size_t j=0;j<n;++j) dest[j]=payload[j];
        const uint64_t fa=cooperative_kernel_stacks[i].top-sizeof(struct nova_interrupt_frame);
        struct nova_interrupt_frame *initial=(struct nova_interrupt_frame *)(uintptr_t)fa;
        if(cooperative_next_generation==0u||cooperative_next_generation==UINT64_MAX||
           !nova_task_context_initialize(&cooperative_contexts[i],initial,fa,
             cooperative_spaces[i].root_physical,cooperative_kernel_stacks[i].bottom,
             cooperative_kernel_stacks[i].top,cooperative_next_generation++,
             NOVA_USER_TEST_CODE_BASE,NOVA_USER_TEST_STACK_BASE+2u*NOVA_PAGE_SIZE-16u)) {
            setup_ok=0;break;
        }
    }
    if(setup_ok&&(cooperative_spaces[0].root_physical==cooperative_spaces[1].root_physical||
       code_phys[0]==code_phys[1]||stack_phys[0]==stack_phys[1])) setup_ok=0;
    if(!setup_ok) {
        (void)nova_vmm_address_space_activate_kernel(); cooperative_release_resources();
        if((saved_flags&(1u<<9))!=0u)__asm__ volatile("sti":::"memory");
        return 0;
    }
    cooperative_schedule_cursor=NOVA_COOPERATIVE_TASK_COUNT-1u;
    cooperative_active_index=UINT32_MAX; cooperative_exit_count=0u; cooperative_fault_count=0u;
    user_last_fault_address=0u; user_last_fault_error_code=0u;
    struct nova_task_context *first=NULL;
    if(!nova_task_context_schedule_next(cooperative_contexts,NOVA_COOPERATIVE_TASK_COUNT,
        &cooperative_schedule_cursor,&first)) {
        cooperative_release_resources();
        if((saved_flags&(1u<<9))!=0u)__asm__ volatile("sti":::"memory");
        return 0;
    }
    cooperative_test_active=1u;
    const uintptr_t begin=(uintptr_t)&cooperative_contexts[0], selected=(uintptr_t)first;
    if(selected<begin||selected>=(uintptr_t)&cooperative_contexts[NOVA_COOPERATIVE_TASK_COUNT]||
       (selected-begin)%sizeof(cooperative_contexts[0])!=0u) {
        cooperative_test_active=0u; cooperative_release_resources();
        if((saved_flags&(1u<<9))!=0u)__asm__ volatile("sti":::"memory");
        return 0;
    }
    cooperative_active_index=(uint32_t)((selected-begin)/sizeof(cooperative_contexts[0]));
    if(!cooperative_switch_to(cooperative_active_index)) {
        cooperative_test_active=0u; (void)nova_vmm_address_space_activate_kernel();
        (void)nova_gdt_update_rsp0_stack(cooperative_saved_rsp0); cooperative_release_resources();
        if((saved_flags&(1u<<9))!=0u)__asm__ volatile("sti":::"memory");
        return 0;
    }
    nova_serial_write("NOVA COOPERATIVE SCHEDULER: starting two isolated Ring-3 tasks.\n");
    nova_task_context_enter_frame(first->saved_frame);
    cooperative_test_active=0u; cooperative_active_index=UINT32_MAX;
    active_user_space=(struct nova_vmm_address_space){0};
    int passed = cooperative_exit_count == 1u && cooperative_fault_count == 1u;
    if (cooperative_contexts[0].state != NOVA_PROCESS_FAULTED ||
        cooperative_write_count[0] != 1u ||
        cooperative_yield_count[0] != 1u ||
        cooperative_exit_status[0] != NOVA_USER_TEST_FAULT_STATUS)
        passed = 0;
    if (cooperative_contexts[1].state != NOVA_PROCESS_EXITED ||
        cooperative_write_count[1] != NOVA_COOPERATIVE_TURN_COUNT ||
        cooperative_yield_count[1] != NOVA_COOPERATIVE_TURN_COUNT ||
        cooperative_exit_status[1] != NOVA_USER_TEST_EXIT_STATUS)
        passed = 0;
    cooperative_release_resources();
    if (passed)
        nova_serial_write("NOVA COOPERATIVE SCHEDULER: contained one Ring-3 fault, resumed its peer, and reclaimed all task resources.\\n");
    else
        nova_serial_write("NOVA COOPERATIVE SCHEDULER: task fault-isolation verification failed.\\n");
    if((saved_flags&(1u<<9))!=0u)__asm__ volatile("sti":::"memory");
    return passed;
}
int nova_process_run_user_mode_smoke_test(uint64_t hhdm_offset) {
    uint8_t write_payload[128] = {0};
    uint8_t read_payload[256] = {0};
    const size_t write_payload_size =
        build_user_write_payload(write_payload, sizeof(write_payload));
    const size_t read_payload_size =
        build_user_read_payload(read_payload, sizeof(read_payload));
    if (write_payload_size == 0u || read_payload_size == 0u)
        return 0;

    const int sequential_tests_passed =
        run_user_payload(hhdm_offset, user_test_syscall_code,
                         sizeof(user_test_syscall_code), NOVA_USER_TEST_EXIT_STATUS,
                         0u, 0u, NOVA_PROCESS_EXITED) &&
        run_user_payload(hhdm_offset, write_payload, write_payload_size,
                         NOVA_USER_TEST_EXIT_STATUS, 0u, 0u, NOVA_PROCESS_EXITED) &&
        run_user_payload(hhdm_offset, read_payload, read_payload_size,
                         NOVA_USER_TEST_EXIT_STATUS, 0u, 0u, NOVA_PROCESS_EXITED) &&
        run_user_payload(hhdm_offset, user_test_fault_code, sizeof(user_test_fault_code),
                         NOVA_USER_TEST_FAULT_STATUS, 0u, 0u, NOVA_PROCESS_FAULTED) &&
        run_user_payload(hhdm_offset, user_test_pagefault_code, sizeof(user_test_pagefault_code),
                         NOVA_USER_TEST_PAGEFAULT_STATUS, NOVA_USER_TEST_UNMAPPED_ADDRESS,
                         0x04u, NOVA_PROCESS_FAULTED) &&
        run_user_payload(hhdm_offset, user_test_protection_fault_code,
                         sizeof(user_test_protection_fault_code), NOVA_USER_TEST_PAGEFAULT_STATUS,
                         NOVA_USER_TEST_CODE_BASE, 0x07u, NOVA_PROCESS_FAULTED);
    return sequential_tests_passed && run_cooperative_two_task_test(hhdm_offset);
}
