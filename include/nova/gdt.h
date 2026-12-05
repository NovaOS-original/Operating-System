#ifndef NOVA_GDT_H
#define NOVA_GDT_H

#include <stdint.h>

#define NOVA_GDT_USER_CODE_SELECTOR 0x2bu
#define NOVA_GDT_USER_DATA_SELECTOR 0x33u

/* Pure descriptor/IST helpers shared with host-side unit tests. */
int nova_gdt_pack_tss_descriptor(uint64_t base, uint32_t limit,
                                 uint64_t *low, uint64_t *high);
uint8_t nova_gdt_ist_for_vector(uint8_t vector);
int nova_gdt_validate_ist_stack_tops(uint64_t ist1_top, uint64_t ist2_top,
                                     uint64_t ist3_top);
int nova_gdt_validate_rsp0_stack_top(uint64_t rsp0_top);
int nova_gdt_validate_runtime_stack_tops(uint64_t rsp0_top,
                                        uint64_t ist1_top, uint64_t ist2_top,
                                        uint64_t ist3_top);
int nova_gdt_validate_stack_roles(uint64_t rsp0_top, uint64_t execution_top,
                                  uint64_t ist1_top, uint64_t ist2_top,
                                  uint64_t ist3_top);

/* Installs the kernel GDT/TSS and hands over to the matching IDT. */
int nova_gdt_init(uint64_t idt_base, uint16_t idt_limit);

/*
 * Atomically hands the active exception stacks to three prepared guarded
 * kernel stacks. Interrupts and NMIs are masked during the TSS update.
 */
int nova_gdt_update_ist_stacks(uint64_t ist1_top, uint64_t ist2_top,
                               uint64_t ist3_top);
int nova_gdt_get_ist_stacks(uint64_t *ist1_top, uint64_t *ist2_top,
                            uint64_t *ist3_top);

/* Sets and reads back the guarded ring-0 entry stack top (TSS.RSP0). */
int nova_gdt_update_rsp0_stack(uint64_t rsp0_top);
int nova_gdt_get_rsp0_stack(uint64_t *rsp0_top);

#endif
