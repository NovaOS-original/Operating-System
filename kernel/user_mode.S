/* Single-CPU, one-at-a-time ring-3 entry/exit trampoline for the smoke test. */
.section .bss
.balign 8
.global nova_user_context_kernel_rsp
nova_user_context_kernel_rsp:
    .quad 0
.global nova_user_context_kernel_rflags
nova_user_context_kernel_rflags:
    .quad 0
.global nova_user_context_saved_rbx
nova_user_context_saved_rbx:
    .quad 0
.global nova_user_context_saved_rbp
nova_user_context_saved_rbp:
    .quad 0
.global nova_user_context_saved_r12
nova_user_context_saved_r12:
    .quad 0
.global nova_user_context_saved_r13
nova_user_context_saved_r13:
    .quad 0
.global nova_user_context_saved_r14
nova_user_context_saved_r14:
    .quad 0
.global nova_user_context_saved_r15
nova_user_context_saved_r15:
    .quad 0

.section .text
.global nova_user_context_enter
.type nova_user_context_enter, @function
nova_user_context_enter:
    /* Do not permit a nested or concurrent user context on this single CPU. */
    cmpq $0, nova_user_context_kernel_rsp(%rip)
    jne .Luser_context_busy

    movq %rsp, nova_user_context_kernel_rsp(%rip)
    pushfq
    popq nova_user_context_kernel_rflags(%rip)
    movq %rbx, nova_user_context_saved_rbx(%rip)
    movq %rbp, nova_user_context_saved_rbp(%rip)
    movq %r12, nova_user_context_saved_r12(%rip)
    movq %r13, nova_user_context_saved_r13(%rip)
    movq %r14, nova_user_context_saved_r14(%rip)
    movq %r15, nova_user_context_saved_r15(%rip)

    /* Long mode still checks selector privilege on explicit segment loads. */
    movw $0x33, %ax
    movw %ax, %ds
    movw %ax, %es

    /* IRETQ frame: SS3, user RSP, user RFLAGS(IF=1), CS3, user RIP. */
    pushq $0x33
    pushq %rsi
    pushfq
    popq %rax
    orq $0x202, %rax
    pushq %rax
    pushq $0x2b
    pushq %rdi
    iretq

.Luser_context_busy:
    movq $-1, %rax
    ret
.size nova_user_context_enter, . - nova_user_context_enter

.global nova_user_context_exit
.type nova_user_context_exit, @function
nova_user_context_exit:
    /* Called by int 0x80 on TSS.RSP0; return to the saved kernel caller. */
    movq nova_user_context_kernel_rsp(%rip), %r11
    testq %r11, %r11
    jz .Luser_context_exit_invalid
    movq $0, nova_user_context_kernel_rsp(%rip)
    movq %r11, %rsp

    movq nova_user_context_saved_rbx(%rip), %rbx
    movq nova_user_context_saved_rbp(%rip), %rbp
    movq nova_user_context_saved_r12(%rip), %r12
    movq nova_user_context_saved_r13(%rip), %r13
    movq nova_user_context_saved_r14(%rip), %r14
    movq nova_user_context_saved_r15(%rip), %r15
    movq nova_user_context_kernel_rflags(%rip), %r10
    pushq %r10
    popfq
    movq %rdi, %rax
    ret

.Luser_context_exit_invalid:
    cli
1:
    hlt
    jmp 1b
.size nova_user_context_exit, . - nova_user_context_exit

.section .note.GNU-stack,"",@progbits
