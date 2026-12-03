#include <stddef.h>
#include <stdint.h>
#include "nova/pci.h"

#define PCI_CONFIG_ADDRESS 0x0cf8u
#define PCI_CONFIG_DATA    0x0cfcu
#define PCI_CONFIG_ENABLE  0x80000000u
#define PCI_MAX_BUSES      256u
#define PCI_MAX_DEVICES    32u
#define PCI_MAX_FUNCTIONS  8u

static struct nova_pci_summary pci_summary;

static inline void outl(uint16_t port, uint32_t value) {
    __asm__ volatile ("outl %0, %1" : : "a"(value), "Nd"(port));
}

static inline uint32_t inl(uint16_t port) {
    uint32_t value;
    __asm__ volatile ("inl %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static uint32_t pci_read_config(uint8_t bus, uint8_t device,
                                uint8_t function, uint8_t offset) {
    const uint32_t address = PCI_CONFIG_ENABLE |
        ((uint32_t)bus << 16) |
        ((uint32_t)device << 11) |
        ((uint32_t)function << 8) |
        ((uint32_t)offset & 0xfcu);
    outl(PCI_CONFIG_ADDRESS, address);
    return inl(PCI_CONFIG_DATA);
}

int nova_pci_scan(void) {
    for (size_t i = 0; i < sizeof(pci_summary); ++i)
        ((uint8_t *)&pci_summary)[i] = 0;

    for (uint32_t bus = 0; bus < PCI_MAX_BUSES; ++bus) {
        for (uint32_t device = 0; device < PCI_MAX_DEVICES; ++device) {
            const uint32_t header0 =
                pci_read_config((uint8_t)bus, (uint8_t)device, 0u, 0x0cu);
            const uint8_t header_type = (uint8_t)((header0 >> 16) & 0xffu);
            const uint8_t functions = nova_pci_function_count(header_type);

            for (uint32_t function = 0; function < functions; ++function) {
                const uint32_t identity =
                    pci_read_config((uint8_t)bus, (uint8_t)device,
                                    (uint8_t)function, 0x00u);
                uint16_t vendor_id = 0, device_id = 0;
                if (!nova_pci_decode_identity(identity, &vendor_id, &device_id))
                    continue;

                const uint32_t class_register =
                    pci_read_config((uint8_t)bus, (uint8_t)device,
                                    (uint8_t)function, 0x08u);
                const uint32_t command_status =
                    pci_read_config((uint8_t)bus, (uint8_t)device,
                                    (uint8_t)function, 0x04u);
                const uint32_t header_register =
                    pci_read_config((uint8_t)bus, (uint8_t)device,
                                    (uint8_t)function, 0x0cu);
                const uint32_t interrupt_register =
                    pci_read_config((uint8_t)bus, (uint8_t)device,
                                    (uint8_t)function, 0x3cu);

                struct nova_pci_device record = {0};
                record.vendor_id = vendor_id;
                record.device_id = device_id;
                record.command = (uint16_t)(command_status & 0xffffu);
                record.status = (uint16_t)(command_status >> 16);
                record.bus = (uint8_t)bus;
                record.device = (uint8_t)device;
                record.function = (uint8_t)function;
                nova_pci_decode_class(class_register, &record.revision,
                    &record.programming_interface, &record.subclass,
                    &record.class_code);
                record.header_type = (uint8_t)((header_register >> 16) & 0x7fu);
                record.interrupt_line = (uint8_t)(interrupt_register & 0xffu);

                if (pci_summary.stored_devices < NOVA_PCI_MAX_STORED_DEVICES)
                    pci_summary.devices[pci_summary.stored_devices++] = record;
                else
                    pci_summary.truncated = 1u;
                ++pci_summary.total_devices;
            }
        }
    }
    pci_summary.ready = 1u;
    return (int)pci_summary.total_devices;
}

void nova_pci_get_summary(struct nova_pci_summary *summary) {
    if (summary == NULL) return;
    for (size_t i = 0; i < sizeof(*summary); ++i)
        ((uint8_t *)summary)[i] = ((const uint8_t *)&pci_summary)[i];
}
