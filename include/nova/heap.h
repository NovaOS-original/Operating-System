#ifndef NOVA_HEAP_H
#define NOVA_HEAP_H

#include <stdint.h>

struct nova_heap_stats {
    uint64_t capacity_bytes;
    uint64_t committed_bytes;
    uint64_t allocated_blocks;
    uint64_t free_blocks;
    uint64_t free_bytes;
    uint8_t ready;
};

/* Pure overflow-safe, 16-byte alignment helper for host tests. */
int nova_heap_align_size(uint64_t requested, uint64_t *aligned);

int nova_heap_init(uint64_t hhdm_offset);
void *nova_heap_alloc(uint64_t size);
int nova_heap_free(void *pointer);
void nova_heap_get_stats(struct nova_heap_stats *stats);

#endif
