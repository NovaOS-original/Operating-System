# NOVA OS architecture baseline

## Current implementation (v0.4 development branch)

NOVA is a freestanding x86_64 kernel loaded by Limine. The current image is a kernel-development environment, not yet a complete general-purpose operating system.

- **Entry:** Limine loads an ELF64 kernel; the assembly entry disables maskable interrupts, clears direction state, and installs a private 64 KiB stack.
- **Diagnostics:** COM1 serial output and polling input are available for QEMU/VM debugging.
- **Display:** Limine framebuffer output supports common 24-bit and 32-bit RGB layouts. A small status screen and text terminal are drawn directly to the framebuffer.
- **Input:** a polling PS/2 keyboard path and COM1 serial input feed a shared command line.
- **CPU discovery:** CPUID reports vendor, brand and selected hardware capability bits without assuming AVX or a particular Intel/AMD model.
- **Memory discovery:** the Limine memory map is read for reporting only. A page allocator and virtual-memory manager are not implemented yet.
- **Interrupts:** a 256-entry IDT, exception/legacy IRQ stubs, fatal serial diagnostics, legacy PIC remapping and a 100 Hz PIT timer are initialized before the shell. Only IRQ0 is unmasked.\n- **Integrity utility:** a freestanding SHA-256 implementation backs the `sha256 TEXT` shell command.

## Planned kernel layers

1. x86_64 CPU tables, exception/interrupt entry, local APIC and timer.
2. Physical page allocator, virtual memory manager, guard pages and kernel heap.
3. ACPI discovery, PCI enumeration, storage, USB, keyboard, mouse and graphics drivers.
4. VFS, block layer and filesystems.
5. User-mode transition, syscall ABI, processes, scheduler and capability-based permissions.
6. Network drivers, packet buffers, TCP/IP, DNS, TLS and a policy-based firewall.
7. Executable loaders and ABI compatibility services.
8. Compositor, window manager, desktop shell, accessibility and applications.

## Architecture strategy

The current code is deliberately isolated under `kernel/` and `include/nova/`. `ARCH=x86_64` is the only enabled build. Future AArch64 and RISC-V 64 support must have their own entry code, linker scripts, interrupt controllers, memory-management code and device discovery. Do not compile the x86_64 C files as if they were portable merely by changing a compiler flag.
