#include "bearssl_rv32zkn.h"
#include "rv32_zkn.h"

unsigned br_aes_rv32zkn_keysched_enc(uint32_t *skey, const void *key, size_t len)
{
    return rv32_aes_keysched_enc(skey, (const uint8_t *)key, len);
}

unsigned br_aes_rv32zkn_keysched_dec(uint32_t *skey, const void *key, size_t len)
{
    return rv32_aes_keysched_dec(skey, (const uint8_t *)key, len);
}

void br_aes_rv32zkn_encrypt_block(unsigned num_rounds, const uint32_t *skey,
                                  uint32_t s[4])
{
    rv32_aes_encrypt_block(num_rounds, skey, s);
}

void br_aes_rv32zkn_decrypt_block(unsigned num_rounds, const uint32_t *skey,
                                  uint32_t s[4])
{
    rv32_aes_decrypt_block(num_rounds, skey, s);
}
