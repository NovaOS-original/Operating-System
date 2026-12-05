#include <stddef.h>
#include <stdint.h>
#include "nova/gdt.h"

#define NOVA_GDT_KERNEL_CODE 0x08u
#define NOVA_GDT_KERNEL_DATA 0x10u
#define NOVA_GDT_TSS         0x18u
#define NOVA_IST_STACK_SIZE  (16u * 1024u)

struct __attribute__((packed)) nova_tss64 {
    uint32_t reserved0;
    uint64_t rsp0;
    uint64_t rsp1;
    uint64_t rsp2;
    uint64_t reserved1;
    uint64_t ist1;
    uint64_t ist2;
    uint64_t ist3;
    uint64_t ist4;
    uint64_t ist5;
    uint64_t ist6;
    uint64_t ist7;
    uint64_t reserved2;
    uint16_t reserved3;
    uint16_t iomap_base;
};

struct __attribute__((packed)) nova_gdtr {
    uint16_t limit;
    uint64_t base;
};

struct __attribute__((packed)) nova_idtr {
    uint16_t limit;
    uint64_t base;
};

_Static_assert(sizeof(struct nova_tss64) == 104u,
               "The x86_64 TSS must be exactly 104 bytes");

static uint64_t gdt[7] __attribute__((aligned(16)));
static struct nova_tss64 tss __attribute__((aligned(16)));
static uint8_t double_fault_stack[NOVA_IST_STACK_SIZE] __attribute__((aligned(16)));
static uint8_t nmi_stack[NOVA_IST_STACK_SIZE] __attribute__((aligned(16)));
static uint8_t page_fault_stack[NOVA_IST_STACK_SIZE] __attribute__((aligned(16)));
static uint8_t gdt_initialized;

extern uint8_t nova_boot_stack_top[];
extern void nova_gdt_load(const struct nova_gdtr *gdtr,
                          const struct nova_idtr *idtr);

int nova_gdt_init(uint64_t idt_base, uint16_t idt_limit) {
    if (gdt_initialized) return 0;
    if (idt_base == 0 || idt_limit == 0) return 0;

    for (size_t i = 0; i < sizeof(gdt) / sizeof(gdt[0]); ++i)
        gdt[i] = 0;

    tss.rsp0 = (uint64_t)(uintptr_t)nova_boot_stack_top;
    tss.ist1 = (uint64_t)(uintptr_t)&double_fault_stack[sizeof(double_fault_stack)];
    tss.ist2 = (uint64_t)(uintptr_t)&nmi_stack[sizeof(nmi_stack)];
    tss.ist3 = (uint64_t)(uintptr_t)&page_fault_stack[sizeof(page_fault_stack)];
    tss.iomap_base = (uint16_t)sizeof(tss); /* No user I/O bitmap is present. */

    /* Ring-0 and ring-3 code/data descriptors; TSS remains at 0x18. */
    gdt[1] = 0x00af9a000000ffffull;
    gdt[2] = 0x00cf92000000ffffull;
    gdt[5] = 0x00affa000000ffffull; /* User code selector 0x2b, DPL3. */
    gdt[6] = 0x00cff2000000ffffull; /* User data selector 0x33, DPL3. */

    if (!nova_gdt_pack_tss_descriptor((uint64_t)(uintptr_t)&tss,
                                      (uint32_t)(sizeof(tss) - 1u),
                                      &gdt[3], &gdt[4]))
        return 0;

    const struct nova_gdtr gdtr = {
        .limit = (uint16_t)(sizeof(gdt) - 1u),
        .base = (uint64_t)(uintptr_t)&gdt[0]
    };
    const struct nova_idtr idtr = {
        .limit = idt_limit,
        .base = idt_base
    };

    /* The assembly routine reloads CS, data selectors, TR and then IDTR. */
    nova_gdt_load(&gdtr, &idtr);

    uint16_t code_selector = 0;
    uint16_t task_selector = 0;
    struct nova_idtr loaded_idtr;
    __asm__ volatile ("mov %%cs, %0" : "=r"(code_selector));
    __asm__ volatile ("str %0" : "=r"(task_selector));
    __asm__ volatile ("sidt %0" : "=m"(loaded_idtr));

    if (code_selector != NOVA_GDT_KERNEL_CODE ||
        task_selector != NOVA_GDT_TSS ||
        loaded_idtr.base != idt_base ||
        loaded_idtr.limit != idt_limit)
        return 0;

    gdt_initialized = 1;
    return 1;
}


