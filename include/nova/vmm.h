#ifndef NOVA_VMM_H
#define NOVA_VMM_H

#include <stdint.h>
#include "nova/vmm_guard_policy.h"

#define NOVA_VMM_WRITE   (1u << 0)
#define NOVA_VMM_USER    (1u << 1)
#define NOVA_VMM_EXECUTE (1u << 2)
#define NOVA_VMM_CACHE_DISABLE (1u << 3) /* Select an uncacheable PAT entry. */
#define NOVA_VMM_WRITE_THROUGH (1u << 4) /* Select a write-through PAT entry. */

/* One 512 GiB PML4 slot reserved exclusively for future per-process mappings. */
#define NOVA_VMM_USER_BASE UINT64_C(0x0000400000000000)
#define NOVA_VMM_USER_LIMIT UINT64_C(0x0000408000000000)
#define NOVA_VMM_USER_PML4_INDEX 128u

struct nova_vmm_stats {
    uint64_t root_physical;
    uint64_t map_operations;
    uint64_t unmap_operations;
    uint64_t protect_operations;
    uint64_t guard_pages_reserved;
    uint64_t owned_page_table_pages;
    uint64_t reclaimed_page_table_pages;
    uint8_t ready;
    uint8_t nx_enabled;
    uint8_t write_protect_enabled;
    uint8_t four_level_paging;
    uint8_t uncached_mapping_supported;
    uint8_t write_through_supported;
};

/* Pure helpers are host-tested without executing privileged CPU instructions. */
int nova_vmm_find_pat_index(uint64_t pat_value, uint8_t memory_type,
                            uint8_t *index_out);
int nova_vmm_is_canonical(uint64_t virtual_address);
int nova_vmm_validate_virtual_page(uint64_t virtual_address);
int nova_vmm_validate_flags(uint64_t flags);
int nova_vmm_is_user_aperture_address(uint64_t virtual_address);
int nova_vmm_validate_user_mapping(uint64_t virtual_address, uint64_t flags);
int nova_vmm_validate_kernel_mapping(uint64_t virtual_address, uint64_t flags);

int nova_vmm_init(uint64_t hhdm_offset);
int nova_vmm_map(uint64_t virtual_address, uint64_t physical_address, uint64_t flags);
int nova_vmm_unmap(uint64_t virtual_address, uint64_t *physical_address);
int nova_vmm_protect(uint64_t virtual_address, uint64_t flags);
int nova_vmm_guard_reserve(uint64_t virtual_address);
int nova_vmm_guard_release(uint64_t virtual_address);
int nova_vmm_translate(uint64_t virtual_address, uint64_t *physical_address,
                       uint64_t *effective_flags);
/* Reject conflicting HHDM aliases of MMIO pages with a different cache type. */
int nova_vmm_validate_uncached_alias(int mapped, uint64_t mapped_physical,
                                     uint64_t requested_physical,
                                     uint64_t effective_flags);
int nova_vmm_uncached_alias_safe(uint64_t physical_address);
void nova_vmm_get_stats(struct nova_vmm_stats *stats);

#endif
