# Milestone 05 — Local APIC MMIO bring-up

## Memory type support

- Inspect the active IA32_PAT MSR only when CPUID reports PAT support.
- Locate an actual UC entry and optional WT entry.
- Encode memory-type indices using leaf PTE PAT/PWT/PCD bits for new 4 KiB mappings.
- Refuse UC mappings when the active PAT table has no UC entry.
- Reject local-APIC MMIO mapping when the physical page already has an HHDM alias without the same verified UC memory type.
- Expose effective cache attributes through the page-translation API.
- Host tests verify default PAT UC/WT selection and missing-type behavior.

## Local APIC bring-up

- Require CPUID APIC support and a valid ACPI MADT local-APIC address.
- Require the IA32_APIC_BASE physical address to match MADT.
- Reject active x2APIC mode in this xAPIC-only milestone.
- Enable the global APIC bit if it was not already enabled.
- Map the APIC register page using a verified UC PAT entry and supervisor-only writable/NX permissions.
- Verify the mapping translation and effective UC/W permissions before MMIO access.
- Read the APIC version and ID registers, enable the software APIC bit and select vector 255 as the spurious vector.
- Treat vector 255 as spurious and do not send an EOI for it.
- Do not configure IOAPIC redirection, LVT timer, IPIs, or device interrupts.

## Verification

- Host tests for PAT memory-type selection, LAPIC address validation and spurious-vector register update.
- Existing SHA-256, PMM, VMM, heap, GDT and ACPI/PCI tests remain required.
- QEMU Q35 BIOS boot must report local APIC MMIO enablement in addition to the prior boot markers.
- Existing page-fault injection and IST3/CR2 diagnostics remain mandatory.

## Not part of this milestone

IOAPIC setup, interrupt-source override programming, APIC timer, SMP, PCIe ECAM, device drivers, storage, VFS/filesystems, USB, network and desktop are not implemented by this milestone.
