#ifndef NOVA_PROCESS_H
#define NOVA_PROCESS_H

#include <stdint.h>

struct nova_interrupt_frame;

/* Runs sequential ring-3 smoke tasks under a bounded, generation-checked
   lifecycle table. Returns 1 only after every task is terminalized, CR3 and
   mappings are restored/reclaimed, and each task record is released. */
int nova_process_run_user_mode_smoke_test(uint64_t hhdm_offset);

/* Called only from the DPL3 int 0x80 gate. */
struct nova_interrupt_frame *nova_process_handle_syscall(struct nova_interrupt_frame *frame);
struct nova_interrupt_frame *nova_process_handle_cooperative_exception(
    const struct nova_interrupt_frame *frame);
/* Contain the controlled ring-3 #UD and user-origin #PF smoke-test faults. */
int nova_process_handle_user_exception(
    const struct nova_interrupt_frame *frame);

#endif
