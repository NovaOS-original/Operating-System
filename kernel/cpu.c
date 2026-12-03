#include <stddef.h>
#include <stdint.h>
#include "nova/cpu.h"

static void cpuid(uint32_t leaf, uint32_t subleaf,
                  uint32_t *a, uint32_t *b, uint32_t *c, uint32_t *d) {
    __asm__ volatile ("cpuid"
        : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d)
        : "a"(leaf), "c"(subleaf));
}

static void copy_u32(char *destination, uint32_t value) {
    destination[0] = (char)(value & 0xffu);
    destination[1] = (char)((value >> 8) & 0xffu);
    destination[2] = (char)((value >> 16) & 0xffu);
    destination[3] = (char)((value >> 24) & 0xffu);
}

void nova_cpu_detect(struct nova_cpu_info *info) {
    if (info == NULL) return;
    for (size_t i = 0; i < sizeof(*info); ++i) ((uint8_t *)info)[i] = 0;

    uint32_t a = 0, b = 0, c = 0, d = 0;
    cpuid(0, 0, &a, &b, &c, &d);
    const uint32_t maximum_basic = a;
    copy_u32(&info->vendor[0], b);
    copy_u32(&info->vendor[4], d);
    copy_u32(&info->vendor[8], c);
    info->vendor[12] = '\0';

    if (maximum_basic >= 1) {
        cpuid(1, 0, &a, &b, &c, &d);
        info->has_apic = (uint8_t)((d >> 9) & 1u);
        info->has_sse2 = (uint8_t)((d >> 26) & 1u);
        info->has_aes = (uint8_t)((c >> 25) & 1u);
        info->has_avx = (uint8_t)((c >> 28) & 1u);
        info->has_vmx = (uint8_t)((c >> 5) & 1u);
        info->hypervisor_present = (uint8_t)((c >> 31) & 1u);
    }

    if (maximum_basic >= 7) {
        cpuid(7, 0, &a, &b, &c, &d);
        info->has_smep = (uint8_t)((b >> 7) & 1u);
        info->has_smap = (uint8_t)((b >> 20) & 1u);
    }

    cpuid(0x80000000u, 0, &a, &b, &c, &d);
    const uint32_t maximum_extended = a;
    if (maximum_extended >= 0x80000001u) {
        cpuid(0x80000001u, 0, &a, &b, &c, &d);
        info->has_nx = (uint8_t)((d >> 20) & 1u);
        info->has_svm = (uint8_t)((c >> 2) & 1u);
    }

    if (maximum_extended >= 0x80000004u) {
        for (uint32_t leaf = 0; leaf < 3; ++leaf) {
            cpuid(0x80000002u + leaf, 0, &a, &b, &c, &d);
            copy_u32(&info->brand[leaf * 16u], a);
            copy_u32(&info->brand[leaf * 16u + 4u], b);
            copy_u32(&info->brand[leaf * 16u + 8u], c);
            copy_u32(&info->brand[leaf * 16u + 12u], d);
        }
        info->brand[48] = '\0';
        size_t first = 0;
        while (first < 48 && info->brand[first] == ' ') ++first;
        if (first != 0) {
            size_t write = 0;
            while (first < 48) info->brand[write++] = info->brand[first++];
            info->brand[write] = '\0';
        }
    } else {
        const char fallback[] = "UNKNOWN X86_64 CPU";
        for (size_t i = 0; i < sizeof(fallback); ++i) info->brand[i] = fallback[i];
    }
}
