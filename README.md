# NOVA OS

NOVA OS is an independent operating-system research project. Its current implementation is a 64-bit x86_64 kernel loaded by Limine. The project is being built in testable milestones; it is not yet a complete desktop operating system.

## v0.9 development foundation

- x86_64 ELF kernel, Limine BIOS/UEFI hybrid ISO recipe, framebuffer console, PS/2 polling and COM1 serial input
- Dedicated kernel GDT with 64-bit code/data descriptors and a 64-bit TSS
- TSS ring-0 stack pointer plus dedicated IST stacks for double faults, NMIs and page faults
- 256-entry IDT handoff using the new kernel code selector
- Page-fault diagnostics with CR2 address and access/protection cause decoding
- QEMU negative test that deliberately faults on an unmapped address and checks IST3 diagnostics
- 8259 PIC remapping, 100 Hz PIT timer and all prior interrupt/PMM/VMM/heap foundations
- Bitmap-backed PMM, four-level active-address-space VMM, NX/CR0.WP and a bounded page-backed kernel heap
- SHA-256 integrity utility and defensive status reports

The GDT/TSS provides a prepared ring-0 stack and fault IST stacks; NOVA does **not** yet switch to ring 3 or run user applications. APIC/IOAPIC, SMP, process address spaces, page-table reclamation, heap guard pages, storage, networking, active firewall, app loaders and desktop services are still missing. Do not use it for sensitive data or production workloads.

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

NOVA now has fault-specific IST stacks and more useful CPU page-fault diagnostics, in addition to physical frame ownership, NX, CR0.WP and W+X rejection on new mappings. These are not a complete hardened security model: ring-3 isolation, APIC/SMP safety, full page-table auditing, guard pages, signed updates, an active firewall and verified secure boot remain unfinished. See [docs/SECURITY-ROADMAP.md](docs/SECURITY-ROADMAP.md).
