#ifndef NOVA_PROCESS_H
#define NOVA_PROCESS_H

#include <stdint.h>

struct nova_interrupt_frame;

/* Runs a minimal ring-3 task in a fresh isolated address space and expects
   syscall exit status 42. Returns 1 only after CR3 and every mapping are
   safely restored/reclaimed. */
int nova_process_run_user_mode_smoke_test(uint64_t hhdm_offset);

/* Called only from the DPL3 int 0x80 gate. */
void nova_process_handle_syscall(struct nova_interrupt_frame *frame);
/* Contain the controlled ring-3 #UD and user-origin #PF smoke-test faults. */
int nova_process_handle_user_exception(
    const struct nova_interrupt_frame *frame);

#endif
