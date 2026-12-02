#ifndef NOVAOS_NOVA_H
#define NOVAOS_NOVA_H
#include <stddef.h>
#include <stdint.h>
#include "limine.h"

struct nova_cpu_info {
    char vendor[13];
    uint32_t max_basic_leaf;
    uint32_t max_extended_leaf;
    uint8_t nx, smep, smap, sse2;
};

void serial_init(void);
void serial_write(const char *text);
void serial_putc(char c);
int serial_getc(void);
void serial_write_u64(uint64_t value);
void cpu_detect(struct nova_cpu_info *info);
void exception_dispatch(uint64_t vector, uint64_t error_code);
void graphics_show_welcome(struct limine_framebuffer *fb,
                           const struct nova_cpu_info *cpu,
                           uint64_t usable_memory_mib);
void terminal_run(const struct nova_cpu_info *cpu,
                  const struct limine_memmap_response *memmap,
                  uint64_t usable_memory_mib);
uint64_t memmap_usable_mib(const struct limine_memmap_response *memmap);
void kernel_panic(const char *reason);

#endif
