# NOVA OS security roadmap

## Implemented in the current development milestones

- Freestanding x86_64 build with separate executable, read-only and writable linker segments.
- CPUID detection for NX, SMEP and SMAP capabilities.
- IDT, exception stubs, fatal exception reporting, legacy PIC remapping and PIT timer.
- Bitmap ownership tracking for physical frames, limited to usable Limine memory-map ranges.
- Zero-filled physical allocation; release validates HHDM pointers, region membership and allocation state, and rejects double frees.
- Initial four-level virtual mapper with EFER.NXE and CR0.WP enabled.
- New mapping API rejects W+X combinations and uses NX for non-executable mappings.
- Bounded kernel heap with 16-byte alignment, overflow-safe request rounding, invalid/double-free rejection and block coalescing.
- Host-side tests for range alignment, reserved metadata exclusion, frame ownership, zeroing, free/reuse, double-free rejection, canonical addresses, W^X policy and heap alignment overflow.

These changes improve memory-management foundations but do not constitute a hardened OS. Existing bootloader page tables have not been fully audited or normalized, and there is no process isolation, ring-3 boundary, guard-page policy, safe user-pointer handling, SMP synchronization or independent security review.

## Required before describing NOVA as hardened

1. GDT/TSS, IST-backed double-fault handling, detailed page-fault decoding and fault-injection tests.
2. Complete page-table lifecycle, address-space management, W^X audit of all mappings, guard pages and kernel heap hardening.
3. SMP-safe page allocator, heap and page-table locks, plus allocation failure/recovery tests.
4. Validate copy-on-user and system-call pointer checking before enabling user applications.
5. Enable SMEP/SMAP only after correct page-table and exception handling exists; validate behavior in QEMU and hardware.
6. Ring-3 userspace, syscall validation, process isolation, per-process address spaces and least-privilege capabilities.
7. Signed boot and update chain, key rotation, rollback protection and reproducible build verification.
8. Driver isolation where feasible; DMA/IOMMU policy; secure device discovery.
9. Filesystem permissions, safe mount defaults, package signatures and a security update process.
10. NIC drivers, network segmentation, a stateful firewall, TLS certificate validation and auditable policy rules.
11. Fuzzing, static analysis, sanitizers in host-side tests, fault injection and independent security review.

Do not store secrets or use this kernel for sensitive workloads.

## Terminal tools

Current: `sec audit`, `sec tools`, `sha256 TEXT`, `pmm` and `memory` (physical allocator statistics), `vmm` (current page-table and permission status), `heap` (kernel heap statistics), `netcheck` and `firewall` (readiness reports only).
