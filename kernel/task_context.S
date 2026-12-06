/* First Ring-3 task entry and return to the suspended kernel test caller. */
.section .bss
.balign 8
nova_task_context_saved_kernel_rsp: .quad 0
nova_task_context_saved_rbx: .quad 0
nova_task_context_saved_rbp: .quad 0
nova_task_context_saved_r12: .quad 0
nova_task_context_saved_r13: .quad 0
nova_task_context_saved_r14: .quad 0
nova_task_context_saved_r15: .quad 0
.section .text
.global nova_task_context_enter_frame
.type nova_task_context_enter_frame, @function
nova_task_context_enter_frame:
    cmpq $0, nova_task_context_saved_kernel_rsp(%rip)
    jne .Ltask_context_busy
    movq %rsp, nova_task_context_saved_kernel_rsp(%rip)
    movq %rbx, nova_task_context_saved_rbx(%rip)
    movq %rbp, nova_task_context_saved_rbp(%rip)
    movq %r12, nova_task_context_saved_r12(%rip)
    movq %r13, nova_task_context_saved_r13(%rip)
    movq %r14, nova_task_context_saved_r14(%rip)
    movq %r15, nova_task_context_saved_r15(%rip)
    movq %rdi, %rsp
    testb $3, 144(%rsp)
    jz .Ltask_kernel_data
    movw $0x33, %ax
    jmp .Ltask_data_ready
.Ltask_kernel_data:
    movw $0x10, %ax
.Ltask_data_ready:
    movw %ax, %ds
    movw %ax, %es
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rsi
    popq %rdi
    popq %rbp
    popq %rdx
    popq %rcx
    popq %rbx
    popq %rax
    addq $16, %rsp
    iretq
.Ltask_context_busy:
    movq $-1, %rax
    ret
.size nova_task_context_enter_frame, . - nova_task_context_enter_frame
.global nova_task_context_return_to_kernel
.type nova_task_context_return_to_kernel, @function
nova_task_context_return_to_kernel:
    movq nova_task_context_saved_kernel_rsp(%rip), %r11
    testq %r11, %r11
    jz .Ltask_context_return_invalid
    movq $0, nova_task_context_saved_kernel_rsp(%rip)
    movq %r11, %rsp
    movq nova_task_context_saved_rbx(%rip), %rbx
    movq nova_task_context_saved_rbp(%rip), %rbp
    movq nova_task_context_saved_r12(%rip), %r12
    movq nova_task_context_saved_r13(%rip), %r13
    movq nova_task_context_saved_r14(%rip), %r14
    movq nova_task_context_saved_r15(%rip), %r15
    xorl %eax, %eax
    ret
.Ltask_context_return_invalid:
    cli
1:  hlt
    jmp 1b
.size nova_task_context_return_to_kernel, . - nova_task_context_return_to_kernel
.section .note.GNU-stack,"",@progbits
