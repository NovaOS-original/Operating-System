#ifndef NOVA_GDT_H
#define NOVA_GDT_H

#include <stdint.h>

/* Pure descriptor/IST helpers shared with host-side tests. */
int nova_gdt_pack_tss_descriptor(uint64_t base, uint32_t limit,
                                 uint64_t *low, uint64_t *high);
uint8_t nova_gdt_ist_for_vector(uint8_t vector);

/* Installs the kernel GDT/TSS and hands over to the matching IDT. */
int nova_gdt_init(uint64_t idt_base, uint16_t idt_limit);

#endif
