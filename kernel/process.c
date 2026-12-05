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

/* mov eax,1; mov edi,42; int 0x80; ud2. No external pointers are accepted. */
static const uint8_t user_test_code[] = {
    0xb8u, 0x01u, 0x00u, 0x00u, 0x00u,
    0xbfu, 0x2au, 0x00u, 0x00u, 0x00u,
    0xcdu, 0x80u,
    0x0fu, 0x0bu
};

extern uint64_t nova_user_context_enter(uint64_t entry, uint64_t stack);
extern __attribute__((noreturn)) void
nova_user_context_exit(uint64_t status);

void nova_process_handle_syscall(struct nova_interrupt_frame *frame) {
    if (frame == NULL)
        for (;;) __asm__ volatile ("cli; hlt");

    if (user_context_active &&
        frame->rax == NOVA_USER_TEST_EXIT_SYSCALL) {
        /* Exit accepts a scalar status only; no user pointer is dereferenced. */
        nova_user_context_exit(frame->rdi);
    }

    /* Unknown calls are reported to the caller without dereferencing arguments. */
    frame->rax = UINT64_MAX;
}

int nova_process_run_user_mode_smoke_test(uint64_t hhdm_offset) {
    struct nova_vmm_address_space space = {0};
    struct nova_vmm_user_region code_region = {0};
    struct nova_vmm_user_region stack_region = {0};
    uint64_t code_physical = 0u;
    uint64_t code_status = 0u;
    int address_space_active = 0;
    int passed = 0;

    if (hhdm_offset == 0u || user_context_active)
        return 0;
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
    for (size_t i = 0; i < sizeof(user_test_code); ++i)
        destination[i] = user_test_code[i];

    if (!nova_vmm_address_space_activate(&space))
        goto cleanup;
    address_space_active = 1;
    user_context_active = 1u;

    const uint64_t user_stack =
        NOVA_USER_TEST_STACK_BASE + NOVA_PAGE_SIZE - 16u;
    code_status = nova_user_context_enter(
        NOVA_USER_TEST_CODE_BASE, user_stack);
    user_context_active = 0u;

    if (!nova_vmm_address_space_activate_kernel())
        goto cleanup;
    address_space_active = 0;

    if (code_status != NOVA_USER_TEST_EXIT_STATUS)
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
