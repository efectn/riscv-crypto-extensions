#include "bearssl_rv32zkn.h"
#include "inner.h"

#include <riscv_bitmanip.h>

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
    unsigned char *buf = (unsigned char *)data;
    const unsigned char *ivb = (const unsigned char *)iv;
    uint32_t iv0 = br_dec32le(ivb + 0);
    uint32_t iv1 = br_dec32le(ivb + 4);
    uint32_t iv2 = br_dec32le(ivb + 8);

    while (len >= 16) {
        uint32_t s[4] = { iv0, iv1, iv2, __riscv_rev8_32(cc++) };
        br_aes_rv32zkn_encrypt_block(ctx->num_rounds, ctx->skey, s);

        br_enc32le(buf + 0, br_dec32le(buf + 0) ^ s[0]);
        br_enc32le(buf + 4, br_dec32le(buf + 4) ^ s[1]);
        br_enc32le(buf + 8, br_dec32le(buf + 8) ^ s[2]);
        br_enc32le(buf + 12, br_dec32le(buf + 12) ^ s[3]);

        buf += 16;
        len -= 16;
    }

    if (len > 0) {
        uint32_t s[4] = { iv0, iv1, iv2, __riscv_rev8_32(cc++) };
        unsigned char tmp[16];
        br_aes_rv32zkn_encrypt_block(ctx->num_rounds, ctx->skey, s);
        br_enc32le(tmp + 0, s[0]);
        br_enc32le(tmp + 4, s[1]);
        br_enc32le(tmp + 8, s[2]);
        br_enc32le(tmp + 12, s[3]);
        for (size_t i = 0; i < len; i++) {
            buf[i] ^= tmp[i];
        }
    }

    return cc;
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
