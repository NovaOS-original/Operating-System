/* Limine enters the x86_64 kernel in long mode. Establish a private stack. */
.section .text
.global _start
.global nova_boot_stack_top
.type _start, @function
.extern kernel_main
_start:
    cli
    cld
    xorq %rbp, %rbp
    leaq boot_stack_top(%rip), %rsp
    andq $-16, %rsp
    call kernel_main
1:
    cli
    hlt
    jmp 1b
.size _start, . - _start

.section .bss
.align 16
boot_stack:
    .skip 65536
nova_boot_stack_top:
boot_stack_top:

.section .note.GNU-stack,"",@progbits
