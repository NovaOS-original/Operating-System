# NOVA OS security roadmap

## Implemented in the current development milestones

- Freestanding x86_64 build with separate executable, read-only and writable linker segments.
- Kernel GDT, 64-bit TSS, IDT and IST stacks for double faults, NMIs and page faults.
- Page-fault CR2/cause diagnostics and QEMU IST3 fault injection.
- Bitmap ownership tracking for physical frames, restricted to usable Limine memory-map ranges; invalid and double frees are rejected.
- Four-level virtual mapper with EFER.NXE and CR0.WP enabled; new mappings reject W+X.
- Active IA32_PAT inspection and explicit UC/WT entry selection for new mappings; MMIO setup is rejected when no UC entry is available or a conflicting mapped HHDM alias exists.
- Bounded kernel heap with alignment, coalescing, growth and invalid/double-free rejection.
- ACPI table reads through temporary read-only, NX mappings with checksum/bounds validation.
- Read-only PCI configuration-space discovery; the scanner does not configure BARs or enable bus mastering.
- Local xAPIC software enablement with verified UC memory mapping and a dedicated spurious vector handler.
- IOAPIC controller discovery through UC MMIO mappings, range validation, and a verified mask bit on all supported redirection entries; no device route is unmasked.
- PIT-calibrated local APIC periodic timer with a dedicated vector and local EOI path; IOAPIC device interrupts remain masked.

These are foundations, not a hardened security model. All bootloader-provided mappings have not been audited for W^X. SMEP/SMAP are detected but remain disabled. There is no ring-3 boundary, process isolation, device interrupt delivery, APIC IPI/SMP synchronization, DMA isolation policy, active firewall or independent security review.

## Required before describing NOVA as hardened

1. Dedicated double-fault and broader exception/fault-injection tests.
2. Carefully selected device IRQ routing, interrupt-source override programming, SMP-safe interrupt routing, PMM/heap/page-table locks and per-CPU stacks.
3. Complete page-table lifecycle, address-space management, W^X audit of all mappings, guard pages and kernel heap hardening.
4. DMA/IOMMU isolation before enabling bus mastering or DMA-capable drivers.
5. Validate copy-on-user and system-call pointer checking before enabling user applications.
6. Ring-3 userspace, syscall validation, process isolation, per-process address spaces and least-privilege capabilities.
7. Signed boot and update chain, key rotation, rollback protection and reproducible build verification.
8. Driver isolation where feasible and secure device discovery.
9. Filesystem permissions, safe mount defaults, package signatures and a security update process.
10. NIC drivers, network segmentation, stateful firewall, TLS certificate validation and auditable policy rules.
11. Fuzzing, static analysis, sanitizers in host-side tests and independent security review.

Do not store secrets or use this kernel for sensitive workloads.

## Terminal tools

Current: `sec audit`, `sec tools`, `sha256 TEXT`, `pmm`, `vmm`, `heap`, `acpi`, `pci`, `lapic` (local APIC and timer status) and `ioapic` (controller status and masked-route counts). `netcheck` and `firewall` remain readiness reports only.
