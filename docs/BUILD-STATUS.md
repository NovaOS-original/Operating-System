# Build status

## v1.4 — CPU, timer and keyboard interrupt foundation

### Limine framebuffer ABI correction and QEMU verification

The Limine framebuffer descriptor now follows the protocol layout: its first field is the framebuffer address, followed by width, height, pitch and pixel-format fields. The descriptor no longer incorrectly includes a leading revision field. Compile-time offset assertions protect the x86_64 ABI, and graphics initialization validates RGB mode, bytes-per-pixel, pitch, dimensions and channel masks before writing pixels.

The standard QEMU BIOS boot log now confirms a 1024x768, 32-bpp framebuffer with a 4096-byte pitch and reports the framebuffer console ready. The same boot verifies that the ACPI MADT IOAPIC ID matches the hardware register, all redirection entries are initially masked, and the PS/2 keyboard IRQ1 route is installed. A mismatch remains a fail-closed error; diagnostics retain the MADT ID and hardware ID for investigation.

CI explicitly requires the framebuffer-ready and IOAPIC initialization markers. The full QEMU pipeline passed BIOS and OVMF UEFI boots, keyboard IRQ injection, Ring-3 tests, NMI handling and guard/fault-injection checks. This is QEMU evidence; Oracle VirtualBox acceptance testing remains a separate step.

NOVA OS currently boots a freestanding x86_64 kernel through Limine. The local APIC timer is calibrated against five 100 Hz PIT tick intervals and uses periodic mode on IDT vector 0x40. The legacy PIT/PIC timer remains active as the reference and fallback.

The kernel installs a GDT, 64-bit TSS and 256-entry IDT. IST1 is assigned to double faults, IST2 to NMIs and IST3 to page faults. Fatal CPU exceptions are reported over COM1; page faults include CR2 and access-cause details.

## PS/2 keyboard IRQ path

After ACPI and IOAPIC discovery, NOVA resolves ISA IRQ1 to its MADT GSI override when present (otherwise GSI 1), validates polarity and trigger flags, and configures the IOAPIC route to the current local APIC ID on vector 0x41. The route remains masked while the 8042 command byte is written and read back. Only after the controller IRQ1 state is verified is the single keyboard GSI unmasked. This order prevents the controller's command-byte response from being consumed as a scan code by the keyboard ISR.

The interrupt handler reads scan codes into a bounded ring buffer and sends a local APIC EOI. The main loop translates Set-1 make codes into ASCII. If controller or route setup fails, NOVA remasks the route and retains polling fallback. All other IOAPIC routes remain masked.

## Fault verification

The normal QEMU CI boot validates the GDT/TSS, timers, PMM, VMM, heap, ACPI, PCI, APIC, IOAPIC and keyboard boot paths. A QMP test types into the guest and requires at least eight delivered keyboard IRQs with no ring-buffer overflow.

A separate page-fault test ISO provokes an unmapped access and verifies the page-fault diagnostic uses IST3. A separate double-fault test ISO temporarily clears the Present bit in the page-fault IDT gate and then provokes an unmapped write. The resulting #PF followed by #NP during exception delivery escalates to #DF; CI verifies vector 8, zero error code and the dedicated IST1 diagnostic. Both tests halt deliberately after reporting the exception.

Host tests cover SHA-256, PMM ownership/ranges, VMM permissions, heap policy, GDT layout, ACPI parsing, PCI parsing, APIC/IOAPIC policy, route encoding and keyboard scancode translation.

## Scope not completed

Only x86_64 is implemented. The APIC timer is local to the current processor. Only PS/2 keyboard IRQ1 is currently routed through the IOAPIC; additional ISA overrides, other device IRQs, IPI/SMP and per-CPU interrupt stacks remain incomplete. PCIe ECAM, PCI resource management, ACPI AML and power management, mouse/display/storage/USB/network drivers, filesystems, userspace, process isolation, networking, compatibility layers and a desktop environment are not implemented yet.

## Release discipline

Do not begin Oracle VirtualBox acceptance testing until every required item in `docs/RELEASE-GATE.md` has implementation and passing test evidence. The latest QEMU CI artifacts include the standard kernel/ISO, keyboard serial log, page-fault test ISO/log and double-fault test ISO/log.


## M3 — VMM-owned page-table reclamation

The active x86_64 VMM now tracks the physical pages it allocates for intermediate page-table levels. On unmap, it walks back up the affected four-level path and reclaims only tables that are fully empty and present in the VMM ownership registry. It verifies the parent entry still points to the exact table page, detaches that entry, executes a memory fence and invalidates the virtual address after detachment before returning the frame to PMM. If PMM refuses a release, the parent entry is restored and the virtual address is invalidated again.

