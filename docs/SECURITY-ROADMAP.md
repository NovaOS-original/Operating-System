# NOVA OS security roadmap

## Implemented in the current development milestones

- Freestanding x86_64 build with separate executable, read-only and writable linker segments.
- CPUID detection for NX, SMEP and SMAP capabilities; capabilities are reported but not falsely described as enabled protections.
- IDT, exception stubs, fatal exception reporting, legacy PIC remapping and PIT timer.
- Physical page allocator that admits only Limine memory-map entries marked USABLE, skips physical page zero and zeroes returned frames.
- Host-side checks for memory-range alignment and integer overflow.
- SHA-256 for manually supplied text and an early-boot security audit.

These are foundations, not a hardened security model. There is no ring-3 isolation, no virtual-memory permission enforcement, and no process sandbox yet.

## Required before describing NOVA as hardened

1. GDT/TSS, IST-backed double-fault handling, detailed page-fault decoding and fault-injection tests.
2. Physical memory release tracking, virtual-memory management, W^X, NX enforcement, guard pages and strict bounds checks.
3. Enable SMEP/SMAP only after correct page-table and exception handling exists; validate behavior in QEMU and hardware.
4. Ring-3 userspace, syscall validation, process isolation, per-process address spaces and least-privilege capabilities.
5. Signed boot and update chain, key rotation, rollback protection and reproducible build verification.
6. Driver isolation where feasible; DMA/IOMMU policy; secure device discovery.
7. Filesystem permissions, safe mount defaults, package signatures and a security update process.
8. NIC drivers, network segmentation, a stateful firewall, TLS certificate validation and auditable policy rules.
9. Fuzzing, static analysis, sanitizers in host-side tests, fault injection and independent security review.

Do not store secrets or use this kernel for sensitive workloads.

## Terminal tools

Current: `sec audit`, `sec tools`, `sha256 TEXT`, `pmm` and `memory` (physical allocator statistics), `netcheck` and `firewall` (readiness reports only).

Future defensive tools include signed-file verification, package provenance checks, local integrity inventory, process and permission audit, firewall rule inspection, DNS/TLS diagnostics, packet capture with user consent and security event logs.
