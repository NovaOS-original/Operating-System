# Oracle VirtualBox acceptance testing — currently gated

> **Do not begin this test yet.** Oracle VirtualBox testing is intentionally deferred until every release-gate item in [RELEASE-GATE.md](RELEASE-GATE.md) has an implementation and passing automated evidence. These notes are for the eventual acceptance run, not an instruction to test the current development kernel.\n\n1. Build the hybrid ISO with `make` on a Linux build host, or download the ISO artifact from a successful GitHub Actions run.
2. Create a new virtual machine with **Type: Other** and **Version: Other/Unknown (64-bit)** (wording varies by VirtualBox release).
3. Assign at least 2 virtual CPUs and 512 MiB RAM; 1 GiB is a more comfortable development setting.
4. Attach `build/novaos.iso` as the virtual optical disk.
5. In System > Motherboard, leave I/O APIC enabled. Try EFI enabled or disabled according to which firmware path you are testing; the ISO contains BIOS and UEFI boot files.
6. In System > Processor, keep PAE/NX enabled when the option is available. Hardware virtualization (AMD-V/VT-x) and nested paging improve VM execution but are not a requirement for this simple guest kernel to run.
7. In Display, use the default VMSVGA/VBoxSVGA-compatible setting and 64–128 MiB video memory. If the framebuffer is unavailable, the kernel should still print diagnostics to COM1.
8. Start the VM. The NOVA status screen should appear. Use the VM window's keyboard for the shell. For serial diagnostics, attach a host serial pipe or use QEMU's `-serial stdio` mode.

## Important distinction

**Nested paging** is a host-side acceleration feature (EPT on Intel, NPT/RVI on AMD). **Nested VT-x/AMD-V** exposes virtualization instructions to a guest so it can run its own hypervisor. Neither should be confused with the CPU's basic x86_64 long-mode capability. NOVA's current guest kernel does not attempt to start a hypervisor.

If a VM reports a CPU-feature panic, capture the exact full error text, VM CPU model, firmware mode (BIOS/EFI), and the first serial output. Do not randomly toggle unrelated Windows Hyper-V settings or change the OS image without the actual diagnostic.
