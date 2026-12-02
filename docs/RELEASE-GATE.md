# NOVA OS release gate — before Oracle VirtualBox testing

Oracle VirtualBox is an acceptance environment, not a substitute for implementing the OS. Do not declare a test-ready release until the following scope is met and CI evidence is attached.

## Platform and boot
- [ ] Document the exact supported x86_64 CPU baseline and required extensions.
- [ ] Complete separate architecture ports and CI for any additional promised target (AArch64, RISC-V 64, etc.). Do not advertise "all processors".
- [ ] Verify BIOS and UEFI boot paths; recovery and panic behavior must be deterministic.
- [ ] Complete GDT/TSS, IDT, APIC/IOAPIC, SMP and per-CPU interrupt stacks.

## Memory and reliability
- [x] Physical page allocator with reserved-range safety, ownership bitmap, release and double-free tests.
- [ ] Virtual-memory manager with permission enforcement, NX and W^X.
- [ ] Kernel heap, allocation-failure behavior, guard pages and fuzz/property tests.
- [ ] Page-fault and double-fault diagnostics; interrupt/fault injection tests.

## OS services
- [ ] ACPI/PCI discovery and stable drivers for required storage, USB, keyboard, pointer, display and audio devices.
- [ ] VFS, read/write filesystem, mount policy, file permissions and crash-safe behavior.
- [ ] Ring-3 userspace, syscall ABI, scheduler, processes, threads and isolation.
- [ ] Init/service manager, user accounts, login/session handling and persistent configuration.

## Networking and security
- [ ] NIC drivers, TCP/IP, DNS and TLS certificate verification.
- [ ] Active stateful firewall with deny-by-default policy and test coverage.
- [ ] Signed packages/updates, secure update and rollback policy, audit logs.
- [ ] Security review, static analysis, fuzzing and negative tests.

## Compatibility
- [ ] Native NOVA application format/ABI documented and supported.
- [ ] Linux ELF compatibility subset and documented supported syscall/API coverage.
- [ ] Windows PE/Win32 compatibility layer or a working, isolated Windows VM workflow.
- [ ] macOS/Mach-O support explicitly scoped; proprietary Apple frameworks and licensing constraints must be respected. Do not promise arbitrary macOS apps.
- [ ] Unsupported binaries are rejected safely, not executed based on extension alone.

## Desktop and usability
- [ ] Compositor/window manager, reliable graphics and input drivers.
- [ ] Settings, file manager, terminal, accessibility and crash recovery.
- [ ] Installer, boot entries, persistent updates, recovery path and user documentation.

## Automated and manual test evidence
- [ ] Host-side unit/integration tests for memory, VFS, parsers, syscall validation and crypto.
- [ ] QEMU BIOS and UEFI automated boot and interactive shell tests.
- [ ] QEMU regression suites for CPU faults, memory exhaustion, storage and networking.
- [ ] Repeatable CI artifacts: kernel, ISO, logs, test results and checksums.
- [ ] Only after all the above pass: Oracle VirtualBox BIOS/UEFI acceptance and snapshots on documented host configurations.

A checkbox is complete only when code exists and tests prove it. The v0.8 kernel has a bitmap-backed physical allocator, an initial single-address-space virtual mapper and a bounded single-kernel heap, but the complete memory-management, device, storage, userspace, networking, compatibility and desktop gates remain open.
