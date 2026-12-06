# NOVA OS release gate — before Oracle VirtualBox testing

Oracle VirtualBox is an acceptance environment, not a substitute for implementing the OS. Do not declare a test-ready release until the following scope is met and CI evidence is attached.

## Platform and boot
- [ ] Document the exact supported x86_64 CPU baseline and required extensions.
- [ ] Complete separate architecture ports and CI for any additional promised target (AArch64, RISC-V 64, etc.). Do not advertise "all processors".
- [x] Verify the hybrid Limine ISO boots under QEMU BIOS and OVMF UEFI; CI checks kernel, VMM and shell markers on both paths.
- [ ] Verify BIOS and UEFI boot in Oracle VirtualBox on documented versions/settings; test recovery and panic behavior deterministically.
- [x] Kernel GDT/TSS and 256-entry IDT with IST1/IST2/IST3 for double fault, NMI and page fault.
- [x] Local xAPIC software enablement with MADT/MSR base validation and a UC PAT-backed MMIO mapping; vector 255 is handled as spurious.
- [x] IOAPIC controllers discovered through UC MMIO; IDs, versions and GSI ranges validated; all available redirection entries verified masked.
- [x] First PS/2 keyboard IOAPIC route resolves IRQ1 through the MADT override (or default GSI) and targets the current local APIC.
- [ ] Additional device routes, exhaustive ISA override cases, SMP/IPI and per-CPU interrupt stacks.

## Memory and reliability
- [x] Physical page allocator with reserved-range safety, ownership bitmap, release and double-free tests.
- [x] Initial x86_64 single-address-space page mapper with permission checks, NX and W^X rejection.
- [ ] Complete PAT/memory-type and page-attribute audit of every existing mapping, beyond the checked APIC HHDM aliases.
- [x] Reclaim empty intermediate page-table pages allocated and owned by the VMM after the final leaf mapping is unmapped; QEMU verifies sibling mappings keep shared tables alive until the final unmap.
- [x] Reserve a dedicated user PML4 aperture and reject user mappings through the kernel root; host/QEMU verify the boundary and permission policy.
- [x] Clone a bounded empty address-space root, preserve shared supervisor kernel mappings, activate/restore CR3 and reclaim the clone after QEMU confirms the live kernel stack remains accessible.
- [x] Add bounded per-space single-page user map/protect/unmap primitives for cloned roots; QEMU verifies the kernel root cannot translate the user page, permission changes, unmap and page-table reclamation. Physical data frames remain caller-owned.
- [x] Add generation-checked managed user-frame allocation, mapping reference counts across cloned roots, deferred release after the last unmap, stale-handle rejection and QEMU/host policy tests. Caller-owned physical frames remain supported.
- [x] Add bounded multi-page user regions with managed zeroed frames, overlap/range checks, region ownership and whole-region release; QEMU verifies isolation, access and reclamation.
- [x] Propagate newly created and reclaimed kernel PML4 entries to all existing address-space clones; QEMU verifies map/protect/unmap propagation.
- [ ] Add SMP-safe TLB shootdowns, real ring-3 process isolation and per-CPU synchronization.
- [x] Bounded 16 MiB single-kernel page-backed heap with alignment, coalescing, growth and invalid/double-free checks.
- [x] Per-page 4 KiB protection-update API for existing mappings; QEMU verifies read-only downgrade, writable restoration and W+X rejection.
- [x] Bounded software guard-page reservation registry blocks ordinary VMM mapping while a virtual page is reserved; QEMU verifies the expected supervisor #PF/CR2/IST3 result.
- [x] Reserve low/high unmapped guard pages around the 16 MiB kernel heap; QEMU verifies map rejection at both boundaries and supervisor write faults at both exact boundary CR2 addresses through IST3.
- [x] Host-side and QEMU tests cover guard registry invalid-address rejection, duplicate rejection while space remains, full 256-slot exhaustion, release and slot reuse.
- [x] Bounded page-backed dynamic kernel-stack allocator with unmapped low/high guards; host layout tests and QEMU permission, allocation, release/reuse and exact guard-fault tests.
- [x] Replace active TSS IST1/IST2/IST3 with three independently guarded page-backed stacks after PMM/VMM startup; QEMU verifies read-back, page-fault IST3 guards and double-fault IST1 use.
- [x] Switch the live kernel shell/input loop to a guarded page-backed execution stack; QEMU verifies active RSP and both lower/upper guards.
- [x] Update TSS.RSP0 to the guarded runtime stack and verify read-back; add a minimal CPL3 IRETQ transition and scalar-only DPL3 int 0x80 exit syscall, verified by QEMU BIOS and OVMF UEFI boot tests.
- [ ] Convert the fixed Limine entry stack and future user RSP0 to guarded/runtime ownership; scheduler/context switching, per-CPU stacks, SMP locking, corruption hardening and process arenas.
- [x] Page-fault CR2/cause diagnostics and QEMU IST3 fault-injection test; dedicated DF/NMI/PF IST stacks are installed.
- [x] Deliberate double-fault injection: provoke #PF with a non-present #PF IDT gate and verify #DF on IST1 in QEMU.
- [x] QMP-injected NMI test verifies the active guarded TSS IST2 stack.
- [ ] Broader fault-injection tests for invalid-opcode, additional stack corruption, page-table and memory-exhaustion cases.

