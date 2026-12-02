#include "bearssl_rv32zkn.h"
#include "rv32_zkn.h"

void br_aes_rv32zkn_ctr_init(br_aes_rv32zkn_ctr_keys *ctx,
                             const void *key, size_t len)
{
    ctx->vtable = &br_aes_rv32zkn_ctr_vtable;
    ctx->num_rounds = br_aes_rv32zkn_keysched_enc(ctx->skey, key, len);
}

uint32_t br_aes_rv32zkn_ctr_run(const br_aes_rv32zkn_ctr_keys *ctx,
                                const void *iv, uint32_t cc,
                                void *data, size_t len)
{
    return rv32_aes_ctr32_crypt(ctx->num_rounds, ctx->skey,
                                (const uint8_t *)iv, cc,
                                (const uint8_t *)data, (uint8_t *)data, len);
}

const br_block_ctr_class br_aes_rv32zkn_ctr_vtable = {
    sizeof(br_aes_rv32zkn_ctr_keys),
    16,
    4,
    (void (*)(const br_block_ctr_class **, const void *, size_t))
        &br_aes_rv32zkn_ctr_init,
    (uint32_t (*)(const br_block_ctr_class *const *,
                  const void *, uint32_t, void *, size_t))
        &br_aes_rv32zkn_ctr_run
};
