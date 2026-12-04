#ifndef NOVA_HEAP_H
#define NOVA_HEAP_H

#include <stdint.h>

#define NOVA_HEAP_VIRTUAL_BASE UINT64_C(0x0000500000000000)
#define NOVA_HEAP_MAX_BYTES UINT64_C(0x01000000)
#define NOVA_HEAP_GUARD_LOW_ADDRESS (NOVA_HEAP_VIRTUAL_BASE - UINT64_C(0x1000))
#define NOVA_HEAP_GUARD_HIGH_ADDRESS (NOVA_HEAP_VIRTUAL_BASE + NOVA_HEAP_MAX_BYTES)

struct nova_heap_stats {
    uint64_t capacity_bytes;
    uint64_t committed_bytes;
    uint64_t allocated_blocks;
    uint64_t free_blocks;
    uint64_t free_bytes;
    uint64_t low_guard_address;
    uint64_t high_guard_address;
    uint8_t ready;
    uint8_t guard_pages_ready;
};

/* Pure overflow-safe, 16-byte alignment helper for host tests. */
int nova_heap_align_size(uint64_t requested, uint64_t *aligned);

int nova_heap_init(uint64_t hhdm_offset);
void *nova_heap_alloc(uint64_t size);
int nova_heap_free(void *pointer);
void nova_heap_get_stats(struct nova_heap_stats *stats);

#endif
