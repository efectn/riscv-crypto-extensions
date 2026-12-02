#include "bearssl_rv32zkn.h"
#include "rv32_zkn.h"

void br_aes_rv32zkn_cbcdec_init(br_aes_rv32zkn_cbcdec_keys *ctx,
                                const void *key, size_t len)
{
    ctx->vtable = &br_aes_rv32zkn_cbcdec_vtable;
    ctx->num_rounds = rv32_aes_keysched_dec(ctx->skey, (const uint8_t *)key, len);
}

void br_aes_rv32zkn_cbcdec_run(const br_aes_rv32zkn_cbcdec_keys *ctx,
                               void *iv, void *data, size_t len)
{
    rv32_aes_cbc_decrypt(ctx->num_rounds, ctx->skey, (uint8_t *)iv,
                         (const uint8_t *)data, (uint8_t *)data, len);
}

const br_block_cbcdec_class br_aes_rv32zkn_cbcdec_vtable = {
    sizeof(br_aes_rv32zkn_cbcdec_keys),
    16,
    4,
    (void (*)(const br_block_cbcdec_class **, const void *, size_t))
        &br_aes_rv32zkn_cbcdec_init,
    (void (*)(const br_block_cbcdec_class *const *, void *, void *, size_t))
        &br_aes_rv32zkn_cbcdec_run
};
