# Build status

## v0.4 development branch

The interrupt milestone adds:
- A 256-entry x86_64 IDT using the active Limine code selector
- Assembly entry stubs for CPU exception vectors 0–31 and legacy PIC IRQ vectors 32–47
- Fatal exception reporting over COM1 and safe halt
- 8259 PIC remapping with only IRQ0 unmasked
- A 100 Hz PIT timer and an `uptime` shell command
- A boot-time wait for real timer ticks before announcing the shell

The CI workflow must compile/link the kernel, run host-side SHA-256 vectors, create the hybrid ISO and observe the timer-verification marker in QEMU. A green run proves only this tested QEMU configuration. It does not prove complete hardware support, UEFI execution, VirtualBox compatibility or full OS functionality.

## Release discipline

Do not start Oracle VirtualBox acceptance testing until the release gate is satisfied: memory management, exception safety, device/storage stack, userspace/process isolation, networking/security, compatibility layers, desktop and regression tests must all be implemented and verified. See `docs/RELEASE-GATE.md`.

A successful compile is not a boot test. A QEMU boot is not a physical-device test. A VirtualBox test on one host is not proof of support for every x86_64 processor.
