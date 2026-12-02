#include <stdint.h>
#include "nova/heap.h"

int nova_heap_align_size(uint64_t requested, uint64_t *aligned) {
    const uint64_t alignment_mask = 15u;
    if (aligned == 0 || requested == 0 ||
        requested > UINT64_MAX - alignment_mask)
        return 0;
    *aligned = (requested + alignment_mask) & ~alignment_mask;
    return *aligned >= requested;
}
