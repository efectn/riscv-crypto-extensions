#include "bearssl_rv32zkn.h"
#include "rv32_zkn.h"

void br_ghash_rv32zbkc(void *y, const void *h, const void *data, size_t len)
{
    rv32_ghash_update((uint8_t *)y, (const uint8_t *)h,
                      (const uint8_t *)data, len);
}
