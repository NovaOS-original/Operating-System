# Build status

The initial repository milestone passed its recorded QEMU serial smoke test on 15 October 2026. That test proved only that the minimal kernel reached its serial halt marker. It did not prove desktop, storage, networking, process, or security functionality.

The foundation rebuild adds a private 64 KiB kernel stack, an x86-64 baseline compiler target, exception IDT gates for CPU vectors 0-31, CPUID capability reporting, Limine memory-map discovery, a framebuffer welcome screen, an interactive COM1 serial shell, and SHA-256 with host-side test vectors.

Local verification performed in the development container:
- make test: passed three SHA-256 test vectors.
- make check-elf: compiled and linked the kernel, confirmed ELF64 output, and confirmed no unresolved symbols.
- QEMU/ISO boot: not run in this container because QEMU, xorriso, and the pinned Limine release files are unavailable here. The GitHub Actions workflow now builds the ISO and checks for the interactive-terminal serial marker using a baseline qemu64 CPU model.

Do not call this a general-purpose OS release. The kernel is still ring-0-only, with no user processes, scheduler, physical/virtual allocator, storage driver, filesystem, network stack, keyboard/mouse driver, or complete desktop. Physical hardware testing remains outstanding.
