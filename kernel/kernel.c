#include <stddef.h>
#include <stdint.h>
#include "limine.h"
#include "nova/cpu.h"
#include "nova/graphics.h"
#include "nova/keyboard.h"
#include "nova/interrupts.h"
#include "nova/pmm.h"
#include "nova/vmm.h"
#include "nova/heap.h"
#include "nova/kstack.h"
#include "nova/gdt.h"
#include "nova/serial.h"
#include "nova/sha256.h"
#include "nova/acpi.h"
#include "nova/pci.h"
#include "nova/lapic.h"
#include "nova/ioapic.h"
#include "nova/process.h"

LIMINE_REQUESTS_START_MARKER
static volatile uint64_t limine_requests_start[] = {
    0xf6b8f4b39de7d1ae, 0xfab91a6940fcb9cf
};

LIMINE_BASE_REVISION(3);

static volatile struct limine_framebuffer_request framebuffer_request LIMINE_REQUEST = {
    .id = { LIMINE_FRAMEBUFFER_REQUEST_ID },
    .revision = 0,
    .response = NULL
};

static volatile struct limine_memmap_request memory_map_request LIMINE_REQUEST = {
    .id = { LIMINE_MEMMAP_REQUEST_ID },
    .revision = 0,
    .response = NULL
};

static volatile struct limine_hhdm_request hhdm_request LIMINE_REQUEST = {
    .id = { LIMINE_HHDM_REQUEST_ID },
    .revision = 0,
    .response = NULL
};

static volatile struct limine_rsdp_request rsdp_request LIMINE_REQUEST = {
    .id = { LIMINE_RSDP_REQUEST_ID },
    .revision = 0,
    .response = NULL
};

static volatile uint64_t limine_requests_end[] LIMINE_REQUESTS_END_MARKER = {
    0xadc0e0531bb10d03, 0x9572709f31764c62
};

static struct nova_cpu_info cpu_info;
static char input_line[128];
static size_t input_length;
static uint8_t swallow_line_feed;
static struct nova_kernel_stack guarded_ist_stacks[3];
static uint8_t guarded_ist_stacks_installed;
static uint8_t guarded_ist_stacks_ready;
static struct nova_kernel_stack guarded_runtime_stack;
static struct nova_kernel_stack guarded_rsp0_stack;
static uint8_t keyboard_irq_active;

static inline void outb(uint16_t port, uint8_t value) {
    __asm__ volatile ("outb %0, %1" : : "a"(value), "Nd"(port));
}

static void console_putc(char c) {
    if (c == '\n') {
        nova_serial_putc('\r');
        nova_serial_putc('\n');
    } else {
        nova_serial_putc(c);
    }
    nova_gfx_putc(c);
}

static void console_write(const char *text) {
    if (text == NULL) return;
    while (*text != '\0') console_putc(*text++);
}

static void console_prompt(void) { console_write("NOVA> "); }

static int text_equal(const char *left, const char *right) {
    while (*left != '\0' && *right != '\0') {
        char a = *left++;
        char b = *right++;
        if (a >= 'a' && a <= 'z') a = (char)(a - 'a' + 'A');
        if (b >= 'a' && b <= 'z') b = (char)(b - 'a' + 'A');
        if (a != b) return 0;
    }
    return *left == '\0' && *right == '\0';
}

static char *skip_spaces(char *text) {
    while (*text == ' ' || *text == '\t') ++text;
    return text;
}

static void print_unsigned(uint64_t value) {
    char buffer[24];
    size_t count = 0;
    if (value == 0) { console_putc('0'); return; }
    while (value != 0 && count < sizeof(buffer)) {
        buffer[count++] = (char)('0' + (value % 10u));
        value /= 10u;
    }
    while (count > 0) console_putc(buffer[--count]);
}

static void print_hex_byte(uint8_t value) {
    static const char digits[] = "0123456789abcdef";
    console_putc(digits[(value >> 4) & 0x0fu]);
    console_putc(digits[value & 0x0fu]);
}

static void print_memory_summary(void) {
    struct limine_memmap_response *map = memory_map_request.response;
    if (map == NULL || map->entries == NULL) {
        console_write("Memory map: unavailable from bootloader.\n");
        return;
    }

    uint64_t usable_bytes = 0;
    uint64_t highest_address = 0;
    uint64_t usable_regions = 0;
    for (uint64_t i = 0; i < map->entry_count; ++i) {
        const struct limine_memmap_entry *entry = map->entries[i];
        if (entry == NULL) continue;
        if (entry->type == LIMINE_MEMMAP_USABLE) {
            if (usable_bytes <= UINT64_MAX - entry->length)
                usable_bytes += entry->length;
            ++usable_regions;
        }
        if (entry->base <= UINT64_MAX - entry->length &&
            entry->base + entry->length > highest_address)
            highest_address = entry->base + entry->length;
    }
    console_write("Usable RAM reported: ");
    print_unsigned(usable_bytes / (1024u * 1024u));
    console_write(" MiB across ");
    print_unsigned(usable_regions);
    console_write(" regions.\nHighest described physical address: 0x");
    for (int shift = 60; shift >= 0; shift -= 4) {
        const uint8_t digit = (uint8_t)((highest_address >> (uint32_t)shift) & 0x0fu);
        static const char hex[] = "0123456789abcdef";
        console_putc(hex[digit]);
    }
    console_write(".\n");
}

static void print_pmm_summary(void) {
    struct nova_pmm_stats stats;
    nova_pmm_get_stats(&stats);
    if (!stats.ready) {
        console_write("Physical page allocator: unavailable.\n");
        return;
    }
    console_write("Usable physical frames: ");
    print_unsigned(stats.total_usable_pages);
    console_write("\nFree frames: ");
    print_unsigned(stats.free_pages);
    console_write("\nAllocated frames: ");
    print_unsigned(stats.allocated_pages);
    console_write("\nReserved metadata frames: ");
    print_unsigned(stats.metadata_pages);
    console_write("\nManaged memory regions: ");
    print_unsigned(stats.region_count);
    console_write("\n");
}

static void print_vmm_summary(void) {
    struct nova_vmm_stats stats;
    nova_vmm_get_stats(&stats);
    if (!stats.ready) {
        console_write("Virtual-memory manager: unavailable.\n");
        return;
    }
    console_write("Virtual-memory manager: active (four-level paging).\n");
    console_write("NXE: ");
    console_write(stats.nx_enabled ? "enabled" : "unavailable");
    console_write("; CR0.WP: ");
    console_write(stats.write_protect_enabled ? "enabled" : "disabled");
    console_write("\nCurrent root physical page: 0x");
    static const char hex[] = "0123456789abcdef";
    for (int shift = 60; shift >= 0; shift -= 4)
        console_putc(hex[(stats.root_physical >> (uint32_t)shift) & 0x0fu]);
    console_write("\nMap operations: ");
    print_unsigned(stats.map_operations);
    console_write("; unmap operations: ");
    print_unsigned(stats.unmap_operations);
    console_write("\nProtect operations: ");
    print_unsigned(stats.protect_operations);
    console_write("; reserved guard pages: ");
    print_unsigned(stats.guard_pages_reserved);
    console_write("\nVMM-owned page-table pages: ");
    print_unsigned(stats.owned_page_table_pages);
    console_write("; reclaimed empty pages: ");
    print_unsigned(stats.reclaimed_page_table_pages);
    console_write("\nNew mappings reject W+X permission combinations.\n");
}

static void print_heap_summary(void) {
    struct nova_heap_stats stats;
    nova_heap_get_stats(&stats);
    if (!stats.ready) {
        console_write("Kernel heap: unavailable.\n");
        return;
    }
    console_write("Kernel heap: active.\nCommitted bytes: ");
    print_unsigned(stats.committed_bytes);
    console_write(" / ");
    print_unsigned(stats.capacity_bytes);
    console_write("\nAllocated blocks: ");
    print_unsigned(stats.allocated_blocks);
    console_write("; free blocks: ");
    print_unsigned(stats.free_blocks);
    console_write("\nFree payload bytes: ");
    print_unsigned(stats.free_bytes);
    console_write("\n");
}

static void print_hex16(uint16_t value) {
    print_hex_byte((uint8_t)(value >> 8));
    print_hex_byte((uint8_t)value);
}

static void print_hex64(uint64_t value) {
    static const char digits[] = "0123456789abcdef";
    for (int shift = 60; shift >= 0; shift -= 4)
        console_putc(digits[(value >> (uint32_t)shift) & 0x0fu]);
}

static void print_acpi_summary(void) {
    struct nova_acpi_summary summary;
    nova_acpi_get_summary(&summary);
    if (!summary.ready) {
        console_write("ACPI discovery: unavailable or invalid.\n");
        return;
    }
    console_write("ACPI root: ");
    console_write(summary.root_is_xsdt ? "XSDT" : "RSDT");
    console_write("; revision: ");
    print_unsigned(summary.revision);
    console_write("; validated tables: ");
    print_unsigned(summary.table_count);
    console_write("\nMADT local APIC address: 0x");
    print_hex64(summary.local_apic_physical_address);
    console_write("\nEnabled local APIC entries: ");
    print_unsigned(summary.enabled_local_apic_count);
    console_write("; IOAPIC entries: ");
    print_unsigned(summary.io_apic_count);
    console_write(" (stored ");
    print_unsigned(summary.io_apics_stored);
    console_write("); IRQ overrides stored: ");
    print_unsigned(summary.irq_overrides_stored);
    console_write("; interrupt overrides: ");
    print_unsigned(summary.interrupt_source_override_count);
    console_write("\nFADT: ");
    console_write(summary.found_fadt ? "yes" : "no");
    console_write("; HPET: ");
    console_write(summary.found_hpet ? "yes" : "no");
    console_write("; MCFG: ");
    console_write(summary.found_mcfg ? "yes" : "no");
    console_write("\n");
}

static void print_pci_summary(void) {
    struct nova_pci_summary summary;
    nova_pci_get_summary(&summary);
    if (!summary.ready) {
        console_write("PCI enumeration: not initialized.\n");
        return;
    }
    console_write("PCI configuration mechanism #1 found ");
    print_unsigned(summary.total_devices);
    console_write(" functions; showing ");
    print_unsigned(summary.stored_devices);
    console_write(" entries");
    if (summary.truncated) console_write(" (record list truncated)");
    console_write("\n");

    for (uint16_t i = 0; i < summary.stored_devices; ++i) {
        const struct nova_pci_device *device = &summary.devices[i];
        console_write("  ");
        print_hex_byte(device->bus);
        console_putc(':');
        print_hex_byte(device->device);
        console_putc('.');
        console_putc((char)('0' + device->function));
        console_write("  ");
        print_hex16(device->vendor_id);
        console_putc(':');
        print_hex16(device->device_id);
        console_write("  class ");
        print_hex_byte(device->class_code);
        console_putc(':');
        print_hex_byte(device->subclass);
        console_write("  prog-if ");
        print_hex_byte(device->programming_interface);
        console_write("\n");
    }
}

static void print_lapic_summary(void) {
    struct nova_lapic_summary summary;
    nova_lapic_get_summary(&summary);
    if (!summary.enabled) {
        console_write("Local APIC: not enabled; failure stage ");
        print_unsigned(summary.status);
        console_write(".\n");
        return;
    }
    console_write("Local APIC: xAPIC MMIO enabled; APIC ID ");
    print_unsigned(summary.apic_id);
    console_write("; version 0x");
    print_hex_byte((uint8_t)(summary.version & 0xffu));
    console_write("; physical base 0x");
    print_hex64(summary.physical_base);
    console_write("; local timer: ");
    if (summary.timer_ready) {
        print_unsigned(summary.timer_frequency_hz);
        console_write(" Hz, initial count ");
        print_unsigned(summary.timer_initial_count);
    } else {
        console_write("not ready (status ");
        print_unsigned(summary.timer_status);
        console_putc(')');
    }
    console_write("; IOAPIC routing status is available with the ioapic command.\n");
}

static void print_ioapic_summary(void) {
    struct nova_ioapic_summary summary;
    nova_ioapic_get_summary(&summary);
    if (!summary.ready) {
        console_write("IOAPIC: not initialized; failure stage ");
        print_unsigned(summary.status);
        console_write(".\n");
        if (summary.id_mismatch_valid) {
            console_write("  IOAPIC ID mismatch: MADT reports ");
            print_unsigned(summary.expected_id);
            console_write(", hardware register reports ");
            print_unsigned(summary.observed_id);
            console_write(".\n");
        }
        return;
    }
    console_write("IOAPIC: ");
    print_unsigned(summary.controller_count);
    console_write(" controller(s); ");
    print_unsigned(summary.total_redirection_entries);
    console_write(" redirection entries; ");
    print_unsigned(summary.total_masked_entries);
    console_write(" redirection entries masked; routes configured ");
    print_unsigned(summary.configured_routes);
    console_write("; routes unmasked ");
    print_unsigned(summary.unmasked_routes);
    console_write(".\n");
    for (uint8_t i = 0; i < summary.controller_count; ++i) {
        const struct nova_ioapic_controller_summary *controller =
            &summary.controllers[i];
        console_write("  ID ");
        print_unsigned(controller->id);
        console_write(" version 0x");
        print_hex_byte(controller->version);
        console_write(" MMIO 0x");
        print_hex64(controller->physical_address);
        console_write(" GSI base ");
        print_unsigned(controller->gsi_base);
        console_write(" entries ");
        print_unsigned(controller->redirection_entries);
        console_write(" masked ");
        print_unsigned(controller->masked_entries);
        console_write("\n");
    }
}

static int resolve_isa_irq(const struct nova_acpi_summary *acpi,
                          uint8_t source_irq, uint32_t *gsi,
                          uint8_t *active_low, uint8_t *level_trigger) {
    if (acpi == NULL || gsi == NULL || active_low == NULL ||
        level_trigger == NULL || !acpi->ready || source_irq >= 16u ||
        acpi->irq_overrides_stored != acpi->interrupt_source_override_count)
        return 0;

    *gsi = source_irq;
    *active_low = 0u;
    *level_trigger = 0u;
    uint8_t found = 0u;
    for (uint8_t i = 0; i < acpi->irq_overrides_stored; ++i) {
        const struct nova_acpi_irq_override_record *override =
            &acpi->irq_overrides[i];
        if (override->bus != 0u || override->source_irq != source_irq)
            continue;
        if (found) return 0;
        if (!nova_ioapic_decode_isa_override(override->bus,
                override->source_irq, override->flags,
                active_low, level_trigger))
            return 0;
        *gsi = override->gsi;
        found = 1u;
    }
    return 1;
}

