#include <stdint.h>
#include "nova/vmm_region_policy.h"

int nova_vmm_region_policy_range_valid(uint64_t base, uint32_t page_count,
                                       uint64_t lower, uint64_t upper,
                                       uint64_t page_size,
                                       uint32_t maximum_pages) {
    if (page_size == 0u || lower >= upper || base < lower || base >= upper ||
        page_count == 0u || page_count > maximum_pages ||
        (base % page_size) != 0u)
        return 0;

    /* Division avoids overflowing page_count * page_size or base + length. */
    return (uint64_t)page_count <= (upper - base) / page_size;
}

int nova_vmm_region_policy_overlaps(uint64_t first_base, uint32_t first_pages,
                                    uint64_t second_base, uint32_t second_pages,
                                    uint64_t page_size) {
    if (page_size == 0u || first_pages == 0u || second_pages == 0u)
        return 1;
    if ((uint64_t)first_pages > (UINT64_MAX - first_base) / page_size ||
        (uint64_t)second_pages > (UINT64_MAX - second_base) / page_size)
        return 1;

    const uint64_t first_end = first_base + (uint64_t)first_pages * page_size;
    const uint64_t second_end = second_base + (uint64_t)second_pages * page_size;
    return first_base < second_end && second_base < first_end;
}

int nova_vmm_region_policy_capacity_valid(uint32_t existing_pages,
                                          uint32_t requested_pages,
                                          uint32_t maximum_pages) {
    return existing_pages <= maximum_pages &&
           requested_pages <= maximum_pages - existing_pages;
}

int nova_vmm_region_policy_copy_range_valid(uint64_t base, uint64_t length,
                                            uint64_t lower, uint64_t upper,
                                            uint64_t maximum_length) {
    if (lower >= upper || maximum_length == 0u || length == 0u ||
        length > maximum_length || base < lower || base >= upper)
        return 0;
    /* Subtraction after checking base avoids base + length overflow. */
    return length <= upper - base;
}
