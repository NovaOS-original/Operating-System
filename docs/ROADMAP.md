# NOVA OS roadmap

## M1 — Repeatable x86_64 boot foundation
- [x] Limine x86_64 ELF entry and hybrid BIOS/UEFI ISO recipe
- [x] Dedicated private kernel stack
- [x] COM1 diagnostics and QEMU serial input
- [x] Framebuffer status display and shell text output
- [x] CPUID processor identification and feature reporting
- [x] Limine memory-map discovery (reporting only)
- [x] SHA-256 text integrity command
- [ ] Verify the v0.3 branch in CI and boot it in QEMU BIOS and UEFI modes
- [ ] Confirm VirtualBox boot on the maintainer's physical host

## M2 — CPU and fault foundations
- [ ] GDT/TSS and IDT
- [ ] Exception stubs, page-fault diagnostics and panic screen
- [ ] PIC/APIC routing and timer interrupt
- [ ] SMP discovery and per-CPU stacks

## M3 — Memory management
- [ ] Physical page allocator with host-side unit tests
- [ ] Virtual-memory map/unmap and permission checks
- [ ] Kernel heap with overflow/alignment tests
- [ ] Enable NX and W^X; later SMEP/SMAP with correct exception handling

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
- [ ] PE/Win32 compatibility research or Windows VM manager
- [ ] Documented macOS VM/emulation constraints
- [ ] AArch64 and RISC-V 64 ports with architecture-specific CI

A checkbox is complete only when implementation and reproducible verification evidence exist. Future targets and compatibility layers must remain labelled as planned until they pass tests.
