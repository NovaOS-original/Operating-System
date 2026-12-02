# NOVA OS architecture baseline

## Current implementation (v0.5 development branch)

NOVA is a freestanding x86_64 kernel loaded by Limine. It is an early kernel development environment, not a complete general-purpose operating system.

- **Entry:** Limine loads an ELF64 kernel; the assembly entry installs a private 64 KiB stack.
- **Diagnostics and input:** COM1 serial output/input and a polling PS/2 keyboard path feed a shared shell.
- **Display:** a framebuffer status screen and text console support common 24-bit and 32-bit RGB layouts.
- **CPU discovery:** CPUID reports vendor, brand and selected capability bits.
- **Interrupts:** a 256-entry IDT, exception/legacy IRQ stubs, fatal serial diagnostics, PIC remapping and a 100 Hz PIT timer are initialized before the shell. Only IRQ0 is unmasked.
- **Memory discovery:** Limine's memory map and HHDM response are used; no fixed direct-map address is assumed.
- **Physical memory:** a free-list page-frame allocator is built only from memory-map entries marked USABLE. It skips physical page zero, validates range arithmetic, and returns zero-filled 4 KiB frames. It currently has no page-free/double-free tracking and does not manage virtual mappings.
- **Integrity utility:** a freestanding SHA-256 implementation backs the `sha256 TEXT` shell command.

## Planned kernel layers

1. GDT/TSS, APIC/IOAPIC, SMP and complete exception handling.
2. Physical page release tracking, virtual memory, page permissions, W^X, guard pages and kernel heap.
3. ACPI/PCI discovery and storage, USB, keyboard, pointer, graphics and audio drivers.
4. VFS, block layer and filesystems.
5. Ring-3 transition, syscall ABI, scheduler, processes and capability-based permissions.
6. NIC drivers, packet buffers, TCP/IP, DNS, TLS and an active firewall.
7. Executable loaders and ABI compatibility services.
8. Compositor, window manager, desktop shell, accessibility and applications.

## Architecture strategy

`ARCH=x86_64` is the only enabled build. Future AArch64 and RISC-V 64 support need separate entry code, linker scripts, interrupt controllers, memory-management code and device discovery. Do not advertise broad processor support merely by changing compiler flags.
