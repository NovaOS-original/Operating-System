#include <stddef.h>
#include <stdint.h>
#include "nova/pmm.h"
#include "nova/vmm.h"
#include "nova/vmm_guard_policy.h"
#include "nova/user_frame_policy.h"
#include "nova/vmm_region_policy.h"

#define X86_PAGE_PRESENT (1ull << 0)
#define X86_PAGE_WRITE   (1ull << 1)
#define X86_PAGE_USER    (1ull << 2)
#define X86_PAGE_PWT     (1ull << 3)
#define X86_PAGE_PCD     (1ull << 4)
#define X86_PAGE_ACCESSED (1ull << 5)
#define X86_PAGE_LARGE   (1ull << 7)
#define X86_PAGE_NX      (1ull << 63)
#define X86_CR0_WP       (1ull << 16)
#define X86_CR4_LA57     (1ull << 12)
#define X86_EFER_NXE     (1ull << 11)
#define X86_IA32_EFER    0xc0000080u
#define X86_IA32_PAT     0x277u
#define X86_PAGE_PAT_4K  (1ull << 7)
#define X86_PAGE_SIZE    4096ull
#define X86_MAX_PHYS_BITS 52u
#define NOVA_VMM_MAX_OWNED_TABLES 1024u
#define NOVA_VMM_MAX_GUARD_PAGES NOVA_VMM_GUARD_PAGE_CAPACITY

static uint64_t hhdm_offset;
static uint64_t physical_address_mask;
static uint64_t root_physical;
static uint64_t kernel_root_physical;
static volatile uint64_t *root_table;
struct vmm_address_space_record {
    uint64_t root_physical;
    uint64_t generation;
    uint32_t user_mapping_count;
    uint8_t ready;
};
static struct vmm_address_space_record address_space_records[NOVA_VMM_ADDRESS_SPACE_CAPACITY];
struct vmm_user_frame_record {
    uint64_t physical_address;
    uint64_t generation;
    uint32_t references;
    uint8_t release_pending;
    uint8_t ready;
};
static struct vmm_user_frame_record
    user_frame_records[NOVA_VMM_USER_FRAME_CAPACITY];
struct vmm_user_region_record {
    uint64_t base;
    uint64_t generation;
    uint64_t address_space_generation;
    uint64_t flags;
    uint32_t page_count;
    uint32_t mapped_page_count;
    uint32_t address_space_slot;
    uint8_t ready;
};
static struct vmm_user_region_record
    user_region_records[NOVA_VMM_USER_REGION_CAPACITY];
static uint64_t next_user_region_generation = 1u;
static uint64_t next_user_frame_generation = 1u;
static uint64_t next_address_space_generation = 1u;
static uint64_t map_operations;
static uint64_t unmap_operations;
static uint64_t protect_operations;
static uint64_t guard_virtual_pages[NOVA_VMM_MAX_GUARD_PAGES];
static uint64_t owned_table_physical[NOVA_VMM_MAX_OWNED_TABLES];
static size_t owned_table_count;
static uint64_t reclaimed_page_table_count;
static uint8_t vmm_ready;
static uint8_t nx_enabled;
static uint8_t write_protect_enabled;
static uint8_t pat_uc_index = 0xffu;
static uint8_t pat_write_through_index = 0xffu;
static int translate_from_root(uint64_t table_root, uint64_t virtual_address,
                               uint64_t *physical_address, uint64_t *effective_flags);

static size_t user_frame_find_physical(uint64_t physical_address) {
    for (size_t i = 0; i < NOVA_VMM_USER_FRAME_CAPACITY; ++i) {
        if (user_frame_records[i].ready &&
            user_frame_records[i].physical_address == physical_address)
            return i;
    }
    return NOVA_VMM_USER_FRAME_CAPACITY;
}

static int user_frame_handle_valid(const struct nova_vmm_user_frame *frame) {
    if (!vmm_ready || frame == NULL || !frame->ready ||
        frame->slot >= NOVA_VMM_USER_FRAME_CAPACITY ||
        frame->physical_address == 0u || frame->generation == 0u)
        return 0;
    const struct vmm_user_frame_record *record =
        &user_frame_records[frame->slot];
    return record->ready &&
           record->physical_address == frame->physical_address &&
           record->generation == frame->generation;
}

static int user_frame_try_reclaim(size_t slot) {
    if (slot >= NOVA_VMM_USER_FRAME_CAPACITY)
        return 0;
    struct vmm_user_frame_record *record = &user_frame_records[slot];
    if (!record->ready ||
        !nova_user_frame_policy_should_reclaim(record->references,
                                               record->release_pending))
        return 1;
    if (record->physical_address > UINT64_MAX - hhdm_offset)
        return 0;
    const uint64_t virtual_address = hhdm_offset + record->physical_address;
    if (!nova_vmm_is_canonical(virtual_address) ||
        !nova_pmm_free_page((void *)(uintptr_t)virtual_address))
        return 0;
    *record = (struct vmm_user_frame_record){0};
    return 1;
}

static void cpuid(uint32_t leaf, uint32_t subleaf,
                  uint32_t *a, uint32_t *b, uint32_t *c, uint32_t *d) {
    __asm__ volatile ("cpuid"
        : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d)
        : "a"(leaf), "c"(subleaf));
}

static uint64_t read_cr0(void) {
    uint64_t value;
    __asm__ volatile ("mov %%cr0, %0" : "=r"(value));
    return value;
}

static uint64_t read_cr3(void) {
    uint64_t value;
    __asm__ volatile ("mov %%cr3, %0" : "=r"(value));
    return value;
}

static uint64_t read_cr4(void) {
    uint64_t value;
    __asm__ volatile ("mov %%cr4, %0" : "=r"(value));
    return value;
}

static void write_cr0(uint64_t value) {
    __asm__ volatile ("mov %0, %%cr0" : : "r"(value) : "memory");
}

static uint64_t read_msr(uint32_t msr) {
    uint32_t low, high;
    __asm__ volatile ("rdmsr" : "=a"(low), "=d"(high) : "c"(msr));
    return ((uint64_t)high << 32) | low;
}

static void write_msr(uint32_t msr, uint64_t value) {
    const uint32_t low = (uint32_t)value;
    const uint32_t high = (uint32_t)(value >> 32);
    __asm__ volatile ("wrmsr" : : "c"(msr), "a"(low), "d"(high) : "memory");
}

static uint64_t irq_save(void) {
    uint64_t flags;
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    return flags;
}

static void irq_restore(uint64_t flags) {
    if ((flags & (1ull << 9)) != 0)
        __asm__ volatile ("sti" : : : "memory");
}

static void invalidate_page(uint64_t virtual_address) {
    __asm__ volatile ("invlpg (%0)" : : "r"((uintptr_t)virtual_address) : "memory");
}

static int discover_physical_mask(uint64_t *mask) {
    uint32_t a = 0, b = 0, c = 0, d = 0;
    cpuid(0x80000000u, 0, &a, &b, &c, &d);
    uint32_t bits = 36u;
    if (a >= 0x80000008u) {
        cpuid(0x80000008u, 0, &a, &b, &c, &d);
        const uint32_t reported = a & 0xffu;
        if (reported >= 32u && reported <= X86_MAX_PHYS_BITS) bits = reported;
    }
    if (bits > X86_MAX_PHYS_BITS) bits = X86_MAX_PHYS_BITS;
    *mask = ((1ull << bits) - 1ull) & ~(X86_PAGE_SIZE - 1ull);
    return 1;
}

static void discover_pat_memory_types(void) {
    uint32_t a = 0, b = 0, c = 0, d = 0;
    cpuid(1u, 0u, &a, &b, &c, &d);
    if ((d & (1u << 16)) == 0u) return; /* CPUID.PAT */

    const uint64_t pat = read_msr(X86_IA32_PAT);
    if (!nova_vmm_find_pat_index(pat, 0u, &pat_uc_index))
        pat_uc_index = 0xffu;
    if (!nova_vmm_find_pat_index(pat, 4u, &pat_write_through_index))
        pat_write_through_index = 0xffu;
}

