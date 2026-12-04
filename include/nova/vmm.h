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
#define NOVA_VMM_USER_BASE UINT64_C(0x0000700000000000)
#define NOVA_VMM_USER_LIMIT UINT64_C(0x0000708000000000)
#define NOVA_VMM_USER_PML4_INDEX 224u

#define NOVA_VMM_ADDRESS_SPACE_CAPACITY 8u
#define NOVA_VMM_ADDRESS_SPACE_MAX_USER_PAGES 64u
#define NOVA_VMM_ADDRESS_SPACE_MAX_USER_TABLES (NOVA_VMM_ADDRESS_SPACE_MAX_USER_PAGES * 3u)

struct nova_vmm_address_space {
    uint64_t root_physical;
    uint64_t generation;
    uint32_t slot;
    uint8_t ready;
};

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
/* Clone the current kernel root, keeping the reserved user PML4 slot empty. */
int nova_vmm_address_space_create(struct nova_vmm_address_space *space);
/* Translate through a registered clone without making it the active CR3. */
int nova_vmm_address_space_translate(
    const struct nova_vmm_address_space *space, uint64_t virtual_address,
    uint64_t *physical_address, uint64_t *effective_flags);
/* Allocate a zero-filled, PMM-owned user page inside the reserved aperture. */
int nova_vmm_address_space_allocate_user_page(
    const struct nova_vmm_address_space *space, uint64_t virtual_address,
    uint64_t flags);
/* Remove a user page, release its frame, and reclaim empty user page tables. */
int nova_vmm_address_space_unmap_user_page(
    const struct nova_vmm_address_space *space, uint64_t virtual_address);
/* Change USER page permissions while retaining W^X enforcement. */
int nova_vmm_address_space_protect_user_page(
    const struct nova_vmm_address_space *space, uint64_t virtual_address,
    uint64_t flags);
/* Switch to a clone or restore the original kernel root. Single-CPU only. */
int nova_vmm_address_space_activate(
    const struct nova_vmm_address_space *space);
int nova_vmm_address_space_activate_kernel(void);
/* Release an inactive empty clone. The reserved user PML4 slot must be empty. */
int nova_vmm_address_space_destroy(struct nova_vmm_address_space *space);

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