Page-table pages inherited from Limine or otherwise not present in the VMM registry are never freed by this path. A bounded registry prevents untracked allocation: once its capacity is reached, new page-table allocations fail safely and return the candidate frame to PMM.

The QEMU boot probe maps two adjacent pages through the same branch. It verifies that unmapping the first page leaves the shared page-table levels intact, the sibling remains accessible, and unmapping the final sibling reclaims the empty VMM-owned levels. The CI boot check requires the explicit reclamation marker. The `vmm` terminal diagnostics report current VMM-owned and cumulatively reclaimed page-table page counts.

This is a single-address-space, single-CPU implementation. It does not yet provide multi-address-space lifecycle management, SMP shootdowns/locking, user-process address-space isolation, guard pages or a complete page-table audit.


## M3 — Per-page protection updates and guard reservations

The active VMM can update permissions on an existing 4 KiB leaf mapping with `nova_vmm_protect`. It validates flags using the same W^X and mutually exclusive cache-policy checks as `nova_vmm_map`, updates leaf write/user/NX/PAT bits, promotes ancestor write/user permissions when requested, clears ancestor NX when an executable leaf is requested, fences the update, and invalidates the affected virtual address. Permission downgrades are applied at the leaf so sibling mappings that share intermediate tables are not accidentally downgraded.

A bounded 256-entry guard registry can reserve an aligned canonical virtual page only when it is currently unmapped. While reserved, `nova_vmm_map` refuses to populate the address. The reservation must be explicitly released before the address can be mapped. These guard slots remain unmapped in hardware, so an access naturally raises a page fault; the software registry prevents accidental mapping through the VMM API.

QEMU normal-boot checks verify a mapped page can be made read-only and writable again, the effective permissions update as expected, and W+X is rejected. They also verify guard reservation blocks mapping, duplicate reservation is rejected, release restores normal mapping, and the reservation counter returns to its original value. A separate guard-fault ISO deliberately writes to the reserved address and requires the page-fault handler to report supervisor write access, a not-present fault, the exact CR2 guard address and the dedicated IST3 diagnostic.

The guard mechanism is not yet wired into kernel-stack, heap or thread-stack allocation. The registry and VMM are still single-CPU/single-address-space and require SMP-safe synchronization and TLB shootdowns before multi-core use.


## M3 — Kernel heap boundary guards

The kernel heap now reserves two unmapped virtual pages: one immediately before `NOVA_HEAP_VIRTUAL_BASE` and one immediately after the full 16 MiB heap arena. Heap initialization fails safely if either boundary cannot be reserved. Heap expansion checks the exclusive upper boundary before allocating or mapping pages, and every dynamic heap mapping remains inside the arena. The VMM's guard registry rejects attempts to map either reserved page.

Normal QEMU boot verifies both addresses are reported by the heap stats, both direct map attempts are rejected, neither address translates, duplicate reservations are rejected, and the heap's two guard entries remain reserved while allocator alignment/coalescing/growth/reuse tests pass.

A separate `NOVA_TEST_HEAP_GUARD_FAULT` ISO writes to the upper guard address, and a separate `NOVA_TEST_HEAP_GUARD_LOW_FAULT` ISO writes to the lower guard address after the heap allocator tests. CI requires supervisor write, not-present page faults on the dedicated IST3 path, with CR2 exactly equal to `0x0000500001000000` and `0x00004ffffffff000`, respectively. This proves both heap boundaries are actually unmapped in the hardware page tables.

The lower and upper heap guards are both exercised by separate QEMU images. CI requires the supervisor write fault to report the exact CR2 address at each boundary and use the dedicated IST3 handler. The fixed 64 KiB boot stack and future thread stacks do not yet use guard pages.


## M3 — Guard registry hardening

The 256-slot unmapped guard registry now uses a standalone pure policy module shared by kernel code and host tests. The policy validates aligned canonical virtual pages, rejects duplicate reservations, fails closed when capacity is exhausted, releases only registered entries, and allows a released slot to be reused. Registry counts are derived from the actual slot table rather than a separately maintained counter.

Host tests cover null pointers, zero capacity, page zero, unaligned and non-canonical addresses, duplicate requests while spare capacity remains, filling every slot, rejecting the next request, rejecting release of missing/invalid entries, release and reuse, and a valid high-canonical address.

The QEMU normal boot probe starts with the two permanent heap boundary guards, fills all remaining slots to exactly 256, verifies that a duplicate request and the next overflow address are rejected, releases every temporary reservation, and verifies the registry returns to its original count. The boot smoke test requires the guard-registry verification marker. This is still a single-CPU registry protected by local interrupt disable; SMP synchronization is not implemented.


