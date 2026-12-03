# Build status

## v1.0 ACPI/PCI discovery milestone

The kernel requests the Limine RSDP response. With the project's current base revision 3, the returned RSDP address is physical; ACPI tables are not assumed to be present in the HHDM. NOVA maps each source page into a temporary read-only, NX virtual slot, copies it, then removes the mapping.

The ACPI parser validates RSDP checksums and length, selects XSDT when a valid extended RSDP is available or falls back to RSDT, validates table headers/checksums and inspects MADT entries for enabled local APICs, IOAPICs and interrupt-source overrides. FADT, HPET and MCFG table presence is reported.

The PCI enumerator performs read-only configuration mechanism #1 accesses across 256 buses, records BDF/vendor/device/class information and retains up to 32 device records for shell output. It does not configure resources or initialize devices.

Host CI adds RSDP/SDT checksum and bounds tests plus PCI configuration decoding tests. QEMU BIOS CI must observe a validated ACPI MADT and at least one enumerated PCI function.

## Scope not completed

No AML interpreter, APIC/IOAPIC programming, PCIe ECAM, bridge resource allocation, DMA policy, storage/USB/input/display/network drivers, block layer or filesystem exists yet. The discovery milestone is not a device-driver milestone.

## Release discipline

Do not begin Oracle VirtualBox acceptance testing until every required release item in `docs/RELEASE-GATE.md` has implementation and passing test evidence. A successful compile is not a boot test. A QEMU test is not a physical-device test.
