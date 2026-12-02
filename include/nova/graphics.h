#ifndef NOVA_GRAPHICS_H
#define NOVA_GRAPHICS_H

#include "limine.h"

void nova_gfx_init(struct limine_framebuffer *framebuffer);
void nova_gfx_putc(char c);
void nova_gfx_write(const char *text);
void nova_gfx_clear(void);
int nova_gfx_ready(void);

#endif
