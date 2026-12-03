#ifndef NOVA_CPU_H
#define NOVA_CPU_H

#include <stdint.h>

struct nova_cpu_info {
    char vendor[13];
    char brand[49];
    uint8_t has_apic;
    uint8_t has_sse2;
    uint8_t has_avx;
    uint8_t has_nx;
    uint8_t has_smep;
    uint8_t has_smap;
    uint8_t has_vmx;
    uint8_t has_svm;
    uint8_t has_aes;
    uint8_t hypervisor_present;
};

void nova_cpu_detect(struct nova_cpu_info *info);

#endif
