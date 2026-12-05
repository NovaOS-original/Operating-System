#include <stddef.h>
#include <stdint.h>
#include "nova/process.h"
#include "nova/interrupts.h"
#include "nova/gdt.h"
#include "nova/vmm.h"

#define NOVA_PAGE_SIZE 4096u
#define NOVA_USER_TEST_CODE_BASE (NOVA_VMM_USER_BASE + UINT64_C(0x02000000))
#define NOVA_USER_TEST_STACK_BASE (NOVA_VMM_USER_BASE + UINT64_C(0x02002000))
#define NOVA_USER_TEST_EXIT_SYSCALL 1u
#define NOVA_USER_TEST_EXIT_STATUS 42u

static volatile uint8_t user_context_active;

/* mov eax,1; mov edi,42; int 0x80; expected scalar exit status 42. */
static const uint8_t user_test_syscall_code[] = {
    0xb8u, 0x01u, 0x00u, 0x00u, 0x00u,
    0xbfu, 0x2au, 0x00u, 0x00u, 0x00u,
    0xcdu, 0x80u
};

/* UD2 is deliberately invalid in ring 3 and must terminate only that task. */
static const uint8_t user_test_fault_code[] = { 0x0fu, 0x0bu };
#define NOVA_USER_TEST_FAULT_STATUS (0x100u | 6u)

extern uint64_t nova_user_context_enter(uint64_t entry, uint64_t stack);
extern __attribute__((noreturn)) void
nova_user_context_exit(uint64_t status);

void nova_process_handle_syscall(struct nova_interrupt_frame *frame) {
    if (frame == NULL)
        for (;;) __asm__ volatile ("cli; hlt");

    if (user_context_active &&
        (frame->cs & 3u) == 3u &&
        frame->rax == NOVA_USER_TEST_EXIT_SYSCALL) {
        /* Exit accepts a scalar status only; no user pointer is dereferenced. */
        nova_user_context_exit(frame->rdi);
    }

    /* Unknown or kernel-origin calls do not dereference any supplied pointer. */
    frame->rax = UINT64_MAX;
}

int nova_process_handle_user_exception(
    const struct nova_interrupt_frame *frame) {
    /* Only #UD is recoverable in this bring-up milestone; severe CPU faults
       continue to use the fatal exception path. */
    if (!user_context_active || frame == NULL ||
        (frame->cs & 3u) != 3u || frame->vector != 6u)
        return 0;

    nova_user_context_exit(NOVA_USER_TEST_FAULT_STATUS);
}

static int run_user_payload(uint64_t hhdm_offset,
                            const uint8_t *payload, size_t payload_size,
                            uint64_t expected_status) {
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
    int passed = 0;

    if (hhdm_offset == 0u || payload == NULL || payload_size == 0u ||
        payload_size > NOVA_PAGE_SIZE || user_context_active)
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

    if (!nova_vmm_address_space_activate(&space))
        goto cleanup;
    address_space_active = 1;
    user_context_active = 1u;

    const uint64_t user_stack =
        NOVA_USER_TEST_STACK_BASE + 2u * NOVA_PAGE_SIZE - 16u;
    code_status = nova_user_context_enter(
        NOVA_USER_TEST_CODE_BASE, user_stack);
    user_context_active = 0u;

    if (!nova_vmm_address_space_activate_kernel())
        goto cleanup;
    address_space_active = 0;

    if (code_status != expected_status)
        goto cleanup;

    passed = 1;

cleanup:
    user_context_active = 0u;
    if (address_space_active &&
        !nova_vmm_address_space_activate_kernel())
        for (;;) __asm__ volatile ("cli; hlt");

    if (code_region.ready &&
        !nova_vmm_address_space_free_region(&space, &code_region))
        for (;;) __asm__ volatile ("cli; hlt");
    if (stack_region.ready &&
        !nova_vmm_address_space_free_region(&space, &stack_region))
        for (;;) __asm__ volatile ("cli; hlt");
    if (space.ready && !nova_vmm_address_space_destroy(&space))
        for (;;) __asm__ volatile ("cli; hlt");

    return passed;
}

int nova_process_run_user_mode_smoke_test(uint64_t hhdm_offset) {
    return run_user_payload(hhdm_offset, user_test_syscall_code,
                            sizeof(user_test_syscall_code),
                            NOVA_USER_TEST_EXIT_STATUS) &&
           run_user_payload(hhdm_offset, user_test_fault_code,
                            sizeof(user_test_fault_code),
                            NOVA_USER_TEST_FAULT_STATUS);
}
