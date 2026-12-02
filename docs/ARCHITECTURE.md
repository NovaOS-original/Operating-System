# NOVA OS architecture baseline

## Current implementation (v0.8 development branch)

NOVA is a freestanding x86_64 kernel loaded by Limine. It is an early kernel development environment, not a complete general-purpose operating system.

- **Entry:** Limine loads an ELF64 kernel; the assembly entry installs a private 64 KiB stack.
- **Diagnostics and input:** COM1 serial output/input and a polling PS/2 keyboard path feed a shared shell.
- **Display:** a framebuffer status screen and text console support common 24-bit and 32-bit RGB layouts.
- **Interrupts:** a 256-entry IDT, exception/legacy IRQ stubs, fatal serial diagnostics, PIC remapping and a 100 Hz PIT timer are initialized before the shell. Only IRQ0 is unmasked.
- **Physical memory:** a bitmap-backed allocator reserves metadata pages within usable regions, allocates only USABLE frames, zeroes each allocation, and rejects invalid or duplicate frees.
- **Virtual memory:** an initial four-level page-table walker operates on the active CR3 root. It maps/unmaps 4 KiB pages, translates addresses, invalidates the local TLB, enables EFER.NXE and CR0.WP, and refuses W+X for new mappings.
- **Kernel heap:** a 16 MiB bounded virtual window backed by PMM/VMM pages. It commits pages on demand, aligns payloads to 16 bytes, splits free blocks, coalesces adjacent free blocks, validates frees and retains committed pages for reuse.
- **Integrity utility:** a freestanding SHA-256 implementation backs the `sha256 TEXT` shell command.

## Memory-management boundaries

The PMM supports at most 128 usable physical regions and has no SMP lock. The VMM assumes four-level paging; it does not create separate address spaces, reclaim page-table pages, free mapped frames automatically, audit all bootloader mappings, or offer a map-protection replacement API. The kernel heap has a fixed 16 MiB window and no guard pages or separate per-process heaps. These components are designed for the current single-CPU kernel only.

## Planned kernel layers

1. GDT/TSS, APIC/IOAPIC, SMP and complete exception handling.
2. Page-table reclamation, address-space lifecycle, guard pages, mapping replacement/protection APIs and heap hardening.
3. ACPI/PCI discovery and storage, USB, keyboard, pointer, graphics and audio drivers.
4. VFS, block layer and filesystems.
5. Ring-3 transition, syscall ABI, scheduler, processes and capability-based permissions.
6. NIC drivers, packet buffers, TCP/IP, DNS, TLS and an active firewall.
7. Executable loaders and ABI compatibility services.
8. Compositor, window manager, desktop shell, accessibility and applications.

## Architecture strategy

`ARCH=x86_64` is the only enabled build. Future AArch64 and RISC-V 64 support need separate entry code, linker scripts, interrupt controllers, memory-management code and device discovery. Do not advertise broad processor support merely by changing compiler flags.
