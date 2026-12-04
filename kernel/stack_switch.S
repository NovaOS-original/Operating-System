/* x86_64 SysV helper: invoke a C entry point on an already mapped stack. */
.section .text
.global nova_kstack_call_on_stack
.type nova_kstack_call_on_stack, @function
nova_kstack_call_on_stack:
    /* Entry ABI: RSP is 8 mod 16. Preserve RBX on the original stack. */
    pushq %rbx
    movq %rsp, %rbx

    /* RDI = exclusive, 16-byte-aligned stack top; RSI = entry; RDX = context. */
    movq %rdi, %rsp
    andq $-16, %rsp
    movq %rdx, %rdi
    call *%rsi

    /* A returning entry resumes on the original stack and returns normally. */
    movq %rbx, %rsp
    popq %rbx
    ret
.size nova_kstack_call_on_stack, . - nova_kstack_call_on_stack

.section .note.GNU-stack,"",@progbits
