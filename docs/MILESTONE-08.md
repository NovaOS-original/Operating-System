# Milestone 08 — PS/2 keyboard IOAPIC interrupt

## Interrupt routing
- Resolve legacy ISA IRQ1 through the MADT interrupt-source override when present; otherwise use GSI 1.
- Reject duplicate or invalid IRQ1 override records and decode active-low/level-triggered flags.
- Prepare and verify the 8042 controller with IRQ1 generation disabled.
- Configure a fixed-delivery, physical-destination IOAPIC route to the current local APIC ID and vector 0x41.
- Write and verify the route while masked; unmask only this GSI after its ISR and device path are ready.
- Enable the 8042 IRQ1 bit only after the IOAPIC route is installed.
- Keep every other IOAPIC redirection entry masked.

## Interrupt handler and input
- Install a dedicated vector 0x41 IDT gate and ISR stub.
- Read exactly one pending keyboard data byte in interrupt context.
- Queue raw scan codes into a bounded ring buffer; count overflow and spurious IRQ conditions.
- Send local APIC EOI after servicing the keyboard interrupt.
- Translate Set-1 make codes in the main loop, including left/right shift and extended-prefix handling.
- Retain a polling fallback if controller or route initialization fails.

## Verification
- Host tests cover route field encoding, allowed vector range, polarity/trigger bits, masked initial state and Set-1 translation.
- QEMU Q35 boot checks that the keyboard route is successfully installed.
- QMP sends the keyboard shell command to the guest and checks that at least eight keyboard IRQs arrive with no queue overflows.
- Existing APIC timer, IOAPIC mask, ACPI/MADT, PCI, memory, heap, GDT/IST and page-fault regression checks remain mandatory.

## Not part of this milestone
No mouse, USB, storage, network or other device route is enabled. No PCI device interrupt, MSI/MSI-X, SMP/IPI, scheduler, userspace, filesystem or desktop is implemented.
