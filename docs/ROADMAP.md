# NOVA OS roadmap

## M1 — Repeatable x86_64 boot foundation
- [x] Limine x86_64 ELF entry and hybrid BIOS/UEFI ISO recipe
- [x] Dedicated private kernel stack
- [x] COM1 diagnostics and QEMU serial input
- [x] Framebuffer status display and shell text output
- [x] CPUID processor identification and feature reporting
- [x] Limine memory-map and HHDM discovery
- [x] SHA-256 text integrity command
- [x] CI build and QEMU BIOS boot smoke test

## M2 — CPU and fault foundations
- [x] Kernel GDT code/data descriptors and 64-bit TSS
- [x] TSS RSP0 and dedicated IST1 double-fault, IST2 NMI and IST3 page-fault stacks
- [x] 256-entry IDT handed over with the new GDT
- [x] Fatal CPU exception diagnostics over serial
- [x] Page-fault CR2 and access-cause diagnostics
- [x] QEMU page-fault injection test for the IST3 diagnostic path
- [x] Legacy 8259 PIC remap and PIT timer at 100 Hz
- [x] QEMU boot-time timer-tick assertion
- [ ] Dedicated double-fault injection test
- [ ] Local APIC/IOAPIC and SMP discovery/per-CPU interrupt stacks

## M3 — Memory management
- [x] Physical page allocator restricted to USABLE ranges
- [x] Bitmap ownership tracking, reserved metadata pages, safe release and double-free rejection
- [x] Zero-filled frame allocation and host-side range/ownership tests
- [x] Four-level page-table walk for the active address space
- [x] Map, translate, unmap and local TLB invalidation
- [x] NXE and CR0.WP enablement; reject W+X on new mappings
- [x] Bounded page-backed kernel heap with alignment, split/coalesce and growth
- [ ] Page-table-page reclamation and virtual address-space lifecycle
- [ ] Guard pages, mapping replacement/protection-update APIs and full page-table audit
- [ ] SMP-safe heap/PMM/VMM synchronization and fault-safe allocation paths
- [ ] Fault-safe copy between kernel and future user address spaces

## M4 — Devices and storage
- [ ] ACPI and PCI discovery
- [ ] Keyboard/mouse, display and block-device drivers
- [ ] VFS and initial read-only filesystem
- [ ] Writable filesystem and mount permissions

## M5 — Userspace and execution
- [ ] Ring 3 transition and syscall ABI
- [ ] Scheduler, process isolation and capabilities
- [ ] ELF64 loader, dynamic linking and init process
- [ ] Persistent shell and terminal applications

## M6 — Networking and defensive security
- [ ] Network drivers and packet buffers
- [ ] TCP/IP, DNS and TLS foundations
- [ ] Stateful firewall and safe diagnostics
- [ ] Signed packages, audit logs and update verification

## M7 — Graphics and desktop
- [ ] Window compositor and GPU/display driver abstraction
- [ ] Window manager, input routing and desktop shell
- [ ] Settings, file manager, terminal emulator and accessibility

## M8 — Compatibility and multi-architecture
- [ ] Linux-compatible ELF/syscall subset
- [ ] PE/Win32 compatibility research or a Windows VM manager
- [ ] Documented macOS VM/emulation constraints
- [ ] AArch64 and RISC-V 64 ports with architecture-specific CI

A checkbox is complete only when implementation and reproducible verification evidence exist. Future targets and compatibility layers must remain labelled as planned until they pass tests. VirtualBox acceptance remains gated by the release checklist.
