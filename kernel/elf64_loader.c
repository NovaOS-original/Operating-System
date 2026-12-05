#include <stddef.h>
#include <stdint.h>
#include "nova/elf64_loader.h"
#include "nova/elf64_policy.h"

#define ELF64_EI_NIDENT 16u
#define ELF64_CLASS_64 2u
#define ELF64_DATA_LSB 1u
#define ELF64_VERSION_CURRENT 1u
#define ELF64_ET_EXEC 2u
#define ELF64_EM_X86_64 62u
#define ELF64_PT_LOAD 1u
#define ELF64_PT_DYNAMIC 2u
#define ELF64_PT_INTERP 3u
#define ELF64_PT_TLS 7u
#define ELF64_PF_X NOVA_ELF64_PF_X
#define ELF64_PF_W NOVA_ELF64_PF_W
#define ELF64_PF_R NOVA_ELF64_PF_R
#define ELF64_MAX_PROGRAM_HEADERS 32u
#define ELF64_MAX_TOTAL_PAGES 256u
#define ELF64_PAGE_SIZE 4096u

struct elf64_header {
    uint8_t ident[ELF64_EI_NIDENT];
    uint16_t type;
    uint16_t machine;
    uint32_t version;
    uint64_t entry;
    uint64_t phoff;
    uint64_t shoff;
    uint32_t flags;
    uint16_t ehsize;
    uint16_t phentsize;
    uint16_t phnum;
    uint16_t shentsize;
    uint16_t shnum;
    uint16_t shstrndx;
} __attribute__((packed));

struct elf64_program_header {
    uint32_t type;
    uint32_t flags;
    uint64_t offset;
    uint64_t virtual_address;
    uint64_t physical_address;
    uint64_t file_size;
    uint64_t memory_size;
    uint64_t alignment;
} __attribute__((packed));

struct elf64_validated_segment {
    struct nova_elf64_policy_segment policy;
    uint64_t page_base;
    uint32_t page_count;
};

static void zero_physical_pages(
    const struct nova_vmm_address_space *space, uint64_t hhdm_offset,
    uint64_t base, uint32_t page_count) {
    for (uint32_t page = 0; page < page_count; ++page) {
        uint64_t physical = 0u;
        uint64_t flags = 0u;
        const uint64_t virtual_address =
            base + (uint64_t)page * ELF64_PAGE_SIZE;
        if (!nova_vmm_address_space_translate(
                space, virtual_address, &physical, &flags) ||
            (flags & NOVA_VMM_USER) == 0u ||
            physical > UINT64_MAX - hhdm_offset)
            return;

        volatile uint8_t *destination =
            (volatile uint8_t *)(uintptr_t)(hhdm_offset + physical);
        for (size_t i = 0; i < ELF64_PAGE_SIZE; ++i)
            destination[i] = 0u;
    }
}

static int zero_region_checked(
    const struct nova_vmm_address_space *space, uint64_t hhdm_offset,
    uint64_t base, uint32_t page_count) {
    for (uint32_t page = 0; page < page_count; ++page) {
        uint64_t physical = 0u;
        uint64_t flags = 0u;
        const uint64_t virtual_address =
            base + (uint64_t)page * ELF64_PAGE_SIZE;
        if (!nova_vmm_address_space_translate(
                space, virtual_address, &physical, &flags) ||
            (flags & NOVA_VMM_USER) == 0u ||
            physical > UINT64_MAX - hhdm_offset)
            return 0;

        volatile uint8_t *destination =
            (volatile uint8_t *)(uintptr_t)(hhdm_offset + physical);
        for (size_t i = 0; i < ELF64_PAGE_SIZE; ++i)
            destination[i] = 0u;
    }
    return 1;
}

static int copy_segment_file_bytes(
    const struct nova_vmm_address_space *space, uint64_t hhdm_offset,
    const uint8_t *image,
    const struct nova_elf64_policy_segment *segment) {
    uint64_t copied = 0u;
    while (copied < segment->file_size) {
        uint64_t physical = 0u;
        uint64_t flags = 0u;
        const uint64_t virtual_address =
            segment->virtual_address + copied;
        if (!nova_vmm_address_space_translate(
                space, virtual_address, &physical, &flags) ||
            (flags & NOVA_VMM_USER) == 0u ||
            physical > UINT64_MAX - hhdm_offset)
            return 0;

        const size_t page_offset =
            (size_t)(virtual_address & (ELF64_PAGE_SIZE - 1u));
        uint64_t chunk = ELF64_PAGE_SIZE - page_offset;
        if (chunk > segment->file_size - copied)
            chunk = segment->file_size - copied;

        volatile uint8_t *destination =
            (volatile uint8_t *)(uintptr_t)(hhdm_offset + physical);
        const uint8_t *source = image + segment->file_offset + copied;
        for (uint64_t i = 0; i < chunk; ++i)
            destination[i] = source[i];

        copied += chunk;
    }
    return 1;
}

int nova_elf64_unload_user_image(
    const struct nova_vmm_address_space *space,
    struct nova_elf64_loaded_image *loaded) {
    if (space == NULL || loaded == NULL ||
        loaded->segment_count > NOVA_ELF64_MAX_LOAD_SEGMENTS)
        return 0;

    for (uint32_t i = loaded->segment_count; i > 0u; --i) {
        struct nova_vmm_user_region *region = &loaded->segments[i - 1u];
        if (region->ready &&
            !nova_vmm_address_space_free_region(space, region))
            return 0;
        *region = (struct nova_vmm_user_region){0};
    }
    loaded->segment_count = 0u;
    loaded->entry_point = 0u;
    return 1;
}