static void print_keyboard_summary(void) {
    struct nova_keyboard_stats stats;
    nova_keyboard_get_stats(&stats);
    console_write("PS/2 keyboard: controller ");
    console_write(stats.controller_ready ? "ready" : "not ready");
    console_write("; IRQ1 ");
    console_write(stats.irq_enabled ? "enabled" : "not enabled (polling fallback)");
    console_write("; IRQs received ");
    print_unsigned(stats.irq_count);
    console_write("; queue overflows ");
    print_unsigned(stats.queue_overflows);
    console_write("; spurious IRQs ");
    print_unsigned(stats.spurious_irqs);
    console_write("; IRQ setup stage ");
    print_unsigned(stats.irq_setup_stage);
    console_write("; 8042 command byte before/write/readback ");
    print_hex_byte(stats.irq_config_before);
    console_putc('/');
    print_hex_byte(stats.irq_config_written);
    console_putc('/');
    print_hex_byte(stats.irq_config_after);
    console_write(".\n");
}

static void print_cpu(void) {
    console_write("CPU vendor: ");
    console_write(cpu_info.vendor);
    console_write("\nCPU model: ");
    console_write(cpu_info.brand);
    console_write("\nFeatures detected: ");
    if (cpu_info.has_apic) console_write("APIC ");
    if (cpu_info.has_sse2) console_write("SSE2 ");
    if (cpu_info.has_avx) console_write("AVX-capable ");
    if (cpu_info.has_nx) console_write("NX ");
    if (cpu_info.has_smep) console_write("SMEP ");
    if (cpu_info.has_smap) console_write("SMAP ");
    if (cpu_info.has_aes) console_write("AES ");
    if (cpu_info.has_vmx) console_write("VT-x ");
    if (cpu_info.has_svm) console_write("AMD-V ");
    console_write("\n");
    console_write(cpu_info.hypervisor_present ?
        "Hypervisor CPUID bit: present (virtual machine likely).\n" :
        "Hypervisor CPUID bit: not exposed.\n");
    console_write("Feature flags are reported, not necessarily enabled by this kernel.\n");
}

static void security_audit(void) {
    console_write("NOVA EARLY-BOOT SECURITY AUDIT\n");
    console_write("CPU NX capability: "); console_write(cpu_info.has_nx ? "available" : "not reported"); console_write("\n");
    console_write("CPU SMEP capability: "); console_write(cpu_info.has_smep ? "available" : "not reported"); console_write("\n");
    console_write("CPU SMAP capability: "); console_write(cpu_info.has_smap ? "available" : "not reported"); console_write("\n");
    console_write("SHA-256 integrity hashing: available in shell.\n");
    console_write("Kernel/user isolation: NOT IMPLEMENTED (kernel currently ring 0 only).\n");
    console_write("ASLR and process sandboxing: NOT IMPLEMENTED.\n");
    console_write("Network firewall: NOT ACTIVE (no network stack or NIC driver yet).\n");
    console_write("Secure-boot verification: not measured by this kernel.\n");
    struct nova_vmm_stats vmm_stats;
    nova_vmm_get_stats(&vmm_stats);
    console_write("NX page enforcement: ");
    console_write(vmm_stats.nx_enabled ? "enabled for NOVA mappings" : "unavailable");
    console_write("\nSupervisor write protection (CR0.WP): ");
    console_write(vmm_stats.write_protect_enabled ? "enabled" : "unavailable");
    console_write("\nSMEP/SMAP: detected CPU capabilities only; not enabled.\n");
    console_write("W^X checks cover new NOVA mappings; bootloader mappings are not yet fully audited.\n");
}

static void print_help(void) {
    console_write("Available commands:\n");
    console_write("  help             Show this help\n");
    console_write("  about, version   NOVA OS build information\n");
    console_write("  cpu              Processor model and feature report\n");
    console_write("  memory           Bootloader memory map and page allocator summary\n");
    console_write("  pmm              Physical page allocator statistics\n");
    console_write("  vmm              Virtual-memory manager status\n");
    console_write("  heap             Kernel heap allocator status\n");
    console_write("  acpi             Validated ACPI firmware tables and MADT summary\n");
    console_write("  pci              PCI device discovery report\n");
    console_write("  lapic            Local APIC status and routing state\n");
    console_write("  ioapic           IOAPIC controller and enabled-route status\n");
    console_write("  keyboard         PS/2 keyboard controller and IRQ statistics\n");
    console_write("  vm               Virtual-machine capability report\n");
    console_write("  uptime           Time since kernel timer initialization\n");
    console_write("  arch             Supported architecture status\n");
    console_write("  compat           Windows/Linux/macOS compatibility status\n");
    console_write("  sec audit        Early-boot defensive security audit\n");
    console_write("  sec tools        List implemented and planned security tools\n");
    console_write("  sha256 TEXT      SHA-256 digest of text (max 128 bytes)\n");
    console_write("  netcheck         Network readiness report\n");
    console_write("  firewall         Firewall readiness report\n");
    console_write("  clear            Clear the display\n");
    console_write("  reboot, halt     Restart or stop the machine\n");
}

static void print_vm_report(void) {
    console_write("Virtual machine report:\n");
    console_write("Guest architecture: x86_64 (64-bit).\n");
    console_write("Boot protocol: Limine; hybrid BIOS/UEFI ISO target.\n");
    console_write("Hypervisor CPUID: ");
    console_write(cpu_info.hypervisor_present ? "detected\n" : "not exposed\n");
    console_write("This kernel does not require nested virtualization to run as a guest.\n");
    console_write("Nested VT-x/AMD-V is only needed to host another hypervisor inside NOVA.\n");
}

static void print_compatibility(void) {
    console_write("Application compatibility status:\n");
    console_write("Linux ELF user applications: not yet supported (no ELF loader/syscall ABI).\n");
    console_write("Windows PE/Win32 applications: not yet supported (no PE loader/Win32 layer).\n");
    console_write("Apple Mach-O applications: not supported by this kernel.\n");
    console_write("Future route: native ABI layers where practical, plus isolated VMs/emulation.\n");
    console_write("A file extension alone cannot make a foreign binary executable.\n");
}

static void print_security_tools(void) {
    console_write("Defensive terminal tools:\n");
    console_write("  sec audit     Report CPU security capabilities and missing protections\n");
    console_write("  sha256 TEXT   Calculate a SHA-256 digest for integrity checking\n");
    console_write("  netcheck      Report network subsystem readiness\n");
    console_write("  firewall      Report firewall subsystem readiness\n");
    console_write("Planned after drivers/user mode: signed package checks, file scanning,\n");
    console_write("process isolation, firewall rules, packet diagnostics and log review.\n");
    console_write("No network scanner or packet tool is claimed operational yet.\n");
}

static void hash_text(const char *text) {
    uint8_t digest[32];
    size_t length = 0;
    while (text[length] != '\0' && length < 128u) ++length;
    nova_sha256((const uint8_t *)text, length, digest);
    console_write("SHA-256: ");
    for (size_t i = 0; i < sizeof(digest); ++i) print_hex_byte(digest[i]);
    console_write("\n");
}

static void stop_machine(void) {
    console_write("NOVA OS halted. It is safe to close the VM.\n");
    for (;;) __asm__ volatile ("cli; hlt");
}

static void reboot_machine(void) {
    console_write("Requesting a hardware reset...\n");
    for (uint32_t i = 0; i < 100000u; ++i) __asm__ volatile ("pause");
    outb(0x64, 0xfe);
    stop_machine();
}

static void execute_command(char *line) {
    char *command = skip_spaces(line);
    if (*command == '\0') return;
    char *arguments = command;
    while (*arguments != '\0' && *arguments != ' ' && *arguments != '\t') ++arguments;
    if (*arguments != '\0') *arguments++ = '\0';
    arguments = skip_spaces(arguments);

    if (text_equal(command, "HELP")) print_help();
    else if (text_equal(command, "ABOUT") || text_equal(command, "VERSION")) {
        console_write("NOVA OS 1.4-dev - PS/2 keyboard IRQ foundation\n");
        console_write("Built as a research OS; not a finished general-purpose desktop OS.\n");
    } else if (text_equal(command, "CPU")) print_cpu();
    else if (text_equal(command, "MEMORY")) { print_memory_summary(); print_pmm_summary(); }
    else if (text_equal(command, "PMM")) print_pmm_summary();
    else if (text_equal(command, "VMM")) print_vmm_summary();
    else if (text_equal(command, "HEAP")) print_heap_summary();
    else if (text_equal(command, "ACPI")) print_acpi_summary();
    else if (text_equal(command, "PCI")) print_pci_summary();
    else if (text_equal(command, "LAPIC")) print_lapic_summary();
    else if (text_equal(command, "IOAPIC")) print_ioapic_summary();
    else if (text_equal(command, "KEYBOARD")) print_keyboard_summary();
    else if (text_equal(command, "VM")) print_vm_report();
    else if (text_equal(command, "UPTIME")) {
        const uint64_t ticks = nova_timer_ticks();
        console_write("System uptime: ");
        print_unsigned(ticks / 100u);
        console_putc('.');
        print_unsigned((ticks % 100u) / 10u);
        console_write(" seconds (100 Hz PIT ticks: ");
        print_unsigned(ticks);
        console_write(").\n");
    }
    else if (text_equal(command, "ARCH")) {
        console_write("Built target: x86_64 only.\n");
        console_write("AArch64, RISC-V 64 and LoongArch 64 are future ports, not enabled builds.\n");
    } else if (text_equal(command, "COMPAT")) print_compatibility();
    else if (text_equal(command, "SEC") || text_equal(command, "SECURITY")) {
        if (text_equal(arguments, "AUDIT")) security_audit();
        else if (text_equal(arguments, "TOOLS")) print_security_tools();
        else { console_write("Usage: sec audit | sec tools\n"); }
    } else if (text_equal(command, "AUDIT")) security_audit();
    else if (text_equal(command, "SHA256")) {
        if (*arguments == '\0') console_write("Usage: sha256 TEXT\n");
        else hash_text(arguments);
    } else if (text_equal(command, "NETCHECK")) {
        console_write("Network status: unavailable. NIC drivers and network stack are not implemented.\n");
    } else if (text_equal(command, "FIREWALL")) {
        console_write("Firewall status: inactive. No network stack exists yet, so no traffic is filtered.\n");
    } else if (text_equal(command, "CLEAR")) {
        nova_gfx_clear();
        nova_serial_write("\033[2J\033[H");
        console_write("NOVA OS console cleared. Type HELP for commands.\n");
    } else if (text_equal(command, "ECHO")) {
        console_write(arguments); console_write("\n");
    } else if (text_equal(command, "REBOOT")) reboot_machine();
    else if (text_equal(command, "HALT") || text_equal(command, "SHUTDOWN")) stop_machine();
    else {
        console_write("Unknown command. Type HELP.\n");
    }
}

static void accept_input_char(char c) {
    if (c == '\r') {
        swallow_line_feed = 1;
        console_write("\n");
        input_line[input_length] = '\0';
        execute_command(input_line);
        input_length = 0;
        console_prompt();
        return;
    }
    if (c == '\n') {
        if (swallow_line_feed) { swallow_line_feed = 0; return; }
        console_write("\n");
        input_line[input_length] = '\0';
        execute_command(input_line);
        input_length = 0;
        console_prompt();
        return;
    }
    swallow_line_feed = 0;
    if (c == '\b' || c == 0x7f) {
        if (input_length > 0) {
            --input_length;
            console_putc('\b');
            nova_serial_putc(' ');
            nova_serial_putc('\b');
        }
        return;
    }
    if ((unsigned char)c >= 32u && (unsigned char)c <= 126u && input_length < sizeof(input_line) - 1u) {
        input_line[input_length++] = c;
        console_putc(c);
    }
}

