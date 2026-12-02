#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "nova/heap.h"

int main(void) {
    uint64_t aligned = 0;
    assert(nova_heap_align_size(1, &aligned) && aligned == 16);
    assert(nova_heap_align_size(16, &aligned) && aligned == 16);
    assert(nova_heap_align_size(17, &aligned) && aligned == 32);
    assert(nova_heap_align_size(4095, &aligned) && aligned == 4096);
    assert(!nova_heap_align_size(0, &aligned));
    assert(!nova_heap_align_size(UINT64_MAX, &aligned));
    assert(!nova_heap_align_size(UINT64_MAX - 7u, &aligned));
    assert(!nova_heap_align_size(1, NULL));

    puts("Kernel-heap alignment and overflow tests passed.");
    return 0;
}
