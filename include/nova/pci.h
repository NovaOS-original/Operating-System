#ifndef NOVA_PCI_H
#define NOVA_PCI_H

#include <stdint.h>

#define NOVA_PCI_MAX_STORED_DEVICES 32u

struct nova_pci_device {
    uint16_t vendor_id;
    uint16_t device_id;
    uint16_t command;
    uint16_t status;
    uint8_t bus;
    uint8_t device;
    uint8_t function;
    uint8_t revision;
    uint8_t programming_interface;
    uint8_t subclass;
    uint8_t class_code;
    uint8_t header_type;
    uint8_t interrupt_line;
};

struct nova_pci_summary {
    struct nova_pci_device devices[NOVA_PCI_MAX_STORED_DEVICES];
    uint32_t total_devices;
    uint16_t stored_devices;
    uint8_t truncated;
    uint8_t ready;
};

/* Pure decoders are shared with host-side tests. */
int nova_pci_decode_identity(uint32_t value, uint16_t *vendor_id,
                             uint16_t *device_id);
void nova_pci_decode_class(uint32_t value, uint8_t *revision,
                           uint8_t *programming_interface,
                           uint8_t *subclass, uint8_t *class_code);
uint8_t nova_pci_function_count(uint8_t header_type);

int nova_pci_scan(void);
void nova_pci_get_summary(struct nova_pci_summary *summary);

#endif
