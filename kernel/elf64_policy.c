#include "nova/elf64_policy.h"

#define NOVA_ELF64_PAGE_SIZE 4096ull

int nova_elf64_policy_file_span_valid(
    uint64_t offset, uint64_t size, uint64_t image_size) {
    return offset <= image_size && size <= image_size - offset;
}

int nova_elf64_policy_memory_span_valid(
    uint64_t address, uint64_t size, uint64_t user_base, uint64_t user_limit) {
    return size != 0u && user_base < user_limit &&
           address >= user_base && address < user_limit &&
           size <= user_limit - address;
}

int nova_elf64_policy_permissions_valid(uint32_t flags) {
    if ((flags & ~NOVA_ELF64_PF_MASK) != 0u ||
        (flags & NOVA_ELF64_PF_R) == 0u)
        return 0;
    return (flags & (NOVA_ELF64_PF_W | NOVA_ELF64_PF_X)) !=
           (NOVA_ELF64_PF_W | NOVA_ELF64_PF_X);
}

int nova_elf64_policy_alignment_valid(
    uint64_t offset, uint64_t address, uint64_t alignment) {
    if (alignment <= 1u)
        return 1;
    if (alignment > NOVA_ELF64_MAX_ALIGNMENT ||
        (alignment & (alignment - 1u)) != 0u)
        return 0;
    return (offset & (alignment - 1u)) ==
           (address & (alignment - 1u));
}

int nova_elf64_policy_page_range(
    uint64_t address, uint64_t size, uint64_t user_base, uint64_t user_limit,
    uint64_t *page_base, uint32_t *page_count) {
    if (page_base == NULL || page_count == NULL ||
        !nova_elf64_policy_memory_span_valid(
            address, size, user_base, user_limit))
        return 0;

    if (size > UINT64_MAX - address)
        return 0;
    const uint64_t end = address + size;
    if (end > UINT64_MAX - (NOVA_ELF64_PAGE_SIZE - 1u))
        return 0;

    const uint64_t first = address & ~(NOVA_ELF64_PAGE_SIZE - 1u);
    const uint64_t last = (end + NOVA_ELF64_PAGE_SIZE - 1u) &
                          ~(NOVA_ELF64_PAGE_SIZE - 1u);
    if (first < user_base || last > user_limit || last <= first)
        return 0;

    const uint64_t pages = (last - first) / NOVA_ELF64_PAGE_SIZE;
    if (pages == 0u || pages > UINT32_MAX)
        return 0;

    *page_base = first;
    *page_count = (uint32_t)pages;
    return 1;
}

int nova_elf64_policy_page_ranges_overlap(
    uint64_t first_base, uint32_t first_pages,
    uint64_t second_base, uint32_t second_pages) {
    if (first_pages == 0u || second_pages == 0u)
        return 0;
    const uint64_t first_size = (uint64_t)first_pages * NOVA_ELF64_PAGE_SIZE;
    const uint64_t second_size = (uint64_t)second_pages * NOVA_ELF64_PAGE_SIZE;
    if (first_base > UINT64_MAX - first_size ||
        second_base > UINT64_MAX - second_size)
        return 1;
    return first_base < second_base + second_size &&
           second_base < first_base + first_size;
}
