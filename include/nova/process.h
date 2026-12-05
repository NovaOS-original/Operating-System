#ifndef NOVA_PROCESS_H
#define NOVA_PROCESS_H

#include <stdint.h>

struct nova_interrupt_frame;

struct nova_process_user_fault {
    uint64_t vector;
    uint64_t error_code;
    uint64_t instruction_pointer;
    uint64_t fault_address;
};

/* Runs a minimal ring-3 exit syscall test in a fresh isolated address space. */
int nova_process_run_user_mode_smoke_test(uint64_t hhdm_offset);
/* Verifies bounded write/getpid syscalls and checked user copy-in/out. */
int nova_process_run_syscall_smoke_test(uint64_t hhdm_offset);
/* Verifies a user #PF is contained to the task, then reclaims its address space. */
int nova_process_run_user_fault_smoke_test(uint64_t hhdm_offset);

/* Called only from DPL3 interrupt/syscall paths. */
void nova_process_handle_syscall(struct nova_interrupt_frame *frame);
__attribute__((noreturn))
void nova_process_handle_user_exception(struct nova_interrupt_frame *frame);
int nova_process_get_last_user_fault(struct nova_process_user_fault *fault);

#endif