## OS services
- [x] ACPI RSDP/SDT checksum validation and MADT IOAPIC/ISA override topology decoding.
- [x] Read-only PCI mechanism #1 enumeration (no BAR assignment or bus mastering).
- [x] PIT-calibrated local APIC periodic timer with vector 0x40, local EOI and QEMU two-tick boot check.
- [x] First selected device IRQ: PS/2 keyboard IRQ1 resolved through MADT to an IOAPIC GSI, vector 0x41, with local APIC EOI and QEMU QMP input verification.
- [ ] Additional ISA interrupt-source overrides, device IRQ delivery, and EOI/routing tests.
- [ ] PCIe ECAM, bridge resource management and stable drivers for storage, USB, keyboard, pointer, display and audio devices.
- [ ] VFS, read/write filesystem, mount policy, file permissions and crash-safe behavior.
- [x] Controlled single-task ring-3 transition with RX code, RW-NX stack, scalar exit and bounded stdout-write syscalls, with tested user-mode #UD, not-present #PF and write-to-RX protection-fault containment; QEMU BIOS/UEFI verifies returned values, output, CR2/error codes, task return and memory cleanup.
- [x] Bounded copy-from/to-user helpers for registered managed frames; full-range preflight, writable checks and cross-page/rejection tests run in QEMU.
- [x] Bounded 16-slot generation-checked process lifecycle with CREATED/READY/RUNNING/EXITED/FAULTED transitions; each sequential ring-3 smoke task is terminalized and its record released, with host tests for invalid transitions, capacity and stale generations.
- [x] Non-blocking ring-3 stdin read from the PS/2 keyboard queue; validate writable managed user buffers and verify QMP-injected input is copied into and echoed from the user buffer.
- [x] Narrow single-CPU cooperative Ring-3 two-task regression: task A's deliberate `#UD` is recorded as FAULTED, task B resumes and exits, and both tasks' resources are reclaimed; BIOS/UEFI QEMU checks enforce the output order.
- [ ] General ring-3 runtime and syscall ABI, arbitrary validated user-copy policy beyond managed frames, containment for all user exceptions, scheduler, concurrent multiple processes/threads and complete process isolation.
- [ ] Init/service manager, user accounts, login/session handling and persistent configuration.

## Networking and security
- [ ] NIC drivers, TCP/IP, DNS and TLS certificate verification.
- [ ] Active stateful firewall with deny-by-default policy and test coverage.
- [ ] Signed packages/updates, secure update and rollback policy, audit logs.
- [ ] Security review, static analysis, fuzzing and negative tests.

## Compatibility
- [ ] Native NOVA application format/ABI documented and supported.
- [ ] Linux ELF compatibility subset and documented supported syscall/API coverage.
- [ ] Windows PE/Win32 compatibility layer or a working, isolated Windows VM workflow.
- [ ] macOS/Mach-O support explicitly scoped; proprietary Apple frameworks and licensing constraints must be respected. Do not promise arbitrary macOS apps.
- [ ] Unsupported binaries are rejected safely, not executed based on extension alone.

## Desktop and usability
- [ ] Compositor/window manager, reliable graphics and input drivers.
- [ ] Settings, file manager, terminal, accessibility and crash recovery.
- [ ] Installer, boot entries, persistent updates, recovery path and user documentation.

## Automated and manual test evidence
- [ ] Host-side unit/integration tests for memory, VFS, parsers, syscall validation and crypto.
- [x] QEMU BIOS and OVMF UEFI automated boot smoke tests of the hybrid ISO, with kernel and VMM boot markers.
- [ ] Interactive shell tests, including keyboard input on BIOS and UEFI boot paths.
- [ ] QEMU regression suites for CPU faults, memory exhaustion, storage and networking.
- [ ] Repeatable CI artifacts: kernel, ISO, logs, test results and checksums.
- [ ] Only after all the above pass: Oracle VirtualBox BIOS/UEFI acceptance and snapshots on documented host configurations.

A checkbox is complete only when code exists and tests prove it. The current VMM reclaims only empty intermediate page tables allocated by its own bounded ownership registry; inherited Limine tables are not freed. QEMU verifies a sibling mapping keeps shared page tables allocated until the final unmap, and that owned pages are then reclaimed. This implementation is for the current single address space and is not SMP-safe. v1.4 includes a PIT-calibrated local APIC timer, QEMU-verified PS/2 keyboard IRQ1 delivery through the IOAPIC, page-fault IST3 testing, and double-fault IST1 testing. Only the keyboard route is unmasked; all other IOAPIC routes remain masked. SMP/IPI, additional device IRQs, PCIe resource management, storage/filesystems, userspace, networking, compatibility and desktop gates remain open.
