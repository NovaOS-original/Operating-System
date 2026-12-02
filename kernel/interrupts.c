#include <stddef.h>
#include <stdint.h>
#include "nova/interrupts.h"
#include "nova/serial.h"

#define IDT_ENTRIES 256u
#define PIT_INPUT_HZ 1193182u
#define PIT_FREQUENCY_HZ 100u

struct __attribute__((packed)) idt_entry {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t ist;
    uint8_t attributes;
    uint16_t offset_middle;
    uint32_t offset_high;
    uint32_t reserved;
};

struct __attribute__((packed)) idt_pointer {
    uint16_t limit;
    uint64_t base;
};

struct interrupt_frame {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rsi, rdi, rbp, rdx, rcx, rbx, rax;
    uint64_t vector;
    uint64_t error_code;
    uint64_t rip;
    uint64_t cs;
    uint64_t rflags;
};

static struct idt_entry idt[IDT_ENTRIES] __attribute__((aligned(16)));
static volatile uint64_t timer_ticks;
extern void *nova_isr_stub_table[48];
extern void isr255(void);

static inline void outb(uint16_t port, uint8_t value) {
    __asm__ volatile ("outb %0, %1" : : "a"(value), "Nd"(port));
}

static inline uint16_t read_cs(void) {
    uint16_t selector;
    __asm__ volatile ("mov %%cs, %0" : "=r"(selector));
    return selector;
}

static void io_wait(void) { outb(0x80, 0); }

static void set_gate(uint8_t vector, uintptr_t handler, uint16_t selector) {
    struct idt_entry *entry = &idt[vector];
    entry->offset_low = (uint16_t)(handler & 0xffffu);
    entry->selector = selector;
    entry->ist = 0;
    entry->attributes = 0x8eu; /* present, ring 0, 64-bit interrupt gate */
    entry->offset_middle = (uint16_t)((handler >> 16) & 0xffffu);
    entry->offset_high = (uint32_t)((handler >> 32) & 0xffffffffu);
    entry->reserved = 0;
}

static void load_idt(void) {
    struct idt_pointer pointer = {
        .limit = (uint16_t)(sizeof(idt) - 1u),
        .base = (uint64_t)(uintptr_t)&idt[0]
    };
    __asm__ volatile ("lidt %0" : : "m"(pointer));
}

static void pic_remap_and_mask(void) {
    /* ICW1: begin initialization. */
    outb(0x20, 0x11); io_wait();
    outb(0xA0, 0x11); io_wait();
    /* ICW2: remap master/slave vectors to 0x20 and 0x28. */
    outb(0x21, 0x20); io_wait();
    outb(0xA1, 0x28); io_wait();
    /* ICW3: slave on IRQ2, cascade identity 2. */
    outb(0x21, 0x04); io_wait();
    outb(0xA1, 0x02); io_wait();
    /* ICW4: 8086 mode. */
    outb(0x21, 0x01); io_wait();
    outb(0xA1, 0x01); io_wait();
    /* Only IRQ0 (PIT) is unmasked. Keyboard and all other IRQs stay masked. */
    outb(0x21, 0xfe);
    outb(0xA1, 0xff);
}

static void pit_init(void) {
    const uint16_t divisor = (uint16_t)(PIT_INPUT_HZ / PIT_FREQUENCY_HZ);
    outb(0x43, 0x36); /* channel 0, low/high byte, square-wave mode */
    outb(0x40, (uint8_t)(divisor & 0xffu));
    outb(0x40, (uint8_t)(divisor >> 8));
}

static void write_hex64(uint64_t value) {
    static const char digits[] = "0123456789abcdef";
    for (int shift = 60; shift >= 0; shift -= 4) {
        const uint8_t nibble = (uint8_t)((value >> (uint32_t)shift) & 0x0fu);
        nova_serial_putc(digits[nibble]);
    }
}

static void fatal_exception(const struct interrupt_frame *frame) {
    nova_serial_write("\nNOVA FATAL: CPU exception vector=0x");
    write_hex64(frame->vector);
    nova_serial_write(" error=0x");
    write_hex64(frame->error_code);
    nova_serial_write(" rip=0x");
    write_hex64(frame->rip);
    nova_serial_write("\nSystem halted to prevent continued execution after a CPU fault.\n");
    for (;;) __asm__ volatile ("cli; hlt");
}

void nova_interrupt_dispatch(struct interrupt_frame *frame) {
    if (frame == NULL) {
        for (;;) __asm__ volatile ("cli; hlt");
    }

    if (frame->vector < 32u || frame->vector >= 48u) {
        fatal_exception(frame);
    }

    /* IRQ0 is the only enabled legacy interrupt in this milestone. */
    if (frame->vector == 32u) {
        ++timer_ticks;
    }

    /* Acknowledge the interrupt controller; slave IRQs need both EOIs. */
    if (frame->vector >= 40u) outb(0xA0, 0x20);
    outb(0x20, 0x20);
}

void nova_interrupt_init(void) {
    const uint16_t code_selector = read_cs();
    for (uint32_t vector = 0; vector < IDT_ENTRIES; ++vector)
        set_gate((uint8_t)vector, (uintptr_t)isr255, code_selector);
    for (uint32_t vector = 0; vector < 48u; ++vector)
        set_gate((uint8_t)vector, (uintptr_t)nova_isr_stub_table[vector], code_selector);

    load_idt();
    pic_remap_and_mask();
    pit_init();
    __asm__ volatile ("sti" : : : "memory");
}

uint64_t nova_timer_ticks(void) {
    return timer_ticks;
}
