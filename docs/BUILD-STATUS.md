# Build status

## v1.4 PS/2 keyboard interrupt foundation

The local APIC timer is programmed with divide-by-16 and calibrated against five 100 Hz PIT tick intervals. Calibration synchronizes the APIC counter start to a PIT tick edge, reads the APIC current count after the reference interval, and derives the reload count for the requested frequency. The timer uses periodic mode and IDT vector 0x40.

The IDT has a dedicated timer stub. Its dispatch path increments a separate APIC tick counter and writes the local APIC EOI register. The existing PIC/PIT timer continues running as the reference and fallback. At boot, NOVA waits for two APIC timer interrupts with a bounded timeout; if delivery fails, it masks the APIC timer and keeps the PIT path active.

## PS/2 keyboard IRQ path

After ACPI and IOAPIC discovery, NOVA resolves ISA IRQ1 to its MADT GSI override when present (otherwise GSI 1), validates polarity/trigger flags, prepares the 8042 controller with IRQ1 generation disabled, configures a masked fixed-delivery IOAPIC route to the current local APIC ID on vector 0x41, unmasks that single GSI, and enables the controller IRQ1 bit. The interrupt handler reads one scan code into a bounded ring buffer and sends a local APIC EOI. The main loop translates Set-1 make codes into ASCII. If setup fails, polling remains available.

All other IOAPIC routes remain masked. The PIT/PIC reference timer remains active.

## Verification

Host tests cover calibration arithmetic, IOAPIC route field encoding, invalid vectors/polarity/trigger combinations and Set-1 keyboard translation including shift and extended-key prefixes. QEMU Q35 BIOS CI must observe the local APIC timer boot marker, the keyboard route marker, and existing ACPI/MADT, PCI, IOAPIC, PAT/MMIO, PMM, VMM, heap and GDT/TSS/IST checks. A QMP test types the keyboard command into the guest and requires at least eight delivered keyboard IRQs with no ring-buffer overflows. The page-fault injection test remains mandatory.

## Scope not completed

The APIC timer is not device interrupt routing. No ISA source override is programmed, no IOAPIC route is unmasked, and no keyboard/network/storage device interrupt is delivered. IPI, SMP, PCIe ECAM, device drivers, storage/USB/input/display/network drivers, filesystems, userspace or desktop remain incomplete.

## Release discipline

Do not begin Oracle VirtualBox acceptance testing until every required item in `docs/RELEASE-GATE.md` has implementation and passing test evidence.
