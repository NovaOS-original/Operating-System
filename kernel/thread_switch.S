/* x86_64 cooperative kernel-thread context switch (SysV ABI). */
.section .text
.global nova_arch_context_switch
.type nova_arch_context_switch, @function
nova_arch_context_switch:
    /* Preserve callee-saved state on the outgoing thread's current stack. */
    pushq %rbp
    pushq %rbx
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    movq %rsp, (%rdi)

    /* Restore another thread's saved frame. */
    movq %rsi, %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbx
    popq %rbp
    ret
.size nova_arch_context_switch, . - nova_arch_context_switch

.global nova_arch_thread_bootstrap
.type nova_arch_thread_bootstrap, @function
.extern nova_thread_validate_active_stack
.extern nova_thread_exit
nova_arch_thread_bootstrap:
    /*
     * The prepared frame enters here with R12=entry, R13=argument and RSP
     * 8 mod 16. Align before calls; both helpers preserve R12/R13 by ABI.
     */
    subq $8, %rsp
    call nova_thread_validate_active_stack
    movq %r13, %rdi
    call *%r12
    call nova_thread_exit
1:
    cli
    hlt
    jmp 1b
.size nova_arch_thread_bootstrap, . - nova_arch_thread_bootstrap

.section .note.GNU-stack,"",@progbits