static void kernel_runtime_main(void *context) {
    (void)context;
    uint64_t current_rsp = 0;
    __asm__ volatile ("mov %%rsp, %0" : "=r"(current_rsp));
    if (!guarded_runtime_stack.ready ||
        current_rsp < guarded_runtime_stack.bottom ||
        current_rsp >= guarded_runtime_stack.top) {
        console_write("NOVA FATAL: guarded runtime stack switch verification failed.\n");
        stop_machine();
    }

    console_write("Kernel execution stack: switched to guarded runtime stack; active RSP verified.\n");
    console_write(keyboard_irq_active ?
        "Input: PS/2 keyboard IOAPIC IRQ1 + COM1 serial.\n" :
        "Input: PS/2 keyboard polling fallback + COM1 serial.\n");
    console_write("Security note: early kernel only; do not use as a secure production OS.\n");
    console_write("Type HELP to see the available commands.\n\n");
    console_prompt();

    /* The caller enters with IF clear while RSP is being handed over.
       Keep maskable interrupts disabled during the intentional runtime/RSP0
       guard-fault probes so a pending APIC timer cannot race the fault under
       test. Normal interactive boots enable interrupts here. */
#if !defined(NOVA_TEST_RUNTIME_STACK_GUARD_LOW_FAULT) && \
    !defined(NOVA_TEST_RUNTIME_STACK_GUARD_HIGH_FAULT) && \
    !defined(NOVA_TEST_RSP0_GUARD_LOW_FAULT) && \
    !defined(NOVA_TEST_RSP0_GUARD_HIGH_FAULT)
    __asm__ volatile ("sti" : : : "memory");
#endif
#if defined(NOVA_TEST_RUNTIME_STACK_GUARD_LOW_FAULT)
    console_write("NOVA RUNTIME STACK GUARD TEST: provoking supervisor write at the active execution stack lower guard.\n");
    *(volatile uint64_t *)(uintptr_t)guarded_runtime_stack.low_guard =
        0x4e4f56415253544bull;
    console_write("NOVA TEST ERROR: lower runtime stack guard access unexpectedly succeeded.\n");
    stop_machine();
#elif defined(NOVA_TEST_RUNTIME_STACK_GUARD_HIGH_FAULT)
    console_write("NOVA RUNTIME STACK GUARD TEST: provoking supervisor write at the active execution stack upper guard.\n");
    *(volatile uint64_t *)(uintptr_t)guarded_runtime_stack.high_guard =
        0x4e4f56415253544bull;
    console_write("NOVA TEST ERROR: upper runtime stack guard access unexpectedly succeeded.\n");
    stop_machine();
#elif defined(NOVA_TEST_RSP0_GUARD_LOW_FAULT)
    if (!guarded_rsp0_stack.ready) {
        console_write("NOVA TEST ERROR: dedicated RSP0 stack is unavailable.\n");
        stop_machine();
    }
    console_write("NOVA RSP0 GUARD TEST: provoking supervisor write at the dedicated TSS RSP0 lower guard.\n");
    *(volatile uint64_t *)(uintptr_t)guarded_rsp0_stack.low_guard =
        0x4e4f56415253504full;
    console_write("NOVA TEST ERROR: lower TSS RSP0 guard access unexpectedly succeeded.\n");
    stop_machine();
#elif defined(NOVA_TEST_RSP0_GUARD_HIGH_FAULT)
    if (!guarded_rsp0_stack.ready) {
        console_write("NOVA TEST ERROR: dedicated RSP0 stack is unavailable.\n");
        stop_machine();
    }
    console_write("NOVA RSP0 GUARD TEST: provoking supervisor write at the dedicated TSS RSP0 upper guard.\n");
    *(volatile uint64_t *)(uintptr_t)guarded_rsp0_stack.high_guard =
        0x4e4f56415253504full;
    console_write("NOVA TEST ERROR: upper TSS RSP0 guard access unexpectedly succeeded.\n");
    stop_machine();
#endif
    for (;;) {
        const int serial_char = nova_serial_read_char();
        if (serial_char >= 0) accept_input_char((char)serial_char);
        const char keyboard_char = nova_keyboard_read_char();
        if (keyboard_char != 0) accept_input_char(keyboard_char);
        __asm__ volatile ("pause");
    }
}

static int verify_vmm_address_space_user_mapping(
    const struct nova_vmm_address_space *space, uint64_t hhdm_offset) {
    struct nova_vmm_user_frame frame = {0};
    struct nova_vmm_user_frame stale_frame = {0};
    struct nova_vmm_user_frame recycled = {0};
    struct nova_vmm_address_space second_space = {0};
    int first_mapping = 0;
    int alias_mapping = 0;
    int second_mapping = 0;
    uint32_t references = 0u;
    uint8_t release_pending = 0u;
    uint32_t failure_stage = 0u;

    if (space == NULL || hhdm_offset == 0u ||
        !nova_vmm_user_frame_alloc(&frame))
        return 0;
    stale_frame = frame;

    const uint64_t frame_physical = frame.physical_address;
    if (frame_physical > UINT64_MAX - hhdm_offset ||
        !nova_vmm_is_canonical(hhdm_offset + frame_physical)) {
        failure_stage = 1u;
        goto cleanup;
    }

    const uint64_t first_virtual = NOVA_VMM_USER_BASE;
    const uint64_t alias_virtual = NOVA_VMM_USER_BASE + NOVA_PAGE_SIZE;
    const uint64_t before_value = 0x4e4f564155534552ull;
    const uint64_t after_value = 0x4e4f56414d415050ull;
    volatile uint64_t *frame_words = (volatile uint64_t *)(uintptr_t)
        (hhdm_offset + frame_physical);
    frame_words[0] = before_value;

    if (!nova_vmm_address_space_create(&second_space)) {
        failure_stage = 2u;
        goto cleanup;
    }

    first_mapping = nova_vmm_address_space_map_frame(
        space, first_virtual, &frame, NOVA_VMM_USER | NOVA_VMM_WRITE);
    if (!first_mapping) {
        failure_stage = 3u;
        goto cleanup;
    }

    alias_mapping = nova_vmm_address_space_map_frame(
        space, alias_virtual, &frame, NOVA_VMM_USER | NOVA_VMM_WRITE);
    if (!alias_mapping) {
        failure_stage = 4u;
        goto cleanup;
    }

    second_mapping = nova_vmm_address_space_map_frame(
        &second_space, first_virtual, &frame, NOVA_VMM_USER | NOVA_VMM_WRITE);
    if (!second_mapping) {
        failure_stage = 5u;
        goto cleanup;
    }

    if (!nova_vmm_user_frame_query(&frame, &references, &release_pending) ||
        references != 3u || release_pending != 0u) {
        failure_stage = 6u;
        goto cleanup;
    }

    /* Release is deferred until all aliases in all address spaces are unmapped. */
    if (!nova_vmm_user_frame_release(&frame) ||
        !nova_vmm_user_frame_query(&frame, &references, &release_pending) ||
        references != 3u || release_pending != 1u) {
        failure_stage = 7u;
        goto cleanup;
    }

    uint64_t kernel_physical = 0u;
    if (nova_vmm_translate(first_virtual, &kernel_physical, NULL) ||
        nova_vmm_address_space_map_frame(
            &second_space, alias_virtual, &frame,
            NOVA_VMM_USER | NOVA_VMM_WRITE) ||
        nova_vmm_address_space_map(
            &second_space, NOVA_VMM_USER_LIMIT, frame_physical, NOVA_VMM_USER) ||
        nova_vmm_address_space_protect(
            space, alias_virtual, NOVA_VMM_USER | NOVA_VMM_WRITE |
                                  NOVA_VMM_EXECUTE)) {
        failure_stage = 8u;
        goto cleanup;
    }

    if (!nova_vmm_address_space_activate(space)) {
        failure_stage = 9u;
        goto cleanup;
    }
    volatile uint64_t *first_words =
        (volatile uint64_t *)(uintptr_t)first_virtual;
    volatile uint64_t *alias_words =
        (volatile uint64_t *)(uintptr_t)alias_virtual;
    if (first_words[0] != before_value || alias_words[0] != before_value) {
        failure_stage = 10u;
        goto cleanup;
    }
    first_words[0] = after_value;
    if (alias_words[0] != after_value || frame_words[0] != after_value) {
        failure_stage = 11u;
        goto cleanup;
    }

    if (!nova_vmm_address_space_protect(space, alias_virtual, NOVA_VMM_USER)) {
        failure_stage = 12u;
        goto cleanup;
    }
    uint64_t protected_physical = 0u, protected_flags = 0u;
    if (!nova_vmm_address_space_translate(space, alias_virtual,
                                         &protected_physical,
                                         &protected_flags) ||
        protected_physical != frame_physical ||
        (protected_flags & NOVA_VMM_USER) == 0u ||
        (protected_flags & (NOVA_VMM_WRITE | NOVA_VMM_EXECUTE)) != 0u) {
        failure_stage = 13u;
        goto cleanup;
    }

    uint64_t removed_physical = 0u;
    if (!nova_vmm_address_space_unmap(space, alias_virtual,
                                     &removed_physical) ||
        removed_physical != frame_physical) {
        failure_stage = 14u;
        goto cleanup;
    }
    alias_mapping = 0;
    if (!nova_vmm_user_frame_query(&frame, &references, &release_pending) ||
        references != 2u || release_pending != 1u) {
        failure_stage = 15u;
        goto cleanup;
    }

    if (!nova_vmm_address_space_activate_kernel() ||
        !nova_vmm_address_space_activate(&second_space)) {
        failure_stage = 16u;
        goto cleanup;
    }
    volatile uint64_t *second_words =
        (volatile uint64_t *)(uintptr_t)first_virtual;
    if (second_words[0] != after_value) {
        failure_stage = 17u;
        goto cleanup;
    }
    removed_physical = 0u;
    if (!nova_vmm_address_space_unmap(&second_space, first_virtual,
                                     &removed_physical) ||
        removed_physical != frame_physical) {
        failure_stage = 18u;
        goto cleanup;
    }
    second_mapping = 0;
    if (!nova_vmm_user_frame_query(&frame, &references, &release_pending) ||
        references != 1u || release_pending != 1u) {
        failure_stage = 19u;
        goto cleanup;
    }

    if (!nova_vmm_address_space_activate_kernel() ||
        !nova_vmm_address_space_activate(space)) {
        failure_stage = 20u;
        goto cleanup;
    }
    removed_physical = 0u;
    if (!nova_vmm_address_space_unmap(space, first_virtual,
                                     &removed_physical) ||
        removed_physical != frame_physical) {
        failure_stage = 21u;
        goto cleanup;
    }
    first_mapping = 0;
    if (nova_vmm_user_frame_query(&frame, &references, &release_pending) ||
        nova_vmm_address_space_map_frame(
            space, first_virtual, &frame, NOVA_VMM_USER)) {
        failure_stage = 22u;
        goto cleanup;
    }

cleanup:
    /* Restore the kernel root before releasing any page-table or data frame. */
    if (!nova_vmm_address_space_activate_kernel())
        stop_machine();

    if (alias_mapping) {
        uint64_t removed = 0u;
        if (nova_vmm_address_space_unmap(space, NOVA_VMM_USER_BASE + NOVA_PAGE_SIZE,
                                         &removed) && removed == frame_physical)
            alias_mapping = 0;
        else
            stop_machine();
    }
    if (second_mapping) {
        uint64_t removed = 0u;
        if (nova_vmm_address_space_unmap(&second_space, NOVA_VMM_USER_BASE,
                                         &removed) && removed == frame_physical)
            second_mapping = 0;
        else
            stop_machine();
    }
    if (first_mapping) {
        uint64_t removed = 0u;
        if (nova_vmm_address_space_unmap(space, NOVA_VMM_USER_BASE,
                                         &removed) && removed == frame_physical)
            first_mapping = 0;
        else
            stop_machine();
    }

    if (frame.ready &&
        nova_vmm_user_frame_query(&frame, &references, &release_pending)) {
        if (references != 0u || !nova_vmm_user_frame_release(&frame)) {
            if (failure_stage == 0u) failure_stage = 23u;
        }
    }

    if (second_space.ready &&
        !nova_vmm_address_space_destroy(&second_space))
        stop_machine();

    /* Slot reuse must not make an old generation-checked handle valid again. */
    if (!nova_vmm_user_frame_alloc(&recycled)) {
        if (failure_stage == 0u) failure_stage = 24u;
    } else {
        if (recycled.slot != stale_frame.slot ||
            recycled.generation == stale_frame.generation ||
            nova_vmm_user_frame_query(&stale_frame, &references, &release_pending) ||
            nova_vmm_user_frame_release(&stale_frame)) {
            if (failure_stage == 0u) failure_stage = 25u;
        }
        if (!nova_vmm_user_frame_release(&recycled) && failure_stage == 0u)
            failure_stage = 26u;
    }

    if (failure_stage != 0u) {
        console_write("User frame probe failed at stage ");
        print_unsigned(failure_stage);
        console_write(".\n");
        return 0;
    }
    return 1;
}


