# Build status

## v0.9 GDT/TSS/IST fault-foundation milestone

The kernel installs a dedicated GDT with 64-bit kernel code/data descriptors and a 64-bit TSS. The TSS uses the boot stack as RSP0 and provides separate 16 KiB IST stacks for double faults, NMIs and page faults. The GDT loader reloads CS and data selectors, loads TR and hands over to the new IDT; the kernel verifies CS=0x08, TR=0x18 and the IDTR base/limit.

The page-fault handler reports CR2 and decodes common access and protection bits. GitHub Actions host tests validate TSS descriptor packing and vector-to-IST assignment. QEMU runs the normal boot path and a separate fault-injection ISO that deliberately writes to an unmapped canonical address; the test requires the IST3 diagnostic, CR2 output and a not-present cause.

This still does not enable ring-3 applications. A dedicated double-fault injection test, APIC/IOAPIC, SMP and per-CPU stacks remain outstanding. The GDT/TSS is a privilege-transition prerequisite, not proof that user-mode isolation or security is ready.

## Release discipline

Do not begin Oracle VirtualBox acceptance testing until every required release item in `docs/RELEASE-GATE.md` has implementation and passing test evidence. A successful compile is not a boot test. A QEMU test is not a physical-device test. A VirtualBox test on one host is not proof of support for every processor.
