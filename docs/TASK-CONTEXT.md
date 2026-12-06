# NOVA OS task-context contract (x86_64)

This document defines the state that a future cooperative context switch must
save and validate. It does not claim that register switching or concurrent
Ring-3 execution is implemented yet.

## Saved frame

The common interrupt entry in `kernel/interrupts.S` pushes the general-purpose
registers before calling `nova_interrupt_dispatch`. The dispatcher returns the
frame pointer that the assembly epilogue restores; current paths return the
same frame, while a future scheduler may select another validated frame. For an interrupt that
originated in CPL3, `struct nova_interrupt_frame` is 22 64-bit words
(176 bytes), in this order:

| Offset | Field |
| ---: | --- |
| 0 | R15 |
| 8 | R14 |
| 16 | R13 |
| 24 | R12 |
| 32 | R11 |
| 40 | R10 |
| 48 | R9 |
| 56 | R8 |
| 64 | RSI |
| 72 | RDI |
| 80 | RBP |
| 88 | RDX |
| 96 | RCX |
| 104 | RBX |
| 112 | RAX |
| 120 | Vector |
| 128 | Error code |
| 136 | RIP |
| 144 | CS |
| 152 | RFLAGS |
| 160 | User RSP |
| 168 | User SS |

The first 15 words preserve all general-purpose registers, including the
callee-saved SysV registers RBX, RBP and R12-R15. The IRET state contains the
instruction pointer, privilege selector, flags, and user stack. The final two
words are present for a privilege transition from CPL3 to CPL0.

## Constructing a first task frame

`nova_task_context_initialize` builds a first-return frame at
`kernel_stack_top - sizeof(struct nova_interrupt_frame)`. It clears all
general-purpose register values, sets the NOVA DPL3 code/data selectors, sets
RFLAGS to the fixed bit plus IF, and starts the context in READY state. The
caller owns the mapping and must ensure the supplied frame pointer refers to
the writable kernel-stack memory represented by the supplied virtual address.
The function does not map pages, allocate a stack, activate CR3, change TSS.RSP0
or enter user mode.

## Cooperative task-state transitions

The task-context policy provides three host-testable operations. A READY context
can become RUNNING only after its saved frame is validated. A RUNNING context
can capture a new READY frame only from the voluntary DPL3 `int 0x80` yield
vector (128); rejected frames leave the original context unchanged. A RUNNING
context can become EXITED or FAULTED only after its final saved frame validates,
and the saved-frame pointer is cleared so a terminal task cannot be resumed.
These are metadata transitions; they do not perform a CPU switch or reclaim
resources.

`nova_task_context_schedule_next` adds a bounded round-robin selector over
validated READY context descriptors. It refuses to choose a second context while
any descriptor remains RUNNING, skips malformed READY frames without changing
them, and marks exactly one selected descriptor RUNNING. The caller must
serialize this policy (the current design keeps interrupts disabled around
scheduler-critical state). The selector returns metadata only; runtime code performs the handoff. The
cooperative test scheduler disables maskable interrupts while modifying
scheduler state, then updates TSS.RSP0 and activates the selected registered
address-space root before the ISR epilogue restores that task's frame. The
single-CPU implementation never runs two tasks concurrently.

## Task metadata

`struct nova_task_context` associates the saved frame with:

- the address-space root that must be loaded before returning to the task;
- the bottom and exclusive top of that task's private guarded kernel stack;
- a non-zero generation used to reject stale task-slot reuse;
- a READY or RUNNING lifecycle state.

The private kernel stack top is also the value that must be installed in
TSS.RSP0 before the task resumes in Ring 3. The frame remains on that task's
own stack; a scheduler must not retain a pointer into a different task's
kernel stack.

## Validation policy

The host-tested policy accepts a context only when:

- the complete 176-byte frame fits inside a page-aligned, upper-half canonical
  kernel stack and its start is 16-byte aligned;
- the CR3 root is non-zero, page-aligned and within the supported 52-bit
  physical-address field;
- the saved selectors are the NOVA DPL3 code/data selectors;
- RIP and RSP lie within the reserved user virtual aperture;
- RFLAGS has its fixed bit and IF set, while IOPL, NT, VM, DF and reserved
  flag bits are clear;
- the context has a non-zero generation and is READY or RUNNING.

This check is a policy guard, not a substitute for page-table permission
checks. The scheduler must still validate that the saved RIP and user RSP are
mapped with the correct user permissions in the context's address space.

## Runtime test and remaining limitations

The kernel now runs two separate Ring-3 test tasks in deterministic
round-robin order. Each task owns a distinct cloned user address space and a
separate guarded supervisor kernel stack. The DPL3 `int 0x80` yield syscall
captures the current frame, changes the task back to READY, selects the next
validated frame, updates TSS.RSP0 and activates the next registered CR3 before
the common ISR epilogue restores it. Task exit is terminal and the test
returns to its suspended kernel caller only after both tasks have exited.
Kernel-stack and user-region resources are reclaimed after the scheduler has
returned to the kernel root.

This test is cooperative, single-CPU and deterministic. It does not implement
preemption, SMP, per-CPU scheduler state, blocking waits, independently owned
stdin queues, general process loading, filesystem-backed applications,
dynamic linking, or production-grade fault isolation. The cooperative QEMU
test exercises stdout, yield, CR3/TSS.RSP0 switching and clean task exit. User
fault containment for the multi-task case remains a follow-up validation target.
