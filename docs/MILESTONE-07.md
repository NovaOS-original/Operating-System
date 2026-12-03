# Milestone 07 — PIT-calibrated local APIC timer

## Calibration and timer programming
- Keep the existing 100 Hz PIT reference and PIC IRQ0 fallback active.
- Synchronize the APIC timer counter start to a PIT tick edge.
- Measure the xAPIC current-count decrement over five PIT intervals.
- Derive the APIC periodic initial count for the requested frequency with overflow and zero-input checks.
- Program divide-by-16, periodic LVT timer mode and dedicated IDT vector 0x40.
- Leave IOAPIC routes masked and do not enable a device interrupt.

## Interrupt dispatch
- Install an ISR stub and IDT gate for vector 0x40.
- Increment a dedicated APIC timer tick counter.
- Write the local APIC EOI register for each APIC timer tick.
- Keep the separate spurious vector 0xff behavior unchanged (no EOI).
- Provide a safe stop operation which masks the timer if delivery verification fails.

## Verification
- Host tests for calibration arithmetic, invalid inputs and 32-bit reload overflow.
- QEMU Q35 BIOS boot must observe two delivered 100 Hz APIC timer interrupts after calibration.
- PIT fallback must continue operating throughout APIC calibration and boot verification.
- Existing ACPI/MADT, PCI, IOAPIC-all-masked, PAT/MMIO, PMM, VMM, heap, GDT/TSS/IST and page-fault injection checks remain mandatory.

## Not part of this milestone
No IOAPIC device route is unmasked, no ISA interrupt-source override is programmed, and no keyboard, network or storage interrupt is delivered. IPI/SMP, PCIe ECAM, device drivers, filesystems, userspace, application compatibility and desktop remain separate work.
