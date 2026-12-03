# NOVA OS

NOVA OS is an independent operating-system research project. Its current implementation is a 64-bit x86_64 kernel loaded by Limine. It is being developed in milestones and is not yet a complete desktop operating system.

## v1.1 development foundation

- x86_64 ELF kernel with hybrid Limine BIOS/UEFI ISO, framebuffer console and PS/2/serial input
- Kernel GDT/TSS, IDT, dedicated IST stacks, exception diagnostics and 100 Hz PIT timer
- Bitmap-backed physical page allocator with release/reuse and double-free rejection
- Four-level page mapper with NXE, CR0.WP, W+X checks and active PAT-derived cache types
- PAT-verified UC and WT mappings, including a check that rejects a conflicting write-back HHDM alias before MMIO use
- Bounded page-backed kernel heap with alignment, split/coalesce, growth and invalid/double-free checks
- ACPI RSDP/SDT validation and MADT topology discovery
- Read-only PCI configuration mechanism #1 enumeration
- Local xAPIC MMIO initialization using a validated MADT/IA32_APIC_BASE match and a PAT-backed UC mapping
- APIC spurious vector handling; NOVA does not configure IOAPIC routes in this milestone
- Host-side policy tests and QEMU boot/fault-injection checks

The local APIC milestone does not yet implement IOAPIC routing, APIC timers, SMP, device interrupt handlers, PCIe ECAM, device drivers, storage, filesystems, USB, networking, user applications, scheduler, compatibility layers or desktop compositor.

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

`help`, `cpu`, `memory`, `pmm`, `vmm`, `heap`, `acpi`, `pci`, `lapic`, `vm`, `uptime`, `compat`, `sec audit`, `sec tools`, `sha256 TEXT`, `netcheck`, `firewall`, `clear`, `reboot`, `halt`.

The `pci` command reports discovered devices; it does not configure BARs, enable bus mastering or load drivers. The `lapic` command reports local APIC status; it does not configure IOAPIC routes.

## Oracle VirtualBox status

**Do not start VirtualBox acceptance testing yet.** The remaining release gate includes IOAPIC/APIC timer routing, SMP, device drivers, storage/filesystems, userspace/process isolation, networking/security, compatibility layers, graphics desktop and BIOS/UEFI/hardware validation. See [docs/RELEASE-GATE.md](docs/RELEASE-GATE.md).

## Compatibility and security

Only x86_64 is currently built. Linux ELF, Windows PE/Win32 and Apple Mach-O applications are not yet natively executable. The kernel is an early research OS, not hardened software and not suitable for sensitive workloads.
