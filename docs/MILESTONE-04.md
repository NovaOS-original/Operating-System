# Milestone 04 — ACPI and PCI discovery

## ACPI

- Use the Limine RSDP request. Under base revision 3 the RSDP address is physical.
- Temporarily map physical ACPI pages as read-only and NX through NOVA's current page mapper; do not assume those regions are in the base-revision-3 HHDM.
- Validate the RSDP signature, legacy checksum and extended checksum/length.
- Select a validated XSDT when available, otherwise use RSDT.
- Validate root and referenced SDT header lengths and checksums before parsing.
- Inspect MADT local APIC, IOAPIC, interrupt source override and local-APIC-address override entries.
- Report FADT, HPET and MCFG presence.

## PCI

- Read PCI config mechanism #1 through 0xCF8/0xCFC.
- Enumerate 256 buses, 32 devices per bus and the functions indicated by the function-zero multifunction bit.
- Record BDF, vendor/device IDs, class/subclass/programming interface and basic command/status metadata.
- Retain at most 32 records for the terminal while keeping a full total count.
- The scanner is read-only. It does not assign BARs, enable bus mastering, configure bridges or load drivers.

## Verification

- Host ACPI checksum and length-bound tests.
- Host PCI identity/class/multifunction decoding tests.
- QEMU Q35 BIOS boot must report a valid ACPI root with MADT and one or more PCI device functions.

## Not part of this milestone

ACPI AML, APIC/IOAPIC setup, PCIe ECAM, PCI bridge/resource allocation, device drivers, storage, VFS/filesystems, USB, input/display/audio drivers and network stack remain separate milestones.
