# NOVA OS

NOVA OS is an independent operating-system research project. Its current implementation is a 64-bit x86_64 kernel loaded by Limine. It is being developed in milestones and is not yet a complete desktop operating system.

## v1.0 development foundation

- x86_64 ELF kernel with a private stack and hybrid Limine BIOS/UEFI ISO
- Framebuffer console, polling PS/2 keyboard path and COM1 serial input/output
- CPU feature reporting, kernel GDT/TSS, IDT, exception diagnostics and dedicated IST stacks
- 100 Hz PIT timer with QEMU boot verification
- Bitmap-backed physical page allocator with release/reuse and double-free rejection
- Four-level virtual page mapper with NXE, CR0.WP and W+X rejection
- Bounded page-backed kernel heap with alignment, split/coalesce, growth and invalid/double-free checks
- ACPI RSDP and RSDT/XSDT checksum validation, MADT topology discovery
- Read-only PCI configuration mechanism #1 enumeration across buses 0–255
- Host-side policy tests and QEMU boot/fault-injection CI

The ACPI/PCI milestone is discovery only. NOVA does not yet have APIC/IOAPIC routing, device drivers, a block layer, filesystem, USB stack, network stack, active firewall, ring-3 applications, scheduler, application compatibility layers or desktop compositor.

## Build

Install `make`, GCC/binutils, `curl`, `tar`, `xorriso` and QEMU.

```sh
make ARCH=x86_64 test-host
make ARCH=x86_64 kernel
make ARCH=x86_64
make run
```

For a cross compiler, use `make CROSS=x86_64-elf- kernel`.

## Terminal commands

`help`, `cpu`, `memory`, `pmm`, `vmm`, `heap`, `acpi`, `pci`, `vm`, `uptime`, `compat`, `sec audit`, `sec tools`, `sha256 TEXT`, `netcheck`, `firewall`, `clear`, `reboot`, `halt`.

The `pci` command reports discovered devices. It does not configure BARs, enable bus mastering or load drivers.

## Oracle VirtualBox status

**Do not start VirtualBox acceptance testing yet.** The remaining release gate includes device drivers, storage/filesystems, userspace/process isolation, networking/security, compatibility layers, graphics desktop, more fault tests and BIOS/UEFI validation. See [docs/RELEASE-GATE.md](docs/RELEASE-GATE.md).

## Compatibility and security

Only x86_64 is currently built. Linux ELF, Windows PE/Win32 and Apple Mach-O applications are not yet natively executable. The kernel is an early research OS, not hardened software and not suitable for sensitive workloads.
