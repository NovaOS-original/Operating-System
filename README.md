# NOVA OS

NOVA OS is an independent operating-system research project. The current development target is a 64-bit x86_64 kernel loaded by Limine, with a framebuffer console and interactive early-boot shell.

## v0.4 interrupt-enabled kernel foundation

- x86_64 ELF kernel with a private 64 KiB stack
- Hybrid BIOS/UEFI ISO build path using a pinned Limine release
- Framebuffer status display and text output (24-bit/32-bit RGB)
- Polling PS/2 keyboard input and COM1 serial input/output
- x86_64 IDT, assembly exception stubs and fatal CPU-fault diagnostics\n- Legacy 8259 PIC remap and PIT system timer (100 Hz) with boot-time tick verification\n- CPUID vendor/model and selected feature report
- Limine physical-memory-map discovery and RAM summary
- Shell: `help`, `cpu`, `memory`, `vm`, `uptime`, `arch`, `compat`, `sec audit`, `sec tools`, `sha256 TEXT`, `netcheck`, `firewall`, `clear`, `reboot`, `halt`

This is still an early kernel foundation. A page allocator, virtual-memory manager, scheduler, user mode, filesystem, network stack, active firewall, application loaders, broad device support, compositor and full desktop are not implemented yet. Do not use it for sensitive data or production workloads.

## Build prerequisites

Install `make`, GCC or an `x86_64-elf-gcc` cross compiler, matching binutils, `curl`, `tar`, `xorriso` and QEMU. Limine's pinned binary archive is downloaded by the Makefile into the ignored `vendor/` and `build/` directories.

```sh
make ARCH=x86_64 kernel
make ARCH=x86_64
make run
```

For a cross compiler:

```sh
make CROSS=x86_64-elf- kernel
```

`make run` opens a QEMU window; use the VM keyboard to enter shell commands. QEMU's serial console is connected to stdio. `make debug` starts QEMU paused with a GDB server at `localhost:1234`.

## VirtualBox

See [docs/VIRTUALBOX.md](docs/VIRTUALBOX.md). The ISO contains BIOS and UEFI boot assets. Use an x86_64 guest; nested virtualization is not required for NOVA to run as a guest.

## CPU and foreign application support

The only enabled kernel build is currently x86_64. AArch64, RISC-V 64 and LoongArch 64 are future architecture ports. Linux, Windows and macOS applications are not natively executable yet; they require executable loaders and ABI/API compatibility layers, or a suitable separate VM/emulator. See [docs/COMPATIBILITY.md](docs/COMPATIBILITY.md).

## Security status

The `sec audit` command reports CPU capabilities and missing protections honestly. The kernel currently lacks user/kernel isolation, an active firewall, signed package management and a verified secure-boot chain. See [docs/SECURITY-ROADMAP.md](docs/SECURITY-ROADMAP.md).
