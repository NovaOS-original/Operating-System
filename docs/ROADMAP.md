# NOVA OS roadmap

NOVA is designed as a modular, security-first operating system. Milestones are not marked complete until code and repeatable test evidence exist.

## Supported target strategy
- First supported architecture: x86-64 baseline (AMD64/Intel 64, avoiding optional SIMD instructions in early kernel code).
- First boot targets: QEMU and VirtualBox-compatible ISO; then VMware/KVM and real UEFI hardware.
- Later architecture ports: AArch64 and RISC-V 64, each with separate boot, interrupt, memory, and device backends. No single kernel binary can support every processor architecture.

## Milestones
1. **Boot foundation** — Limine boot, stack setup, serial output, framebuffer, CI smoke test.
2. **CPU and fault handling** — CPUID capability detection, IDT, exception diagnostics, timer and interrupt controllers.
3. **Memory safety** — boot memory map, physical page allocator, virtual memory, heap, guard pages, NX/W^X and tests.
4. **Devices and storage** — PCI discovery, virtio block/console/net, USB input, AHCI/NVMe, FAT32 and ext2 read support.
5. **Execution and isolation** — privilege transitions, syscall ABI, users/groups, processes, scheduler, IPC, ELF64 loader, sandboxing.
6. **Networking and defensive security** — Ethernet, IPv4/IPv6, TCP/UDP, DNS, TLS integration, firewall policy, signed updates, audit logs and safe local diagnostics.
7. **Desktop** — compositing/window manager, keyboard/mouse, themes, accessibility, audio, settings, file manager and application launcher.
8. **Compatibility** — POSIX-like ABI for selected Linux ELF apps; Windows PE apps through a Wine-like compatibility layer or Windows VM; macOS Mach-O support is not promised and requires a separately engineered Darwin-compatible environment and licensing review.
9. **More CPU families** — AArch64 and RISC-V ports with hardware CI and emulator matrices.

## Compatibility principles
File extensions alone do not make programs portable. A program needs a compatible executable format, calling convention, system-call ABI, runtime libraries, drivers, and often licensing-compatible services. NOVA will use native file-format support where practical and virtual machines/emulators for operating systems that cannot safely or legally be reimplemented as a simple loader.

## Security principles
- Least privilege and kernel/user separation before general third-party apps.
- W^X memory permissions, NX, ASLR where supported, stack canaries where the runtime permits, signed boot/update chain, secure defaults and explicit permissions.
- Defensive security tools are local-first and non-destructive by default. Network testing must be authorized, scoped, rate-limited, and logged.
- Experimental builds must run in a VM and must not hold production credentials or irreplaceable data.
