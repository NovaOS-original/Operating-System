#include <stddef.h>
#include <stdint.h>
#include "nova/pci.h"

int nova_pci_decode_identity(uint32_t value, uint16_t *vendor_id,
                             uint16_t *device_id) {
    const uint16_t vendor = (uint16_t)(value & 0xffffu);
    if (vendor == 0xffffu || vendor_id == NULL || device_id == NULL)
        return 0;
    *vendor_id = vendor;
    *device_id = (uint16_t)(value >> 16);
    return 1;
}

void nova_pci_decode_class(uint32_t value, uint8_t *revision,
                           uint8_t *programming_interface,
                           uint8_t *subclass, uint8_t *class_code) {
    if (revision != NULL) *revision = (uint8_t)(value & 0xffu);
    if (programming_interface != NULL) *programming_interface = (uint8_t)((value >> 8) & 0xffu);
    if (subclass != NULL) *subclass = (uint8_t)((value >> 16) & 0xffu);
    if (class_code != NULL) *class_code = (uint8_t)((value >> 24) & 0xffu);
}

uint8_t nova_pci_function_count(uint8_t header_type) {
    return (header_type & 0x80u) != 0u ? 8u : 1u;
}
