# NOVA OS architecture baseline

## Current implementation (v1.4 development branch)

NOVA is a freestanding x86_64 kernel loaded by Limine. It remains an early kernel development environment, not a complete general-purpose operating system.

- **CPU entry:** private stack, kernel GDT, 64-bit TSS, 256-entry IDT, dedicated IST1/IST2/IST3 stacks and serial exception diagnostics.
- **Timers and interrupts:** the legacy 8259 PIC/PIT remains active at 100 Hz. The local xAPIC is enabled, and its periodic timer is calibrated against five PIT tick intervals. The timer uses IDT vector 0x40, increments a separate APIC tick counter, and sends a local APIC EOI. The kernel verifies two periodic APIC ticks at boot; if they are not delivered, it masks the APIC timer and retains the PIT fallback.
- **Memory:** bitmap-backed PMM, four-level active-address-space VMM and bounded page-backed kernel heap. No process address spaces yet.
- **Cache attributes:** VMM reads the active IA32_PAT MSR and locates an explicit UC entry and optional WT entry. New 4 KiB mappings encode PAT/PWT/PCD bits. If no UC PAT entry exists, an uncached mapping request is rejected. Before APIC MMIO mapping, the kernel checks for a conflicting HHDM alias.
- **ACPI:** RSDP/SDT physical pages are temporarily mapped read-only/NX. RSDP, RSDT/XSDT and table checksums/lengths are validated. MADT decoding stores bounded IOAPIC address/GSI records and ISA interrupt-source overrides.
- **PCI:** read-only configuration mechanism #1 scans buses 0–255, retains the first 32 BDF/vendor/device/class records and never writes configuration space or enables bus mastering.
- **Local APIC:** only xAPIC MMIO mode is enabled. The MADT LAPIC address must match IA32_APIC_BASE; x2APIC mode is rejected for now. The MMIO page uses a verified UC PAT entry, and the APIC software-enable bit/spurious vector are checked. Vector 255 is handled without EOI.
- **IOAPIC:** each MADT IOAPIC record is mapped supervisor-only, writable and NX using a verified UC PAT entry. NOVA checks the hardware controller ID and version, validates its GSI range and rejects overlapping controller ranges. It sets the mask bit on every redirection entry while preserving the other low/high route fields and verifies the readback. No route is unmasked, and ISA source overrides are decoded/validated but not programmed.
- **Input/display:** PS/2 keyboard controller setup, scan-code interrupt delivery on the IOAPIC GSI resolved from ISA IRQ1, vector 0x41, bounded ISR-to-main-loop ring buffer, Set-1 shift translation and local APIC EOI. COM1 serial and a basic framebuffer terminal remain available.

## Important hardware boundaries

The APIC timer is a local timer source. One IOAPIC route for the PS/2 keyboard (ISA IRQ1, using its MADT GSI override when present) is configured to vector 0x41 and unmasked after the 8042 controller is prepared; the ISR drains one scan code to a bounded queue and sends a local APIC EOI. Other IOAPIC entries remain masked. The PIT/PIC remains active as a timer fallback. No mouse, storage, PCI, network or other device interrupt driver is enabled; no DMA-capable driver is enabled.

## Planned kernel layers

1. Extend the single keyboard IRQ path to other selected device routes with interrupt-source overrides, device-specific handlers and EOI policy tests.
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
