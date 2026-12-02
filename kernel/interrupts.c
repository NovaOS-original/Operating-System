#include <stdint.h>
#include "nova.h"
#include "idt.h"
struct idt_gate {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t ist;
    uint8_t attributes;
    uint16_t offset_middle;
    uint32_t offset_high;
    uint32_t reserved;
} __attribute__((packed));
struct idt_pointer { uint16_t limit; uint64_t base; } __attribute__((packed));
static struct idt_gate idt[256] __attribute__((aligned(16)));
extern void *isr_stub_table[32];
static uint16_t current_code_selector(void) {
    uint16_t selector;
    __asm__ volatile ("mov %%cs, %0" : "=r"(selector));
    return selector;
}
static void set_gate(uint8_t vector, uintptr_t handler, uint16_t selector) {
    idt[vector].offset_low = (uint16_t)(handler & 0xffffu);
    idt[vector].selector = selector;
    idt[vector].ist = 0;
    idt[vector].attributes = 0x8e;
    idt[vector].offset_middle = (uint16_t)((handler >> 16) & 0xffffu);
    idt[vector].offset_high = (uint32_t)(handler >> 32);
    idt[vector].reserved = 0;
}
void idt_install(void) {
    for (unsigned i = 0; i < 256; ++i) {
        idt[i].offset_low = 0;
        idt[i].selector = 0;
        idt[i].ist = 0;
        idt[i].attributes = 0;
        idt[i].offset_middle = 0;
        idt[i].offset_high = 0;
        idt[i].reserved = 0;
    }
    uint16_t cs = current_code_selector();
    for (uint8_t i = 0; i < 32; ++i)
        set_gate(i, (uintptr_t)isr_stub_table[i], cs);
    struct idt_pointer pointer = {
        .limit = (uint16_t)(sizeof(idt) - 1),
        .base = (uint64_t)(uintptr_t)idt
    };
    __asm__ volatile ("lidt %0" : : "m"(pointer) : "memory");
}
static void write_decimal(uint64_t value) { serial_write_u64(value); }
void exception_dispatch(uint64_t vector, uint64_t error_code) {
    serial_write("\n\n[NOVA KERNEL PANIC] CPU exception vector=");
    write_decimal(vector);
    serial_write(" error=0x");
    static const char hex[] = "0123456789abcdef";
    for (int shift = 60; shift >= 0; shift -= 4)
        serial_putc(hex[(error_code >> (unsigned)shift) & 0xfu]);
    serial_write("\nSystem halted to protect memory state.\n");
    for (;;) __asm__ volatile ("cli; hlt");
}
