#include "bearssl_rv32zkn.h"
#include "rv32_zkn.h"

uint32_t br_chacha20_rv32zbkb_run(const void *key, const void *iv,
                                  uint32_t cc, void *data, size_t len)
{
    return rv32_chacha20_crypt((const uint8_t *)key, (const uint8_t *)iv,
                               cc, (const uint8_t *)data, (uint8_t *)data, len);
}
