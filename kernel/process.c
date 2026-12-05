#include <stddef.h>
#include <stdint.h>
#include "nova/process.h"
#include "nova/interrupts.h"
#include "nova/vmm.h"

#define NOVA_PAGE_SIZE 4096u
#define NOVA_USER_TEST_CODE_BASE (NOVA_VMM_USER_BASE + UINT64_C(0x02000000))
#define NOVA_USER_TEST_STACK_BASE (NOVA_VMM_USER_BASE + UINT64_C(0x02002000))
#define NOVA_USER_TEST_EXIT_SYSCALL 1u
#define NOVA_USER_TEST_EXIT_STATUS 42u
#define NOVA_USER_FAULT_EXIT_BASE UINT64_C(0xffffffffffff0000)
#define NOVA_USER_FAULT_ADDRESS (NOVA_VMM_USER_BASE + UINT64_C(0x1000))
#define NOVA_USER_PAGE_FAULT_VECTOR 14u

static volatile uint8_t user_context_active;
static struct nova_process_user_fault last_user_fault;

/* mov eax,1; mov edi,42; int 0x80; ud2. No external pointers are accepted. */
static const uint8_t user_exit_code[] = {
    0xb8u, 0x01u, 0x00u, 0x00u, 0x00u,
    0xbfu, 0x2au, 0x00u, 0x00u, 0x00u,
    0xcdu, 0x80u,
    0x0fu, 0x0bu
};

/* mov rax,unmapped_user_va; mov rbx,[rax]; ud2. Expected to raise #PF. */
static const uint8_t user_fault_code[] = {
    0x48u, 0xb8u, 0x00u, 0x10u, 0x00u, 0x00u, 0x00u, 0x70u, 0x00u, 0x00u,
    0x48u, 0x8bu, 0x18u,
    0x0fu, 0x0bu
};

extern uint64_t nova_user_context_enter(uint64_t entry, uint64_t stack);
extern __attribute__((noreturn)) void
nova_user_context_exit(uint64_t status);

static uint64_t run_user_payload(uint64_t hhdm_offset,
                                 const uint8_t *payload, size_t payload_size) {
    struct nova_vmm_address_space space = {0};
    struct nova_vmm_user_region code_region = {0};
    struct nova_vmm_user_region stack_region = {0};
    uint64_t code_physical = 0u;
    uint64_t result = UINT64_MAX;
    int address_space_active = 0;

    if (hhdm_offset == 0u || payload == NULL || payload_size == 0u ||
        payload_size > NOVA_PAGE_SIZE || user_context_active)
        return UINT64_MAX;

    if (!nova_vmm_address_space_create(&space))
        goto cleanup;
    if (!nova_vmm_address_space_alloc_region(
            &space, NOVA_USER_TEST_CODE_BASE, 1u,
            NOVA_VMM_USER | NOVA_VMM_EXECUTE, &code_region) ||
        !nova_vmm_address_space_alloc_region(
            &space, NOVA_USER_TEST_STACK_BASE, 1u,
            NOVA_VMM_USER | NOVA_VMM_WRITE, &stack_region))
        goto cleanup;

    if (!nova_vmm_address_space_translate(
            &space, NOVA_USER_TEST_CODE_BASE, &code_physical, NULL) ||
        code_physical == 0u || code_physical > UINT64_MAX - hhdm_offset)
        goto cleanup;

    volatile uint8_t *destination =
        (volatile uint8_t *)(uintptr_t)(hhdm_offset + code_physical);
    for (size_t i = 0; i < payload_size; ++i)
        destination[i] = payload[i];

    if (!nova_vmm_address_space_activate(&space))
        goto cleanup;
    address_space_active = 1;
    user_context_active = 1u;

    const uint64_t user_stack =
        NOVA_USER_TEST_STACK_BASE + NOVA_PAGE_SIZE - 16u;
    result = nova_user_context_enter(NOVA_USER_TEST_CODE_BASE, user_stack);
    user_context_active = 0u;

    if (!nova_vmm_address_space_activate_kernel())
        goto cleanup;
    address_space_active = 0;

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

    return result;
}

void nova_process_handle_syscall(struct nova_interrupt_frame *frame) {
    if (frame == NULL)
        for (;;) __asm__ volatile ("cli; hlt");

    if (user_context_active &&
        frame->rax == NOVA_USER_TEST_EXIT_SYSCALL) {
        /* Exit accepts a scalar status only; no user pointer is dereferenced. */
        nova_user_context_exit(frame->rdi);
    }

    /* Unknown calls are reported without dereferencing any user argument. */
    frame->rax = UINT64_MAX;
}

__attribute__((noreturn))
void nova_process_handle_user_exception(struct nova_interrupt_frame *frame) {
    if (frame == NULL || !user_context_active || (frame->cs & 3u) != 3u ||
        frame->vector == 2u || frame->vector == 8u || frame->vector == 18u) {
        for (;;) __asm__ volatile ("cli; hlt");
    }

    last_user_fault.vector = frame->vector;
    last_user_fault.error_code = frame->error_code;
    last_user_fault.instruction_pointer = frame->rip;
    last_user_fault.fault_address = 0u;
    if (frame->vector == NOVA_USER_PAGE_FAULT_VECTOR) {
        uint64_t fault_address = 0u;
        __asm__ volatile ("mov %%cr2, %0" : "=r"(fault_address));
        last_user_fault.fault_address = fault_address;
    }

    /* Terminate only this user context; the saved kernel caller is restored. */
    nova_user_context_exit(NOVA_USER_FAULT_EXIT_BASE | frame->vector);
}

int nova_process_get_last_user_fault(struct nova_process_user_fault *fault) {
    if (fault == NULL || last_user_fault.vector == 0u)
        return 0;
    *fault = last_user_fault;
    return 1;
}

int nova_process_run_user_mode_smoke_test(uint64_t hhdm_offset) {
    last_user_fault = (struct nova_process_user_fault){0};
    return run_user_payload(hhdm_offset, user_exit_code,
                            sizeof(user_exit_code)) ==
           NOVA_USER_TEST_EXIT_STATUS;
}

int nova_process_run_user_fault_smoke_test(uint64_t hhdm_offset) {
    last_user_fault = (struct nova_process_user_fault){0};
    const uint64_t exit_status =
        run_user_payload(hhdm_offset, user_fault_code,
                         sizeof(user_fault_code));
    struct nova_process_user_fault fault = {0};
    return exit_status ==
               (NOVA_USER_FAULT_EXIT_BASE | NOVA_USER_PAGE_FAULT_VECTOR) &&
           nova_process_get_last_user_fault(&fault) &&
           fault.vector == NOVA_USER_PAGE_FAULT_VECTOR &&
           (fault.error_code & (1u << 2)) != 0u &&
           fault.fault_address == NOVA_USER_FAULT_ADDRESS &&
           fault.instruction_pointer >= NOVA_USER_TEST_CODE_BASE &&
           fault.instruction_pointer <
               NOVA_USER_TEST_CODE_BASE + NOVA_PAGE_SIZE;
}
