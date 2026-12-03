# Milestone 06 — IOAPIC discovery and masked-route initialization

## ACPI MADT records
- Decode and retain bounded IOAPIC ID, physical address and GSI base records.
- Decode and retain bounded ISA interrupt-source overrides.
- Validate MADT signature, checksum, overall length and every known record length.
- Reject initialization if IOAPIC or override records were truncated or malformed.

## IOAPIC MMIO and route-table checks
- Require successful local xAPIC initialization.
- Reject misaligned/invalid physical addresses, unsafe HHDM cache aliases or missing UC PAT support.
- Map each controller supervisor-only, writable, NX and UC.
- Verify MMIO translation, hardware ID and version.
- Bound the redirection-table count to register indices representable by IOREGSEL.
- Validate GSI arithmetic and reject overlapping controller ranges.
- Set the mask bit on every available redirection entry, preserving its other low/high route fields, then verify masked readback.
- Leave all routes masked; do not enable a timer, keyboard or other device interrupt.

## Verification
- Host ACPI tests cover MADT IOAPIC and ISA-override parsing, malformed record lengths and checksums.
- Host IOAPIC tests cover controller version, GSI overflow/overlap, index conversion, mask-bit setting and ISA override flag validation.
- QEMU Q35 BIOS boot must observe ACPI MADT, successful local xAPIC, and the IOAPIC all-routes-masked marker.
- Existing SHA-256, PMM, VMM/PAT, heap, GDT/TSS/IST and page-fault injection tests remain mandatory.

## Not part of this milestone
APIC timer, actual interrupt delivery, EOI routing, programming ISA override redirection destinations, IPI/SMP, PCIe ECAM, device drivers, storage, VFS/filesystems, USB/network stacks, ring-3 applications and desktop are not implemented.