static void apply_pat_index(uint64_t *entry, uint8_t index) {
    if (entry == NULL) return;
    if ((index & 1u) != 0u) *entry |= X86_PAGE_PWT;
    if ((index & 2u) != 0u) *entry |= X86_PAGE_PCD;
    if ((index & 4u) != 0u) *entry |= X86_PAGE_PAT_4K;
}

static int enable_nx_and_wp(void) {
    uint32_t a = 0, b = 0, c = 0, d = 0;
    cpuid(0x80000000u, 0, &a, &b, &c, &d);
    if (a < 0x80000001u) return 0;
    cpuid(0x80000001u, 0, &a, &b, &c, &d);
    if ((d & (1u << 20)) == 0) return 0;

    uint64_t efer = read_msr(X86_IA32_EFER);
    if ((efer & X86_EFER_NXE) == 0) {
        efer |= X86_EFER_NXE;
        write_msr(X86_IA32_EFER, efer);
    }
    nx_enabled = 1;

    uint64_t cr0 = read_cr0();
    if ((cr0 & X86_CR0_WP) == 0) {
        cr0 |= X86_CR0_WP;
        write_cr0(cr0);
    }
    write_protect_enabled = 1;
    return 1;
}

static volatile uint64_t *table_from_physical(uint64_t physical) {
    if ((physical & (X86_PAGE_SIZE - 1ull)) != 0 ||
        (physical & ~physical_address_mask) != 0 ||
        physical > UINT64_MAX - hhdm_offset)
        return NULL;
    const uint64_t virtual_address = hhdm_offset + physical;
    if (!nova_vmm_is_canonical(virtual_address)) return NULL;
    return (volatile uint64_t *)(uintptr_t)virtual_address;
}

static uint64_t physical_from_hhdm_pointer(const void *pointer) {
    const uint64_t virtual_address = (uint64_t)(uintptr_t)pointer;
    if (virtual_address < hhdm_offset) return UINT64_MAX;
    const uint64_t physical = virtual_address - hhdm_offset;
    if ((physical & (X86_PAGE_SIZE - 1ull)) != 0 ||
        (physical & ~physical_address_mask) != 0)
        return UINT64_MAX;
    return physical;
}

static int guard_page_is_reserved(uint64_t virtual_address) {
    return nova_vmm_guard_registry_contains(guard_virtual_pages,
                                            NOVA_VMM_MAX_GUARD_PAGES,
                                            virtual_address);
}

static size_t owned_table_index(uint64_t physical) {
    for (size_t i = 0; i < owned_table_count; ++i) {
        if (owned_table_physical[i] == physical) return i;
    }
    return owned_table_count;
}

static int register_owned_table(uint64_t physical) {
    if (physical == UINT64_MAX || owned_table_count >= NOVA_VMM_MAX_OWNED_TABLES ||
        owned_table_index(physical) != owned_table_count)
        return 0;
    owned_table_physical[owned_table_count++] = physical;
    return 1;
}

static int free_owned_table(volatile uint64_t *table) {
    if (table == NULL) return 0;
    const uint64_t physical = physical_from_hhdm_pointer((const void *)table);
    if (physical == UINT64_MAX) return 0;
    const size_t index = owned_table_index(physical);
    if (index == owned_table_count) return 0;

    /* Only release a frame after its parent entry has been detached. */
    if (!nova_pmm_free_page((void *)(uintptr_t)table)) return 0;
    --owned_table_count;
    owned_table_physical[index] = owned_table_physical[owned_table_count];
    owned_table_physical[owned_table_count] = 0;
    ++reclaimed_page_table_count;
    return 1;
}

static int page_table_is_empty(volatile uint64_t *table) {
    if (table == NULL) return 0;
    for (size_t i = 0; i < 512u; ++i) {
        if (table[i] != 0u) return 0;
    }
    return 1;
}

static volatile uint64_t *child_table(volatile uint64_t *parent,
                                      uint16_t index, int user_mapping,
                                      int executable_mapping, int create) {
    uint64_t entry = parent[index];
    if ((entry & X86_PAGE_PRESENT) == 0) {
        if (!create) return NULL;
        void *page = nova_pmm_alloc_page();
        if (page == NULL) return NULL;
        const uint64_t physical = physical_from_hhdm_pointer(page);
        if (!register_owned_table(physical)) {
            (void)nova_pmm_free_page(page);
            return NULL;
        }
        entry = physical | X86_PAGE_PRESENT | X86_PAGE_WRITE;
        if (user_mapping) entry |= X86_PAGE_USER;
        parent[index] = entry;
        return (volatile uint64_t *)page;
    }

    /* A 1 GiB or 2 MiB mapping cannot be used as a page-table pointer. */
    if ((entry & X86_PAGE_LARGE) != 0) return NULL;
    if (create && (entry & X86_PAGE_WRITE) == 0) {
        entry |= X86_PAGE_WRITE;
        parent[index] = entry;
    }
    if (create && user_mapping && (entry & X86_PAGE_USER) == 0) {
        entry |= X86_PAGE_USER;
        parent[index] = entry;
    }
    if (create && executable_mapping && (entry & X86_PAGE_NX) != 0) {
        entry &= ~X86_PAGE_NX;
        parent[index] = entry;
    }
    return table_from_physical(entry & physical_address_mask);
}

struct page_table_walk {
    volatile uint64_t *tables[4];
    uint16_t indexes[4];
    volatile uint64_t *leaf;
    uint8_t depth;
};

static int locate_page_tables_in_root(volatile uint64_t *base_root,
                                       uint64_t virtual_address,
                                       struct page_table_walk *walk,
                                       int user_mapping, int executable_mapping,
                                       int create) {
    if (walk == NULL) return 0;
    for (size_t i = 0; i < 4u; ++i) {
        walk->tables[i] = NULL;
        walk->indexes[i] = 0;
    }
    walk->leaf = NULL;
    walk->depth = 0;
    if (base_root == NULL) return 0;
    walk->indexes[0] = (uint16_t)((virtual_address >> 39) & 0x1ffu);
    walk->indexes[1] = (uint16_t)((virtual_address >> 30) & 0x1ffu);
    walk->indexes[2] = (uint16_t)((virtual_address >> 21) & 0x1ffu);
    walk->indexes[3] = (uint16_t)((virtual_address >> 12) & 0x1ffu);
    walk->tables[0] = base_root;

    for (size_t level = 0; level < 3u; ++level) {
        volatile uint64_t *child = child_table(walk->tables[level],
            walk->indexes[level], user_mapping, executable_mapping, create);
        if (child == NULL) return 0;
        walk->tables[level + 1u] = child;
        walk->depth = (uint8_t)(level + 1u);
    }

    walk->leaf = &walk->tables[3][walk->indexes[3]];
    return 1;
}

static int locate_page_tables(uint64_t virtual_address,
                              struct page_table_walk *walk,
                              int user_mapping, int executable_mapping,
                              int create) {
    return locate_page_tables_in_root(root_table, virtual_address, walk,
                                       user_mapping, executable_mapping, create);
}

static void reclaim_empty_owned_tables(struct page_table_walk *walk,
                                       uint64_t virtual_address) {
    if (walk == NULL) return;
    for (int level = (int)walk->depth; level > 0; --level) {
        volatile uint64_t *table = walk->tables[level];
        if (!page_table_is_empty(table)) return;

        const uint64_t physical = physical_from_hhdm_pointer((const void *)table);
        if (physical == UINT64_MAX || owned_table_index(physical) == owned_table_count)
            return;

        volatile uint64_t *parent = walk->tables[level - 1];
        if (parent == NULL) return;
        const uint16_t parent_index = walk->indexes[level - 1];
        const uint64_t parent_entry = parent[parent_index];
        if ((parent_entry & X86_PAGE_PRESENT) == 0u ||
            (parent_entry & physical_address_mask) != physical)
            return;

        parent[parent_index] = 0;
        __asm__ volatile ("mfence" : : : "memory");
        /* Flush paging-structure cache entries after detaching this level and
           before its physical page can be returned to the allocator. */
        invalidate_page(virtual_address);
        if (!free_owned_table(table)) {
            parent[parent_index] = parent_entry;
            __asm__ volatile ("mfence" : : : "memory");
            invalidate_page(virtual_address);
            return;
        }
        walk->tables[level] = NULL;
    }
}

