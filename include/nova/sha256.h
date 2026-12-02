#ifndef NOVA_SHA256_H
#define NOVA_SHA256_H

#include <stddef.h>
#include <stdint.h>

void nova_sha256(const uint8_t *data, size_t length, uint8_t digest[32]);

#endif
