# NOVA OS roadmap

## M1 — Repeatable x86_64 boot foundation
- [x] Limine x86_64 ELF entry and hybrid BIOS/UEFI ISO recipe
- [x] Dedicated private kernel stack
- [x] COM1 diagnostics and QEMU serial input
- [x] Framebuffer status display and shell text output
- [x] CPUID processor identification and feature reporting
- [x] Limine memory-map and HHDM discovery
- [x] SHA-256 text integrity command
- [x] CI build and QEMU BIOS boot smoke test

## M2 — CPU and fault foundations
- [x] Kernel GDT/code/data descriptors and 64-bit TSS
- [x] TSS RSP0 and dedicated IST1 double-fault, IST2 NMI and IST3 page-fault stacks
- [x] 256-entry IDT handed over with the new GDT
- [x] Fatal CPU exception diagnostics over serial
- [x] Page-fault CR2 and access-cause diagnostics
- [x] QEMU page-fault injection test for the IST3 diagnostic path
- [x] Legacy 8259 PIC remap and PIT timer at 100 Hz
- [x] QEMU boot-time timer-tick assertion
- [x] QEMU double-fault escalation test: non-present #PF gate, #PF→#NP escalation, and #DF captured on IST1
- [x] First IOAPIC device interrupt: PS/2 keyboard IRQ1 routed to vector 0x41 with local APIC EOI and QMP input verification
- [ ] Additional device IRQ routing, interrupt-source override cases and SMP interrupt setup

## M3 — Memory management
- [x] Physical page allocator restricted to USABLE ranges
- [x] Bitmap ownership tracking, reserved metadata pages, safe release and double-free rejection
- [x] Zero-filled frame allocation and host-side range/ownership tests
- [x] Four-level page-table walk for the active address space
- [x] Map, translate, unmap and local TLB invalidation
- [x] NXE and CR0.WP enablement; reject W+X on new mappings
- [x] PAT discovery and selection of UC/WT memory types for new mappings
- [x] Reject APIC MMIO when the existing HHDM alias has a conflicting cache type
- [x] Bounded page-backed kernel heap with alignment, split/coalesce and growth
- [x] Reclaim empty VMM-owned intermediate page-table pages after the final mapping is removed; QEMU verifies sibling retention and final reclamation
- [x] Reserve a dedicated 512 GiB user PML4 aperture; kernel-only VMM map/protect/unmap/guard APIs reject it, and host/QEMU verify W^X and user/kernel mapping policy
- [x] Add a bounded empty address-space root lifecycle: clone supervisor root entries, keep the user PML4 slot empty, translate shared kernel mappings, switch CR3, restore the kernel root and reclaim the clone; QEMU verifies the live kernel stack across the switch
- [x] Add bounded per-space single-page user map/protect/unmap primitives in cloned roots; verify kernel-root isolation, permission updates, frame return and user page-table reclamation in QEMU
- [x] Add generation-checked managed user-frame handles, cross-address-space mapping references, deferred release until the final unmap, stale-handle rejection and QEMU/host policy tests
- [x] Add bounded multi-page user virtual-memory regions with overlap/range validation, zeroed managed frames, region ownership and whole-region release; QEMU verifies user-root isolation, write/read access, stale-handle rejection and managed-frame reclamation
- [x] Propagate new and reclaimed kernel PML4 entries into all registered address-space clones; QEMU verifies a clone created before the kernel mapping sees map/protect/unmap changes
- [ ] Add SMP-safe TLB shootdowns and per-CPU address-space synchronization
- [x] Per-page 4 KiB mapping protection updates for write/user/execute/PAT flags; reject W+X and verify downgrade/restore in QEMU
- [x] Bounded 256-slot unmapped guard-page reservations that reject VMM mappings until explicitly released; QEMU verifies a write causes #PF at the reserved CR2 address
- [x] Reserve unmapped low/high boundary guard pages around the bounded 16 MiB kernel heap; QEMU verifies both mappings are blocked and supervisor writes fault on IST3 at both boundaries
- [x] Host-side and QEMU tests cover guard registry invalid addresses, duplicate rejection, 256-slot exhaustion, release and slot reuse
- [x] Add a page-backed kernel-stack allocator with unmapped low/high guards, bounded slots and rollback/reuse checks; host/QEMU validate guard faults and supervisor NX mappings
- [x] Switch the normal shell/input execution loop from the early boot stack to a guarded runtime kernel stack; QEMU verifies active RSP and faults on both live stack boundaries
- [x] Allocate a separate guarded supervisor/NX stack for TSS.RSP0, distinct from the live execution stack and all IST stacks; validate mapping/guard isolation, verify TSS read-back and fault both RSP0 guard boundaries in QEMU
- [x] Replace active TSS IST1/IST2/IST3 with three guarded page-backed stacks after PMM/VMM initialization; QEMU verifies TSS read-back, QMP NMI/IST2 delivery, and page-fault/double-fault guard behavior
- [ ] Add a guard to the fixed Limine entry stack; connect stack ownership to scheduler/context-switching and per-CPU stacks, then complete the existing page-table audit
- [ ] SMP-safe heap/PMM/VMM synchronization and fault-safe allocation paths
- [ ] Fault-safe copy between kernel and future user address spaces