static int verify_vmm_address_space_user_region(
    const struct nova_vmm_address_space *space, uint64_t hhdm_offset) {
    const uint64_t base = NOVA_VMM_USER_BASE + 0x00100000ull;
    const uint32_t page_count = 4u;
    struct nova_vmm_address_space second_space = {0};
    struct nova_vmm_user_region region = {0};
    struct nova_vmm_user_region stale_region = {0};
    struct nova_vmm_user_region second_region = {0};
    struct nova_vmm_user_region overlapping_region = {0};
    struct nova_vmm_user_region reused_region = {0};
    struct nova_vmm_user_frame rejected_frame = {0};
    uint64_t physical[4] = {0};
    uint64_t second_physical[4] = {0};
    uint64_t failure_stage = 0u;
    int active = 0;
    int passed = 0;

    if (space == NULL || hhdm_offset == 0u)
        return 0;

    if (!nova_vmm_address_space_alloc_region(
            space, base, page_count, NOVA_VMM_USER | NOVA_VMM_WRITE,
            &region)) {
        failure_stage = 1u;
        goto cleanup;
    }
    stale_region = region;

    /* The same virtual range is allowed in a separate address-space root. */
    if (!nova_vmm_address_space_create(&second_space) ||
        !nova_vmm_address_space_alloc_region(
            &second_space, base, page_count,
            NOVA_VMM_USER | NOVA_VMM_WRITE, &second_region)) {
        failure_stage = 2u;
        goto cleanup;
    }

    /* A region owns its entire virtual interval, not only its first page. */
    if (nova_vmm_address_space_alloc_region(
            space, base + NOVA_PAGE_SIZE, 1u,
            NOVA_VMM_USER | NOVA_VMM_WRITE, &overlapping_region) ||
        nova_vmm_address_space_alloc_region(
            space, NOVA_VMM_USER_LIMIT - NOVA_PAGE_SIZE, 2u,
            NOVA_VMM_USER | NOVA_VMM_WRITE, &overlapping_region) ||
        nova_vmm_address_space_alloc_region(
            space, base, 0u, NOVA_VMM_USER | NOVA_VMM_WRITE,
            &overlapping_region)) {
        failure_stage = 3u;
        goto cleanup;
    }

    for (uint32_t i = 0; i < page_count; ++i) {
        const uint64_t address = base + (uint64_t)i * NOVA_PAGE_SIZE;
        uint64_t effective_flags = 0u;
        uint64_t second_flags = 0u;
        if (!nova_vmm_address_space_translate(
                space, address, &physical[i], &effective_flags) ||
            physical[i] == 0u ||
            (effective_flags & (NOVA_VMM_USER | NOVA_VMM_WRITE)) !=
                (NOVA_VMM_USER | NOVA_VMM_WRITE) ||
            (effective_flags & NOVA_VMM_EXECUTE) != 0u ||
            !nova_vmm_address_space_translate(
                &second_space, address, &second_physical[i], &second_flags) ||
            second_physical[i] == 0u ||
            second_physical[i] == physical[i] ||
            (second_flags & NOVA_VMM_USER) == 0u) {
            failure_stage = 4u;
            goto cleanup;
        }
        for (uint32_t prior = 0; prior < i; ++prior) {
            if (physical[prior] == physical[i] ||
                second_physical[prior] == second_physical[i]) {
                failure_stage = 5u;
                goto cleanup;
            }
        }
        for (uint32_t prior = 0; prior < page_count; ++prior) {
            if (second_physical[i] == physical[prior]) {
                failure_stage = 6u;
                goto cleanup;
            }
        }
        if (physical[i] > UINT64_MAX - hhdm_offset ||
            second_physical[i] > UINT64_MAX - hhdm_offset ||
            *(volatile uint64_t *)(uintptr_t)(hhdm_offset + physical[i]) != 0u ||
            *(volatile uint64_t *)(uintptr_t)
                (hhdm_offset + second_physical[i]) != 0u) {
            failure_stage = 7u;
            goto cleanup;
        }
    }

    /* Generic single-page APIs cannot silently mutate region ownership. */
    uint64_t unmapped_physical = 0u;
    if (nova_vmm_address_space_unmap(space, base, &unmapped_physical) ||
        nova_vmm_address_space_protect(space, base, NOVA_VMM_USER)) {
        failure_stage = 8u;
        goto cleanup;
    }
    if (!nova_vmm_user_frame_alloc(&rejected_frame)) {
        failure_stage = 9u;
        goto cleanup;
    }
    if (nova_vmm_address_space_map(
            space, base, rejected_frame.physical_address,
            NOVA_VMM_USER | NOVA_VMM_WRITE)) {
        failure_stage = 10u;
        goto cleanup;
    }
    if (!nova_vmm_user_frame_release(&rejected_frame)) {
        failure_stage = 11u;
        goto cleanup;
    }

    if (!nova_vmm_address_space_activate(space)) {
        failure_stage = 12u;
        goto cleanup;
    }
    active = 1;
    for (uint32_t i = 0; i < page_count; ++i) {
        volatile uint64_t *user_page = (volatile uint64_t *)(uintptr_t)
            (base + (uint64_t)i * NOVA_PAGE_SIZE);
        const uint64_t pattern = 0x4e4f564152454700ull | (uint64_t)i;
        if (user_page[0] != 0u) {
            failure_stage = 13u;
            goto cleanup;
        }
        user_page[0] = pattern;
        if (user_page[0] != pattern ||
            *(volatile uint64_t *)(uintptr_t)(hhdm_offset + physical[i]) !=
                pattern) {
            failure_stage = 14u;
            goto cleanup;
        }
    }

    /* In the second root, the same virtual addresses expose separate pages. */
    if (!nova_vmm_address_space_activate_kernel() ||
        !nova_vmm_address_space_activate(&second_space)) {
        failure_stage = 15u;
        goto cleanup;
    }
    active = 1;
    for (uint32_t i = 0; i < page_count; ++i) {
        volatile uint64_t *user_page = (volatile uint64_t *)(uintptr_t)
            (base + (uint64_t)i * NOVA_PAGE_SIZE);
        const uint64_t pattern = 0x5345434f4e440000ull | (uint64_t)i;
        if (user_page[0] != 0u) {
            failure_stage = 16u;
            goto cleanup;
        }
        user_page[0] = pattern;
        if (user_page[0] != pattern ||
            *(volatile uint64_t *)(uintptr_t)
                (hhdm_offset + second_physical[i]) != pattern) {
            failure_stage = 17u;
            goto cleanup;
        }
    }

    /* Switching back must reveal the first root's unmodified data. */
    if (!nova_vmm_address_space_activate_kernel() ||
        !nova_vmm_address_space_activate(space)) {
        failure_stage = 18u;
        goto cleanup;
    }
    active = 1;
    for (uint32_t i = 0; i < page_count; ++i) {
        volatile uint64_t *user_page = (volatile uint64_t *)(uintptr_t)
            (base + (uint64_t)i * NOVA_PAGE_SIZE);
        if (user_page[0] != (0x4e4f564152454700ull | (uint64_t)i)) {
            failure_stage = 19u;
            goto cleanup;
        }
    }
    if (!nova_vmm_address_space_activate_kernel())
        stop_machine();
    active = 0;

    /* Region release removes every mapping and makes stale handles unusable. */
    uint64_t removed_translation = 0u;
    if (!nova_vmm_address_space_free_region(space, &region) ||
        region.ready ||
        nova_vmm_address_space_translate(
            space, base, &removed_translation, NULL) ||
        nova_vmm_address_space_translate(
            space, base + (uint64_t)(page_count - 1u) * NOVA_PAGE_SIZE,
            &removed_translation, NULL) ||
        nova_vmm_address_space_free_region(space, &stale_region)) {
        failure_stage = 20u;
        goto cleanup;
    }

    /* Slot reuse must increment the generation and reject the stale copy. */
    if (!nova_vmm_address_space_alloc_region(
            space, base, 2u, NOVA_VMM_USER | NOVA_VMM_WRITE,
            &reused_region) ||
        reused_region.slot != stale_region.slot ||
        reused_region.generation == stale_region.generation ||
        nova_vmm_address_space_free_region(space, &stale_region)) {
        failure_stage = 21u;
        goto cleanup;
    }
    if (!nova_vmm_address_space_free_region(space, &reused_region)) {
        failure_stage = 22u;
        goto cleanup;
    }
    if (!nova_vmm_address_space_free_region(&second_space, &second_region)) {
        failure_stage = 23u;
        goto cleanup;
    }
    if (!nova_vmm_address_space_destroy(&second_space)) {
        failure_stage = 24u;
        goto cleanup;
    }

    passed = 1;

cleanup:
    if (active && !nova_vmm_address_space_activate_kernel())
        stop_machine();
    if (region.ready &&
        !nova_vmm_address_space_free_region(space, &region))
        stop_machine();
    if (reused_region.ready &&
        !nova_vmm_address_space_free_region(space, &reused_region))
        stop_machine();
    if (second_region.ready &&
        !nova_vmm_address_space_free_region(&second_space, &second_region))
        stop_machine();
    if (second_space.ready &&
        !nova_vmm_address_space_destroy(&second_space))
        stop_machine();
    if (rejected_frame.ready &&
        !nova_vmm_user_frame_release(&rejected_frame))
        stop_machine();

    if (failure_stage != 0u) {
        console_write("User region probe failed at stage ");
        print_unsigned(failure_stage);
        console_write(".\n");
    }
    return passed;
}


static int verify_vmm_kernel_mapping_propagation(
    const struct nova_vmm_address_space *space, uint64_t hhdm_offset) {
    const uint64_t virtual_address = 0xffffff0000000000ull;
    void *page = NULL;
    uint64_t physical_address = 0u;
    uint64_t translated = 0u;
    uint64_t effective_flags = 0u;
    uint64_t removed_physical = 0u;
    uint32_t failure_stage = 0u;
    int mapped = 0;
    int passed = 0;

    if (space == NULL || hhdm_offset == 0u)
        return 0;
    page = nova_pmm_alloc_page();
    if (page == NULL) {
        failure_stage = 1u;
        goto cleanup;
    }
    const uint64_t page_virtual = (uint64_t)(uintptr_t)page;
    if (page_virtual < hhdm_offset) {
        failure_stage = 2u;
        goto cleanup;
    }
    physical_address = page_virtual - hhdm_offset;

    /* The chosen PML4 slot was absent when the address space was cloned. */
    if (nova_vmm_address_space_translate(
            space, virtual_address, &translated, NULL)) {
        failure_stage = 3u;
        goto cleanup;
    }
    if (!nova_vmm_map(virtual_address, physical_address, NOVA_VMM_WRITE)) {
        failure_stage = 4u;
        goto cleanup;
    }
    mapped = 1;

    /* New root entries are mirrored into every pre-existing clone. */
    if (!nova_vmm_translate(virtual_address, &translated, &effective_flags) ||
        translated != physical_address ||
        !nova_vmm_address_space_translate(
            space, virtual_address, &translated, &effective_flags) ||
        translated != physical_address ||
        (effective_flags & NOVA_VMM_WRITE) == 0u ||
        (effective_flags & NOVA_VMM_USER) != 0u) {
        failure_stage = 4u;
        goto cleanup;
    }

    /* The leaf permissions live in shared lower-level tables. */
    if (!nova_vmm_protect(virtual_address, 0u) ||
        !nova_vmm_address_space_translate(
            space, virtual_address, &translated, &effective_flags) ||
        translated != physical_address ||
        (effective_flags & NOVA_VMM_WRITE) != 0u ||
        (effective_flags & NOVA_VMM_EXECUTE) != 0u) {
        failure_stage = 5u;
        goto cleanup;
    }
    if (!nova_vmm_protect(virtual_address, NOVA_VMM_WRITE) ||
        !nova_vmm_address_space_translate(
            space, virtual_address, &translated, &effective_flags) ||
        (effective_flags & NOVA_VMM_WRITE) == 0u) {
        failure_stage = 6u;
        goto cleanup;
    }

    /* Removing the final kernel mapping clears the clone's copied PML4 entry. */
    if (!nova_vmm_unmap(virtual_address, &removed_physical) ||
        removed_physical != physical_address) {
        failure_stage = 7u;
        goto cleanup;
    }
    mapped = 0;
    if (nova_vmm_translate(virtual_address, &translated, NULL) ||
        nova_vmm_address_space_translate(
            space, virtual_address, &translated, NULL)) {
        failure_stage = 8u;
        goto cleanup;
    }

    if (!nova_pmm_free_page(page)) {
        failure_stage = 9u;
        goto cleanup;
    }
    page = NULL;
    passed = 1;

cleanup:
    if (mapped) {
        uint64_t cleanup_physical = 0u;
        if (!nova_vmm_unmap(virtual_address, &cleanup_physical) ||
            cleanup_physical != physical_address)
            stop_machine();
    }
    if (page != NULL && !nova_pmm_free_page(page))
        stop_machine();
    if (failure_stage != 0u) {
        console_write("Kernel-map propagation probe failed at stage ");
        print_unsigned(failure_stage);
        console_write(".\n");
    }
    return passed;
}

static int verify_vmm_address_space_root_lifecycle(uint64_t hhdm_offset) {
    struct nova_vmm_stats original_vmm;
    struct nova_pmm_stats original_pmm;
    nova_vmm_get_stats(&original_vmm);
    nova_pmm_get_stats(&original_pmm);
    if (!original_vmm.ready || !original_pmm.ready ||
        original_vmm.root_physical == 0u)
        return 0;

    volatile uint64_t kernel_stack_probe = 0x4e4f564153504143ull;
    const uint64_t probe_virtual =
        (uint64_t)(uintptr_t)&kernel_stack_probe;
    uint64_t original_physical = 0, original_flags = 0;
    if (!nova_vmm_translate(probe_virtual, &original_physical,
                            &original_flags))
        return 0;

    struct nova_vmm_address_space space = {0};
    if (!nova_vmm_address_space_create(&space))
        return 0;
    const struct nova_vmm_address_space stale_handle = space;
    const int kernel_map_probe_ok =
        verify_vmm_kernel_mapping_propagation(&space, hhdm_offset);
    console_write(kernel_map_probe_ok ?
        "Virtual-memory manager: new kernel PML4 mappings, shared permission updates and final unmap propagated to live clones.\n" :
        "Virtual-memory manager: live kernel-map propagation verification failed.\n");

    const int user_mapping_probe_ok =
        kernel_map_probe_ok &&
        verify_vmm_address_space_user_mapping(&space, hhdm_offset);
    console_write(user_mapping_probe_ok ?
        "Virtual-memory manager: isolated per-space user map/protect/unmap and caller-owned frame contract verified.\n" :
        "Virtual-memory manager: per-space user mapping verification failed.\n");

    console_write(user_mapping_probe_ok ?
        "User frames: generation-checked allocation, cross-address-space references and deferred release verified.\n" :
        "User frames: managed allocation/reference verification failed.\n");

    const int user_region_probe_ok =
        user_mapping_probe_ok &&
        verify_vmm_address_space_user_region(&space, hhdm_offset);
    console_write(user_region_probe_ok ?
        "Virtual-memory manager: bounded multi-page user regions, overlap/range rejection, cross-address-space isolation and region-wide reclaim verified.\n" :
        "Virtual-memory manager: multi-page user region verification failed.\n");

    uint64_t clone_physical = 0, clone_flags = 0;
    uint64_t ignored = 0;
    int checks_ok = user_mapping_probe_ok && user_region_probe_ok &&
        space.root_physical != original_vmm.root_physical &&
        nova_vmm_address_space_translate(&space, probe_virtual,
                                         &clone_physical, &clone_flags) &&
        clone_physical == original_physical &&
        clone_flags == original_flags &&
        !nova_vmm_address_space_translate(
            &space, NOVA_VMM_USER_BASE, &ignored, NULL) &&
        !nova_vmm_address_space_translate(
            &space, NOVA_VMM_USER_LIMIT - NOVA_PAGE_SIZE, &ignored, NULL);

    /* A live clone must not be destroyed while it is the active CR3. */
    if (checks_ok && nova_vmm_address_space_activate(&space)) {
        checks_ok = !nova_vmm_address_space_destroy(&space);
        kernel_stack_probe = 0x4e4f564153574954ull;
        checks_ok = checks_ok &&
            kernel_stack_probe == 0x4e4f564153574954ull &&
            nova_vmm_translate(probe_virtual, &clone_physical, &clone_flags) &&
            clone_physical == original_physical &&
            clone_flags == original_flags &&
            !nova_vmm_translate(NOVA_VMM_USER_BASE, &ignored, NULL);
    } else {
        checks_ok = 0;
    }

    /*
     * This is essential even if a previous check failed: never continue boot
     * with an unexpected clone active, and never free an active root.
     */
    if (!nova_vmm_address_space_activate_kernel())
        stop_machine();

    struct nova_vmm_stats restored_vmm;
    nova_vmm_get_stats(&restored_vmm);
    checks_ok = checks_ok &&
        restored_vmm.root_physical == original_vmm.root_physical &&
        kernel_stack_probe == 0x4e4f564153574954ull &&
        nova_vmm_translate(probe_virtual, &clone_physical, &clone_flags) &&
        clone_physical == original_physical && clone_flags == original_flags;

    if (!nova_vmm_address_space_destroy(&space))
        stop_machine();
    checks_ok = checks_ok && !space.ready &&
        !nova_vmm_address_space_translate(
            &stale_handle, probe_virtual, &ignored, NULL);

    /* A reused slot must receive a new generation; stale handles stay dead. */
    struct nova_vmm_address_space reused = {0};
    if (!nova_vmm_address_space_create(&reused))
        stop_machine();
    checks_ok = checks_ok && reused.slot == stale_handle.slot &&
        reused.generation != stale_handle.generation &&
        !nova_vmm_address_space_translate(
            &stale_handle, probe_virtual, &ignored, NULL);
    if (!nova_vmm_address_space_destroy(&reused))
        stop_machine();

    /* Fill the bounded registry and require the ninth root to be rejected. */
    struct nova_vmm_address_space pool[NOVA_VMM_ADDRESS_SPACE_CAPACITY] = {{0}};
    size_t created = 0;
    for (; created < NOVA_VMM_ADDRESS_SPACE_CAPACITY; ++created) {
        if (!nova_vmm_address_space_create(&pool[created]))
            break;
    }
    checks_ok = checks_ok && created == NOVA_VMM_ADDRESS_SPACE_CAPACITY;
    struct nova_vmm_address_space overflow = {0};
    const int overflow_rejected = !nova_vmm_address_space_create(&overflow);
    checks_ok = checks_ok && overflow_rejected;
    while (created > 0u) {
        --created;
        if (!nova_vmm_address_space_destroy(&pool[created]))
            stop_machine();
    }

    struct nova_pmm_stats restored_pmm;
    nova_pmm_get_stats(&restored_pmm);
    checks_ok = checks_ok && restored_pmm.free_pages == original_pmm.free_pages;
    return checks_ok;
}

