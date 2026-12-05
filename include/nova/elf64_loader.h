#ifndef NOVA_ELF64_LOADER_H
#define NOVA_ELF64_LOADER_H

#include <stddef.h>
#include <stdint.h>
#include "nova/vmm.h"

#define NOVA_ELF64_MAX_LOAD_SEGMENTS 8u
#define NOVA_ELF64_MAX_IMAGE_SIZE (8u * 1024u * 1024u)

struct nova_elf64_loaded_image {
    uint64_t entry_point;
    uint32_t segment_count;
    struct nova_vmm_user_region segments[NOVA_ELF64_MAX_LOAD_SEGMENTS];
};

/* Load a static x86-64 ET_EXEC image into a caller-created address space.
   Only validated PT_LOAD segments are mapped; W+X and dynamic images reject. */
int nova_elf64_load_user_image(
    const struct nova_vmm_address_space *space,
    const uint8_t *image, size_t image_size, uint64_t hhdm_offset,
    struct nova_elf64_loaded_image *loaded);

/* Release all mappings owned by a loaded ELF image. */
int nova_elf64_unload_user_image(
    const struct nova_vmm_address_space *space,
    struct nova_elf64_loaded_image *loaded);

#endif