static uint64_t irq_save(void) {
    uint64_t flags;
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    return flags;
}

static void irq_restore(uint64_t flags) {
    if ((flags & (1ull << 9)) != 0u)
        __asm__ volatile ("sti" : : : "memory");
}

static uint8_t cmos_read_index(void) {
    uint8_t value;
    __asm__ volatile ("inb %1, %0" : "=a"(value) : "Nd"((uint16_t)0x70u));
    return value;
}

static void cmos_write_index(uint8_t value) {
    __asm__ volatile ("outb %0, %1" : : "a"(value), "Nd"((uint16_t)0x70u));
}

int nova_gdt_update_ist_stacks(uint64_t ist1_top, uint64_t ist2_top,
                               uint64_t ist3_top) {
    if (!gdt_initialized ||
        !nova_gdt_validate_ist_stack_tops(ist1_top, ist2_top, ist3_top))
        return 0;

    const uint64_t saved_flags = irq_save();
    const uint8_t saved_cmos_index = cmos_read_index();
    cmos_write_index((uint8_t)(saved_cmos_index | 0x80u));

    /*
     * Keep early .bss IST stacks active until all dynamic stacks exist.
     * Masking NMI prevents delivery from observing a partially updated TSS.
     */
    tss.ist1 = ist1_top;
    tss.ist2 = ist2_top;
    tss.ist3 = ist3_top;
    __asm__ volatile ("mfence" : : : "memory");

    cmos_write_index(saved_cmos_index);
    irq_restore(saved_flags);
    return 1;
}

int nova_gdt_get_ist_stacks(uint64_t *ist1_top, uint64_t *ist2_top,
                            uint64_t *ist3_top) {
    if (!gdt_initialized || ist1_top == NULL ||
        ist2_top == NULL || ist3_top == NULL)
        return 0;

    const uint64_t saved_flags = irq_save();
    *ist1_top = tss.ist1;
    *ist2_top = tss.ist2;
    *ist3_top = tss.ist3;
    irq_restore(saved_flags);
    return 1;
}


int nova_gdt_update_rsp0_stack(uint64_t rsp0_top) {
    if (!gdt_initialized ||
        !nova_gdt_validate_rsp0_stack_top(rsp0_top))
        return 0;

    const uint64_t saved_flags = irq_save();
    const uint8_t saved_cmos_index = cmos_read_index();
    cmos_write_index((uint8_t)(saved_cmos_index | 0x80u));

    /*
     * TSS.RSP0 is the future CPL3-to-CPL0 entry stack. Keep NMI and maskable
     * interrupts masked while switching it away from the early boot stack.
     * It must not alias one of the dedicated exception IST stacks.
     */
    if (!nova_gdt_validate_runtime_stack_tops(
            rsp0_top, tss.ist1, tss.ist2, tss.ist3)) {
        cmos_write_index(saved_cmos_index);
        irq_restore(saved_flags);
        return 0;
    }

    tss.rsp0 = rsp0_top;
    __asm__ volatile ("mfence" : : : "memory");

    cmos_write_index(saved_cmos_index);
    irq_restore(saved_flags);
    return 1;
}

int nova_gdt_get_rsp0_stack(uint64_t *rsp0_top) {
    if (!gdt_initialized || rsp0_top == NULL)
        return 0;

    const uint64_t saved_flags = irq_save();
    *rsp0_top = tss.rsp0;
    irq_restore(saved_flags);
    return 1;
}
