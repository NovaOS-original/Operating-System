/* Load the kernel GDT/TSS and hand over to the matching IDT. */
.section .text
.global nova_gdt_load
.type nova_gdt_load, @function
nova_gdt_load:
    lgdt (%rdi)

    /* A far return reloads CS from the new GDT. */
    pushq $0x08
    leaq 1f(%rip), %rax
    pushq %rax
    lretq

1:
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    xorw %ax, %ax
    movw %ax, %fs
    movw %ax, %gs

    movw $0x18, %ax
    ltr %ax

    /* The new IDT uses the GDT code selector and IST entries backed by this TSS. */
    lidt (%rsi)
    ret

.size nova_gdt_load, . - nova_gdt_load
.section .note.GNU-stack,"",@progbits
