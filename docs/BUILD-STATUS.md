# Build status

## v1.3 periodic local APIC timer foundation

The local APIC timer is programmed with divide-by-16 and calibrated against five 100 Hz PIT tick intervals. Calibration synchronizes the APIC counter start to a PIT tick edge, reads the APIC current count after the reference interval, and derives the reload count for the requested frequency. The timer uses periodic mode and IDT vector 0x40.

The IDT has a dedicated timer stub. Its dispatch path increments a separate APIC tick counter and writes the local APIC EOI register. The existing PIC/PIT timer continues running as the reference and fallback. At boot, NOVA waits for two APIC timer interrupts with a bounded timeout; if delivery fails, it masks the APIC timer and keeps the PIT path active.

## Verification

Host tests cover the calibration arithmetic, zero/invalid inputs and overflow. QEMU Q35 BIOS CI must observe the local APIC timer boot marker after two delivered timer ticks. Existing ACPI/MADT, PCI, IOAPIC-all-masked, PAT/MMIO, PMM, VMM, heap, GDT/TSS/IST and page-fault injection checks remain mandatory.

## Scope not completed

The APIC timer is not device interrupt routing. No ISA source override is programmed, no IOAPIC route is unmasked, and no keyboard/network/storage device interrupt is delivered. IPI, SMP, PCIe ECAM, device drivers, storage/USB/input/display/network drivers, filesystems, userspace or desktop remain incomplete.

## Release discipline

Do not begin Oracle VirtualBox acceptance testing until every required item in `docs/RELEASE-GATE.md` has implementation and passing test evidence.