int nova_elf64_load_user_image(
    const struct nova_vmm_address_space *space,
    const uint8_t *image, size_t image_size, uint64_t hhdm_offset,
    struct nova_elf64_loaded_image *loaded) {
    if (space == NULL || image == NULL || loaded == NULL ||
        !space->ready || hhdm_offset == 0u || image_size < sizeof(struct elf64_header) ||
        image_size > NOVA_ELF64_MAX_IMAGE_SIZE ||
        loaded->segment_count != 0u || loaded->entry_point != 0u)
        return 0;

    const struct elf64_header *header =
        (const struct elf64_header *)(const void *)image;
    if (header->ident[0] != 0x7fu || header->ident[1] != 'E' ||
        header->ident[2] != 'L' || header->ident[3] != 'F' ||
        header->ident[4] != ELF64_CLASS_64 ||
        header->ident[5] != ELF64_DATA_LSB ||
        header->ident[6] != ELF64_VERSION_CURRENT ||
        (header->ident[7] != 0u && header->ident[7] != 3u) ||
        header->type != ELF64_ET_EXEC ||
        header->machine != ELF64_EM_X86_64 ||
        header->version != ELF64_VERSION_CURRENT ||
        header->ehsize != sizeof(struct elf64_header) ||
        header->phentsize != sizeof(struct elf64_program_header) ||
        header->phnum == 0u ||
        header->phnum > ELF64_MAX_PROGRAM_HEADERS ||
        !nova_elf64_policy_file_span_valid(
            header->phoff,
            (uint64_t)header->phnum * sizeof(struct elf64_program_header),
            image_size))
        return 0;

    struct elf64_validated_segment segments[NOVA_ELF64_MAX_LOAD_SEGMENTS] = {0};
    uint32_t segment_count = 0u;
    uint32_t total_pages = 0u;
    int entry_is_executable = 0;

    for (uint32_t index = 0; index < header->phnum; ++index) {
        const uint64_t ph_offset =
            header->phoff +
            (uint64_t)index * sizeof(struct elf64_program_header);
        const struct elf64_program_header *program =
            (const struct elf64_program_header *)(const void *)
                (image + ph_offset);

        if (program->type == ELF64_PT_DYNAMIC ||
            program->type == ELF64_PT_INTERP ||
            program->type == ELF64_PT_TLS)
            return 0;
        if (program->type != ELF64_PT_LOAD)
            continue;

        if (segment_count >= NOVA_ELF64_MAX_LOAD_SEGMENTS ||
            program->file_size > program->memory_size ||
            !nova_elf64_policy_file_span_valid(
                program->offset, program->file_size, image_size) ||
            !nova_elf64_policy_memory_span_valid(
                program->virtual_address, program->memory_size,
                NOVA_VMM_USER_BASE, NOVA_VMM_USER_LIMIT) ||
            !nova_elf64_policy_permissions_valid(program->flags) ||
            !nova_elf64_policy_alignment_valid(
                program->offset, program->virtual_address,
                program->alignment))
            return 0;

        struct elf64_validated_segment *segment =
            &segments[segment_count];
        segment->policy.file_offset = program->offset;
        segment->policy.file_size = program->file_size;
        segment->policy.virtual_address = program->virtual_address;
        segment->policy.memory_size = program->memory_size;
        segment->policy.alignment = program->alignment;
        segment->policy.flags = program->flags;

        if (!nova_elf64_policy_page_range(
                program->virtual_address, program->memory_size,
                NOVA_VMM_USER_BASE, NOVA_VMM_USER_LIMIT,
                &segment->page_base, &segment->page_count) ||
            segment->page_count > ELF64_MAX_TOTAL_PAGES - total_pages)
            return 0;
        total_pages += segment->page_count;

        for (uint32_t prior = 0; prior < segment_count; ++prior) {
            if (nova_elf64_policy_page_ranges_overlap(
                    segments[prior].page_base,
                    segments[prior].page_count,
                    segment->page_base, segment->page_count))
                return 0;
        }

        const uint64_t segment_end =
            program->virtual_address + program->memory_size;
        if ((program->flags & ELF64_PF_X) != 0u &&
            header->entry >= program->virtual_address &&
            header->entry < segment_end)
            entry_is_executable = 1;

        ++segment_count;
    }

    if (segment_count == 0u || !entry_is_executable)
        return 0;

    loaded->entry_point = header->entry;
    loaded->segment_count = 0u;

    for (uint32_t index = 0; index < segment_count; ++index) {
        const struct elf64_validated_segment *segment = &segments[index];
        uint64_t flags = NOVA_VMM_USER;
        if ((segment->policy.flags & ELF64_PF_W) != 0u)
            flags |= NOVA_VMM_WRITE;
        if ((segment->policy.flags & ELF64_PF_X) != 0u)
            flags |= NOVA_VMM_EXECUTE;

        struct nova_vmm_user_region *region =
            &loaded->segments[loaded->segment_count];
        if (!nova_vmm_address_space_alloc_region(
                space, segment->page_base, segment->page_count,
                flags, region)) {
            (void)nova_elf64_unload_user_image(space, loaded);
            return 0;
        }
        ++loaded->segment_count;

        if (!zero_region_checked(
                space, hhdm_offset,
                segment->page_base, segment->page_count) ||
            !copy_segment_file_bytes(
                space, hhdm_offset, image, &segment->policy)) {
            (void)nova_elf64_unload_user_image(space, loaded);
            return 0;
        }
    }

    return 1;
}
