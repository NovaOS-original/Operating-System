#ifndef NOVA_VMM_H
#define NOVA_VMM_H

#include <stddef.h>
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
#define NOVA_VMM_ADDRESS_SPACE_MAX_USER_MAPPINGS 256u
#define NOVA_VMM_USER_FRAME_CAPACITY 2048u
#define NOVA_VMM_USER_REGION_CAPACITY 32u
#define NOVA_VMM_MAX_USER_COPY_BYTES (NOVA_VMM_ADDRESS_SPACE_MAX_USER_MAPPINGS * 4096u)

struct nova_vmm_address_space {
    uint64_t root_physical;
    uint64_t generation;
    uint32_t slot;
    uint8_t ready;
};

/* A generation-checked handle to a PMM frame managed by the user VMM.
   Initialize new handles with {0}; stale copies are rejected after release. */
struct nova_vmm_user_frame {
    uint64_t physical_address;
    uint64_t generation;
    uint32_t slot;
    uint8_t ready;
};

/* Generation-checked handle for one eagerly-backed multi-page user region. */
struct nova_vmm_user_region {
    uint64_t base;
    uint64_t generation;
    uint32_t page_count;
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
/* Bounded copies only traverse registered managed user frames. The whole
   user range is preflighted before any bytes are copied. */
/* Validate an entire managed user range without consuming or changing data. */
int nova_vmm_address_space_validate_user_range(
    const struct nova_vmm_address_space *space, uint64_t user_address,
    size_t length, int require_write);
int nova_vmm_address_space_copy_from_user(
    const struct nova_vmm_address_space *space, void *destination,
    uint64_t user_source, size_t length);
int nova_vmm_address_space_copy_to_user(
    const struct nova_vmm_address_space *space, uint64_t user_destination,
    const void *source, size_t length);
/* Allocate a zeroed, reference-counted PMM frame; pass a zero-initialized handle. */
int nova_vmm_user_frame_alloc(struct nova_vmm_user_frame *frame);
/* Request frame release; actual PMM free is deferred until its last mapping leaves. */
int nova_vmm_user_frame_release(struct nova_vmm_user_frame *frame);
/* Read the live mapping-reference count and deferred-release state. */
int nova_vmm_user_frame_query(const struct nova_vmm_user_frame *frame,
                             uint32_t *references, uint8_t *release_pending);
/* Map a managed frame through its generation-checked handle. */
int nova_vmm_address_space_map_frame(
    const struct nova_vmm_address_space *space, uint64_t virtual_address,
    const struct nova_vmm_user_frame *frame, uint64_t flags);
/* Allocate and map a bounded multi-page region using managed zeroed frames.
   The entire range is reserved atomically; each frame is reclaimed on free. */
int nova_vmm_address_space_alloc_region(
    const struct nova_vmm_address_space *space, uint64_t base,
    uint32_t page_count, uint64_t flags,
    struct nova_vmm_user_region *region);
/* Unmap every page in a region, reclaim managed frames and invalidate its handle. */
int nova_vmm_address_space_free_region(
    const struct nova_vmm_address_space *space,
    struct nova_vmm_user_region *region);

/* Map a caller-owned physical frame; registered managed frames are retained too. */
int nova_vmm_address_space_map(
    const struct nova_vmm_address_space *space, uint64_t virtual_address,
    uint64_t physical_address, uint64_t flags);
/* Change permissions on an existing user mapping; W+X is always rejected. */
int nova_vmm_address_space_protect(
    const struct nova_vmm_address_space *space, uint64_t virtual_address,
    uint64_t flags);
/* Remove a user mapping and return its physical frame address. A managed frame
   may be reclaimed here if release was requested and this was its final mapping. */
int nova_vmm_address_space_unmap(
    const struct nova_vmm_address_space *space, uint64_t virtual_address,
    uint64_t *physical_address);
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