## M3 — Guarded page-backed kernel stacks

A bounded x86_64 kernel-stack allocator now assigns each stack a fixed virtual slot in a dedicated high-canonical arena. Each slot contains an unmapped lower guard, between one and sixteen writable/NX supervisor stack pages, and an unmapped upper guard. Stack tops are page-aligned and suitable for later architecture-specific context setup; this milestone does not yet switch execution to these stacks.

Allocation reserves both guards before mapping frames. If construction fails, mapped pages are removed and frames returned; slots are quarantined rather than reused when rollback cannot prove ownership is restored. Free validates every frame translation and permission before unmapping, restores mappings/guards on recoverable failures, rejects stale handles, and only returns a slot to the allocator after complete release. The implementation uses the current VMM/PMM locking model and is not SMP-safe.

Host tests verify slot bounds, maximum stack size, canonical page alignment and isolation. The normal QEMU boot allocates a four-page stack, verifies zero-filled memory at both ends of every page, checks supervisor writable/NX translations, checks that guards reject mapping, frees and reuses the slot with a fresh generation, and requires guard counts to return to baseline. Separate fault-injection ISOs write to each guard; CI requires a not-present supervisor write #PF with the exact CR2 address on IST3.

The fixed 64 KiB Limine entry stack and the static TSS IST1/IST2/IST3 exception stacks are not converted in this milestone. No scheduler, thread creation, stack switching, per-CPU stacks or SMP locking is implemented yet.


## M3 — Guard-backed runtime exception stacks

After PMM, VMM and the guarded kernel-stack allocator are initialized, NOVA now allocates three independent four-page supervisor/NX stacks and atomically installs their tops into TSS IST1 (double fault), IST2 (NMI) and IST3 (page fault). The original static BSS IST stacks remain available during early boot, before the physical and virtual memory managers exist. The TSS handoff masks ordinary interrupts and the NMI source while updating all three pointers, then restores the prior interrupt/NMI state. A TSS read-back verifies all three pointers before the handoff is considered ready.

The normal QEMU boot requires the explicit dynamic-IST activation marker. A QMP test injects a real NMI after the handoff and verifies that the NMI handler runs through IST2. The double-fault injection now runs after this handoff and therefore exercises the guard-backed IST1. Lower/upper stack-fault images write to the active IST3 stack's own guard pages; CI verifies the exact CR2 addresses and confirms the page-fault handler itself successfully uses the new IST3 stack.

The fixed 64 KiB Limine entry stack and TSS RSP0 are unchanged. The kernel still has no ring-3 execution, scheduler, context switch, per-CPU stack ownership or SMP-safe memory management. Static early-boot IST buffers remain reserved in BSS as fallback storage; they are not dynamically reclaimed.


## M3 — Guarded runtime kernel execution stack

After memory management and guarded IST1/IST2/IST3 stacks are initialized, NOVA allocates a separate eight-page supervisor/NX kernel execution stack and calls the shell/input loop on it using a small x86_64 System V ABI stack-switch trampoline. The runtime entry validates that its live RSP lies inside the stack mapping before enabling interrupts and servicing serial/PS/2 input. The stack is kept allocated for the lifetime of the shell loop.

The 64 KiB Limine entry stack remains the early boot stack used while the allocator and hardware managers initialize; it is no longer the stack used by the continuing shell loop. A separate pair of QEMU fault-injection images write to the low and high guards of the active runtime stack. CI checks that the runtime RSP marker is present and that both accesses raise supervisor not-present #PFs with the exact CR2 addresses while the dynamic IST3 handler remains operational. After allocating the shell execution stack, NOVA allocates a second eight-page guarded supervisor/NX stack dedicated to TSS.RSP0. The entry stack is verified to have mapped writable, supervisor-only, NX pages, unmapped low/high guards and a virtual range disjoint from the live execution stack. TSS.RSP0 is pointed at this dedicated stack and read back. Host policy tests reject aliased RSP0, execution and IST stack tops; normal QEMU boot requires the distinct-stack marker. Two dedicated fault-injection ISOs write to the RSP0 stack's low and high guards; CI checks exact CR2 values and verifies the fault is safely caught through IST3.

TSS.RSP0 is prepared with a dedicated guarded stack but is not exercised by a privilege transition because NOVA has no ring-3 entry path yet. The kernel execution stack remains separate so a future user-to-kernel entry cannot overwrite suspended shell frames. This does not implement a scheduler or per-thread RSP0 selection. This milestone does not reclaim the early boot stack or provide per-thread/per-CPU stack ownership. PMM/VMM and guard registry operations remain single-CPU.


## M3 — Reserved user virtual-address aperture

