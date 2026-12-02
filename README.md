# NOVA OS

NOVA OS is an independent operating-system research project. Its current implementation is a 64-bit x86_64 kernel loaded by Limine. The project is being built in testable milestones; it is not yet a complete desktop operating system.

## v0.5 development foundation

- x86_64 ELF kernel with a private 64 KiB stack and Limine BIOS/UEFI hybrid ISO recipe
- Framebuffer status screen and terminal with PS/2 polling and COM1 serial input
- CPUID vendor/model and selected hardware feature reporting
- IDT, exception/legacy IRQ stubs, fatal exception diagnostics and remapped 8259 PIC
- 100 Hz PIT timer, boot-time tick verification and `uptime` command
- Limine memory-map and HHDM discovery
- Physical page-frame allocator using only memory-map entries marked USABLE
- Zero-filled 4 KiB page allocation, range/overflow validation and host-side tests
- SHA-256 text integrity command and defensive readiness reports

The kernel still lacks a virtual-memory manager, process scheduler, ring-3 userspace, filesystem, broad hardware drivers, network stack, active firewall, application loaders, compositor and desktop. Do not use it for sensitive data or production workloads.

## Build prerequisites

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

Oracle VirtualBox acceptance testing is deliberately gated. Do not test the current development ISO in VirtualBox until every required release item has passing implementation and test evidence in [docs/RELEASE-GATE.md](docs/RELEASE-GATE.md). The VirtualBox guide is retained for the future acceptance run.

## CPU and foreign application support

The only enabled kernel build is x86_64. AArch64, RISC-V 64 and other architecture targets require separate, tested ports. Linux ELF, Windows PE/Win32 and Apple Mach-O applications are not natively executable yet; those require executable loaders and ABI/API compatibility layers or suitable separate VMs/emulators. See [docs/COMPATIBILITY.md](docs/COMPATIBILITY.md).

## Security status

The `sec audit` command reports detected CPU capabilities and missing protections. The kernel still has no ring-3 isolation, active firewall, signed package manager or verified secure-boot chain. See [docs/SECURITY-ROADMAP.md](docs/SECURITY-ROADMAP.md).
