# NOVA OS

NOVA OS is an independent operating-system research project. Its current implementation is a 64-bit x86_64 kernel loaded by Limine. The project is being built in testable milestones; it is not yet a complete desktop operating system.

## v0.7 development foundation

- x86_64 ELF kernel, Limine BIOS/UEFI hybrid ISO recipe, framebuffer console, PS/2 polling and COM1 serial input
- CPUID hardware capability reporting
- IDT, exception/legacy IRQ stubs, fatal exception diagnostics, remapped 8259 PIC and 100 Hz PIT timer
- Limine memory-map and HHDM discovery
- Bitmap-backed physical page allocator restricted to usable memory-map entries
- Zero-filled 4 KiB page allocation, page release, page reuse and double-free rejection
- Four-level x86_64 page-table mapper for the active address space: map, translate, unmap and TLB invalidation
- NX support and supervisor write protection; W+X mapping rejection
- Host tests for memory ownership and canonical-address/permission policy
- SHA-256 utility and defensive status reports

The virtual-memory layer is an initial single-address-space mapper. It does not yet provide per-process address spaces, page-table reclamation, guard pages, a kernel heap or complete page-fault recovery. The kernel also lacks a scheduler, ring-3 userspace, filesystem, broad hardware drivers, network stack, active firewall, application loaders, compositor and desktop. Do not use it for sensitive data or production workloads.

## Build

Install `make`, GCC or an `x86_64-elf-gcc` cross compiler, matching binutils, `curl`, `tar`, `xorriso` and QEMU.

```sh
make ARCH=x86_64 test-host
make ARCH=x86_64 kernel
make ARCH=x86_64
make run
```

For a cross compiler:

```sh
make CROSS=x86_64-elf- kernel
```

`make run` launches QEMU with its display and serial console. `make debug` starts QEMU paused with a GDB server at `localhost:1234`.

## VirtualBox

Oracle VirtualBox acceptance testing is deliberately gated. Do not test the current development ISO in VirtualBox until every required release item in [docs/RELEASE-GATE.md](docs/RELEASE-GATE.md) has implementation and passing test evidence.

## CPU and foreign application support

The only enabled kernel build is x86_64 with four-level paging and NX support. AArch64, RISC-V 64 and other architecture targets require separate tested ports. Linux ELF, Windows PE/Win32 and Apple Mach-O applications are not natively executable yet; those require executable loaders and ABI/API compatibility layers or suitable separate VMs/emulators. See [docs/COMPATIBILITY.md](docs/COMPATIBILITY.md).

## Security status

NOVA tracks ownership of managed physical frames and rejects invalid/double frees. It enables NX support and CR0.WP and rejects writable+executable flags for newly created mappings. This is not a complete hardened security model: existing bootloader mappings are not yet audited, and there is no ring-3 isolation, signed package manager, active firewall or verified secure-boot chain. See [docs/SECURITY-ROADMAP.md](docs/SECURITY-ROADMAP.md).
