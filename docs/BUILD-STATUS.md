# Build status

## v0.6 virtual-memory development milestone

The v0.6 branch adds a four-level x86_64 page-table mapper on the currently active CR3. It supports mapping, translating and unmapping 4 KiB pages, local TLB invalidation, 48-bit canonical-address validation, EFER.NXE and CR0.WP enablement, and rejection of writable+executable flag combinations for newly created mappings.

Host tests cover canonical-address boundaries and mapping-flag policy. CI must compile/link the kernel and hybrid ISO, run SHA-256/PMM/VMM policy tests, then boot QEMU and observe a mapping probe that writes a value, verifies its translated physical address and effective permissions, unmaps it and confirms the translation disappears.

This is not yet a full virtual-memory subsystem. It does not support address-space lifecycle, page reclamation, page-table freeing, protection replacement, guard pages, heap allocation, global W^X auditing or user-mode process isolation.

## Release discipline

Do not begin Oracle VirtualBox acceptance testing until every required release item in `docs/RELEASE-GATE.md` has implementation and passing test evidence. A successful compile is not a boot test. A QEMU test is not a physical-device test. A VirtualBox test on one host is not proof of support for every processor.
