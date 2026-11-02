#ifndef API_CHACHA20_H
#define API_CHACHA20_H

#include <stddef.h>
#include <stdint.h>

void chacha20_xor(uint8_t *output, const uint8_t *input, size_t bytes,
                  const uint8_t key[32], const uint8_t nonce[12], uint32_t counter);

#endif