static int verify_vmm_user_aperture_policy(void) {
    const uint64_t first = NOVA_VMM_USER_BASE;
    const uint64_t last = NOVA_VMM_USER_LIMIT - NOVA_PAGE_SIZE;
    uint64_t physical = 0;
    int checks_ok =
        nova_vmm_is_user_aperture_address(first) &&
        nova_vmm_is_user_aperture_address(last) &&
        !nova_vmm_is_user_aperture_address(first - NOVA_PAGE_SIZE) &&
        !nova_vmm_is_user_aperture_address(NOVA_VMM_USER_LIMIT) &&
        nova_vmm_validate_user_mapping(
            first, NOVA_VMM_USER | NOVA_VMM_EXECUTE) &&
        nova_vmm_validate_user_mapping(
            first + NOVA_PAGE_SIZE, NOVA_VMM_USER | NOVA_VMM_WRITE) &&
        !nova_vmm_validate_user_mapping(
            first, NOVA_VMM_USER | NOVA_VMM_WRITE | NOVA_VMM_EXECUTE) &&
        !nova_vmm_validate_kernel_mapping(first, NOVA_VMM_WRITE) &&
        !nova_vmm_validate_kernel_mapping(
            first, NOVA_VMM_USER | NOVA_VMM_EXECUTE) &&
        nova_vmm_validate_kernel_mapping(
            0x0000500000000000ull, NOVA_VMM_WRITE) &&
        !nova_vmm_translate(first, &physical, NULL) &&
        !nova_vmm_translate(last, &physical, NULL);

    /* The active kernel root cannot populate the reserved user PML4 slot. */
    const int supervisor_map_rejected =
        !nova_vmm_map(first, 0x1000u, NOVA_VMM_WRITE);
    const int user_map_rejected =
        !nova_vmm_map(first, 0x1000u,
                      NOVA_VMM_USER | NOVA_VMM_EXECUTE);
    const int guard_rejected = !nova_vmm_guard_reserve(first);
    return checks_ok && supervisor_map_rejected &&
           user_map_rejected && guard_rejected;
}

static int verify_guarded_rsp0_stack(
    const struct nova_kernel_stack *entry_stack,
    const struct nova_kernel_stack *execution_stack) {
    if (entry_stack == NULL || execution_stack == NULL ||
        !entry_stack->ready || !execution_stack->ready ||
        entry_stack->top == execution_stack->top ||
        !(entry_stack->top <= execution_stack->bottom ||
          execution_stack->top <= entry_stack->bottom))
        return 0;

    uint64_t physical = 0;
    if (nova_vmm_translate(entry_stack->low_guard, &physical, NULL) ||
        nova_vmm_translate(entry_stack->high_guard, &physical, NULL))
        return 0;

    for (uint32_t i = 0; i < entry_stack->page_count; ++i) {
        const uint64_t address =
            entry_stack->bottom + (uint64_t)i * NOVA_PAGE_SIZE;
        uint64_t flags = 0;
        if (!nova_vmm_translate(address, &physical, &flags) ||
            (flags & NOVA_VMM_WRITE) == 0u ||
            (flags & (NOVA_VMM_USER | NOVA_VMM_EXECUTE)) != 0u)
            return 0;
    }
    return 1;
}

static int verify_vmm_guard_registry_capacity(void) {
    struct nova_vmm_stats before;
    nova_vmm_get_stats(&before);
    if (!before.ready || before.guard_pages_reserved != 2u ||
        before.guard_pages_reserved >= NOVA_VMM_GUARD_PAGE_CAPACITY)
        return 0;

    uint64_t reservations[NOVA_VMM_GUARD_PAGE_CAPACITY];
    size_t reserved_count = 0;
    int checks_ok = 1;
    const uint64_t first_address = 0x0000600000000000ull;
    const size_t pages_to_fill =
        (size_t)(NOVA_VMM_GUARD_PAGE_CAPACITY - before.guard_pages_reserved);

    /* Fill every remaining slot with unique, canonical and unmapped pages. */
    for (size_t i = 0; i < pages_to_fill; ++i) {
        const uint64_t address =
            first_address + (uint64_t)i * (uint64_t)NOVA_PAGE_SIZE;
        if (!nova_vmm_guard_reserve(address)) {
            checks_ok = 0;
            break;
        }
        reservations[reserved_count++] = address;

        if (i == 0u) {
            /* Check duplicate rejection before the registry is full. */
            const int duplicate_accepted = nova_vmm_guard_reserve(address);
            struct nova_vmm_stats after_duplicate;
            nova_vmm_get_stats(&after_duplicate);
            if (duplicate_accepted ||
                after_duplicate.guard_pages_reserved !=
                    before.guard_pages_reserved + 1u) {
                checks_ok = 0;
                /* Clean up all copies if a regression inserted duplicates. */
                while (nova_vmm_guard_release(address)) { }
                --reserved_count;
                break;
            }
        }
    }

    if (checks_ok && reserved_count > 0u) {
        /* The first page after the filled range must fail at full capacity. */
        const uint64_t overflow_address =
            first_address + (uint64_t)pages_to_fill * (uint64_t)NOVA_PAGE_SIZE;
        if (nova_vmm_guard_reserve(overflow_address)) {
            (void)nova_vmm_guard_release(overflow_address);
            checks_ok = 0;
        }

        struct nova_vmm_stats full;
        nova_vmm_get_stats(&full);
        if (full.guard_pages_reserved != NOVA_VMM_GUARD_PAGE_CAPACITY)
            checks_ok = 0;
    }

    /* Always release every slot we successfully acquired, even after failure. */
    while (reserved_count > 0u) {
        --reserved_count;
        if (!nova_vmm_guard_release(reservations[reserved_count]))
            checks_ok = 0;
    }

    struct nova_vmm_stats restored;
    nova_vmm_get_stats(&restored);
    if (restored.guard_pages_reserved != before.guard_pages_reserved)
        checks_ok = 0;

    /* A released slot must be reusable, and releasing it restores the baseline. */
    if (checks_ok) {
        if (!nova_vmm_guard_reserve(first_address)) {
            checks_ok = 0;
        } else if (!nova_vmm_guard_release(first_address)) {
            checks_ok = 0;
        }
    }

    struct nova_vmm_stats final_stats;
    nova_vmm_get_stats(&final_stats);
    if (final_stats.guard_pages_reserved != before.guard_pages_reserved)
        checks_ok = 0;

    return checks_ok;
}

static int verify_kernel_stack_allocator(uint64_t hhdm_offset) {
    struct nova_vmm_stats before;
    nova_vmm_get_stats(&before);
    if (!before.ready || before.guard_pages_reserved != 2u ||
        !nova_kstack_init(hhdm_offset))
        return 0;

    struct nova_kernel_stack stack = {0};
    if (!nova_kstack_alloc(4u, &stack)) return 0;

    const uint64_t saved_bottom = stack.bottom;
    const uint64_t saved_top = stack.top;
    const uint64_t saved_low_guard = stack.low_guard;
    const uint64_t saved_high_guard = stack.high_guard;
    const uint64_t saved_generation = stack.generation;
    const uint32_t saved_slot = stack.slot;
    int checks_ok = stack.ready &&
        stack.page_count == 4u &&
        (stack.bottom & 15u) == 0u &&
        (stack.top & 15u) == 0u &&
        stack.top - stack.bottom == 4u * (uint64_t)NOVA_PAGE_SIZE &&
        stack.low_guard + NOVA_PAGE_SIZE == stack.bottom &&
        stack.high_guard == stack.top;

    uint64_t unexpected_physical = 0;
    checks_ok = checks_ok &&
        !nova_vmm_translate(stack.low_guard, &unexpected_physical, NULL) &&
        !nova_vmm_translate(stack.high_guard, &unexpected_physical, NULL);

    for (uint32_t i = 0; i < stack.page_count; ++i) {
        const uint64_t address =
            stack.bottom + (uint64_t)i * NOVA_PAGE_SIZE;
        uint64_t physical = 0;
        uint64_t flags = 0;
        if (!nova_vmm_translate(address, &physical, &flags) ||
            (flags & NOVA_VMM_WRITE) == 0u ||
            (flags & (NOVA_VMM_USER | NOVA_VMM_EXECUTE)) != 0u) {
            checks_ok = 0;
            continue;
        }

        volatile uint64_t *first = (volatile uint64_t *)(uintptr_t)address;
        volatile uint64_t *last = (volatile uint64_t *)(uintptr_t)
            (address + NOVA_PAGE_SIZE - sizeof(uint64_t));
        const uint64_t pattern = 0x4e4f564153544b00ull | i;
        if (*first != 0u || *last != 0u) checks_ok = 0;
        *first = pattern;
        *last = ~pattern;
        if (*first != pattern || *last != ~pattern) checks_ok = 0;
    }

    void *guard_probe_page = nova_pmm_alloc_page();
    int guard_probe_frame_released = 0;
    int low_guard_map_succeeded = 0;
    int high_guard_map_succeeded = 0;
    int guard_probe_page_still_mapped = 0;
    if (guard_probe_page != NULL) {
        const uint64_t probe_address =
            (uint64_t)(uintptr_t)guard_probe_page;
        if (probe_address >= hhdm_offset) {
            const uint64_t probe_physical = probe_address - hhdm_offset;
            low_guard_map_succeeded =
                nova_vmm_map(saved_low_guard, probe_physical, NOVA_VMM_WRITE);
            high_guard_map_succeeded =
                nova_vmm_map(saved_high_guard, probe_physical, NOVA_VMM_WRITE);
            if (low_guard_map_succeeded) {
                uint64_t removed = 0;
                if (!nova_vmm_unmap(saved_low_guard, &removed) ||
                    removed != probe_physical)
                    guard_probe_page_still_mapped = 1;
            }
            if (high_guard_map_succeeded) {
                uint64_t removed = 0;
                if (!nova_vmm_unmap(saved_high_guard, &removed) ||
                    removed != probe_physical)
                    guard_probe_page_still_mapped = 1;
            }
            if (!guard_probe_page_still_mapped)
                guard_probe_frame_released =
                    nova_pmm_free_page(guard_probe_page);
        }
        if (probe_address < hhdm_offset || guard_probe_page_still_mapped)
            checks_ok = 0;
    } else {
        checks_ok = 0;
    }
    checks_ok = checks_ok && !low_guard_map_succeeded &&
                !high_guard_map_succeeded && guard_probe_frame_released;

    const int released = nova_kstack_free(&stack);
    checks_ok = checks_ok && released && !stack.ready;
    if (released) {
        for (uint32_t i = 0; i < 4u; ++i) {
            const uint64_t address =
                saved_bottom + (uint64_t)i * NOVA_PAGE_SIZE;
            if (nova_vmm_translate(address, &unexpected_physical, NULL))
                checks_ok = 0;
        }
        if (nova_vmm_translate(saved_low_guard, &unexpected_physical, NULL) ||
            nova_vmm_translate(saved_high_guard, &unexpected_physical, NULL))
            checks_ok = 0;
    }
    if (nova_kstack_free(&stack)) checks_ok = 0; /* A cleared handle is stale. */

    struct nova_kernel_stack reused = {0};
    if (released && nova_kstack_alloc(4u, &reused)) {
        checks_ok = checks_ok && reused.slot == saved_slot &&
                    reused.generation != saved_generation;
        checks_ok = nova_kstack_free(&reused) && checks_ok;
    } else {
        checks_ok = 0;
    }

    struct nova_vmm_stats after;
    nova_vmm_get_stats(&after);
    if (after.guard_pages_reserved != before.guard_pages_reserved)
        checks_ok = 0;
    (void)saved_top;
    return checks_ok;
}

