# NOVA OS

NOVA OS is an experimental, modular, operating-system project. The first target is a Limine-booted x86-64 kernel that can be built and tested in QEMU and VirtualBox-compatible virtual machines.

## Current rebuild branch
- Own 64 KiB kernel stack and x86-64 baseline compilation (no optional SIMD dependency in early kernel C).
- Exception IDT entries for CPU exception vectors 0-31 with serial panic diagnostics.
- CPUID vendor and NX/SMEP/SMAP/SSE2 capability reporting.
- Limine boot-memory-map discovery.
- Framebuffer welcome screen with serial-only fallback.
- Interactive COM1 serial terminal with help, about, cpu, mem, security, selftest, sha256 TEXT, clear, and halt commands.
- Portable SHA-256 implementation with host test vectors.

## Build

Install make, GCC/binutils (or an x86_64-elf cross-toolchain), QEMU, xorriso, and curl. Place the Limine binary release files under vendor/limine/, or let the Makefile download the pinned release.

Run these commands from the repository root:

    make test
    make check-elf
    make
    make run

make run starts QEMU with the qemu64 CPU model and a serial terminal. Type help in the terminal. Use make debug to start QEMU paused for GDB.

## Scope and limitations

This is not yet a general-purpose desktop OS. Storage/filesystems, user mode, processes, scheduler, keyboard/mouse, networking, audio, GPU acceleration, a full desktop, and compatibility runtimes remain future milestones. The current kernel targets x86-64 only; AArch64 and RISC-V require distinct architecture ports. Windows/Linux/macOS applications will not run merely because their files can be opened: each needs its executable format and OS ABI, or a VM/emulator.

See docs/ROADMAP.md and docs/BUILD-STATUS.md. Use an emulator for development; physical hardware validation has not been completed.
