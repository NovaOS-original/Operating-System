#ifndef NOVA_INTERRUPTS_H
#define NOVA_INTERRUPTS_H

#include <stdint.h>

void nova_interrupt_init(void);
__attribute__((noreturn)) void nova_interrupt_test_double_fault(void);
uint64_t nova_timer_ticks(void);
uint64_t nova_apic_timer_ticks(void);

#endif
