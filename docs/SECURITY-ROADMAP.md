# NOVA OS security roadmap

## Implemented in the current development milestones

- Freestanding x86_64 build with separate executable, read-only and writable linker segments.
- CPUID detection for NX, SMEP and SMAP capabilities.
- IDT, exception stubs, fatal exception reporting, legacy PIC remapping and PIT timer.
- Physical page allocator limited to usable Limine memory-map ranges; returned frames are zeroed.
- Initial four-level virtual mapper with EFER.NXE and CR0.WP enabled.
- New mapping API rejects W+X combinations and uses NX for non-executable mappings.
- Host-side tests for canonical virtual addresses and W^X policy.

These changes improve memory-permission foundations but do not constitute a hardened OS. Existing bootloader page tables have not been fully audited or normalized, and there is no process isolation, ring-3 boundary, guard-page policy, safe user-pointer handling or independent security review.

## Required before describing NOVA as hardened

1. GDT/TSS, IST-backed double-fault handling, detailed page-fault decoding and fault-injection tests.
2. Complete page-frame lifecycle, virtual-address-space management, W^X audit of all mappings, guard pages and kernel heap hardening.
3. Validate copy-on-user and system-call pointer checking before enabling user applications.
4. Enable SMEP/SMAP only after correct page-table and exception handling exists; validate behavior in QEMU and hardware.
5. Ring-3 userspace, syscall validation, process isolation, per-process address spaces and least-privilege capabilities.
6. Signed boot and update chain, key rotation, rollback protection and reproducible build verification.
7. Driver isolation where feasible; DMA/IOMMU policy; secure device discovery.
8. Filesystem permissions, safe mount defaults, package signatures and a security update process.
9. NIC drivers, network segmentation, a stateful firewall, TLS certificate validation and auditable policy rules.
10. Fuzzing, static analysis, sanitizers in host-side tests, fault injection and independent security review.

Do not store secrets or use this kernel for sensitive workloads.

## Terminal tools

Current: `sec audit`, `sec tools`, `sha256 TEXT`, `pmm` and `memory` (physical allocator statistics), `vmm` (current page-table and permission status), `netcheck` and `firewall` (readiness reports only).