int nova_vmm_init(uint64_t offset) {
    if (vmm_ready || !nova_vmm_is_canonical(offset) || offset == 0) return 0;
    if ((read_cr4() & X86_CR4_LA57) != 0) return 0;
    if (!discover_physical_mask(&physical_address_mask)) return 0;
    if (!enable_nx_and_wp()) return 0;
    discover_pat_memory_types();

    hhdm_offset = offset;
    root_physical = read_cr3() & physical_address_mask;
    if (root_physical == 0) return 0;
    kernel_root_physical = root_physical;
    root_table = table_from_physical(root_physical);
    if (root_table == NULL) return 0;
    owned_table_count = 0;
    reclaimed_page_table_count = 0;
    next_address_space_generation = 1u;
    next_user_frame_generation = 1u;
    next_user_region_generation = 1u;
    for (size_t i = 0; i < NOVA_VMM_ADDRESS_SPACE_CAPACITY; ++i)
        address_space_records[i] =
            (struct vmm_address_space_record){0};
    for (size_t i = 0; i < NOVA_VMM_USER_FRAME_CAPACITY; ++i)
        user_frame_records[i] =
            (struct vmm_user_frame_record){0};
    for (size_t i = 0; i < NOVA_VMM_USER_REGION_CAPACITY; ++i)
        user_region_records[i] =
            (struct vmm_user_region_record){0};
    for (size_t i = 0; i < NOVA_VMM_MAX_GUARD_PAGES; ++i)
        guard_virtual_pages[i] = 0u;

    vmm_ready = 1;
    return 1;
}

struct vmm_kernel_root_snapshot {
    volatile uint64_t *roots[NOVA_VMM_ADDRESS_SPACE_CAPACITY];
};

/* Preflight every live clone before changing a kernel PML4 entry. */
static int snapshot_kernel_roots(struct vmm_kernel_root_snapshot *snapshot) {
    if (!vmm_ready || snapshot == NULL ||
        root_physical != kernel_root_physical || root_table == NULL)
        return 0;

    for (size_t i = 0; i < NOVA_VMM_ADDRESS_SPACE_CAPACITY; ++i)
        snapshot->roots[i] = NULL;

    for (size_t i = 0; i < NOVA_VMM_ADDRESS_SPACE_CAPACITY; ++i) {
        if (!address_space_records[i].ready)
            continue;
        snapshot->roots[i] =
            table_from_physical(address_space_records[i].root_physical);
        if (snapshot->roots[i] == NULL)
            return 0;
    }
    return 1;
}

/* Kernel PML4 entries are shared by reference, but a new top-level entry must
   be published to every existing clone before any clone may run again. */
static void publish_kernel_pml4_entry(
    const struct vmm_kernel_root_snapshot *snapshot, uint16_t index) {
    if (snapshot == NULL || index >= 512u ||
        index == NOVA_VMM_USER_PML4_INDEX || root_table == NULL)
        return;

    const uint64_t entry = root_table[index];
    for (size_t i = 0; i < NOVA_VMM_ADDRESS_SPACE_CAPACITY; ++i) {
        if (snapshot->roots[i] != NULL)
            snapshot->roots[i][index] = entry;
    }
    __asm__ volatile ("mfence" : : : "memory");
}

static int address_space_handle_valid(
    const struct nova_vmm_address_space *space) {
    if (!vmm_ready || space == NULL || !space->ready ||
        space->slot >= NOVA_VMM_ADDRESS_SPACE_CAPACITY ||
        space->root_physical == 0u || space->generation == 0u)
        return 0;

    const struct vmm_address_space_record *record =
        &address_space_records[space->slot];
    return record->ready &&
           record->root_physical == space->root_physical &&
           record->generation == space->generation;
}

static size_t user_region_find_for_address(
    const struct nova_vmm_address_space *space, uint64_t virtual_address) {
    if (space == NULL || space->slot >= NOVA_VMM_ADDRESS_SPACE_CAPACITY)
        return NOVA_VMM_USER_REGION_CAPACITY;
    for (size_t i = 0; i < NOVA_VMM_USER_REGION_CAPACITY; ++i) {
        const struct vmm_user_region_record *record = &user_region_records[i];
        if (!record->ready ||
            record->address_space_slot != space->slot ||
            record->address_space_generation != space->generation)
            continue;
        const uint64_t length = (uint64_t)record->page_count * X86_PAGE_SIZE;
        if (virtual_address >= record->base &&
            virtual_address - record->base < length)
            return i;
    }
    return NOVA_VMM_USER_REGION_CAPACITY;
}

static int user_region_handle_valid(
    const struct nova_vmm_address_space *space,
    const struct nova_vmm_user_region *region) {
    if (!address_space_handle_valid(space) || region == NULL ||
        !region->ready || region->slot >= NOVA_VMM_USER_REGION_CAPACITY ||
        region->base == 0u || region->generation == 0u ||
        region->page_count == 0u)
        return 0;
    const struct vmm_user_region_record *record =
        &user_region_records[region->slot];
    return record->ready &&
           record->base == region->base &&
           record->generation == region->generation &&
           record->page_count == region->page_count &&
           record->address_space_slot == space->slot &&
           record->address_space_generation == space->generation &&
           record->mapped_page_count <= record->page_count;
}

int nova_vmm_address_space_create(struct nova_vmm_address_space *space) {
    if (!vmm_ready || space == NULL || space->ready ||
        root_physical != kernel_root_physical ||
        next_address_space_generation == 0u ||
        next_address_space_generation == UINT64_MAX ||
        root_table == NULL ||
        root_table[NOVA_VMM_USER_PML4_INDEX] != 0u)
        return 0;

    const uint64_t saved_flags = irq_save();
    size_t slot = NOVA_VMM_ADDRESS_SPACE_CAPACITY;
    for (size_t i = 0; i < NOVA_VMM_ADDRESS_SPACE_CAPACITY; ++i) {
        if (!address_space_records[i].ready) {
            slot = i;
            break;
        }
    }
    if (slot == NOVA_VMM_ADDRESS_SPACE_CAPACITY) {
        irq_restore(saved_flags);
        return 0;
    }

    void *root_page = nova_pmm_alloc_page();
    if (root_page == NULL) {
        irq_restore(saved_flags);
        return 0;
    }
    const uint64_t new_root_physical =
        physical_from_hhdm_pointer(root_page);
    if (new_root_physical == UINT64_MAX) {
        (void)nova_pmm_free_page(root_page);
        irq_restore(saved_flags);
        return 0;
    }

    volatile uint64_t *new_root = (volatile uint64_t *)root_page;
    for (size_t i = 0; i < 512u; ++i)
        new_root[i] = root_table[i];

    /* This PML4 slot is private to the future process and starts empty. */
    new_root[NOVA_VMM_USER_PML4_INDEX] = 0u;
    __asm__ volatile ("mfence" : : : "memory");

    const uint64_t generation = next_address_space_generation++;
    address_space_records[slot].root_physical = new_root_physical;
    address_space_records[slot].generation = generation;
    address_space_records[slot].user_mapping_count = 0u;
    address_space_records[slot].ready = 1u;
    space->root_physical = new_root_physical;
    space->generation = generation;
    space->slot = (uint32_t)slot;
    space->ready = 1u;
    irq_restore(saved_flags);
    return 1;
}

int nova_vmm_address_space_translate(
    const struct nova_vmm_address_space *space, uint64_t virtual_address,
    uint64_t *physical_address, uint64_t *effective_flags) {
    if (!address_space_handle_valid(space) || physical_address == NULL)
        return 0;
    return translate_from_root(space->root_physical, virtual_address,
                               physical_address, effective_flags);
}