## M4 — Firmware, buses, devices and storage
- [x] Limine RSDP discovery with physical-address handling for base revision 3
- [x] RSDP and RSDT/XSDT checksum and length validation
- [x] MADT topology parsing for local APIC, IOAPIC, ISA source overrides and x2APIC processor records
- [x] Read-only PCI configuration mechanism #1 enumeration across all 256 buses
- [x] Local xAPIC software enablement with MADT/MSR base validation and PAT-backed UC mapping
- [x] Dedicated spurious APIC vector handler; no EOI is issued for vector 255
- [x] IOAPIC UC MMIO mapping and controller ID/version validation
- [x] IOAPIC GSI-range and overlap validation
- [x] Every available IOAPIC redirection entry set to masked state, preserving its other route fields
- [x] PIT-calibrated periodic local APIC timer and dedicated vector 0x40 handler with local APIC EOI
- [x] Resolve PS/2 ISA IRQ1 through its MADT override (or default GSI) and target the current local APIC
- [ ] Generalize interrupt-source override coverage, destination policy and routing beyond the first keyboard IRQ
- [ ] Enable and test selected IOAPIC device routes with controlled EOI handling
- [ ] PCIe ECAM/MCFG support and PCI bridge/resource-tree management
- [ ] ACPI namespace/AML interpreter and power-management interfaces
- [ ] SMP discovery, per-CPU interrupt routing and synchronization
- [x] PS/2 keyboard IRQ path, bounded scan-code queue and Set-1 text translation
- [ ] Mouse, display and block-device drivers
- [ ] VFS and initial read-only filesystem
- [ ] Writable filesystem, mount permissions and crash-safe writes

## M5 — Userspace and execution
- [x] Minimal single-task ring-3 transition with separate RX user code/RW-NX user stack, DPL3 int 0x80 exit and bounded stdout-write syscalls; contain tested user-mode #UD, not-present #PF and write-to-RX protection faults, record/verify CR2 and error codes, return from task and reclaim it on QEMU BIOS/UEFI
- [x] Bounded copy-from/to-user helpers preflight every page, require registered managed frames and writable permissions for writes; QEMU verifies a cross-page copy and rejects RX destinations, unmapped pages, over-limit lengths and aperture overflow
- [x] Bounded 16-slot generation-checked process lifecycle with CREATED/READY/RUNNING/EXITED/FAULTED transitions; every sequential QEMU ring-3 smoke task is tracked, terminalized and released, with host tests for illegal transitions, table exhaustion and stale-handle reuse
- [x] Add a non-blocking DPL3 `read(stdin, buffer, length)` syscall backed by the PS/2 keyboard queue; preflight writable managed user memory and QMP-verify an injected key reaches and is echoed from the ring-3 buffer
- [ ] Broader syscall ABI (filesystem, process, time and device calls), multi-process scheduling, concurrent process isolation and per-CPU task ownership
- [ ] Preemptive scheduler, capabilities and SMP-safe context switching
- [ ] ELF64 loader, dynamic linking and init process
- [ ] Persistent shell and terminal applications

## M6 — Networking and defensive security
- [ ] Network drivers and packet buffers
- [ ] TCP/IP, DNS and TLS foundations
- [ ] Stateful firewall and safe diagnostics
- [ ] Signed packages, audit logs and update verification

## M7 — Graphics and desktop
- [ ] Window compositor and GPU/display driver abstraction
- [ ] Window manager, input routing and desktop shell
- [ ] Settings, file manager, terminal emulator and accessibility

## M8 — Compatibility and multi-architecture
- [ ] Linux-compatible ELF/syscall subset
- [ ] PE/Win32 compatibility research or a Windows VM manager
- [ ] Documented macOS VM/emulation constraints
- [ ] AArch64 and RISC-V 64 ports with architecture-specific CI

A checkbox is complete only when implementation and reproducible verification evidence exist. The APIC timer is local to the current processor. The first device IRQ milestone enables only PS/2 keyboard IRQ1 through a validated IOAPIC GSI and vector 0x41; all other device routes remain masked. Future targets and compatibility layers must remain labelled as planned until they pass tests. VirtualBox acceptance remains gated by the release checklist.
