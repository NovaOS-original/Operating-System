# NOVA OS

NOVA OS is an independent operating-system research project. Its current implementation is a 64-bit x86_64 kernel loaded by Limine. It is being developed in milestones and is not yet a complete desktop operating system.

## v1.2 development foundation

- x86_64 ELF kernel with hybrid Limine BIOS/UEFI ISO, framebuffer console and PS/2/serial input
- Kernel GDT/TSS, IDT, dedicated IST stacks, exception diagnostics and 100 Hz PIT timer
- Bitmap-backed physical page allocator, four-level page mapper and bounded kernel heap
- NXE, CR0.WP, W+X checks and active PAT-derived UC/WT memory types
- Validated ACPI RSDP/SDT and MADT topology discovery, including IOAPIC and ISA IRQ override records
- Read-only PCI configuration mechanism #1 enumeration
- Local xAPIC MMIO initialization with verified UC memory mapping and spurious-vector handling
- IOAPIC UC MMIO discovery, ID/version and GSI-range validation, and masking of every redirection entry while preserving its other route fields
- Host-side policy tests and QEMU BIOS boot/fault-injection checks

**No device IRQ is enabled by the IOAPIC milestone.** The legacy PIC/PIT remains the active timer path. APIC timer, interrupt-source override programming, device IRQ delivery, SMP, PCIe ECAM, device drivers, storage, filesystems, USB, networking, userspace, application compatibility and desktop remain future work.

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

The `pci` command reports discovered devices but does not initialize drivers. The `lapic` and `ioapic` commands report controller status; this milestone leaves every IOAPIC redirection entry masked and does not deliver device interrupts.

## Oracle VirtualBox status

**Do not start VirtualBox acceptance testing yet.** The release gate still includes APIC timer and IRQ delivery, SMP, storage/filesystems, USB and device drivers, userspace/process isolation, networking/security, compatibility layers, graphics desktop and BIOS/UEFI/physical-hardware validation. See [docs/RELEASE-GATE.md](docs/RELEASE-GATE.md).

## Compatibility and security

Only x86_64 is currently built. Linux ELF, Windows PE/Win32 and Apple Mach-O applications are not yet natively executable. The kernel is an early research OS, not hardened software and not suitable for sensitive workloads.
