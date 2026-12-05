#ifndef NOVA_ELF64_POLICY_H
#define NOVA_ELF64_POLICY_H

#include <stddef.h>
#include <stdint.h>

#define NOVA_ELF64_PF_X 0x1u
#define NOVA_ELF64_PF_W 0x2u
#define NOVA_ELF64_PF_R 0x4u
#define NOVA_ELF64_PF_MASK 0x7u
#define NOVA_ELF64_MAX_ALIGNMENT 0x200000ull

struct nova_elf64_policy_segment {
    uint64_t file_offset;
    uint64_t file_size;
    uint64_t virtual_address;
    uint64_t memory_size;
    uint64_t alignment;
    uint32_t flags;
};

int nova_elf64_policy_file_span_valid(
    uint64_t offset, uint64_t size, uint64_t image_size);
int nova_elf64_policy_memory_span_valid(
    uint64_t address, uint64_t size, uint64_t user_base, uint64_t user_limit);
int nova_elf64_policy_permissions_valid(uint32_t flags);
int nova_elf64_policy_alignment_valid(
    uint64_t offset, uint64_t address, uint64_t alignment);
int nova_elf64_policy_page_range(
    uint64_t address, uint64_t size, uint64_t user_base, uint64_t user_limit,
    uint64_t *page_base, uint32_t *page_count);
int nova_elf64_policy_page_ranges_overlap(
    uint64_t first_base, uint32_t first_pages,
    uint64_t second_base, uint32_t second_pages);

#endif