static int user_copy_page_valid(
    const struct nova_vmm_address_space *space, uint64_t virtual_page,
    int require_write) {
    uint64_t physical_page = 0u;
    uint64_t flags = 0u;
    if (!address_space_handle_valid(space) ||
        (virtual_page & (X86_PAGE_SIZE - 1u)) != 0u ||
        !nova_vmm_is_user_aperture_address(virtual_page) ||
        !translate_from_root(space->root_physical, virtual_page,
                             &physical_page, &flags) ||
        (physical_page & (X86_PAGE_SIZE - 1u)) != 0u ||
        (flags & NOVA_VMM_USER) == 0u ||
        (require_write && (flags & NOVA_VMM_WRITE) == 0u))
        return 0;

    const size_t slot = user_frame_find_physical(physical_page);
    if (slot >= NOVA_VMM_USER_FRAME_CAPACITY ||
        !user_frame_records[slot].ready ||
        user_frame_records[slot].references == 0u)
        return 0;

    if (physical_page > UINT64_MAX - hhdm_offset)
        return 0;
    const uint64_t hhdm_page = hhdm_offset + physical_page;
    if (hhdm_page > UINT64_MAX - (X86_PAGE_SIZE - 1u))
        return 0;
    return nova_vmm_is_canonical(hhdm_page) &&
           nova_vmm_is_canonical(hhdm_page + X86_PAGE_SIZE - 1u);
}

static int user_copy_range_preflight(
    const struct nova_vmm_address_space *space, uint64_t user_address,
    size_t length, int require_write) {
    if (!address_space_handle_valid(space))
        return 0;
    if (length == 0u)
        return 1;
    if (!nova_vmm_region_policy_copy_range_valid(
            user_address, (uint64_t)length, NOVA_VMM_USER_BASE,
            NOVA_VMM_USER_LIMIT, NOVA_VMM_MAX_USER_COPY_BYTES))
        return 0;

    const uint64_t first_page = user_address & ~(X86_PAGE_SIZE - 1u);
    const uint64_t last_address = user_address + (uint64_t)length - 1u;
    const uint64_t last_page = last_address & ~(X86_PAGE_SIZE - 1u);
    for (uint64_t page = first_page;; page += X86_PAGE_SIZE) {
        if (!user_copy_page_valid(space, page, require_write))
            return 0;
        if (page == last_page)
            break;
    }
    return 1;
}

int nova_vmm_address_space_validate_user_range(
    const struct nova_vmm_address_space *space, uint64_t user_address,
    size_t length, int require_write) {
    const uint64_t saved_flags = irq_save();
    const int valid = user_copy_range_preflight(
        space, user_address, length, require_write != 0);
    irq_restore(saved_flags);
    return valid;
}

int nova_vmm_address_space_copy_from_user(
    const struct nova_vmm_address_space *space, void *destination,
    uint64_t user_source, size_t length) {
    if (length == 0u)
        return address_space_handle_valid(space);
    if (destination == NULL)
        return 0;

    const uint64_t saved_flags = irq_save();
    if (!user_copy_range_preflight(space, user_source, length, 0)) {
        irq_restore(saved_flags);
        return 0;
    }

    uint8_t *output = (uint8_t *)destination;
    uint64_t current = user_source;
    size_t remaining = length;
    while (remaining != 0u) {
        uint64_t physical = 0u;
        if (!translate_from_root(space->root_physical, current,
                                 &physical, NULL) ||
            physical > UINT64_MAX - hhdm_offset) {
            irq_restore(saved_flags);
            return 0;
        }
        const size_t offset = (size_t)(current & (X86_PAGE_SIZE - 1u));
        size_t chunk = (size_t)X86_PAGE_SIZE - offset;
        if (chunk > remaining) chunk = remaining;
        const volatile uint8_t *input =
            (const volatile uint8_t *)(uintptr_t)(hhdm_offset + physical);
        for (size_t i = 0; i < chunk; ++i)
            output[i] = input[i];
        output += chunk;
        current += chunk;
        remaining -= chunk;
    }
    irq_restore(saved_flags);
    return 1;
}

int nova_vmm_address_space_copy_to_user(
    const struct nova_vmm_address_space *space, uint64_t user_destination,
    const void *source, size_t length) {
    if (length == 0u)
        return address_space_handle_valid(space);
    if (source == NULL)
        return 0;

    const uint64_t saved_flags = irq_save();
    if (!user_copy_range_preflight(space, user_destination, length, 1)) {
        irq_restore(saved_flags);
        return 0;
    }

    const uint8_t *input = (const uint8_t *)source;
    uint64_t current = user_destination;
    size_t remaining = length;
    while (remaining != 0u) {
        uint64_t physical = 0u;
        if (!translate_from_root(space->root_physical, current,
                                 &physical, NULL) ||
            physical > UINT64_MAX - hhdm_offset) {
            irq_restore(saved_flags);
            return 0;
        }
        const size_t offset = (size_t)(current & (X86_PAGE_SIZE - 1u));
        size_t chunk = (size_t)X86_PAGE_SIZE - offset;
        if (chunk > remaining) chunk = remaining;
        volatile uint8_t *output =
            (volatile uint8_t *)(uintptr_t)(hhdm_offset + physical);
        for (size_t i = 0; i < chunk; ++i)
            output[i] = input[i];
        input += chunk;
        current += chunk;
        remaining -= chunk;
    }
    irq_restore(saved_flags);
    return 1;
}

int nova_vmm_user_frame_alloc(struct nova_vmm_user_frame *frame) {
    if (!vmm_ready || frame == NULL || frame->ready ||
        next_user_frame_generation == 0u ||
        next_user_frame_generation == UINT64_MAX)
        return 0;

    const uint64_t saved_flags = irq_save();
    size_t slot = NOVA_VMM_USER_FRAME_CAPACITY;
    for (size_t i = 0; i < NOVA_VMM_USER_FRAME_CAPACITY; ++i) {
        if (!user_frame_records[i].ready) {
            slot = i;
            break;
        }
    }
    if (slot == NOVA_VMM_USER_FRAME_CAPACITY) {
        irq_restore(saved_flags);
        return 0;
    }

    void *page = nova_pmm_alloc_page();
    if (page == NULL) {
        irq_restore(saved_flags);
        return 0;
    }
    const uint64_t physical_address = physical_from_hhdm_pointer(page);
    if (physical_address == UINT64_MAX || physical_address == 0u) {
        (void)nova_pmm_free_page(page);
        irq_restore(saved_flags);
        return 0;
    }

    const uint64_t generation = next_user_frame_generation++;
    user_frame_records[slot] = (struct vmm_user_frame_record){
        .physical_address = physical_address,
        .generation = generation,
        .references = 0u,
        .release_pending = 0u,
        .ready = 1u
    };
    *frame = (struct nova_vmm_user_frame){
        .physical_address = physical_address,
        .generation = generation,
        .slot = (uint32_t)slot,
        .ready = 1u
    };
    irq_restore(saved_flags);
    return 1;
}

int nova_vmm_user_frame_release(struct nova_vmm_user_frame *frame) {
    if (!user_frame_handle_valid(frame))
        return 0;

    const uint64_t saved_flags = irq_save();
    if (!user_frame_handle_valid(frame)) {
        irq_restore(saved_flags);
        return 0;
    }
    struct vmm_user_frame_record *record = &user_frame_records[frame->slot];
    if (!nova_user_frame_policy_request_release(record->references,
                                                &record->release_pending)) {
        irq_restore(saved_flags);
        return 0;
    }

    if (nova_user_frame_policy_should_reclaim(record->references,
                                              record->release_pending)) {
        if (!user_frame_try_reclaim(frame->slot)) {
            irq_restore(saved_flags);
            return 0;
        }
        *frame = (struct nova_vmm_user_frame){0};
    }
    irq_restore(saved_flags);
    return 1;
}

int nova_vmm_user_frame_query(const struct nova_vmm_user_frame *frame,
                              uint32_t *references, uint8_t *release_pending) {
    if (references == NULL || release_pending == NULL ||
        !user_frame_handle_valid(frame))
        return 0;

    const uint64_t saved_flags = irq_save();
    if (!user_frame_handle_valid(frame)) {
        irq_restore(saved_flags);
        return 0;
    }
    const struct vmm_user_frame_record *record =
        &user_frame_records[frame->slot];
    *references = record->references;
    *release_pending = record->release_pending;
    irq_restore(saved_flags);
    return 1;
}

