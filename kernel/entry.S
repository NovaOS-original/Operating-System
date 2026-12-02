/* Limine transfers control in x86-64 long mode. Establish our own ABI stack. */
.section .text
.global _start
.type _start, @function
.extern kernel_main
_start:
    cli
    cld
    leaq kernel_stack_top(%rip), %rsp
    andq $-16, %rsp
    xorq %rbp, %rbp
    call kernel_main
1:
    cli
    hlt
    jmp 1b
.size _start, . - _start

.section .bss
.align 16
kernel_stack_bottom:
    .skip 65536
kernel_stack_top:
