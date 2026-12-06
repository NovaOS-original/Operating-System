#include <stddef.h>
#include <stdint.h>
#include "nova/interrupts.h"
#include "nova/gdt.h"
#include "nova/serial.h"
#include "nova/lapic.h"
#include "nova/keyboard.h"
#include "nova/process.h"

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

static struct idt_entry idt[IDT_ENTRIES] __attribute__((aligned(16)));
static volatile uint64_t timer_ticks;
static volatile uint64_t apic_timer_tick_count;
extern void *nova_isr_stub_table[48];
extern void isr64(void);
extern void isr65(void);
extern void isr128(void);
extern void isr255(void);

static inline void outb(uint16_t port, uint8_t value) {
    __asm__ volatile ("outb %0, %1" : : "a"(value), "Nd"(port));
}

static inline uint8_t inb(uint16_t port) {
    uint8_t value;
    __asm__ volatile ("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static void io_wait(void) { outb(0x80, 0); }

static void set_gate(uint8_t vector, uintptr_t handler, uint16_t selector, uint8_t ist, uint8_t attributes) {
    struct idt_entry *entry = &idt[vector];
    entry->offset_low = (uint16_t)(handler & 0xffffu);
    entry->selector = selector;
    entry->ist = (uint8_t)(ist & 0x07u);
    entry->attributes = attributes;
    entry->offset_middle = (uint16_t)((handler >> 16) & 0xffffu);
    entry->offset_high = (uint32_t)((handler >> 32) & 0xffffffffu);
    entry->reserved = 0;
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

static void fatal_exception(const struct nova_interrupt_frame *frame) {
    nova_serial_write("\nNOVA FATAL: CPU exception vector=0x");
    write_hex64(frame->vector);
    nova_serial_write(" error=0x");
    write_hex64(frame->error_code);
    nova_serial_write(" rip=0x");
    write_hex64(frame->rip);

    if (frame->vector == 8u) {
        nova_serial_write("\nDouble fault: dedicated IST1 stack was selected.");
    } else if (frame->vector == 2u) {
        nova_serial_write("\nNon-maskable interrupt: dedicated IST2 stack was selected.");
    } else if (frame->vector == 14u) {
        uint64_t fault_address = 0;
        __asm__ volatile ("mov %%cr2, %0" : "=r"(fault_address));
        nova_serial_write("\nPage fault: dedicated IST3 stack was selected.");
        nova_serial_write("\nPage-fault address (CR2): 0x");
        write_hex64(fault_address);
        nova_serial_write("\nPage-fault cause: ");
        nova_serial_write((frame->error_code & 1u) ? "protection violation" : "page not present");
        if ((frame->error_code & (1u << 1)) != 0)
            nova_serial_write(", write access");
        else
            nova_serial_write(", read access");
        if ((frame->error_code & (1u << 2)) != 0)
            nova_serial_write(", user-mode access");
        else
            nova_serial_write(", supervisor access");
        if ((frame->error_code & (1u << 3)) != 0)
            nova_serial_write(", reserved page-table bit");
        if ((frame->error_code & (1u << 4)) != 0)
            nova_serial_write(", instruction fetch");
        if ((frame->error_code & (1u << 5)) != 0)
            nova_serial_write(", protection-key violation");
        if ((frame->error_code & (1u << 6)) != 0)
            nova_serial_write(", shadow-stack access");
    }

    nova_serial_write("\nSystem halted to prevent continued execution after a CPU fault.\n");
    for (;;) __asm__ volatile ("cli; hlt");
}

struct nova_interrupt_frame *nova_interrupt_dispatch(
    struct nova_interrupt_frame *frame) {
    if (frame == NULL) {
        for (;;) __asm__ volatile ("cli; hlt");
    }

    /* APIC spurious vector: do not send an EOI. */
    if (frame->vector == 255u) return frame;

    if (frame->vector == 128u)
        return nova_process_handle_syscall(frame);

    if (frame->vector == 65u) {
        nova_keyboard_irq_handler();
        nova_lapic_eoi();
        return frame;
    }

    if (frame->vector == 64u) {
        ++apic_timer_tick_count;
        nova_lapic_eoi();
        return frame;
    }

    if (frame->vector < 32u || frame->vector >= 48u) {
        if ((frame->cs & 3u) == 3u) {
            struct nova_interrupt_frame *selected =
                nova_process_handle_cooperative_exception(frame);
            if (selected != NULL)
                return selected;
            if (nova_process_handle_user_exception(frame))
                return frame;
        }
        fatal_exception(frame);
    }

    /* IRQ0 is the only enabled legacy interrupt in this milestone. */
    if (frame->vector == 32u) {
        ++timer_ticks;
    }

    /* Acknowledge the interrupt controller; slave IRQs need both EOIs. */
    if (frame->vector >= 40u) outb(0xA0, 0x20);
    outb(0x20, 0x20);
    return frame;
}

/*
 * CI-only fault escalation probe. Clearing the #PF gate's present bit causes
 * the deliberate unmapped write below to raise #PF; delivery then raises #NP
 * because the #PF gate is not present. The page-fault/contributory pair must
 * escalate to #DF, whose gate selects the dedicated IST1 stack.
 */
__attribute__((noreturn))
void nova_interrupt_test_double_fault(void) {
    volatile struct idt_entry *page_fault_gate = &idt[14];
    const uint8_t original_attributes = page_fault_gate->attributes;
    if ((original_attributes & 0x80u) == 0u) {
        nova_serial_write("NOVA TEST ERROR: page-fault IDT gate was already non-present.\n");
        for (;;) __asm__ volatile ("cli; hlt");
    }

    nova_serial_write("Double-fault test: making the #PF gate non-present, then provoking #PF.\n");
    page_fault_gate->attributes = (uint8_t)(original_attributes & (uint8_t)~0x80u);
    __asm__ volatile ("mfence" : : : "memory");

    *(volatile uint64_t *)(uintptr_t)0x0000600000000000ull =
        0x4e4f564144464155ull;

    nova_serial_write("NOVA TEST ERROR: expected double fault did not occur.\n");
    for (;;) __asm__ volatile ("cli; hlt");
}

void nova_interrupt_init(void) {
    __asm__ volatile ("cli" : : : "memory");

    /* Keep NMIs masked only while the new GDT, TSS and IDT are handed over. */
    const uint8_t saved_cmos_index = inb(0x70u);
    outb(0x70u, (uint8_t)(saved_cmos_index | 0x80u));

    const uint16_t code_selector = 0x08u;
    for (uint32_t vector = 0; vector < IDT_ENTRIES; ++vector) {
        const uint8_t ist = nova_gdt_ist_for_vector((uint8_t)vector);
        set_gate((uint8_t)vector, (uintptr_t)isr255, code_selector, ist, 0x8eu);
    }
    for (uint32_t vector = 0; vector < 48u; ++vector) {
        const uint8_t ist = nova_gdt_ist_for_vector((uint8_t)vector);
        set_gate((uint8_t)vector, (uintptr_t)nova_isr_stub_table[vector],
                 code_selector, ist, 0x8eu);
    }
    set_gate(64u, (uintptr_t)isr64, code_selector, 0u, 0x8eu);
    set_gate(65u, (uintptr_t)isr65, code_selector, 0u, 0x8eu);
    set_gate(128u, (uintptr_t)isr128, code_selector, 0u, 0xeeu);

    const struct idt_pointer idtr = {
        .limit = (uint16_t)(sizeof(idt) - 1u),
        .base = (uint64_t)(uintptr_t)&idt[0]
    };
    if (!nova_gdt_init(idtr.base, idtr.limit)) {
        nova_serial_write("NOVA FATAL: GDT/TSS/IDT initialization failed.\n");
        for (;;) __asm__ volatile ("cli; hlt");
    }

    /* New IDT and IST stacks are live before NMI delivery is restored. */
    outb(0x70u, saved_cmos_index);
    pic_remap_and_mask();
    pit_init();
    nova_serial_write("GDT/TSS: loaded (CS=0x08, TR=0x18); DF/NMI/PF IST stacks ready.\n");
    __asm__ volatile ("sti" : : : "memory");
}

uint64_t nova_timer_ticks(void) {
    return timer_ticks;
}

uint64_t nova_apic_timer_ticks(void) {
    return apic_timer_tick_count;
}