int nova_vmm_address_space_map_frame(
    const struct nova_vmm_address_space *space, uint64_t virtual_address,
    const struct nova_vmm_user_frame *frame, uint64_t flags) {
    if (!user_frame_handle_valid(frame))
        return 0;

    /* Keep handle validation and the nested map operation atomic on this CPU. */
    const uint64_t saved_flags = irq_save();
    if (!user_frame_handle_valid(frame)) {
        irq_restore(saved_flags);
        return 0;
    }
    const int mapped = nova_vmm_address_space_map(
        space, virtual_address, frame->physical_address, flags);
    irq_restore(saved_flags);
    return mapped;
}

static int address_space_map_internal(
    const struct nova_vmm_address_space *space, uint64_t virtual_address,
    uint64_t physical_address, uint64_t flags,
    size_t allowed_region_slot) {
    if (!address_space_handle_valid(space) ||
        !nova_vmm_validate_user_mapping(virtual_address, flags) ||
        physical_address == 0u ||
        (physical_address & (X86_PAGE_SIZE - 1ull)) != 0u ||
        (physical_address & ~physical_address_mask) != 0u ||
        ((flags & NOVA_VMM_CACHE_DISABLE) != 0u && pat_uc_index == 0xffu) ||
        ((flags & NOVA_VMM_WRITE_THROUGH) != 0u &&
         pat_write_through_index == 0xffu))
        return 0;

    const uint64_t saved_flags = irq_save();
    if (!address_space_handle_valid(space)) {
        irq_restore(saved_flags);
        return 0;
    }
    const size_t reserved_region_slot =
        user_region_find_for_address(space, virtual_address);
    if ((reserved_region_slot < NOVA_VMM_USER_REGION_CAPACITY &&
         reserved_region_slot != allowed_region_slot) ||
        (allowed_region_slot < NOVA_VMM_USER_REGION_CAPACITY &&
         reserved_region_slot != allowed_region_slot)) {
        irq_restore(saved_flags);
        return 0;
    }
    struct vmm_address_space_record *record =
        &address_space_records[space->slot];
    if (record->user_mapping_count >= NOVA_VMM_ADDRESS_SPACE_MAX_USER_MAPPINGS) {
        irq_restore(saved_flags);
        return 0;
    }
    const size_t managed_frame_slot =
        user_frame_find_physical(physical_address);
    struct vmm_user_frame_record *managed_frame =
        managed_frame_slot < NOVA_VMM_USER_FRAME_CAPACITY
            ? &user_frame_records[managed_frame_slot] : NULL;
    if (managed_frame != NULL &&
        !nova_user_frame_policy_can_retain(managed_frame->references,
                                           managed_frame->release_pending)) {
        irq_restore(saved_flags);
        return 0;
    }

    /* Never overwrite an existing translation or broaden its ancestors. */
    uint64_t existing_physical = 0u;
    if (translate_from_root(space->root_physical, virtual_address,
                            &existing_physical, NULL)) {
        irq_restore(saved_flags);
        return 0;
    }

    volatile uint64_t *space_root = table_from_physical(space->root_physical);
    struct page_table_walk walk;
    if (space_root == NULL ||
        !locate_page_tables_in_root(space_root, virtual_address, &walk,
                                    1, (flags & NOVA_VMM_EXECUTE) != 0u, 1)) {
        if (space_root != NULL)
            reclaim_empty_owned_tables(&walk, virtual_address);
        irq_restore(saved_flags);
        return 0;
    }
    if (walk.leaf == NULL || (*walk.leaf & X86_PAGE_PRESENT) != 0u) {
        irq_restore(saved_flags);
        return 0;
    }
    if (managed_frame != NULL &&
        !nova_user_frame_policy_retain(&managed_frame->references,
                                       managed_frame->release_pending)) {
        reclaim_empty_owned_tables(&walk, virtual_address);
        irq_restore(saved_flags);
        return 0;
    }

    uint64_t entry = physical_address | X86_PAGE_PRESENT | X86_PAGE_USER;
    if ((flags & NOVA_VMM_WRITE) != 0u) entry |= X86_PAGE_WRITE;
    if ((flags & NOVA_VMM_CACHE_DISABLE) != 0u)
        apply_pat_index(&entry, pat_uc_index);
    else if ((flags & NOVA_VMM_WRITE_THROUGH) != 0u)
        apply_pat_index(&entry, pat_write_through_index);
    if ((flags & NOVA_VMM_EXECUTE) == 0u) entry |= X86_PAGE_NX;
    *walk.leaf = entry;
    __asm__ volatile ("mfence" : : : "memory");
    if (space->root_physical == root_physical)
        invalidate_page(virtual_address);
    ++record->user_mapping_count;
    ++map_operations;
    irq_restore(saved_flags);
    return 1;
}

int nova_vmm_address_space_map(
    const struct nova_vmm_address_space *space, uint64_t virtual_address,
    uint64_t physical_address, uint64_t flags) {
    return address_space_map_internal(space, virtual_address, physical_address,
                                      flags, NOVA_VMM_USER_REGION_CAPACITY);
}

int nova_vmm_address_space_protect(
    const struct nova_vmm_address_space *space, uint64_t virtual_address,
    uint64_t flags) {
    if (!address_space_handle_valid(space) ||
        !nova_vmm_validate_user_mapping(virtual_address, flags) ||
        ((flags & NOVA_VMM_CACHE_DISABLE) != 0u && pat_uc_index == 0xffu) ||
        ((flags & NOVA_VMM_WRITE_THROUGH) != 0u &&
         pat_write_through_index == 0xffu))
        return 0;

    const uint64_t saved_flags = irq_save();
    if (!address_space_handle_valid(space)) {
        irq_restore(saved_flags);
        return 0;
    }

    if (user_region_find_for_address(space, virtual_address) <
        NOVA_VMM_USER_REGION_CAPACITY) {
        irq_restore(saved_flags);
        return 0;
    }

    uint64_t mapped_physical = 0u, effective_flags = 0u;
    if (!translate_from_root(space->root_physical, virtual_address,
                             &mapped_physical, &effective_flags) ||
        (effective_flags & NOVA_VMM_USER) == 0u) {
        irq_restore(saved_flags);
        return 0;
    }

    volatile uint64_t *space_root = table_from_physical(space->root_physical);
    struct page_table_walk walk;
    if (space_root == NULL ||
        !locate_page_tables_in_root(space_root, virtual_address, &walk,
                                    0, 0, 0) ||
        walk.leaf == NULL || (*walk.leaf & X86_PAGE_PRESENT) == 0u) {
        irq_restore(saved_flags);
        return 0;
    }

    /* Ancestors are only promoted: sibling user mappings may need them. */
    for (size_t level = 0; level < 3u; ++level) {
        volatile uint64_t *parent = walk.tables[level];
        uint64_t entry = parent[walk.indexes[level]];
        entry |= X86_PAGE_USER;
        if ((flags & NOVA_VMM_WRITE) != 0u) entry |= X86_PAGE_WRITE;
        if ((flags & NOVA_VMM_EXECUTE) != 0u) entry &= ~X86_PAGE_NX;
        parent[walk.indexes[level]] = entry;
    }

    uint64_t entry = *walk.leaf;
    entry &= ~(X86_PAGE_WRITE | X86_PAGE_USER | X86_PAGE_PWT |
               X86_PAGE_PCD | X86_PAGE_NX | X86_PAGE_PAT_4K);
    entry |= X86_PAGE_USER;
    if ((flags & NOVA_VMM_WRITE) != 0u) entry |= X86_PAGE_WRITE;
    if ((flags & NOVA_VMM_CACHE_DISABLE) != 0u)
        apply_pat_index(&entry, pat_uc_index);
    else if ((flags & NOVA_VMM_WRITE_THROUGH) != 0u)
        apply_pat_index(&entry, pat_write_through_index);
    if ((flags & NOVA_VMM_EXECUTE) == 0u) entry |= X86_PAGE_NX;
    *walk.leaf = entry;
    __asm__ volatile ("mfence" : : : "memory");
    if (space->root_physical == root_physical)
        invalidate_page(virtual_address);
    ++protect_operations;
    irq_restore(saved_flags);
    return 1;
}

