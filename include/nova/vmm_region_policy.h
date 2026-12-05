#ifndef NOVA_VMM_REGION_POLICY_H
#define NOVA_VMM_REGION_POLICY_H

#include <stdint.h>

/* Pure helpers for bounded user virtual-memory region arithmetic. */
int nova_vmm_region_policy_range_valid(uint64_t base, uint32_t page_count,
                                       uint64_t lower, uint64_t upper,
                                       uint64_t page_size,
                                       uint32_t maximum_pages);
int nova_vmm_region_policy_overlaps(uint64_t first_base, uint32_t first_pages,
                                    uint64_t second_base, uint32_t second_pages,
                                    uint64_t page_size);
int nova_vmm_region_policy_capacity_valid(uint32_t existing_pages,
                                          uint32_t requested_pages,
                                          uint32_t maximum_pages);
int nova_vmm_region_policy_copy_range_valid(uint64_t base, uint64_t length,
                                            uint64_t lower, uint64_t upper,
                                            uint64_t maximum_length);

#endif
