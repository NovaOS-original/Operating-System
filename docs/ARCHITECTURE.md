# NOVA OS architecture baseline

## Current implementation (v1.3 development branch)

NOVA is a freestanding x86_64 kernel loaded by Limine. It remains an early kernel development environment, not a complete general-purpose operating system.

- **CPU entry:** private stack, kernel GDT, 64-bit TSS, 256-entry IDT, dedicated IST1/IST2/IST3 stacks and serial exception diagnostics.
- **Timers and interrupts:** the legacy 8259 PIC/PIT remains active at 100 Hz. The local xAPIC is enabled, and its periodic timer is calibrated against five PIT tick intervals. The timer uses IDT vector 0x40, increments a separate APIC tick counter, and sends a local APIC EOI. The kernel verifies two periodic APIC ticks at boot; if they are not delivered, it masks the APIC timer and retains the PIT fallback.
- **Memory:** bitmap-backed PMM, four-level active-address-space VMM and bounded page-backed kernel heap. No process address spaces yet.
- **Cache attributes:** VMM reads the active IA32_PAT MSR and locates an explicit UC entry and optional WT entry. New 4 KiB mappings encode PAT/PWT/PCD bits. If no UC PAT entry exists, an uncached mapping request is rejected. Before APIC MMIO mapping, the kernel checks for a conflicting HHDM alias.
- **ACPI:** RSDP/SDT physical pages are temporarily mapped read-only/NX. RSDP, RSDT/XSDT and table checksums/lengths are validated. MADT decoding stores bounded IOAPIC address/GSI records and ISA interrupt-source overrides.
- **PCI:** read-only configuration mechanism #1 scans buses 0–255, retains the first 32 BDF/vendor/device/class records and never writes configuration space or enables bus mastering.
- **Local APIC:** only xAPIC MMIO mode is enabled. The MADT LAPIC address must match IA32_APIC_BASE; x2APIC mode is rejected for now. The MMIO page uses a verified UC PAT entry, and the APIC software-enable bit/spurious vector are checked. Vector 255 is handled without EOI.
- **IOAPIC:** each MADT IOAPIC record is mapped supervisor-only, writable and NX using a verified UC PAT entry. NOVA checks the hardware controller ID and version, validates its GSI range and rejects overlapping controller ranges. It sets the mask bit on every redirection entry while preserving the other low/high route fields and verifies the readback. No route is unmasked, and ISA source overrides are decoded/validated but not programmed.
- **Input/display:** polling PS/2 keyboard, COM1 serial and a basic framebuffer terminal.

## Important hardware boundaries

The APIC timer is a local timer source only. It does not enable IOAPIC device routes, program ISA interrupt-source overrides, deliver device IRQs or provide SMP/IPI support. The 8259 PIC/PIT remains active as a fallback. PCI discovery does not initialize devices. No DMA-capable driver is enabled.

## Planned kernel layers

1. Program interrupt-source overrides, selected IOAPIC routes, device interrupt handlers and EOI policy with explicit tests.
2. SMP discovery, per-CPU timer/interrupt state and synchronization.
3. PCIe ECAM, bridge resource discovery, ACPI AML subset and device drivers.
4. Storage, USB, keyboard, mouse, graphics and audio drivers.
5. VFS, block layer and filesystems.
6. Ring-3 transition, syscall ABI, scheduler, processes and capability-based permissions.
7. NIC drivers, packet buffers, TCP/IP, DNS, TLS and an active firewall.
8. Executable loaders and ABI compatibility services.
9. Compositor, window manager, desktop shell, accessibility and applications.

## Architecture strategy

`ARCH=x86_64` is the only enabled build. Future AArch64 and RISC-V 64 support need separate entry code, linker scripts, interrupt controllers, memory-management code and device discovery. Do not advertise broad processor support merely by changing compiler flags.