static int address_space_unmap_internal(
    const struct nova_vmm_address_space *space, uint64_t virtual_address,
    uint64_t *physical_address,
    size_t allowed_region_slot) {
    if (!address_space_handle_valid(space) || physical_address == NULL ||
        !nova_vmm_validate_virtual_page(virtual_address) ||
        !nova_vmm_is_user_aperture_address(virtual_address))
        return 0;

    const uint64_t saved_flags = irq_save();
    if (!address_space_handle_valid(space)) {
        irq_restore(saved_flags);
        return 0;
    }
    const size_t reserved_region_slot =
        user_region_find_for_address(space, virtual_address);
    if ((reserved_region_slot < NOVA_VMM_USER_REGION_CAPACITY &&
         reserved_region_slot != allowed_region_slot) ||
        (allowed_region_slot < NOVA_VMM_USER_REGION_CAPACITY &&
         reserved_region_slot != allowed_region_slot)) {
        irq_restore(saved_flags);
        return 0;
    }
    struct vmm_address_space_record *record =
        &address_space_records[space->slot];
    if (record->user_mapping_count == 0u) {
        irq_restore(saved_flags);
        return 0;
    }

    uint64_t mapped_physical = 0u, effective_flags = 0u;
    if (!translate_from_root(space->root_physical, virtual_address,
                             &mapped_physical, &effective_flags) ||
        (effective_flags & NOVA_VMM_USER) == 0u) {
        irq_restore(saved_flags);
        return 0;
    }

    volatile uint64_t *space_root = table_from_physical(space->root_physical);
    struct page_table_walk walk;
    if (space_root == NULL ||
        !locate_page_tables_in_root(space_root, virtual_address, &walk,
                                    0, 0, 0) ||
        walk.leaf == NULL || (*walk.leaf & X86_PAGE_PRESENT) == 0u ||
        (*walk.leaf & X86_PAGE_USER) == 0u) {
        irq_restore(saved_flags);
        return 0;
    }

    *physical_address = *walk.leaf & physical_address_mask;
    const size_t managed_frame_slot = user_frame_find_physical(mapped_physical);
    if (managed_frame_slot < NOVA_VMM_USER_FRAME_CAPACITY &&
        user_frame_records[managed_frame_slot].references == 0u) {
        irq_restore(saved_flags);
        return 0;
    }

    *walk.leaf = 0u;
    __asm__ volatile ("mfence" : : : "memory");
    if (space->root_physical == root_physical)
        invalidate_page(virtual_address);
    reclaim_empty_owned_tables(&walk, virtual_address);
    if (managed_frame_slot < NOVA_VMM_USER_FRAME_CAPACITY) {
        struct vmm_user_frame_record *managed_frame =
            &user_frame_records[managed_frame_slot];
        if (!nova_user_frame_policy_drop(&managed_frame->references)) {
            irq_restore(saved_flags);
            return 0;
        }
        (void)user_frame_try_reclaim(managed_frame_slot);
    }
    --record->user_mapping_count;
    ++unmap_operations;
    irq_restore(saved_flags);
    return 1;
}

int nova_vmm_address_space_unmap(
    const struct nova_vmm_address_space *space, uint64_t virtual_address,
    uint64_t *physical_address) {
    return address_space_unmap_internal(space, virtual_address,
                                        physical_address,
                                        NOVA_VMM_USER_REGION_CAPACITY);
}

int nova_vmm_address_space_alloc_region(
    const struct nova_vmm_address_space *space, uint64_t base,
    uint32_t page_count, uint64_t flags,
    struct nova_vmm_user_region *region) {
    if (!address_space_handle_valid(space) || region == NULL || region->ready ||
        !nova_vmm_region_policy_range_valid(
            base, page_count, NOVA_VMM_USER_BASE, NOVA_VMM_USER_LIMIT,
            X86_PAGE_SIZE, NOVA_VMM_ADDRESS_SPACE_MAX_USER_MAPPINGS) ||
        !nova_vmm_validate_user_mapping(base, flags) ||
        !nova_vmm_validate_user_mapping(
            base + ((uint64_t)page_count - 1u) * X86_PAGE_SIZE, flags) ||
        ((flags & NOVA_VMM_CACHE_DISABLE) != 0u && pat_uc_index == 0xffu) ||
        ((flags & NOVA_VMM_WRITE_THROUGH) != 0u &&
         pat_write_through_index == 0xffu))
        return 0;

    const uint64_t saved_flags = irq_save();
    if (!address_space_handle_valid(space) ||
        !nova_vmm_region_policy_capacity_valid(
            address_space_records[space->slot].user_mapping_count,
            page_count, NOVA_VMM_ADDRESS_SPACE_MAX_USER_MAPPINGS)) {
        irq_restore(saved_flags);
        return 0;
    }

    size_t region_slot = NOVA_VMM_USER_REGION_CAPACITY;
    for (size_t i = 0; i < NOVA_VMM_USER_REGION_CAPACITY; ++i) {
        const struct vmm_user_region_record *existing = &user_region_records[i];
        if (!existing->ready) {
            if (region_slot == NOVA_VMM_USER_REGION_CAPACITY) region_slot = i;
            continue;
        }
        if (existing->address_space_slot == space->slot &&
            existing->address_space_generation == space->generation &&
            nova_vmm_region_policy_overlaps(
                base, page_count, existing->base, existing->page_count,
                X86_PAGE_SIZE)) {
            irq_restore(saved_flags);
            return 0;
        }
    }
    if (region_slot == NOVA_VMM_USER_REGION_CAPACITY ||
        next_user_region_generation == 0u ||
        next_user_region_generation == UINT64_MAX) {
        irq_restore(saved_flags);
        return 0;
    }

    /* Reject ranges that contain any earlier single-page mapping. */
    for (uint32_t i = 0; i < page_count; ++i) {
        const uint64_t address = base + (uint64_t)i * X86_PAGE_SIZE;
        uint64_t existing_physical = 0u;
        if (translate_from_root(space->root_physical, address,
                                &existing_physical, NULL)) {
            irq_restore(saved_flags);
            return 0;
        }
    }

    const uint64_t generation = next_user_region_generation++;
    user_region_records[region_slot] = (struct vmm_user_region_record){
        .base = base,
        .generation = generation,
        .address_space_generation = space->generation,
        .flags = flags,
        .page_count = page_count,
        .mapped_page_count = 0u,
        .address_space_slot = space->slot,
        .ready = 1u
    };
    *region = (struct nova_vmm_user_region){
        .base = base,
        .generation = generation,
        .page_count = page_count,
        .slot = (uint32_t)region_slot,
        .ready = 1u
    };

    int allocation_ok = 1;
    for (uint32_t i = 0; i < page_count; ++i) {
        struct nova_vmm_user_frame frame = {0};
        const uint64_t address = base + (uint64_t)i * X86_PAGE_SIZE;
        if (!nova_vmm_user_frame_alloc(&frame)) {
            allocation_ok = 0;
            break;
        }
        if (!address_space_map_internal(space, address,
                                        frame.physical_address, flags,
                                        region_slot)) {
            (void)nova_vmm_user_frame_release(&frame);
            allocation_ok = 0;
            break;
        }
        ++user_region_records[region_slot].mapped_page_count;
        if (!nova_vmm_user_frame_release(&frame)) {
            allocation_ok = 0;
            break;
        }
    }

    irq_restore(saved_flags);
    if (allocation_ok) return 1;

    /* Roll back every successfully committed page; keep a live handle if a
       lower-level release fails so the caller can retry free_region safely. */
    (void)nova_vmm_address_space_free_region(space, region);
    return 0;
}

int nova_vmm_address_space_free_region(
    const struct nova_vmm_address_space *space,
    struct nova_vmm_user_region *region) {
    if (!user_region_handle_valid(space, region))
        return 0;

    const uint64_t saved_flags = irq_save();
    if (!user_region_handle_valid(space, region)) {
        irq_restore(saved_flags);
        return 0;
    }
    struct vmm_user_region_record *record =
        &user_region_records[region->slot];

    while (record->mapped_page_count > 0u) {
        const uint32_t page_index = record->mapped_page_count - 1u;
        const uint64_t address =
            record->base + (uint64_t)page_index * X86_PAGE_SIZE;
        uint64_t removed_physical = 0u;
        if (!address_space_unmap_internal(space, address, &removed_physical,
                                          region->slot)) {
            irq_restore(saved_flags);
            return 0;
        }
        --record->mapped_page_count;
    }

    *record = (struct vmm_user_region_record){0};
    *region = (struct nova_vmm_user_region){0};
    irq_restore(saved_flags);
    return 1;
}

