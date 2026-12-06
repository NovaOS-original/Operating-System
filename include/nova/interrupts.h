#ifndef NOVA_INTERRUPTS_H
#define NOVA_INTERRUPTS_H

#include <stdint.h>

struct nova_interrupt_frame {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rsi, rdi, rbp, rdx, rcx, rbx, rax;
    uint64_t vector, error_code, rip, cs, rflags;
    /* Present only for privilege transitions from ring 3 to ring 0. */
    uint64_t user_rsp, user_ss;
};

/* The dispatcher returns the frame that the common ISR epilogue must restore. */
struct nova_interrupt_frame *nova_interrupt_dispatch(
    struct nova_interrupt_frame *frame);

void nova_interrupt_init(void);
__attribute__((noreturn)) void nova_interrupt_test_double_fault(void);
uint64_t nova_timer_ticks(void);
uint64_t nova_apic_timer_ticks(void);

#endif
