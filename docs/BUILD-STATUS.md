# Build status

## v1.4 — CPU, timer and keyboard interrupt foundation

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