int nova_vmm_address_space_activate(
    const struct nova_vmm_address_space *space) {
    /* Registered-root switching is supported on the current single CPU.
       Mapping changes remain restricted to the kernel root. */
    if (!address_space_handle_valid(space))
        return 0;

    volatile uint64_t *new_root = table_from_physical(space->root_physical);
    if (new_root == NULL)
        return 0;

    const uint64_t saved_flags = irq_save();
    root_table = new_root;
    root_physical = space->root_physical;
    __asm__ volatile ("mov %0, %%cr3" : : "r"(root_physical) : "memory");
    __asm__ volatile ("mfence" : : : "memory");
    irq_restore(saved_flags);
    return 1;
}

int nova_vmm_address_space_activate_kernel(void) {
    if (!vmm_ready || kernel_root_physical == 0u)
        return 0;

    volatile uint64_t *kernel_root = table_from_physical(kernel_root_physical);
    if (kernel_root == NULL)
        return 0;

    const uint64_t saved_flags = irq_save();
    root_table = kernel_root;
    root_physical = kernel_root_physical;
    __asm__ volatile ("mov %0, %%cr3" : : "r"(root_physical) : "memory");
    __asm__ volatile ("mfence" : : : "memory");
    irq_restore(saved_flags);
    return 1;
}

int nova_vmm_address_space_destroy(struct nova_vmm_address_space *space) {
    if (!address_space_handle_valid(space) ||
        space->root_physical == root_physical ||
        address_space_records[space->slot].user_mapping_count != 0u)
        return 0;

    const uint64_t saved_flags = irq_save();
    volatile uint64_t *space_root = table_from_physical(space->root_physical);
    if (space_root == NULL ||
        space_root[NOVA_VMM_USER_PML4_INDEX] != 0u ||
        root_table == NULL) {
        irq_restore(saved_flags);
        return 0;
    }

    /*
     * Kernel half and existing supervisor mappings are shared from the
     * original root. Refuse destruction if any shared PML4 entry diverged.
     */
    volatile uint64_t *kernel_root = table_from_physical(kernel_root_physical);
    if (kernel_root == NULL) {
        irq_restore(saved_flags);
        return 0;
    }
    for (size_t i = 0; i < 512u; ++i) {
        if (i == NOVA_VMM_USER_PML4_INDEX)
            continue;
        /* Hardware may set the PML4 Accessed bit in the active clone. */
        if ((space_root[i] & ~X86_PAGE_ACCESSED) !=
            (kernel_root[i] & ~X86_PAGE_ACCESSED)) {
            irq_restore(saved_flags);
            return 0;
        }
    }

    if (!nova_pmm_free_page((void *)space_root)) {
        irq_restore(saved_flags);
        return 0;
    }

    address_space_records[space->slot] =
        (struct vmm_address_space_record){0};
    *space = (struct nova_vmm_address_space){0};
    irq_restore(saved_flags);
    return 1;
}

int nova_vmm_map(uint64_t virtual_address, uint64_t physical_address, uint64_t flags) {
    if (!vmm_ready || root_physical != kernel_root_physical ||
        !nova_vmm_validate_kernel_mapping(virtual_address, flags) ||
        (physical_address & (X86_PAGE_SIZE - 1ull)) != 0 ||
        (physical_address & ~physical_address_mask) != 0 ||
        !nova_vmm_validate_flags(flags) ||
        ((flags & NOVA_VMM_CACHE_DISABLE) != 0u && pat_uc_index == 0xffu) ||
        ((flags & NOVA_VMM_WRITE_THROUGH) != 0u &&
         pat_write_through_index == 0xffu))
        return 0;

    const uint64_t saved_flags = irq_save();
    struct vmm_kernel_root_snapshot root_snapshot;
    if (!snapshot_kernel_roots(&root_snapshot)) {
        irq_restore(saved_flags);
        return 0;
    }
    if (guard_page_is_reserved(virtual_address)) {
        irq_restore(saved_flags);
        return 0;
    }
    struct page_table_walk walk;
    if (!locate_page_tables(virtual_address, &walk,
                            (flags & NOVA_VMM_USER) != 0,
                            (flags & NOVA_VMM_EXECUTE) != 0, 1) ||
        walk.leaf == NULL) {
        reclaim_empty_owned_tables(&walk, virtual_address);
        irq_restore(saved_flags);
        return 0;
    }
    if ((*walk.leaf & X86_PAGE_PRESENT) != 0) {
        irq_restore(saved_flags);
        return 0;
    }

    uint64_t entry = physical_address | X86_PAGE_PRESENT;
    if ((flags & NOVA_VMM_WRITE) != 0) entry |= X86_PAGE_WRITE;
    if ((flags & NOVA_VMM_USER) != 0) entry |= X86_PAGE_USER;
    if ((flags & NOVA_VMM_CACHE_DISABLE) != 0)
        apply_pat_index(&entry, pat_uc_index);
    else if ((flags & NOVA_VMM_WRITE_THROUGH) != 0)
        apply_pat_index(&entry, pat_write_through_index);
    if ((flags & NOVA_VMM_EXECUTE) == 0) entry |= X86_PAGE_NX;
    /* Publish the new root branch before a clone can be scheduled. */
    publish_kernel_pml4_entry(
        &root_snapshot, (uint16_t)((virtual_address >> 39) & 0x1ffu));
    *walk.leaf = entry;
    invalidate_page(virtual_address);
    ++map_operations;
    irq_restore(saved_flags);
    return 1;
}

int nova_vmm_protect(uint64_t virtual_address, uint64_t flags) {
    if (!vmm_ready || root_physical != kernel_root_physical ||
        !nova_vmm_validate_kernel_mapping(virtual_address, flags) ||
        ((flags & NOVA_VMM_CACHE_DISABLE) != 0u && pat_uc_index == 0xffu) ||
        ((flags & NOVA_VMM_WRITE_THROUGH) != 0u &&
         pat_write_through_index == 0xffu))
        return 0;

    const uint64_t saved_flags = irq_save();
    if (guard_page_is_reserved(virtual_address)) {
        irq_restore(saved_flags);
        return 0;
    }

    struct page_table_walk walk;
    if (!locate_page_tables(virtual_address, &walk, 0, 0, 0) ||
        walk.leaf == NULL || (*walk.leaf & X86_PAGE_PRESENT) == 0u) {
        irq_restore(saved_flags);
        return 0;
    }

    /* Promote ancestor permissions when needed. Never demote them here:
       sibling leaf mappings may legitimately require broader permissions. */
    for (size_t level = 0; level < 3u; ++level) {
        volatile uint64_t *parent = walk.tables[level];
        uint64_t entry = parent[walk.indexes[level]];
        if ((flags & NOVA_VMM_WRITE) != 0u) entry |= X86_PAGE_WRITE;
        if ((flags & NOVA_VMM_USER) != 0u) entry |= X86_PAGE_USER;
        if ((flags & NOVA_VMM_EXECUTE) != 0u) entry &= ~X86_PAGE_NX;
        parent[walk.indexes[level]] = entry;
    }

    uint64_t entry = *walk.leaf;
    entry &= ~(X86_PAGE_WRITE | X86_PAGE_USER | X86_PAGE_PWT |
               X86_PAGE_PCD | X86_PAGE_NX | X86_PAGE_PAT_4K);
    if ((flags & NOVA_VMM_WRITE) != 0u) entry |= X86_PAGE_WRITE;
    if ((flags & NOVA_VMM_USER) != 0u) entry |= X86_PAGE_USER;
    if ((flags & NOVA_VMM_CACHE_DISABLE) != 0u)
        apply_pat_index(&entry, pat_uc_index);
    else if ((flags & NOVA_VMM_WRITE_THROUGH) != 0u)
        apply_pat_index(&entry, pat_write_through_index);
    if ((flags & NOVA_VMM_EXECUTE) == 0u) entry |= X86_PAGE_NX;

    *walk.leaf = entry;
    __asm__ volatile ("mfence" : : : "memory");
    invalidate_page(virtual_address);
    ++protect_operations;
    irq_restore(saved_flags);
    return 1;
}

