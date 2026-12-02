# Build status

The main branch contains the initial x86_64/Limine diagnostic kernel. Its GitHub Actions workflow has passed a QEMU BIOS serial smoke test for the current base revision. That does not establish physical-hardware compatibility or a complete desktop OS.

The `rebuild/v0.3-interactive-foundation` branch adds a framebuffer shell, PS/2 and serial input polling, CPUID reporting, Limine memory-map reporting and a SHA-256 shell utility. Its own CI run must pass before the milestone is called boot-verified.

A successful compile is not a boot test. A QEMU test is not a physical-device test. A VirtualBox test on one host is not proof of support for every x86_64 processor. Check the matching GitHub Actions run and retain its serial log and ISO artifact.
