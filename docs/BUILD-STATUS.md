# Build status

## v1.2 IOAPIC discovery and masked-routing foundation

The ACPI MADT decoder now retains bounded IOAPIC records (hardware ID, physical MMIO address and GSI base) and ISA interrupt-source overrides. It validates entry lengths, the table checksum, and supported fields before publishing the topology. If record or override arrays are truncated, IOAPIC initialization fails closed.

For each controller, the kernel checks the xAPIC is ready, the physical address is aligned and within the xAPIC MMIO range, no conflicting HHDM cache alias exists, and the page mapper can supply a verified UC mapping. It reads the IOAPIC ID and version, validates the redirection count and GSI range, and rejects overlapping GSI ranges.

After validating all controllers, NOVA sets the mask bit in every redirection entry. It preserves existing vector, delivery and destination fields, verifies the masked bit and high-word readback, and does not unmask any route. The 8259 PIC/PIT remains the active timer path. ISA source override flags are decoded/validated only; they are not yet applied to IOAPIC routes.

## Verification

Host tests cover ACPI RSDP/SDT and MADT checksums/bounds, MADT IOAPIC/override decoding, IOAPIC version/GSI range overlap, register-mask encoding and ISA override validation. QEMU Q35 BIOS CI must report successful local xAPIC initialization and that all available IOAPIC redirection entries are masked. Existing SHA-256, PMM, VMM/PAT, heap, GDT/TSS/IST and page-fault tests remain mandatory.

## Scope not completed

No unmasked device IRQ, APIC timer, interrupt-source override programming, IPI, SMP, PCIe ECAM, bridge resource allocation, storage/USB/input/display/network drivers, block layer, VFS/filesystem, userspace or desktop exists yet. This milestone does not make NOVA a complete interrupt-controller or device-driver subsystem.

## Release discipline

Do not begin Oracle VirtualBox acceptance testing until every required item in `docs/RELEASE-GATE.md` has implementation and passing test evidence.
