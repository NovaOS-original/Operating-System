# Build status

## v1.1 local APIC and MMIO foundation

The VMM discovers memory-type entries from the active IA32_PAT MSR. It selects an explicit UC entry for MMIO and an optional WT entry for new mappings. Mapping flags are encoded into 4 KiB leaf PTE PAT/PWT/PCD bits; translation reports the effective type. If PAT is unsupported or no UC entry is available, APIC setup does not attempt an MMIO mapping.

The local APIC initializer requires CPUID APIC support, a valid MADT LAPIC base and a matching IA32_APIC_BASE MSR value. It also checks whether the same physical page already has a direct-map/HHDM alias and refuses an uncached mapping if that alias is mapped with another cache type. It rejects x2APIC mode for this milestone, enables the global APIC bit when necessary, maps one MMIO page using the verified UC PAT entry, checks the ID/version registers, enables the software APIC bit and selects vector 255 as the spurious vector. The IDT dispatch path ignores vector 255 without sending an EOI.

No IOAPIC redirection entries, APIC timer interrupts, IPIs or device IRQ routes are programmed. The existing legacy PIC/PIT tick remains in service.

## Verification

Host tests cover PAT memory-type lookup, mapping-flag policy and LAPIC base/SVR policy. QEMU BIOS CI must verify normal kernel startup, ACPI MADT and PCI discovery, and local APIC register access/enablement. Earlier PMM/VMM/heap/GDT/IST/page-fault regression tests remain mandatory.

## Scope not completed

No IOAPIC programming, APIC timer, SMP, PCIe ECAM, bridge resource allocation, storage/USB/input/display/network drivers, block layer, VFS/filesystem, userspace or desktop exists yet. The local APIC milestone is not a complete interrupt-controller or device-driver subsystem.

## Release discipline

Do not begin Oracle VirtualBox acceptance testing until every required release item in `docs/RELEASE-GATE.md` has implementation and passing test evidence.