static int activate_guarded_ist_stacks(void) {
    if (guarded_ist_stacks_ready) return 0;

    size_t allocated = 0;
    for (; allocated < 3u; ++allocated) {
        if (!nova_kstack_alloc(4u, &guarded_ist_stacks[allocated]))
            break;
    }

    if (allocated != 3u) {
        while (allocated > 0u) {
            --allocated;
            (void)nova_kstack_free(&guarded_ist_stacks[allocated]);
        }
        return 0;
    }

    const uint64_t ist1_top = guarded_ist_stacks[0].top;
    const uint64_t ist2_top = guarded_ist_stacks[1].top;
    const uint64_t ist3_top = guarded_ist_stacks[2].top;
    if (!nova_gdt_update_ist_stacks(ist1_top, ist2_top, ist3_top))
        goto cleanup;
    guarded_ist_stacks_installed = 1u;

    uint64_t read_ist1 = 0, read_ist2 = 0, read_ist3 = 0;
    if (!nova_gdt_get_ist_stacks(&read_ist1, &read_ist2, &read_ist3) ||
        read_ist1 != ist1_top || read_ist2 != ist2_top ||
        read_ist3 != ist3_top) {
        /* The TSS may already reference one or more new stacks: retain all. */
        return 0;
    }

    guarded_ist_stacks_ready = 1u;
    return 1;

cleanup:
    while (allocated > 0u) {
        --allocated;
        (void)nova_kstack_free(&guarded_ist_stacks[allocated]);
    }
    return 0;
}

