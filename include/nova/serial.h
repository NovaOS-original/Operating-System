#ifndef NOVA_SERIAL_H
#define NOVA_SERIAL_H

void nova_serial_init(void);
void nova_serial_putc(char c);
void nova_serial_write(const char *text);
int nova_serial_read_char(void);

#endif
