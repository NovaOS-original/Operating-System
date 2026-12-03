# NOVA OS

NOVA OS is an independent operating-system research project. Its current implementation is a 64-bit x86_64 kernel loaded by Limine. It is being developed in milestones and is not yet a complete desktop operating system.

## v1.3 development foundation

- x86_64 ELF kernel with hybrid Limine BIOS/UEFI ISO, framebuffer console and PS/2/serial input
- Kernel GDT/TSS, IDT, dedicated IST stacks, exception diagnostics and 100 Hz PIT reference timer
- Bitmap-backed physical page allocator, four-level page mapper and bounded kernel heap
- NXE, CR0.WP, W+X checks and active PAT-derived UC/WT memory types
- Validated ACPI RSDP/SDT and MADT topology discovery, including IOAPIC and ISA IRQ override records
- Read-only PCI configuration mechanism #1 enumeration
- Local xAPIC MMIO initialization, spurious-vector handling, and a PIT-calibrated 100 Hz periodic local APIC timer on vector 0x40
- IOAPIC UC MMIO discovery and validation, with all redirection entries masked; no device route is unmasked
- Host-side policy tests and QEMU BIOS boot/fault-injection checks

The APIC timer is a local timer source only. The PIT remains active as the calibration reference and fallback. IOAPIC device interrupts, ISA override programming, IPI/SMP, PCIe ECAM, hardware drivers, storage, filesystems, USB, networking, userspace, application compatibility and desktop remain future work.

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

`help`, `cpu`, `memory`, `pmm`, `vmm`, `heap`, `acpi`, `pci`, `lapic`, `ioapic`, `vm`, `uptime`, `compat`, `sec audit`, `sec tools`, `sha256 TEXT`, `netcheck`, `firewall`, `clear`, `reboot`, `halt`.

The `lapic` report includes local timer calibration and status. The `ioapic` report describes controller status; all device routes remain masked.

## Oracle VirtualBox status

**Do not start VirtualBox acceptance testing yet.** The release gate still includes deliberate APIC/IOAPIC device IRQ delivery and EOI tests, SMP, storage/filesystems, USB and device drivers, userspace/process isolation, networking/security, compatibility layers, graphics desktop and BIOS/UEFI/physical-hardware validation. See [docs/RELEASE-GATE.md](docs/RELEASE-GATE.md).

## Compatibility and security

Only x86_64 is currently built. Linux ELF, Windows PE/Win32 and Apple Mach-O applications are not yet natively executable. The kernel is an early research OS, not hardened software and not suitable for sensitive workloads.
