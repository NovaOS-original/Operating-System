# NOVA OS security roadmap

## Implemented in this development milestone

- Compile as freestanding code with stack protector/runtime assumptions disabled only where required by the current no-libc kernel environment.
- Keep the linker segments distinct for requests, executable text, read-only data and writable data.
- Detect CPU security capabilities (NX, SMEP, SMAP) but report them as CPU capabilities, not as protections already enabled.
- Provide SHA-256 for manually supplied text to support basic integrity exercises.
- Provide an early-boot audit that explicitly reports missing security subsystems.\n- Install an IDT and fatal exception handler; remap the legacy PIC and run a timer IRQ. These are reliability foundations, not isolation controls.

## Required before describing NOVA as hardened

1. Complete exception handling, page-fault decoding, double-fault IST stack, interrupt-controller hardening and fault-injection tests.
2. Physical/virtual memory management with W^X mappings, NX enforcement, guard pages and strict bounds checks.
3. Enable SMEP/SMAP only after correct page-table and fault handling exists; validate behavior in QEMU and hardware.
4. Ring 3 userspace, syscall validation, process isolation, per-process address spaces and least-privilege capabilities.
5. Signed boot and update chain, key rotation, rollback protection and reproducible build verification.
6. Driver isolation where feasible; DMA/IOMMU policy; secure device discovery.
7. Filesystem permissions, safe mount defaults, package signatures and a security update process.
8. Network segmentation, a stateful firewall, TLS certificate validation and auditable policy rules.
9. Fuzzing, static analysis, sanitizers in host-side tests, fault injection and independent security review.

The present kernel is an early development system. It has no userspace isolation, network stack, active firewall, package manager or verified secure-boot measurement. Do not store secrets or use it for sensitive workloads.

## Terminal tools

Current: `sec audit`, `sec tools`, `sha256 TEXT`, `netcheck`, `firewall` (readiness reports only).

Future defensive tools: signed-file verification, package provenance checks, local integrity inventory, process and permission audit, firewall rule inspection, DNS/TLS diagnostics, packet capture with user consent, and security event logs. Offensive scanning/exploitation features are outside the initial trusted base.
