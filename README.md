# NOVA OS

NOVA OS is an independent operating-system research project. Its current implementation is a 64-bit x86_64 kernel loaded by Limine. It is being developed in milestones and is not yet a complete desktop operating system.

## v1.4 development foundation

- x86_64 ELF kernel with hybrid Limine BIOS/UEFI ISO, framebuffer console and PS/2/serial input
- Kernel GDT/TSS, IDT, dedicated IST stacks, exception diagnostics and 100 Hz PIT reference timer
- Bitmap-backed physical page allocator, four-level page mapper with owned-table reclamation, per-page protection updates and reserved guard-page slots, a 16 MiB heap with low/high guards, and a page-backed dynamic kernel-stack allocator with low/high guards
- NXE, CR0.WP, W+X checks and active PAT-derived UC/WT memory types
- Validated ACPI RSDP/SDT and MADT topology discovery, including IOAPIC and ISA IRQ override records
- Read-only PCI configuration mechanism #1 enumeration
- Local xAPIC MMIO initialization, spurious-vector handling, and a PIT-calibrated 100 Hz periodic local APIC timer on vector 0x40
- IOAPIC UC MMIO discovery and validation; all redirection entries start masked, and only the PS/2 keyboard IRQ1 route is enabled
- First routed PS/2 keyboard interrupt: ACPI-resolved IRQ1/GSI to vector 0x41, bounded scan-code queue and local APIC EOI
- Host-side policy tests, QEMU BIOS and OVMF UEFI boot tests of the hybrid ISO, page-fault IST3 and double-fault IST1 checks, QMP keyboard-input test, shared page-table reclamation, protection updates, guard-registry exhaustion/reuse, generic guard faults, lower/upper heap boundary faults, guarded kernel-stack allocation/reuse, active TSS IST1/2/3 handoff, QMP-injected NMI/IST2 test, guarded runtime shell-stack switch, isolated guarded TSS RSP0 setup, RSP0 boundary-fault tests and live stack/IST guard-fault tests

The APIC timer is a local timer source. The keyboard is the first device interrupt routed through the IOAPIC; NOVA enables only IRQ1 and keeps all other device routes masked. The controller command byte is verified while the IOAPIC route is still masked, before route unmasking. QEMU CI verifies the keyboard path and the page-fault/double-fault IST handlers. The PIT remains active as the calibration reference and fallback. Mouse, storage, display, network and other device interrupts, PCIe ECAM, IPI/SMP, filesystems, USB, a general userspace runtime, application compatibility and desktop remain future work. QEMU now verifies a minimal CPL3 transition with a separate user code/stack mapping and a scalar-only exit syscall. The VMM now includes bounded multi-page user regions backed by separately allocated, zeroed managed frames, with overlap/range checks and region-wide reclamation verified in QEMU.

## Task-context contract

The x86_64 saved-frame layout, host-tested validation rules, initial Ring-3 frame constructor and cooperative scheduler handoff are documented in [docs/TASK-CONTEXT.md](docs/TASK-CONTEXT.md). The scheduler milestone adds a bounded round-robin selector, a voluntary yield syscall, per-task guarded kernel stacks, per-task address spaces, CR3/TSS.RSP0 switching on one CPU, and deterministic two-task BIOS/UEFI QEMU tests. The scheduler is cooperative, not preemptive or SMP. The QEMU regression also injects a controlled Ring-3 `#UD` in task A, verifies that A becomes FAULTED, and proves task B resumes, finishes its remaining work and exits before the test reclaims both tasks' resources. This is a narrow fault-containment test, not production-grade isolation or proof that every user exception is contained.

## Build

Install `make`, GCC/binutils, `curl`, `tar`, `xorriso` and QEMU.

```sh
make ARCH=x86_64 test-host
make ARCH=x86_64 kernel
make ARCH=x86_64
make run
```

For a cross compiler, use `make CROSS=x86_64-elf- kernel`.

## Terminal commands

