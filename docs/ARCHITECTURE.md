# NOVA OS architecture baseline

## Current implementation (v1.0 development branch)

NOVA is a freestanding x86_64 kernel loaded by Limine. It remains an early kernel development environment, not a complete general-purpose operating system.

- **CPU entry:** private 64 KiB stack, kernel GDT, 64-bit TSS, 256-entry IDT, dedicated IST1/IST2/IST3 stacks and serial exception diagnostics.
- **Interrupts:** legacy 8259 PIC remapping and 100 Hz PIT timer. APIC/IOAPIC routing and SMP are not implemented.
- **Memory:** bitmap-backed PMM, four-level active-address-space VMM and bounded 16 MiB kernel heap. No separate process address spaces yet.
- **ACPI:** requests the Limine RSDP using protocol base revision 3, where the response gives a physical address. It maps firmware table pages temporarily through a read-only, NX virtual mapping instead of assuming ACPI memory is in the HHDM. It validates RSDP, RSDT/XSDT and referenced SDT checksums/lengths, then reports MADT local APIC, IOAPIC and interrupt-source-override entries and presence of FADT, HPET and MCFG.
- **PCI:** performs read-only PCI configuration mechanism #1 reads through ports CF8/CFC for buses 0–255, decodes BDF/vendor/device/class data and retains the first 32 entries for reporting. It does not write configuration space, allocate BARs, enable bus mastering or load drivers.
- **Input/display:** polling PS/2 keyboard, COM1 serial and a basic framebuffer terminal.

## Important hardware boundaries

ACPI parsing is not an AML interpreter or power-management driver. MADT parsing identifies interrupt topology but does not program APIC/IOAPIC registers. PCI mechanism #1 scans standard configuration space only; PCIe ECAM, extended configuration space, bridge resource assignment and device drivers remain future work. No DMA-capable driver is enabled by this milestone.

## Planned kernel layers

1. PCIe ECAM, PCI bridge/resource discovery, ACPI AML subset and APIC/IOAPIC interrupt routing.
2. Storage, USB, keyboard, mouse, graphics and audio drivers.
3. VFS, block layer and filesystems.
4. Ring-3 transition, syscall ABI, scheduler, processes and capability-based permissions.
5. NIC drivers, packet buffers, TCP/IP, DNS, TLS and an active firewall.
6. Executable loaders and ABI compatibility services.
7. Compositor, window manager, desktop shell, accessibility and applications.

## Architecture strategy

`ARCH=x86_64` is the only enabled build. Future AArch64 and RISC-V 64 support need separate entry code, linker scripts, interrupt controllers, memory-management code and device discovery. Do not advertise broad processor support merely by changing compiler flags.
