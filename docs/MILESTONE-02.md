# Milestone 02 — IDT, exceptions and timer

## Implementation in v0.4 development

- The kernel installs a 256-entry IDT using the currently active code segment selector.
- Assembly stubs normalize CPU exception and legacy PIC IRQ stack frames.
- CPU exceptions outside the supported IRQ range print vector, error code and instruction pointer to COM1, then stop the system.
- The 8259 master/slave PICs are remapped to vectors 0x20/0x28.
- Only IRQ0 is enabled; all other legacy lines remain masked until their drivers and handlers exist.
- PIT channel 0 is programmed to approximately 100 Hz.
- The shell exposes `uptime`, backed by the timer tick counter.
- Boot waits until at least two actual timer interrupts arrive before printing the timer-verification line.

## Verification required

- Host SHA-256 test vectors pass.
- Freestanding x86_64 C and assembly compile with warnings treated as errors.
- Linker emits an ELF64 x86_64 kernel without unresolved symbols.
- QEMU BIOS smoke test observes both the NOVA v0.4 banner and timer-verification marker.
- Later tests must deliberately trigger selected exceptions in a disposable QEMU guest and verify the diagnostic path.

## Not included yet

- GDT/TSS setup and ring-3 interrupt stacks.
- IST-backed double-fault handling.
- Local APIC/IOAPIC routing, SMP and per-CPU timer support.
- Complete page-fault decoding and recovery.
- Physical page allocator and virtual-memory manager.

A passing QEMU test is not a claim that these unfinished features are available or that VirtualBox acceptance is ready.