`help`, `cpu`, `memory`, `pmm`, `vmm`, `heap`, `acpi`, `pci`, `lapic`, `ioapic`, `keyboard`, `vm`, `uptime`, `compat`, `sec audit`, `sec tools`, `sha256 TEXT`, `netcheck`, `firewall`, `clear`, `reboot`, `halt`.

The `lapic` report includes local timer calibration and status. The `ioapic` report describes configured and unmasked routes; in this milestone, only the PS/2 keyboard IRQ1 route may be unmasked.

## Oracle VirtualBox status

**Do not start VirtualBox acceptance testing yet.** GitHub Actions now boots the hybrid ISO under both QEMU BIOS and OVMF UEFI, but this is not an Oracle VirtualBox acceptance run. The release gate still includes additional IOAPIC device IRQ delivery and EOI tests, SMP, storage/filesystems, USB and device drivers, general ring-3/process isolation, networking/security, compatibility layers, graphics desktop, physical-hardware validation and an actual VirtualBox BIOS/UEFI test matrix. See [docs/RELEASE-GATE.md](docs/RELEASE-GATE.md).

## Compatibility and security

Only x86_64 is currently built. Linux ELF, Windows PE/Win32 and Apple Mach-O applications are not yet natively executable. The VMM can switch between registered address spaces on the current single CPU; only one executes at a time. It can clone a kernel root that shares current supervisor mappings and provides bounded per-space single-page map/protect/unmap primitives inside the reserved user aperture. Caller-owned physical frames remain supported. For managed user frames, NOVA provides generation-checked allocation handles, a handle-validated mapping API and reference counts across address spaces; a release request is deferred until the final mapping is removed. The registry is bounded to 2,048 managed frames. The VMM now propagates newly created/reclaimed kernel PML4 entries into registered clones on the single CPU, and supports bounded eager multi-page user regions with region-wide release. A bounded 16-slot, generation-checked process table now tracks CREATED, READY, RUNNING, EXITED and FAULTED states for the sequential ring-3 smoke tasks. The test scheduler alternates two cooperative tasks on one CPU; preemption, SMP, per-CPU lifecycle state, SMP TLB shootdowns, lazy page commitment, a broad syscall ABI, independently owned stdin queues and general user-fault containment remain unimplemented. A minimal single-task ring-3 test enters through IRETQ, supports scalar exit and bounded stdout-write DPL3 syscalls, and contains deliberate user-mode invalid-opcode (#UD), not-present page (#PF) and write-to-RX protection faults under BIOS and UEFI QEMU, checking CR2, page-fault error codes and task cleanup. The initial write call copies at most 255 bytes from a validated managed user buffer into a kernel buffer before sending text to serial. The syscall ABI also provides non-blocking `read(stdin, buffer, length)` from the PS/2 keyboard queue, with managed writable-buffer preflight and a QMP test that injects and echoes a key. Bounded copy-from/to-user helpers preflight complete ranges, require managed user frames and enforce writable permissions; QEMU tests a cross-page transfer and rejection cases. The heap arena and the new dynamic kernel-stack allocator use low/high guard pages. The fixed Limine entry stack remains an unguarded early-boot stack; the shell/input loop switches to its own page-backed guarded runtime stack. The TSS uses three page-backed guarded IST stacks after PMM/VMM initialization, while static BSS IST buffers remain as early-boot fallback storage. TSS RSP0 now points to its own guarded supervisor/NX entry stack, separate from the live kernel execution stack and the three IST stacks, and is read back during boot. The Ring-3 tests now include sequential syscall/fault smoke tests and a two-task cooperative context-switch test with separate user roots and guarded kernel stacks. This remains an early single-CPU research kernel, not hardened software and not suitable for sensitive workloads. Multi-process address spaces and SMP-safe mapping/protection/guard operations and TLB shootdowns are not implemented. The kernel is an early research OS, not hardened software and not suitable for sensitive workloads.
