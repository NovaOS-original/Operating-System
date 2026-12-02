#include <stdint.h>
#include "nova.h"

static void store_u32_le(char *p, uint32_t value) {
    p[0] = (char)(value & 0xffu);
    p[1] = (char)((value >> 8) & 0xffu);
    p[2] = (char)((value >> 16) & 0xffu);
    p[3] = (char)((value >> 24) & 0xffu);
}

static void cpuid(uint32_t leaf, uint32_t subleaf,
                  uint32_t *a, uint32_t *b, uint32_t *c, uint32_t *d) {
    uint32_t ra, rb, rc, rd;
    __asm__ volatile ("cpuid"
        : "=a"(ra), "=b"(rb), "=c"(rc), "=d"(rd)
        : "a"(leaf), "c"(subleaf));
    if (a) *a = ra;
    if (b) *b = rb;
    if (c) *c = rc;
    if (d) *d = rd;
}

void cpu_detect(struct nova_cpu_info *info) {
    uint32_t a = 0, b = 0, c = 0, d = 0;
    for (unsigned i = 0; i < sizeof(*info); ++i) ((uint8_t *)info)[i] = 0;
    cpuid(0, 0, &a, &b, &c, &d);
    info->max_basic_leaf = a;
    store_u32_le(&info->vendor[0], b);
    store_u32_le(&info->vendor[4], d);
    store_u32_le(&info->vendor[8], c);
    info->vendor[12] = '\0';

    cpuid(0x80000000u, 0, &a, &b, &c, &d);
    info->max_extended_leaf = a;
    if (info->max_basic_leaf >= 1) {
        cpuid(1, 0, &a, &b, &c, &d);
        info->sse2 = (uint8_t)((d >> 26) & 1u);
    }
    if (info->max_extended_leaf >= 0x80000001u) {
        cpuid(0x80000001u, 0, &a, &b, &c, &d);
        info->nx = (uint8_t)((d >> 20) & 1u);
    }
    if (info->max_basic_leaf >= 7) {
        cpuid(7, 0, &a, &b, &c, &d);
        info->smep = (uint8_t)((b >> 7) & 1u);
        info->smap = (uint8_t)((b >> 20) & 1u);
    }
}

uint64_t memmap_usable_mib(const struct limine_memmap_response *memmap) {
    if (memmap == 0 || memmap->entries == 0) return 0;
    uint64_t total = 0;
    for (uint64_t i = 0; i < memmap->entry_count; ++i) {
        const struct limine_memmap_entry *entry = memmap->entries[i];
        if (entry != 0 && entry->type == LIMINE_MEMMAP_USABLE &&
            UINT64_MAX - total >= entry->length)
            total += entry->length;
    }
    return total / (1024u * 1024u);
}
