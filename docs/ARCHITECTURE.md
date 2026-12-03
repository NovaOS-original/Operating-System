# NOVA OS architecture baseline

## Current implementation (v1.1 development branch)

NOVA is a freestanding x86_64 kernel loaded by Limine. It remains an early kernel development environment, not a complete general-purpose operating system.

- **CPU entry:** private stack, kernel GDT, 64-bit TSS, 256-entry IDT, dedicated IST1/IST2/IST3 stacks and serial exception diagnostics.
- **Legacy interrupts:** 8259 PIC remapping and a 100 Hz PIT timer remain active. APIC timer and IOAPIC routing are not configured.
- **Memory:** bitmap-backed PMM, four-level active-address-space VMM and bounded page-backed kernel heap. No process address spaces yet.
- **Cache attributes:** VMM reads the active IA32_PAT MSR and locates an explicit UC entry and optional WT entry. New 4 KiB mappings encode the corresponding PAT/PWT/PCD bits and translation reports the effective memory type. If no UC PAT entry exists, an uncached mapping request is rejected. Before mapping local APIC MMIO, the kernel checks the HHDM alias and refuses to create a conflicting cache-type alias.
- **ACPI:** RSDP/SDT physical pages are temporarily mapped read-only/NX; RSDP, RSDT/XSDT and table checksums/lengths are validated, with MADT topology discovery.
- **PCI:** read-only configuration mechanism #1 scans buses 0–255, retains the first 32 BDF/vendor/device/class records and never writes configuration space or enables bus mastering.
- **Local APIC:** only xAPIC MMIO mode is enabled. The MADT LAPIC address must match the physical base in IA32_APIC_BASE; x2APIC mode is rejected for now. The MMIO page is mapped using a verified UC PAT entry, and the APIC software-enable bit/spurious vector are checked. Vector 255 is handled without EOI. NOVA does not configure any IOAPIC routes.
- **Input/display:** polling PS/2 keyboard, COM1 serial and a basic framebuffer terminal.

## Important hardware boundaries

ACPI MADT parsing does not program an IOAPIC. Local APIC software enablement does not set up timer interrupts, IPI delivery, SMP or device IRQ routing. PCI discovery does not initialize devices. No DMA-capable driver is enabled.

## Planned kernel layers

1. IOAPIC redirection entries, interrupt-source overrides, APIC timer and EOI policy.
2. PCIe ECAM, bridge resource discovery, ACPI AML subset and device drivers.
3. Storage, USB, keyboard, mouse, graphics and audio drivers.
4. VFS, block layer and filesystems.
5. Ring-3 transition, syscall ABI, scheduler, processes and capability-based permissions.
6. NIC drivers, packet buffers, TCP/IP, DNS, TLS and an active firewall.
7. Executable loaders and ABI compatibility services.
8. Compositor, window manager, desktop shell, accessibility and applications.

## Architecture strategy

`ARCH=x86_64` is the only enabled build. Future AArch64 and RISC-V 64 support need separate entry code, linker scripts, interrupt controllers, memory-management code and device discovery. Do not advertise broad processor support merely by changing compiler flags.
