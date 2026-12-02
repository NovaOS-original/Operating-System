# Milestone 07 — GDT, TSS, IST and page-fault diagnostics

## Implementation

- Dedicated x86_64 GDT with null, ring-0 64-bit code, ring-0 data and 64-bit TSS descriptors.
- RSP0 initialized to the top of the kernel boot stack.
- Separate 16 KiB TSS IST stacks for double fault (IST1), NMI (IST2) and page fault (IST3).
- IDT gates 8, 2 and 14 use their matching IST indexes.
- GDT loader reloads CS, DS, ES, SS, FS and GS, loads TR and loads the new IDT before NMI delivery is restored.
- Verify CS selector, TR selector and loaded IDTR base/limit.
- Page-fault diagnostics read CR2 and decode present/protection, write/read, user/supervisor, reserved-bit, instruction-fetch, protection-key and shadow-stack flags.
- QEMU fault-injection build deliberately accesses an unmapped canonical virtual address and checks IST3/CR2/cause output.
- Host tests validate the 64-bit TSS descriptor layout and IST index assignment.

## Deliberate limitations

- Ring 3 and user process transitions are not enabled.
- RSP0 is configured for the single kernel stack; there is no scheduler or per-thread kernel stack lifecycle.
- APIC/IOAPIC and SMP are not implemented.
- Double-fault IST is installed, but deliberate double-fault injection is still pending.
- IST stacks have no guard pages or canaries.
