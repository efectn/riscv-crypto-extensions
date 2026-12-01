#include "bearssl_rv32zkn.h"
#include "inner.h"

void br_aes_rv32zkn_cbcenc_init(br_aes_rv32zkn_cbcenc_keys *ctx,
                                const void *key, size_t len)
{
    ctx->vtable = &br_aes_rv32zkn_cbcenc_vtable;
    ctx->num_rounds = br_aes_rv32zkn_keysched_enc(ctx->skey, key, len);
}

void br_aes_rv32zkn_cbcenc_run(const br_aes_rv32zkn_cbcenc_keys *ctx,
                               void *iv, void *data, size_t len)
{
    unsigned char *buf = (unsigned char *)data;
    unsigned char *ivbuf = (unsigned char *)iv;
    uint32_t s[4];

    s[0] = br_dec32le(ivbuf + 0);
    s[1] = br_dec32le(ivbuf + 4);
    s[2] = br_dec32le(ivbuf + 8);
    s[3] = br_dec32le(ivbuf + 12);

    while (len > 0) {
        s[0] ^= br_dec32le(buf + 0);
        s[1] ^= br_dec32le(buf + 4);
        s[2] ^= br_dec32le(buf + 8);
        s[3] ^= br_dec32le(buf + 12);

        br_aes_rv32zkn_encrypt_block(ctx->num_rounds, ctx->skey, s);

        br_enc32le(buf + 0, s[0]);
        br_enc32le(buf + 4, s[1]);
        br_enc32le(buf + 8, s[2]);
        br_enc32le(buf + 12, s[3]);

        buf += 16;
        len -= 16;
    }

    br_enc32le(ivbuf + 0, s[0]);
    br_enc32le(ivbuf + 4, s[1]);
    br_enc32le(ivbuf + 8, s[2]);
    br_enc32le(ivbuf + 12, s[3]);
}

const br_block_cbcenc_class br_aes_rv32zkn_cbcenc_vtable = {
    sizeof(br_aes_rv32zkn_cbcenc_keys),
    16,
    4,
    (void (*)(const br_block_cbcenc_class **, const void *, size_t))
        &br_aes_rv32zkn_cbcenc_init,
    (void (*)(const br_block_cbcenc_class *const *, void *, void *, size_t))
        &br_aes_rv32zkn_cbcenc_run
};