int nova_vmm_guard_reserve(uint64_t virtual_address) {
    if (!vmm_ready || !nova_vmm_validate_virtual_page(virtual_address) ||
        nova_vmm_is_user_aperture_address(virtual_address))
        return 0;

    const uint64_t saved_flags = irq_save();
    if (guard_page_is_reserved(virtual_address)) {
        irq_restore(saved_flags);
        return 0;
    }

    uint64_t translated = 0;
    if (nova_vmm_translate(virtual_address, &translated, NULL)) {
        irq_restore(saved_flags);
        return 0;
    }

    const int reserved = nova_vmm_guard_registry_reserve(
        guard_virtual_pages, NOVA_VMM_MAX_GUARD_PAGES, virtual_address);
    irq_restore(saved_flags);
    return reserved;
}

int nova_vmm_guard_release(uint64_t virtual_address) {
    if (!vmm_ready || !nova_vmm_validate_virtual_page(virtual_address) ||
        nova_vmm_is_user_aperture_address(virtual_address))
        return 0;

    const uint64_t saved_flags = irq_save();
    const int released = nova_vmm_guard_registry_release(
        guard_virtual_pages, NOVA_VMM_MAX_GUARD_PAGES, virtual_address);
    if (!released) {
        irq_restore(saved_flags);
        return 0;
    }

    irq_restore(saved_flags);
    return 1;
}

int nova_vmm_unmap(uint64_t virtual_address, uint64_t *physical_address) {
    if (!vmm_ready || root_physical != kernel_root_physical ||
        physical_address == NULL ||
        !nova_vmm_validate_kernel_mapping(virtual_address, 0u))
        return 0;

    const uint64_t saved_flags = irq_save();
    struct vmm_kernel_root_snapshot root_snapshot;
    if (!snapshot_kernel_roots(&root_snapshot)) {
        irq_restore(saved_flags);
        return 0;
    }
    struct page_table_walk walk;
    if (!locate_page_tables(virtual_address, &walk, 0, 0, 0) ||
        walk.leaf == NULL || (*walk.leaf & X86_PAGE_PRESENT) == 0) {
        irq_restore(saved_flags);
        return 0;
    }

    *physical_address = *walk.leaf & physical_address_mask;
    *walk.leaf = 0;
    invalidate_page(virtual_address);
    reclaim_empty_owned_tables(&walk, virtual_address);
    publish_kernel_pml4_entry(
        &root_snapshot, (uint16_t)((virtual_address >> 39) & 0x1ffu));
    ++unmap_operations;
    irq_restore(saved_flags);
    return 1;
}

static int translate_from_root(uint64_t table_root,
                               uint64_t virtual_address,
                               uint64_t *physical_address,
                               uint64_t *effective_flags) {
    if (!vmm_ready || table_root == 0u || physical_address == NULL ||
        !nova_vmm_is_canonical(virtual_address))
        return 0;

    const uint16_t indexes[4] = {
        (uint16_t)((virtual_address >> 39) & 0x1ffu),
        (uint16_t)((virtual_address >> 30) & 0x1ffu),
        (uint16_t)((virtual_address >> 21) & 0x1ffu),
        (uint16_t)((virtual_address >> 12) & 0x1ffu)
    };
    volatile uint64_t *table = table_from_physical(table_root);
    if (table == NULL) return 0;
    int writable = 1, user = 1, executable = 1;
    uint8_t leaf_pat_index = 0;

    for (size_t level = 0; level < 4u; ++level) {
        const uint64_t entry = table[indexes[level]];
        if ((entry & X86_PAGE_PRESENT) == 0) return 0;
        writable = writable && ((entry & X86_PAGE_WRITE) != 0);
        user = user && ((entry & X86_PAGE_USER) != 0);
        executable = executable && ((entry & X86_PAGE_NX) == 0);

        if (level == 1u && (entry & X86_PAGE_LARGE) != 0) {
            *physical_address =
                (entry & physical_address_mask & ~((1ull << 30) - 1ull)) |
                (virtual_address & ((1ull << 30) - 1ull));
            leaf_pat_index = (uint8_t)((((entry >> 12) & 1u) << 2) |
                (((entry >> 4) & 1u) << 1) | ((entry >> 3) & 1u));
            goto done;
        }
        if (level == 2u && (entry & X86_PAGE_LARGE) != 0) {
            *physical_address =
                (entry & physical_address_mask & ~((1ull << 21) - 1ull)) |
                (virtual_address & ((1ull << 21) - 1ull));
            leaf_pat_index = (uint8_t)((((entry >> 12) & 1u) << 2) |
                (((entry >> 4) & 1u) << 1) | ((entry >> 3) & 1u));
            goto done;
        }
        if (level == 3u) {
            *physical_address = (entry & physical_address_mask) |
                                (virtual_address & (X86_PAGE_SIZE - 1ull));
            leaf_pat_index = (uint8_t)((((entry >> 7) & 1u) << 2) |
                (((entry >> 4) & 1u) << 1) | ((entry >> 3) & 1u));
            goto done;
        }

        table = table_from_physical(entry & physical_address_mask);
        if (table == NULL) return 0;
    }

    return 0;

done:
    if (effective_flags != NULL) {
        uint64_t flags = 0;
        if (writable) flags |= NOVA_VMM_WRITE;
        if (user) flags |= NOVA_VMM_USER;
        if (executable) flags |= NOVA_VMM_EXECUTE;
        if (pat_uc_index != 0xffu && leaf_pat_index == pat_uc_index)
            flags |= NOVA_VMM_CACHE_DISABLE;
        else if (pat_write_through_index != 0xffu &&
                 leaf_pat_index == pat_write_through_index)
            flags |= NOVA_VMM_WRITE_THROUGH;
        *effective_flags = flags;
    }
    return 1;
}

int nova_vmm_translate(uint64_t virtual_address, uint64_t *physical_address,
                       uint64_t *effective_flags) {
    return translate_from_root(root_physical, virtual_address,
                               physical_address, effective_flags);
}

int nova_vmm_uncached_alias_safe(uint64_t physical_address) {
    if (!vmm_ready || (physical_address & (X86_PAGE_SIZE - 1ull)) != 0u ||
        (physical_address & ~physical_address_mask) != 0u ||
        physical_address > UINT64_MAX - hhdm_offset)
        return 0;

    const uint64_t alias = hhdm_offset + physical_address;
    if (!nova_vmm_is_canonical(alias)) return 0;

    uint64_t translated = 0;
    uint64_t effective_flags = 0;
    const int mapped = nova_vmm_translate(alias, &translated, &effective_flags);
    return nova_vmm_validate_uncached_alias(mapped, translated,
                                             physical_address, effective_flags);
}

void nova_vmm_get_stats(struct nova_vmm_stats *stats) {
    if (stats == NULL) return;
    stats->root_physical = root_physical;
    stats->map_operations = map_operations;
    stats->unmap_operations = unmap_operations;
    stats->protect_operations = protect_operations;
    stats->guard_pages_reserved =
        nova_vmm_guard_registry_count(guard_virtual_pages,
                                      NOVA_VMM_MAX_GUARD_PAGES);
    stats->owned_page_table_pages = owned_table_count;
    stats->reclaimed_page_table_pages = reclaimed_page_table_count;
    stats->ready = vmm_ready;
    stats->nx_enabled = nx_enabled;
    stats->write_protect_enabled = write_protect_enabled;
    stats->four_level_paging = (uint8_t)((read_cr4() & X86_CR4_LA57) == 0);
    stats->uncached_mapping_supported = (uint8_t)(pat_uc_index != 0xffu);
    stats->write_through_supported = (uint8_t)(pat_write_through_index != 0xffu);
}