void kernel_main(void) {
    nova_serial_init();
    nova_cpu_detect(&cpu_info);

    struct limine_framebuffer_response *fb_response = framebuffer_request.response;
    nova_serial_write("NOVA FB TRACE: checking Limine framebuffer response.\n");
    if (fb_response == NULL) {
        nova_serial_write("NOVA FB TRACE: response is NULL.\n");
    } else {
        nova_serial_write("NOVA FB TRACE: framebuffer count = ");
        print_unsigned(fb_response->framebuffer_count);
        nova_serial_write("\n");
        if (fb_response->framebuffers == NULL || fb_response->framebuffer_count == 0u ||
            fb_response->framebuffers[0] == NULL) {
            nova_serial_write("NOVA FB TRACE: no usable framebuffer descriptor.\n");
        } else {
            struct limine_framebuffer *fb = fb_response->framebuffers[0];
            nova_serial_write("NOVA FB TRACE: width=");
            print_unsigned(fb->width);
            nova_serial_write(" height=");
            print_unsigned(fb->height);
            nova_serial_write(" bpp=");
            print_unsigned(fb->bpp);
            nova_serial_write(" pitch=");
            print_unsigned(fb->pitch);
            nova_serial_write(" address=");
            nova_serial_write(fb->address != NULL ? "present\n" : "NULL\n");
            if (fb->address == NULL)
                nova_serial_write("NOVA FB TRACE: rejected because address is NULL.\n");
            else if (fb->bpp != 24u && fb->bpp != 32u)
                nova_serial_write("NOVA FB TRACE: rejected because bpp is not 24 or 32.\n");
            else if (fb->width < 320u || fb->height < 240u)
                nova_serial_write("NOVA FB TRACE: rejected because dimensions are below 320x240.\n");
            nova_gfx_init(fb);
        }
    }
    nova_serial_write(nova_gfx_ready() ?
        "NOVA FB TRACE: framebuffer console initialized.\n" :
        "NOVA FB TRACE: framebuffer console remains unavailable.\n");

    nova_interrupt_init();
#if defined(NOVA_TEST_PAGE_FAULT)
    /* CI-only negative test: this canonical address is deliberately unmapped. */
    *(volatile uint64_t *)(uintptr_t)0x0000600000000000ull = 0x4e4f564150464155ull;
    for (;;) __asm__ volatile ("cli; hlt");
#endif
    while (nova_timer_ticks() < 2u) __asm__ volatile ("hlt");
    console_write("Interrupt system: IDT loaded; PIC remapped; 100 Hz PIT timer verified.\n");
    int pmm_ready = 0;
    int pmm_probe_ok = 0;
    struct limine_hhdm_response *hhdm = hhdm_request.response;
    nova_serial_write("NOVA BOOT TRACE: reached PMM initialization boundary.\n");
    if (hhdm == NULL) {
        nova_serial_write("NOVA BOOT TRACE: Limine HHDM response is missing.\n");
    } else if (memory_map_request.response == NULL) {
        nova_serial_write("NOVA BOOT TRACE: Limine memory-map response is missing.\n");
    } else {
        nova_serial_write("NOVA BOOT TRACE: entering nova_pmm_init.\n");
        pmm_ready = nova_pmm_init(memory_map_request.response, hhdm->offset);
        nova_serial_write(pmm_ready ?
            "NOVA BOOT TRACE: nova_pmm_init returned READY.\n" :
            "NOVA BOOT TRACE: nova_pmm_init returned NOT READY.\n");
        if (pmm_ready) {
            nova_serial_write("NOVA BOOT TRACE: requesting first PMM probe page.\n");
            volatile uint8_t *probe = (volatile uint8_t *)nova_pmm_alloc_page();
            nova_serial_write(probe != NULL ?
                "NOVA BOOT TRACE: first PMM allocation returned non-null.\n" :
                "NOVA BOOT TRACE: first PMM allocation returned NULL.\n");
            if (probe != NULL) {
                nova_serial_write("NOVA BOOT TRACE: checking zero-filled probe page.\n");
                if (probe[0] == 0 && probe[NOVA_PAGE_SIZE - 1u] == 0) {
                    nova_serial_write("NOVA BOOT TRACE: zero-filled probe check passed.\n");
                    const int freed_once = nova_pmm_free_page((void *)probe);
                    nova_serial_write(freed_once ?
                        "NOVA BOOT TRACE: probe page freed.\n" :
                        "NOVA BOOT TRACE: probe page free failed.\n");
                    const int double_free_rejected =
                        !nova_pmm_free_page((void *)probe);
                    nova_serial_write(double_free_rejected ?
                        "NOVA BOOT TRACE: double-free rejection passed.\n" :
                        "NOVA BOOT TRACE: double-free rejection failed.\n");
                    volatile uint8_t *reused =
                        (volatile uint8_t *)nova_pmm_alloc_page();
                    nova_serial_write(reused != NULL ?
                        "NOVA BOOT TRACE: reused-page allocation returned non-null.\n" :
                        "NOVA BOOT TRACE: reused-page allocation returned NULL.\n");
                    if (reused != NULL) {
                        nova_serial_write("NOVA BOOT TRACE: checking reused-page contents.\n");
                        pmm_probe_ok = freed_once &&
                            double_free_rejected &&
                            reused == probe &&
                            reused[0] == 0 &&
                            reused[NOVA_PAGE_SIZE - 1u] == 0;
                        nova_serial_write(pmm_probe_ok ?
                            "NOVA BOOT TRACE: complete PMM probe PASSED.\n" :
                            "NOVA BOOT TRACE: complete PMM probe FAILED.\n");
                    }
                } else {
                    nova_serial_write("NOVA BOOT TRACE: first PMM page was not zero-filled.\n");
                }
            }
        }
    }
    console_write("\nNOVA OS 1.4-dev\n");
    console_write("64-bit kernel foundation loaded through Limine.\n");
    console_write("CPU: "); console_write(cpu_info.brand); console_write("\n");
    console_write(nova_gfx_ready() ? "Framebuffer console: ready.\n" : "Framebuffer console: unavailable; using serial.\n");
    console_write(memory_map_request.response != NULL ? "Bootloader memory map: received.\n" : "Bootloader memory map: unavailable.\n");
    console_write(pmm_probe_ok ? "Physical page allocator: zero-page, release, reuse and double-free rejection verified.\n" : "Physical page allocator: unavailable or failed verification.\n");
    int vmm_ready = 0;
    int vmm_probe_ok = 0;
    int vmm_reclaim_probe_ok = 0;
    int vmm_protect_probe_ok = 0;
    int vmm_guard_probe_ok = 0;
    int vmm_user_aperture_probe_ok = 0;
    const uint64_t vmm_test_virtual = 0x0000400000000000ull;
    const uint64_t vmm_test_virtual_sibling = vmm_test_virtual + NOVA_PAGE_SIZE;
    const uint64_t vmm_guard_test_virtual = 0x0000500000000000ull;
    if (pmm_ready && hhdm != NULL)
        vmm_ready = nova_vmm_init(hhdm->offset);
    if (vmm_ready) {
        uint64_t unexpected_physical = 0;
        const int test_range_unmapped =
            !nova_vmm_translate(vmm_test_virtual, &unexpected_physical, NULL) &&
            !nova_vmm_translate(vmm_test_virtual_sibling, &unexpected_physical, NULL);
        void *test_page = nova_pmm_alloc_page();
        void *sibling_page = nova_pmm_alloc_page();
        int test_page_mapped = 0;
        int sibling_page_mapped = 0;
        int test_page_released = 0;
        int sibling_page_released = 0;
        uint64_t test_physical = UINT64_MAX;
        uint64_t sibling_physical = UINT64_MAX;

        struct nova_vmm_stats vmm_before;
        nova_vmm_get_stats(&vmm_before);

        if (test_range_unmapped && test_page != NULL && sibling_page != NULL) {
            test_physical = (uint64_t)(uintptr_t)test_page - hhdm->offset;
            sibling_physical = (uint64_t)(uintptr_t)sibling_page - hhdm->offset;
            if (nova_vmm_map(vmm_test_virtual, test_physical, NOVA_VMM_WRITE)) {
                test_page_mapped = 1;
                volatile uint64_t *mapped =
                    (volatile uint64_t *)(uintptr_t)vmm_test_virtual;
                *mapped = 0x4e4f5641564d4d31ull;

                if (nova_vmm_map(vmm_test_virtual_sibling, sibling_physical,
                                 NOVA_VMM_WRITE)) {
                    sibling_page_mapped = 1;
                    volatile uint64_t *sibling_mapped =
                        (volatile uint64_t *)(uintptr_t)vmm_test_virtual_sibling;
                    *sibling_mapped = 0x4e4f5641564d4d32ull;

                    uint64_t translated = 0;
                    uint64_t effective_flags = 0;
                    const int first_translation_ok =
                        nova_vmm_translate(vmm_test_virtual, &translated,
                                           &effective_flags) &&
                        translated == test_physical;
                    const int first_flags_ok =
                        (effective_flags & NOVA_VMM_WRITE) != 0u &&
                        (effective_flags & NOVA_VMM_EXECUTE) == 0u;
                    const int sibling_translation_ok =
                        nova_vmm_translate(vmm_test_virtual_sibling, &translated,
                                           &effective_flags) &&
                        translated == sibling_physical;
                    const int sibling_flags_ok =
                        (effective_flags & NOVA_VMM_WRITE) != 0u &&
                        (effective_flags & NOVA_VMM_EXECUTE) == 0u;
                    const int first_value_ok =
                        *mapped == 0x4e4f5641564d4d31ull;
                    const int sibling_value_ok =
                        *sibling_mapped == 0x4e4f5641564d4d32ull;

                    const int read_only_set =
                        nova_vmm_protect(vmm_test_virtual, 0u);
                    uint64_t protected_physical = 0;
                    uint64_t protected_flags = 0;
                    const int read_only_verified =
                        nova_vmm_translate(vmm_test_virtual, &protected_physical,
                                           &protected_flags) &&
                        protected_physical == test_physical &&
                        (protected_flags & NOVA_VMM_WRITE) == 0u &&
                        (protected_flags & NOVA_VMM_EXECUTE) == 0u;
                    const int write_execute_rejected =
                        !nova_vmm_protect(vmm_test_virtual,
                                          NOVA_VMM_WRITE | NOVA_VMM_EXECUTE);
                    const int write_restored =
                        nova_vmm_protect(vmm_test_virtual, NOVA_VMM_WRITE) &&
                        nova_vmm_translate(vmm_test_virtual, &protected_physical,
                                           &protected_flags) &&
                        protected_physical == test_physical &&
                        (protected_flags & NOVA_VMM_WRITE) != 0u &&
                        (protected_flags & NOVA_VMM_EXECUTE) == 0u;
                    vmm_protect_probe_ok =
                        read_only_set && read_only_verified &&
                        write_execute_rejected && write_restored;

                    struct nova_vmm_stats vmm_after_map;
                    nova_vmm_get_stats(&vmm_after_map);

                    uint64_t removed_physical = 0;
                    const int first_unmap_ok =
                        nova_vmm_unmap(vmm_test_virtual, &removed_physical) &&
                        removed_physical == test_physical;
                    if (first_unmap_ok) {
                        test_page_mapped = 0;
                        test_page_released = nova_pmm_free_page(test_page);
                    }

                    struct nova_vmm_stats vmm_after_first_unmap;
                    nova_vmm_get_stats(&vmm_after_first_unmap);
                    const int first_absent =
                        !nova_vmm_translate(vmm_test_virtual, &translated, NULL);
                    const int sibling_still_present =
                        nova_vmm_translate(vmm_test_virtual_sibling, &translated, NULL) &&
                        translated == sibling_physical;

                    removed_physical = 0;
                    const int sibling_unmap_ok =
                        nova_vmm_unmap(vmm_test_virtual_sibling, &removed_physical) &&
                        removed_physical == sibling_physical;
                    if (sibling_unmap_ok) {
                        sibling_page_mapped = 0;
                        sibling_page_released = nova_pmm_free_page(sibling_page);
                    }

                    struct nova_vmm_stats vmm_after_final_unmap;
                    nova_vmm_get_stats(&vmm_after_final_unmap);
                    const int both_absent =
                        !nova_vmm_translate(vmm_test_virtual, &translated, NULL) &&
                        !nova_vmm_translate(vmm_test_virtual_sibling, &translated, NULL);

                    vmm_probe_ok =
                        first_translation_ok && first_flags_ok &&
                        sibling_translation_ok && sibling_flags_ok &&
                        first_value_ok && sibling_value_ok &&
                        vmm_protect_probe_ok &&
                        first_unmap_ok && first_absent && sibling_still_present &&
                        sibling_unmap_ok && both_absent &&
                        test_page_released && sibling_page_released;

                    const uint64_t tables_created =
                        vmm_after_map.owned_page_table_pages -
                        vmm_before.owned_page_table_pages;
                    const uint64_t tables_reclaimed =
                        vmm_after_final_unmap.reclaimed_page_table_pages -
                        vmm_before.reclaimed_page_table_pages;
                    vmm_reclaim_probe_ok =
                        tables_created != 0u &&
                        vmm_after_first_unmap.owned_page_table_pages ==
                            vmm_after_map.owned_page_table_pages &&
                        vmm_after_first_unmap.reclaimed_page_table_pages ==
                            vmm_after_map.reclaimed_page_table_pages &&
                        vmm_after_final_unmap.owned_page_table_pages ==
                            vmm_before.owned_page_table_pages &&
                        tables_reclaimed == tables_created;
                }
            }
        }

        /*
         * A guard reservation is a software-owned unmapped slot: maps must be
         * rejected until the reservation is explicitly released. Once released,
         * the same virtual page must be mappable and protectable again.
         */
        void *guard_page = nova_pmm_alloc_page();
        int guard_page_mapped = 0;
        int guard_page_released = 0;
        int guard_reserved = 0;
        uint64_t guard_physical = UINT64_MAX;
        if (guard_page != NULL) {
            guard_physical =
                (uint64_t)(uintptr_t)guard_page - hhdm->offset;
            struct nova_vmm_stats guard_before;
            nova_vmm_get_stats(&guard_before);

            guard_reserved =
                nova_vmm_guard_reserve(vmm_guard_test_virtual);
            const int duplicate_guard_rejected =
                !nova_vmm_guard_reserve(vmm_guard_test_virtual);
            const int reserved_mapping_rejected =
                guard_reserved &&
                !nova_vmm_map(vmm_guard_test_virtual, guard_physical,
                              NOVA_VMM_WRITE);
            const int reserved_page_unmapped =
                !nova_vmm_translate(vmm_guard_test_virtual,
                                    &unexpected_physical, NULL);
            const int guard_released =
                nova_vmm_guard_release(vmm_guard_test_virtual);
            guard_reserved = guard_reserved && !guard_released;

            const int mapping_after_release =
                guard_released &&
                nova_vmm_map(vmm_guard_test_virtual, guard_physical,
                             NOVA_VMM_WRITE);
            if (mapping_after_release) {
                guard_page_mapped = 1;
                volatile uint64_t *guard_probe =
                    (volatile uint64_t *)(uintptr_t)vmm_guard_test_virtual;
                *guard_probe = 0x4e4f564147554152ull;

                const int guard_read_only =
                    nova_vmm_protect(vmm_guard_test_virtual, 0u);
                uint64_t guard_translated = 0;
                uint64_t guard_flags = 0;
                const int guard_read_only_verified =
                    nova_vmm_translate(vmm_guard_test_virtual,
                                       &guard_translated, &guard_flags) &&
                    guard_translated == guard_physical &&
                    (guard_flags & NOVA_VMM_WRITE) == 0u &&
                    (guard_flags & NOVA_VMM_EXECUTE) == 0u;
                const int guard_wx_rejected =
                    !nova_vmm_protect(vmm_guard_test_virtual,
                                      NOVA_VMM_WRITE | NOVA_VMM_EXECUTE);
                const int guard_write_restored =
                    nova_vmm_protect(vmm_guard_test_virtual, NOVA_VMM_WRITE) &&
                    nova_vmm_translate(vmm_guard_test_virtual,
                                       &guard_translated, &guard_flags) &&
                    (guard_flags & NOVA_VMM_WRITE) != 0u &&
                    (guard_flags & NOVA_VMM_EXECUTE) == 0u;
                const int guard_value_ok =
                    *guard_probe == 0x4e4f564147554152ull;

                uint64_t guard_removed = 0;
                const int guard_unmapped =
                    nova_vmm_unmap(vmm_guard_test_virtual, &guard_removed) &&
                    guard_removed == guard_physical;
                if (guard_unmapped) {
                    guard_page_mapped = 0;
                    guard_page_released = nova_pmm_free_page(guard_page);
                }
                struct nova_vmm_stats guard_after;
                nova_vmm_get_stats(&guard_after);
                vmm_guard_probe_ok =
                    duplicate_guard_rejected && reserved_mapping_rejected &&
                    reserved_page_unmapped && guard_read_only &&
                    guard_read_only_verified && guard_wx_rejected &&
                    guard_write_restored && guard_value_ok && guard_unmapped &&
                    guard_page_released &&
                    guard_after.guard_pages_reserved ==
                        guard_before.guard_pages_reserved;
            }
        }

        /* Roll back partially completed probes, but never free a frame while
           a live translation may still reference it. */
        if (test_page_mapped) {
            uint64_t removed = 0;
            if (nova_vmm_unmap(vmm_test_virtual, &removed) &&
                removed == test_physical) {
                test_page_mapped = 0;
                test_page_released = nova_pmm_free_page(test_page);
            }
        }
        if (sibling_page_mapped) {
            uint64_t removed = 0;
            if (nova_vmm_unmap(vmm_test_virtual_sibling, &removed) &&
                removed == sibling_physical) {
                sibling_page_mapped = 0;
                sibling_page_released = nova_pmm_free_page(sibling_page);
            }
        }
        if (!test_page_mapped && !test_page_released && test_page != NULL)
            (void)nova_pmm_free_page(test_page);
        if (!sibling_page_mapped && !sibling_page_released && sibling_page != NULL)
            (void)nova_pmm_free_page(sibling_page);
        if (guard_reserved)
            (void)nova_vmm_guard_release(vmm_guard_test_virtual);
        if (guard_page_mapped) {
            uint64_t removed = 0;
            if (nova_vmm_unmap(vmm_guard_test_virtual, &removed) &&
                removed == guard_physical) {
                guard_page_mapped = 0;
                guard_page_released = nova_pmm_free_page(guard_page);
            }
        }
        if (!guard_page_mapped && !guard_page_released && guard_page != NULL)
            (void)nova_pmm_free_page(guard_page);
    }
    console_write(vmm_probe_ok ? "Virtual-memory mapper: map, write, translate, NX and unmap verified.\n" : "Virtual-memory mapper: unavailable or failed verification.\n");
    console_write(vmm_reclaim_probe_ok ? "Virtual-memory mapper: empty VMM-owned page-table levels reclaimed on final sibling unmap.\n" : "Virtual-memory mapper: page-table reclamation verification failed or unavailable.\n");
    console_write(vmm_protect_probe_ok ? "Virtual-memory mapper: per-page protection updates verified; W+X rejected.\n" : "Virtual-memory mapper: protection update verification failed or unavailable.\n");
    console_write(vmm_guard_probe_ok ? "Virtual-memory mapper: reserved guard pages reject mapping until explicitly released.\n" : "Virtual-memory mapper: guard reservation verification failed or unavailable.\n");
    vmm_user_aperture_probe_ok = vmm_ready && verify_vmm_user_aperture_policy();
    console_write(vmm_user_aperture_probe_ok ? "Virtual-memory manager: reserved user PML4 aperture rejects mappings through the kernel-only VMM API.\n" : "Virtual-memory manager: user aperture policy verification failed or unavailable.\n");
#if defined(NOVA_TEST_GUARD_FAULT)
    const uint64_t guard_fault_address = 0x0000500000000000ull;
    uint64_t guard_fault_unexpected_physical = 0;
    void *guard_fault_page = nova_pmm_alloc_page();
    uint64_t guard_fault_physical = guard_fault_page != NULL ?
        (uint64_t)(uintptr_t)guard_fault_page - hhdm->offset : UINT64_MAX;
    if (!vmm_guard_probe_ok || guard_fault_page == NULL ||
        !nova_vmm_guard_reserve(guard_fault_address) ||
        nova_vmm_map(guard_fault_address, guard_fault_physical, NOVA_VMM_WRITE) ||
        nova_vmm_translate(guard_fault_address,
                           &guard_fault_unexpected_physical, NULL)) {
        console_write("NOVA TEST ERROR: guard-page fault injection precondition failed.\n");
        stop_machine();
    }
    console_write("NOVA GUARD TEST: reserved address remains unmapped; provoking supervisor write fault.\n");
    *(volatile uint64_t *)(uintptr_t)guard_fault_address = 0x4e4f564147554152ull;
    console_write("NOVA TEST ERROR: guard-page access unexpectedly succeeded.\n");
    stop_machine();
#endif
    int acpi_ready = 0;
    if (vmm_ready && rsdp_request.response != NULL)
        acpi_ready = nova_acpi_init(rsdp_request.response->address);
    int lapic_ready = 0;
    if (acpi_ready && cpu_info.has_apic) {
        struct nova_acpi_summary acpi_lapic;
        nova_acpi_get_summary(&acpi_lapic);
        if (acpi_lapic.found_madt)
            lapic_ready = nova_lapic_init(cpu_info.has_apic,
                                          acpi_lapic.local_apic_physical_address);
    }
    if (lapic_ready) {
        console_write("Local APIC: xAPIC MMIO enabled; local vector and EOI path ready.\n");
    } else {
        struct nova_lapic_summary lapic_report;
        nova_lapic_get_summary(&lapic_report);
        console_write("Local APIC: safely skipped; failure stage ");
        print_unsigned(lapic_report.status);
        console_write(".\n");
    }

    int ioapic_ready = 0;
    if (lapic_ready && acpi_ready) {
        struct nova_acpi_summary ioapic_acpi;
        nova_acpi_get_summary(&ioapic_acpi);
        ioapic_ready = nova_ioapic_init(&ioapic_acpi);
    }
    if (ioapic_ready) {
        struct nova_ioapic_summary ioapic_report;
        nova_ioapic_get_summary(&ioapic_report);
        console_write("IOAPIC: all redirection entries initialized masked before device routing.\n");
    } else {
        struct nova_ioapic_summary ioapic_report;
        nova_ioapic_get_summary(&ioapic_report);
        console_write("IOAPIC safely skipped; failure stage ");
        print_unsigned(ioapic_report.status);
        if (ioapic_report.id_mismatch_valid) {
            console_write(" (MADT ID ");
            print_unsigned(ioapic_report.expected_id);
            console_write(", hardware ID ");
            print_unsigned(ioapic_report.observed_id);
            console_putc(')');
        }
        console_write(".\n");
    }

    int apic_timer_ready = 0;
    if (lapic_ready)
        apic_timer_ready = nova_lapic_timer_init(100u);
    if (apic_timer_ready) {
        const uint64_t start_apic_ticks = nova_apic_timer_ticks();
        const uint64_t start_pit_ticks = nova_timer_ticks();
        while ((nova_apic_timer_ticks() - start_apic_ticks) < 2u &&
               (nova_timer_ticks() - start_pit_ticks) < 20u)
            __asm__ volatile ("hlt");
        apic_timer_ready =
            (nova_apic_timer_ticks() - start_apic_ticks) >= 2u;
        if (!apic_timer_ready) nova_lapic_timer_stop();
    }
    if (apic_timer_ready) {
        console_write("Local APIC timer: 100 Hz periodic; two ticks verified.\n");
    } else {
        struct nova_lapic_summary timer_report;
        nova_lapic_get_summary(&timer_report);
        console_write("Local APIC timer: unavailable; failure stage ");
        print_unsigned(timer_report.timer_status);
        console_write("; PIT remains active.\n");
    }

    int keyboard_prepared = nova_keyboard_prepare();
    int keyboard_irq_ready = 0;
    int keyboard_override_ready = 0;
    int keyboard_route_ready = 0;
    int keyboard_route_unmasked = 0;
    int keyboard_controller_irq_ready = 0;
    uint32_t keyboard_gsi = 1u;
    uint8_t keyboard_active_low = 0u;
    uint8_t keyboard_level_trigger = 0u;
    struct nova_acpi_summary keyboard_acpi;
    nova_acpi_get_summary(&keyboard_acpi);
    struct nova_lapic_summary keyboard_lapic;
    nova_lapic_get_summary(&keyboard_lapic);

    if (keyboard_prepared && ioapic_ready && keyboard_lapic.enabled) {
        keyboard_override_ready = resolve_isa_irq(&keyboard_acpi, 1u,
            &keyboard_gsi, &keyboard_active_low, &keyboard_level_trigger);
        if (keyboard_override_ready) {
            keyboard_route_ready = nova_ioapic_route_gsi(keyboard_gsi, 0x41u,
                (uint8_t)keyboard_lapic.apic_id,
                keyboard_active_low, keyboard_level_trigger);
            if (keyboard_route_ready) {
                /* Keep the IOAPIC route masked while the controller command
                   byte is written and read back. The read-back response uses
                   the same 8042 output buffer as scan codes and must not be
                   consumed by the keyboard ISR. */
                keyboard_controller_irq_ready = nova_keyboard_enable_irq();
                if (keyboard_controller_irq_ready) {
                    keyboard_route_unmasked =
                        nova_ioapic_set_gsi_mask(keyboard_gsi, 0u);
                    keyboard_irq_ready = keyboard_route_unmasked;
                    if (!keyboard_route_unmasked) {
                        (void)nova_ioapic_set_gsi_mask(keyboard_gsi, 1u);
                        (void)nova_keyboard_disable_irq();
                    }
                }
            }
        }
    }

    if (keyboard_irq_ready) {
        console_write("PS/2 keyboard: IRQ1 routed through IOAPIC GSI ");
        print_unsigned(keyboard_gsi);
        console_write(" to vector 0x41; APIC EOI enabled.\n");
    } else if (!keyboard_prepared) {
        console_write("PS/2 keyboard: controller setup failed; polling input will be attempted.\n");
    } else if (!ioapic_ready) {
        console_write("PS/2 keyboard: IOAPIC unavailable; polling fallback active.\n");
    } else if (!keyboard_lapic.enabled) {
        console_write("PS/2 keyboard: local APIC unavailable; polling fallback active.\n");
    } else if (!keyboard_override_ready) {
        console_write("PS/2 keyboard: ACPI ISA IRQ1 override could not be resolved; polling fallback active.\n");
    } else if (!keyboard_route_ready) {
        struct nova_ioapic_summary route_report;
        nova_ioapic_get_summary(&route_report);
        console_write("PS/2 keyboard: IOAPIC route setup failed at stage ");
        print_unsigned(route_report.status);
        console_write("; polling fallback active.\n");
    } else if (!keyboard_controller_irq_ready) {
        console_write("PS/2 keyboard: 8042 controller refused IRQ1 enable while IOAPIC route remained masked; polling fallback active.\n");
        print_keyboard_summary();
    } else if (!keyboard_route_unmasked) {
        console_write("PS/2 keyboard: IOAPIC route unmask failed; controller IRQ1 rolled back; polling fallback active.\n");
        print_keyboard_summary();
    }

    const int pci_device_count = nova_pci_scan();
    int acpi_madt_ready = 0;
    if (acpi_ready) {
        struct nova_acpi_summary acpi_report;
        nova_acpi_get_summary(&acpi_report);
        acpi_madt_ready = acpi_report.found_madt;
    }
    console_write(acpi_madt_ready ? "ACPI: RSDP/root checksums valid; MADT found.\n" :
        (acpi_ready ? "ACPI: root tables valid; MADT not found.\n" :
                      "ACPI: unavailable or invalid; continuing without firmware tables.\n"));
    if (pci_device_count > 0)
        console_write("PCI: configuration mechanism #1 enumerated device functions.\n");
    else
        console_write("PCI: no configuration-space devices found.\n");

    int heap_probe_ok = 0;
    int heap_guard_probe_ok = 0;
    int kstack_probe_ok = 0;
    int guard_registry_capacity_probe_ok = 0;
    if (vmm_probe_ok && nova_heap_init(hhdm->offset)) {
        guard_registry_capacity_probe_ok = verify_vmm_guard_registry_capacity();
        struct nova_heap_stats initial_heap_stats;
        nova_heap_get_stats(&initial_heap_stats);
        void *heap_guard_test_page = nova_pmm_alloc_page();
        int low_guard_map_succeeded = 0;
        int high_guard_map_succeeded = 0;
        int low_guard_unmapped = 0;
        int high_guard_unmapped = 0;
        int heap_guard_frame_released = 0;

        if (heap_guard_test_page != NULL) {
            const uint64_t heap_guard_test_physical =
                (uint64_t)(uintptr_t)heap_guard_test_page - hhdm->offset;
            low_guard_map_succeeded =
                nova_vmm_map(NOVA_HEAP_GUARD_LOW_ADDRESS,
                             heap_guard_test_physical, NOVA_VMM_WRITE);
            high_guard_map_succeeded =
                nova_vmm_map(NOVA_HEAP_GUARD_HIGH_ADDRESS,
                             heap_guard_test_physical, NOVA_VMM_WRITE);

            low_guard_unmapped = !low_guard_map_succeeded;
            if (low_guard_map_succeeded) {
                uint64_t removed = 0;
                low_guard_unmapped =
                    nova_vmm_unmap(NOVA_HEAP_GUARD_LOW_ADDRESS, &removed) &&
                    removed == heap_guard_test_physical;
            }

            high_guard_unmapped = !high_guard_map_succeeded;
            if (high_guard_map_succeeded) {
                uint64_t removed = 0;
                high_guard_unmapped =
                    nova_vmm_unmap(NOVA_HEAP_GUARD_HIGH_ADDRESS, &removed) &&
                    removed == heap_guard_test_physical;
            }

            uint64_t guard_translation = 0;
            const int both_guards_still_unmapped =
                !nova_vmm_translate(NOVA_HEAP_GUARD_LOW_ADDRESS,
                                    &guard_translation, NULL) &&
                !nova_vmm_translate(NOVA_HEAP_GUARD_HIGH_ADDRESS,
                                    &guard_translation, NULL);
            const int duplicate_low_guard_rejected =
                !nova_vmm_guard_reserve(NOVA_HEAP_GUARD_LOW_ADDRESS);
            const int duplicate_high_guard_rejected =
                !nova_vmm_guard_reserve(NOVA_HEAP_GUARD_HIGH_ADDRESS);

            if (low_guard_unmapped && high_guard_unmapped)
                heap_guard_frame_released =
                    nova_pmm_free_page(heap_guard_test_page);

            struct nova_vmm_stats heap_guard_vmm_stats;
            nova_vmm_get_stats(&heap_guard_vmm_stats);
            heap_guard_probe_ok =
                initial_heap_stats.guard_pages_ready &&
                initial_heap_stats.low_guard_address ==
                    NOVA_HEAP_GUARD_LOW_ADDRESS &&
                initial_heap_stats.high_guard_address ==
                    NOVA_HEAP_GUARD_HIGH_ADDRESS &&
                !low_guard_map_succeeded && !high_guard_map_succeeded &&
                low_guard_unmapped && high_guard_unmapped &&
                both_guards_still_unmapped &&
                duplicate_low_guard_rejected &&
                duplicate_high_guard_rejected &&
                heap_guard_frame_released &&
                heap_guard_vmm_stats.guard_pages_reserved == 2u;
        }

        uint8_t *first = (uint8_t *)nova_heap_alloc(128u);
        uint8_t *second = (uint8_t *)nova_heap_alloc(256u);
        uint8_t *third = (uint8_t *)nova_heap_alloc(128u);
        int checks_ok = first != NULL && second != NULL && third != NULL;
        if (checks_ok) {
            checks_ok = (((uintptr_t)first & 15u) == 0u) &&
                        (((uintptr_t)second & 15u) == 0u) &&
                        (((uintptr_t)third & 15u) == 0u);
            first[0] = 0x11u;
            second[0] = 0x22u;
            third[0] = 0x33u;
            checks_ok = checks_ok && first[0] == 0x11u &&
                        second[0] == 0x22u && third[0] == 0x33u;
            checks_ok = checks_ok &&
                        nova_heap_free(first) &&
                        nova_heap_free(second);
            void *merged = checks_ok ? nova_heap_alloc(320u) : NULL;
            checks_ok = checks_ok && merged == first;
            if (merged != NULL) checks_ok = checks_ok && nova_heap_free(merged);
            checks_ok = checks_ok && nova_heap_free(third);

            uint8_t *large = (uint8_t *)nova_heap_alloc(8192u);
            checks_ok = checks_ok && large != NULL;
            if (large != NULL) {
                large[0] = 0x5au;
                large[8191] = 0xa5u;
                checks_ok = checks_ok && large[0] == 0x5au &&
                            large[8191] == 0xa5u;
                const int freed = nova_heap_free(large);
                const int double_free_rejected = !nova_heap_free(large);
                checks_ok = checks_ok && freed && double_free_rejected;
            }
            uint8_t stack_value = 0;
            checks_ok = checks_ok && !nova_heap_free(&stack_value);
            void *reuse = nova_heap_alloc(64u);
            checks_ok = checks_ok && reuse != NULL &&
                        (((uintptr_t)reuse & 15u) == 0u);
            if (reuse != NULL) checks_ok = checks_ok && nova_heap_free(reuse);
        }
        heap_probe_ok = checks_ok && heap_guard_probe_ok && guard_registry_capacity_probe_ok;
        if (heap_probe_ok)
            kstack_probe_ok = verify_kernel_stack_allocator(hhdm->offset);
    }
    console_write(guard_registry_capacity_probe_ok ? "Virtual-memory manager: guard registry capacity, duplicate, release/reuse and exhaustion verified.\n" : "Virtual-memory manager: guard registry capacity verification failed or unavailable.\n");
    console_write(heap_guard_probe_ok ? "Kernel heap: low/high boundary guard pages reserved and VMM mapping blocked.\n" : "Kernel heap: boundary guard-page verification failed or unavailable.\n");
    console_write(heap_probe_ok ? "Kernel heap: alignment, coalescing, growth, reuse and invalid/double-free checks verified.\n" : "Kernel heap: unavailable or failed verification.\n");
    console_write(kstack_probe_ok ? "Kernel stacks: guarded page-backed allocation, supervisor NX permissions, release and slot reuse verified.\n" : "Kernel stacks: guarded allocator verification failed or unavailable.\n");
    if (kstack_probe_ok)
        guarded_ist_stacks_ready = (uint8_t)activate_guarded_ist_stacks();
    if (guarded_ist_stacks_ready) {
        console_write("Exception stacks: dynamic guarded IST1/IST2/IST3 installed and read-back verified.\n");
    } else if (guarded_ist_stacks_installed) {
        console_write("Exception stacks: dynamic IST update committed but read-back failed; allocations retained.\n");
    } else {
        console_write("Exception stacks: dynamic IST handoff failed; early static stacks remain active.\n");
    }
#if defined(NOVA_TEST_DOUBLE_FAULT)
    const uint64_t double_fault_probe = 0x0000600000000000ull;
    uint64_t unexpected_mapping = 0;
    if (!vmm_probe_ok || !guarded_ist_stacks_ready ||
        nova_vmm_translate(double_fault_probe, &unexpected_mapping, NULL)) {
        console_write("NOVA TEST ERROR: guarded IST double-fault precondition failed.\n");
        stop_machine();
    }
    nova_interrupt_test_double_fault();
#endif
#if defined(NOVA_TEST_KSTACK_GUARD_LOW_FAULT) || defined(NOVA_TEST_KSTACK_GUARD_HIGH_FAULT)
    if (!kstack_probe_ok || !guarded_ist_stacks_ready) {
        console_write("NOVA TEST ERROR: guarded IST stack precondition failed.\n");
        stop_machine();
    }
#if defined(NOVA_TEST_KSTACK_GUARD_LOW_FAULT)
    console_write("NOVA IST3 GUARD TEST: provoking supervisor write at the active page-fault IST3 lower guard.\n");
    *(volatile uint64_t *)(uintptr_t)guarded_ist_stacks[2].low_guard =
        0x4e4f56414b53544bull;
#else
    console_write("NOVA IST3 GUARD TEST: provoking supervisor write at the active page-fault IST3 upper guard.\n");
    *(volatile uint64_t *)(uintptr_t)guarded_ist_stacks[2].high_guard =
        0x4e4f56414b53544bull;
#endif
    console_write("NOVA TEST ERROR: active IST3 guard access unexpectedly succeeded.\n");
    stop_machine();
#endif
#if defined(NOVA_TEST_HEAP_GUARD_FAULT)
    if (!heap_probe_ok || !heap_guard_probe_ok) {
        console_write("NOVA TEST ERROR: kernel heap guard-fault precondition failed.\n");
        stop_machine();
    }
    console_write("NOVA HEAP GUARD TEST: provoking supervisor write at the upper heap boundary guard.\n");
    *(volatile uint64_t *)(uintptr_t)NOVA_HEAP_GUARD_HIGH_ADDRESS =
        0x4e4f564148454150ull;
    console_write("NOVA TEST ERROR: heap boundary guard access unexpectedly succeeded.\n");
    stop_machine();
#endif
#if defined(NOVA_TEST_HEAP_GUARD_LOW_FAULT)
    if (!heap_probe_ok || !heap_guard_probe_ok) {
        console_write("NOVA TEST ERROR: lower heap guard-fault precondition failed.\n");
        stop_machine();
    }
    console_write("NOVA HEAP GUARD TEST: provoking supervisor write at the lower heap boundary guard.\n");
    *(volatile uint64_t *)(uintptr_t)NOVA_HEAP_GUARD_LOW_ADDRESS =
        0x4e4f564148454150ull;
    console_write("NOVA TEST ERROR: lower heap boundary guard access unexpectedly succeeded.\n");
    stop_machine();
#endif
    keyboard_irq_active = (uint8_t)keyboard_irq_ready;
    if (!nova_kstack_alloc(8u, &guarded_runtime_stack)) {
        console_write("NOVA FATAL: could not allocate guarded kernel execution stack.\n");
        stop_machine();
    }

    /*
     * Keep the future CPL3-to-CPL0 entry stack separate from the kernel stack
     * that is currently executing. A user interrupt must not overwrite the
     * suspended shell call frames on guarded_runtime_stack.
     */
    if (!nova_kstack_alloc(8u, &guarded_rsp0_stack)) {
        (void)nova_kstack_free(&guarded_runtime_stack);
        console_write("NOVA FATAL: could not allocate dedicated guarded TSS RSP0 stack.\n");
        stop_machine();
    }
    if (!verify_guarded_rsp0_stack(&guarded_rsp0_stack,
                                   &guarded_runtime_stack) ||
        !nova_gdt_validate_stack_roles(
            guarded_rsp0_stack.top, guarded_runtime_stack.top,
            guarded_ist_stacks[0].top, guarded_ist_stacks[1].top,
            guarded_ist_stacks[2].top)) {
        (void)nova_kstack_free(&guarded_rsp0_stack);
        (void)nova_kstack_free(&guarded_runtime_stack);
        console_write("NOVA FATAL: TSS entry and execution stack isolation failed.\n");
        stop_machine();
    }
    if (!nova_gdt_update_rsp0_stack(guarded_rsp0_stack.top)) {
        (void)nova_kstack_free(&guarded_rsp0_stack);
        (void)nova_kstack_free(&guarded_runtime_stack);
        console_write("NOVA FATAL: could not update guarded TSS RSP0.\n");
        stop_machine();
    }
    uint64_t rsp0_readback = 0;
    if (!nova_gdt_get_rsp0_stack(&rsp0_readback) ||
        rsp0_readback != guarded_rsp0_stack.top) {
        /* Keep the stack allocated if the TSS may already reference it. */
        console_write("NOVA FATAL: TSS RSP0 read-back did not match dedicated guarded stack.\n");
        stop_machine();
    }
    console_write("TSS RSP0: dedicated guarded entry stack installed; distinct from live runtime stack and read-back verified.\n");
    const int address_space_probe_ok =
        verify_vmm_address_space_root_lifecycle(hhdm->offset);
    console_write(address_space_probe_ok ? "Virtual-memory manager: cloned kernel root, shared supervisor mappings, CR3 switch/restore and root reclamation verified.\n" : "Virtual-memory manager: address-space root lifecycle verification failed or unavailable.\n");

    const int user_mode_probe_ok =
        address_space_probe_ok &&
        nova_process_run_user_mode_smoke_test(hhdm->offset);
    console_write(user_mode_probe_ok ?
        "Process manager: CPL3 read/write/exit, user faults and generation-checked task lifecycle verified.\n" :
        "Process manager: ring-3 user-mode smoke test failed.\n");

    /* All live mappings and TSS stacks are ready; hand off the active RSP. */
    __asm__ volatile ("cli" : : : "memory");
    nova_kstack_call_on_stack(guarded_runtime_stack.top,
                              kernel_runtime_main, NULL);
    console_write("NOVA FATAL: guarded runtime stack entry unexpectedly returned.\n");
    stop_machine();
}