The x86_64 four-level paging layout now reserves PML4 index 224, the 512 GiB interval beginning at `0x0000700000000000`, exclusively for future user-space mappings. The existing active-kernel VMM APIs validate kernel mappings as supervisor-only and reject every map, protect, unmap or global guard reservation that targets this aperture. User mappings must carry the user permission, remain inside the aperture and satisfy the same W^X/cache-policy checks. This prevents the kernel-only root or its global guard registry from accidentally consuming addresses reserved for future process roots.

Host tests verify the aperture boundaries, exact PML4 index/size, first and last valid pages, alignment, W^X rejection and user/kernel permission separation. The normal QEMU boot probe confirms the aperture is currently unmapped and both supervisor/user mapping attempts plus global guard reservation are rejected. This is a reservation and policy boundary only: NOVA does not yet create independent CR3 roots, map user pages, switch address spaces or run ring 3.


## M3 — Initial address-space root lifecycle

The VMM now supports a bounded registry of eight empty address-space root clones. Creation allocates a dedicated zero-filled PML4 page, copies the current kernel root entries so existing supervisor kernel, HHDM and device mappings remain visible, and leaves the reserved user PML4 index 224 empty. Root handles carry a generation and registry slot; stale, forged or already-released handles are rejected.

A clone can be inspected with a root-specific read-only translator, activated by loading its physical root into CR3, and safely returned to the original kernel root. Destruction is allowed only for an inactive registered clone whose reserved user slot is empty and whose shared kernel PML4 entries still match the original root; only the clone's own root page is returned to PMM. The implementation refuses to guess ownership or free shared kernel page tables.

The QEMU boot probe translates a live kernel stack address through the clone, switches CR3 to the clone, writes to the same kernel stack, checks translation again, restores the original CR3, destroys the clone and verifies the PMM free-page count returns to its baseline. CI requires the lifecycle marker.

This is not yet process isolation: no API maps user pages into the clone's reserved slot, there is no per-space user frame ownership or user page-table branch reclamation, and no ring-3 code runs. The current root can still be switched only on the single boot CPU; SMP TLB shootdowns and per-address-space synchronization remain unimplemented. Kernel mappings are shared snapshots of the existing root entries, so kernel mapping propagation to already-created clones is not yet generalized.


## M3 — Bounded per-address-space user mapping primitives

Cloned address spaces now support up to 256 single-page user mappings each inside the reserved user PML4 aperture. The kernel-only mapping API continues to reject this aperture. Per-space map, protect and unmap operations require an active registered handle, aligned non-zero physical frames, user permissions and the existing W^X/PAT policy. Protection updates promote shared ancestor permissions without demoting sibling mappings.

The mapped data frames remain caller-owned. Mapping does not transfer PMM ownership or add reference counts; the caller must keep every frame allocated until unmap succeeds. Empty VMM-owned user page-table branches are reclaimed when the final mapping is removed. The QEMU boot probe maps a frame into a clone, verifies the kernel root cannot translate the user address, activates the clone, writes through the mapping, changes it to read-only/NX, unmaps it, restores the kernel root and releases the caller-owned frame.

This is still a single-CPU memory-management foundation, not process isolation. Ring-3 execution, fault-safe user copies, per-process frame ownership/refcounts, multi-page process regions, kernel-map propagation and SMP TLB shootdowns remain unimplemented.


## M3 — Managed user-frame ownership and reference counting

The VMM now offers generation-checked handles for up to 2,048 managed user frames. A handle-validated map API verifies the live generation before mapping, while the legacy raw-physical API remains available for caller-owned frames. Mapping a managed frame into any registered clone increments its mapping reference count; each successful unmap decrements it. A release request marks the frame pending and prevents new mappings. The physical page is returned to PMM only when the last mapping is removed. If a PMM free attempt fails, the zero-reference pending record remains available for a safe retry.

Stale handles are rejected after a registry slot is reused with a new generation. Caller-owned physical frames remain supported by the existing map API, but they are not entered into the managed-frame registry and remain the caller's responsibility. A managed frame must be released through its generation-checked handle, not directly through PMM.

Host tests cover reference overflow, release-pending map rejection, decrement-to-zero behavior and reclamation eligibility. The QEMU boot probe maps one managed page through two virtual aliases in one clone and another clone, verifies a reference count of three, requests release, proves new mappings are rejected, removes mappings one by one, confirms deferred reclamation on the final unmap, and checks that a stale handle cannot release a frame after slot reuse.

This remains a single-CPU memory-management layer. It does not yet provide process-wide multi-page regions, ring-3 execution, per-process virtual memory policies, SMP locks or TLB shootdowns.
