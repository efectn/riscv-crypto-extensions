#include "bearssl_rv32zkn.h"
#include "inner.h"

void br_aes_rv32zkn_cbcdec_init(br_aes_rv32zkn_cbcdec_keys *ctx,
                                const void *key, size_t len)
{
    ctx->vtable = &br_aes_rv32zkn_cbcdec_vtable;
    ctx->num_rounds = br_aes_rv32zkn_keysched_dec(ctx->skey, key, len);
}

void br_aes_rv32zkn_cbcdec_run(const br_aes_rv32zkn_cbcdec_keys *ctx,
                               void *iv, void *data, size_t len)
{
    unsigned char *buf = (unsigned char *)data;
    unsigned char *ivbuf = (unsigned char *)iv;
    uint32_t ivw[4];

    ivw[0] = br_dec32le(ivbuf + 0);
    ivw[1] = br_dec32le(ivbuf + 4);
    ivw[2] = br_dec32le(ivbuf + 8);
    ivw[3] = br_dec32le(ivbuf + 12);

    while (len > 0) {
        uint32_t c0 = br_dec32le(buf + 0);
        uint32_t c1 = br_dec32le(buf + 4);
        uint32_t c2 = br_dec32le(buf + 8);
        uint32_t c3 = br_dec32le(buf + 12);
        uint32_t s[4] = { c0, c1, c2, c3 };

        br_aes_rv32zkn_decrypt_block(ctx->num_rounds, ctx->skey, s);

        br_enc32le(buf + 0, s[0] ^ ivw[0]);
        br_enc32le(buf + 4, s[1] ^ ivw[1]);
        br_enc32le(buf + 8, s[2] ^ ivw[2]);
        br_enc32le(buf + 12, s[3] ^ ivw[3]);

        ivw[0] = c0;
        ivw[1] = c1;
        ivw[2] = c2;
        ivw[3] = c3;

        buf += 16;
        len -= 16;
    }

    br_enc32le(ivbuf + 0, ivw[0]);
    br_enc32le(ivbuf + 4, ivw[1]);
    br_enc32le(ivbuf + 8, ivw[2]);
    br_enc32le(ivbuf + 12, ivw[3]);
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
