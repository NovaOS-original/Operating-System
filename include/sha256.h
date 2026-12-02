#ifndef NOVAOS_SHA256_H
#define NOVAOS_SHA256_H
#include <stddef.h>
#include <stdint.h>
void nova_sha256(const void *data, size_t length, uint8_t digest[32]);
#endif
