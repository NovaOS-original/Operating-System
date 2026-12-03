#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "nova/pci.h"

int main(void) {
    uint16_t vendor = 0, device = 0;
    assert(nova_pci_decode_identity(0x12348086u, &vendor, &device));
    assert(vendor == 0x8086u);
    assert(device == 0x1234u);
    assert(!nova_pci_decode_identity(0xffffffffu, &vendor, &device));
    assert(!nova_pci_decode_identity(0x12348086u, NULL, &device));
    assert(!nova_pci_decode_identity(0x12348086u, &vendor, NULL));

    uint8_t revision = 0, prog_if = 0, subclass = 0, class_code = 0;
    nova_pci_decode_class(0x01060102u, &revision, &prog_if, &subclass, &class_code);
    assert(revision == 0x02u);
    assert(prog_if == 0x01u);
    assert(subclass == 0x06u);
    assert(class_code == 0x01u);

    assert(nova_pci_function_count(0x00u) == 1u);
    assert(nova_pci_function_count(0x80u) == 8u);
    assert(nova_pci_function_count(0x81u) == 8u);

    puts("PCI configuration decoding tests passed.");
    return 0;
}
