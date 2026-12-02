#include <stdint.h>
#include "nova/serial.h"

static inline void outb(uint16_t port, uint8_t value) {
    __asm__ volatile ("outb %0, %1" : : "a"(value), "Nd"(port));
}

static inline uint8_t inb(uint16_t port) {
    uint8_t value;
    __asm__ volatile ("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

void nova_serial_init(void) {
    outb(0x3F9, 0x00);
    outb(0x3FB, 0x80);
    outb(0x3F8, 0x01);
    outb(0x3F9, 0x00);
    outb(0x3FB, 0x03);
    outb(0x3FA, 0xC7);
    outb(0x3FC, 0x0B);
}

void nova_serial_putc(char c) {
    for (uint32_t tries = 0; tries < 100000u; ++tries) {
        if ((inb(0x3FD) & 0x20u) != 0) {
            outb(0x3F8, (uint8_t)c);
            return;
        }
    }
}

void nova_serial_write(const char *text) {
    if (text == 0) return;
    while (*text != '\0') {
        if (*text == '\n') nova_serial_putc('\r');
        nova_serial_putc(*text++);
    }
}

int nova_serial_read_char(void) {
    if ((inb(0x3FD) & 0x01u) == 0) return -1;
    return (int)inb(0x3F8);
}
