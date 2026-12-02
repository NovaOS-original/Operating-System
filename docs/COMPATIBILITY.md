# CPU and application compatibility

## Processor targets

| Target | Current status | Work required |
|---|---|---|
| AMD64 / x86_64 | Implemented boot target | Continue CPU, chipset, ACPI and driver coverage |
| Intel 64 / x86_64 | Same x86_64 target; not individually hardware-certified | Test across Intel generations and firmware |
| AArch64 / ARM64 | Not implemented | New Limine entry, ABI, MMU and drivers |
| RISC-V 64 | Not implemented | New entry, SBI, trap, MMU and drivers |
| LoongArch 64 | Not implemented | New architecture port and platform testing |
| 32-bit x86 | Not targeted | Separate kernel design/build if ever required |

No operating system can be guaranteed to support every processor. NOVA will target explicitly documented ISA families and avoid optional instructions unless runtime feature detection and fallback paths exist.

## Running in virtual machines

The current x86_64 image is designed for QEMU and VirtualBox-style x86_64 guests through a Limine hybrid BIOS/UEFI ISO. The guest kernel does not need nested virtualization simply to boot. VT-x/AMD-V pass-through is only needed when NOVA itself is expected to host another virtual machine or hypervisor.

## Application formats

A file format is not an application compatibility layer. Running foreign applications requires executable loading, a userspace ABI, system calls, dynamic linking, libraries and device APIs.

- **Linux:** future ELF64 loader and a documented Linux-compatible syscall subset. Compatibility will be incremental; not every distribution binary will work.
- **Windows:** future PE/COFF loader and Win32/NT API layer, or a Wine-like compatibility project. A Windows VM is the practical route for full Windows software.
- **Apple/macOS:** Mach-O and Apple frameworks are proprietary and have platform/licensing constraints. Do not promise that arbitrary macOS applications can run natively on NOVA. A separately licensed, supported VM on appropriate hardware is the practical route where permitted.
- **Other formats:** use explicit loaders, interpreters or emulators with sandboxing. Never execute unknown files merely because their extension appears familiar.

The current `compat` shell command reports these limitations accurately; no foreign application loader is present yet.
