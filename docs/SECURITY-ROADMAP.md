# NOVA OS security roadmap

## Implemented in the current development milestones

- Freestanding x86_64 build with separate executable, read-only and writable linker segments.
- CPUID detection for NX, SMEP and SMAP capabilities.
- Kernel GDT, 64-bit TSS and IDT with dedicated IST stacks for double faults, NMIs and page faults.
- Page-fault diagnostics decode CR2 and common x86 page-fault error bits; QEMU deliberately triggers a page fault to test the IST3 path.
- Fatal exception reporting, legacy PIC remapping and PIT timer.
- Bitmap ownership tracking for physical frames, limited to usable Limine memory-map ranges; invalid and double frees are rejected.
- Initial four-level virtual mapper with EFER.NXE and CR0.WP enabled.
- New mapping API rejects W+X combinations and uses NX for non-executable mappings.
- Bounded kernel heap with 16-byte alignment, overflow-safe request rounding, invalid/double-free rejection and block coalescing.

These changes improve fault containment and memory-management foundations but do not constitute a hardened OS. There is no ring-3 boundary, process isolation, APIC/SMP synchronization, complete page-table audit, guard-page policy, safe user-pointer handling or independent security review. The double-fault IST path is installed but does not yet have a deliberate double-fault injection test.

## Required before describing NOVA as hardened

1. Dedicated double-fault and broader exception/fault-injection tests, GDT/TSS/IST audit and complete page-fault recovery/diagnostics.
2. APIC/IOAPIC, SMP-safe interrupt routing, PMM/heap/page-table locks and per-CPU stacks.
3. Complete page-table lifecycle, address-space management, W^X audit of all mappings, guard pages and kernel heap hardening.
4. Validate copy-on-user and system-call pointer checking before enabling user applications.
5. Enable SMEP/SMAP only after correct page-table and exception handling exists; validate behavior in QEMU and hardware.
6. Ring-3 userspace, syscall validation, process isolation, per-process address spaces and least-privilege capabilities.
7. Signed boot and update chain, key rotation, rollback protection and reproducible build verification.
8. Driver isolation where feasible; DMA/IOMMU policy; secure device discovery.
9. Filesystem permissions, safe mount defaults, package signatures and a security update process.
10. NIC drivers, network segmentation, a stateful firewall, TLS certificate validation and auditable policy rules.
11. Fuzzing, static analysis, sanitizers in host-side tests and independent security review.

Do not store secrets or use this kernel for sensitive workloads.

## Terminal tools

Current: `sec audit`, `sec tools`, `sha256 TEXT`, `pmm` and `memory` (physical allocator statistics), `vmm` (current page-table and permission status), `heap` (kernel heap statistics), `netcheck` and `firewall` (readiness reports only).
