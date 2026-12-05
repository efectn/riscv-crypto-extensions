#include "tf_psa_crypto_common.h"

#if defined(MBEDTLS_GCM_C)

#include "psa/crypto.h"
#include "mbedtls/private/gcm.h"
#include "mbedtls/platform_util.h"
#include "rv32_zkn.h"

#include <string.h>

/*
 * mbedtls_gcm_context reserves uint64_t H[16][2] (256 bytes) for a software
 * GHASH table. We store the 16-byte hash subkey H at offset 0 and use the
 * remaining spare bytes for streaming partial-block state without modifying
 * upstream headers.
 */
typedef struct {
    uint8_t ectr[16];      /* cached keystream block for partial payload updates */
    uint8_t ghash_buf[16]; /* partial 16-byte block pending for GHASH */
    uint8_t ectr_used;     /* 0..16 bytes consumed from ectr (16 = empty) */
    uint8_t ghash_used;    /* 0..15 bytes currently buffered in ghash_buf */
    uint8_t in_payload;    /* 0 while accepting AAD, 1 once payload has started */
} gcm_rv32_state_t;

_Static_assert(sizeof(gcm_rv32_state_t) <= sizeof(((mbedtls_gcm_context *)0)->H) - 16u,
               "gcm_rv32_state_t exceeds spare H table space");

static inline gcm_rv32_state_t *gcm_rv32_state(mbedtls_gcm_context *ctx)
{
    return (gcm_rv32_state_t *)((uint8_t *)ctx->H + 16u);
}

static void gcm_ghash_feed(mbedtls_gcm_context *ctx,
                           const uint8_t *data, size_t len)
{
    if (len == 0u) {
        return;
    }

    gcm_rv32_state_t *st = gcm_rv32_state(ctx);
    const uint8_t *h = (const uint8_t *)ctx->H;

    if (st->ghash_used > 0u) {
        size_t need = 16u - st->ghash_used;
        size_t take = len < need ? len : need;
        memcpy(st->ghash_buf + st->ghash_used, data, take);
        st->ghash_used += (uint8_t)take;
        data += take;
        len -= take;
        if (st->ghash_used == 16u) {
            rv32_ghash_update(ctx->buf, h, st->ghash_buf, 16u);
            st->ghash_used = 0u;
        }
    }

    if (len >= 16u) {
        size_t full = len & ~(size_t)15u;
        rv32_ghash_update(ctx->buf, h, data, full);
        data += full;
        len -= full;
    }

    if (len > 0u) {
        memcpy(st->ghash_buf, data, len);
        st->ghash_used = (uint8_t)len;
    }
}

static void gcm_ghash_pad_flush(mbedtls_gcm_context *ctx)
{
    gcm_rv32_state_t *st = gcm_rv32_state(ctx);
    if (st->ghash_used > 0u) {
        memset(st->ghash_buf + st->ghash_used, 0, 16u - st->ghash_used);
        rv32_ghash_update(ctx->buf, (const uint8_t *)ctx->H, st->ghash_buf, 16u);
        st->ghash_used = 0u;
    }
}

static void gcm_inc32(uint8_t y[16])
{
    for (int i = 15; i >= 12; i--) {
        if (++y[i] != 0) {
            break;
        }
    }
}

void mbedtls_gcm_init(mbedtls_gcm_context *ctx)
{
    memset(ctx, 0, sizeof(*ctx));
}

static int gcm_encrypt_block(mbedtls_gcm_context *ctx,
                             const uint8_t in[16], uint8_t out[16])
{
    size_t olen = 0;
    return mbedtls_cipher_update(&ctx->cipher_ctx, in, 16, out, &olen);
}

int mbedtls_gcm_setkey(mbedtls_gcm_context *ctx,
                       mbedtls_cipher_id_t cipher,
                       const unsigned char *key,
                       unsigned int keybits)
{
    const mbedtls_cipher_info_t *info =
        mbedtls_cipher_info_from_values(cipher, (int)keybits, MBEDTLS_MODE_ECB);
    if (info == NULL || info->block_size != 16) {
        return MBEDTLS_ERR_GCM_BAD_INPUT;
    }

    uint8_t h[16] = { 0 };
    mbedtls_cipher_free(&ctx->cipher_ctx);

    int ret = mbedtls_cipher_setup(&ctx->cipher_ctx, info);
    if (ret == 0) {
        ret = mbedtls_cipher_setkey(&ctx->cipher_ctx, key, (int)keybits, MBEDTLS_ENCRYPT);
    }
    if (ret == 0) {
        ret = gcm_encrypt_block(ctx, h, h);
    }
    if (ret == 0) {
        memcpy(ctx->H, h, 16);
    }
    return ret;
}

int mbedtls_gcm_starts(mbedtls_gcm_context *ctx,
                       int mode,
                       const unsigned char *iv,
                       size_t iv_len)
{
    if (iv_len == 0 || ((uint64_t)iv_len) >> 61 != 0) {
        return MBEDTLS_ERR_GCM_BAD_INPUT;
    }

    const uint8_t *h = (const uint8_t *)ctx->H;
    gcm_rv32_state_t *st = gcm_rv32_state(ctx);
    memset(ctx->y, 0, 16);
    memset(ctx->buf, 0, 16);
    memset(st, 0, sizeof(*st));
    st->ectr_used = 16u;
    ctx->mode = (unsigned char)mode;
    ctx->len = 0;
    ctx->add_len = 0;

    if (iv_len == 12) {
        memcpy(ctx->y, iv, 12);
        ctx->y[15] = 1;
    } else {
        uint8_t len_block[16] = { 0 };
        rv32_store64_be(len_block + 8, (uint64_t)iv_len * 8);
        rv32_ghash_update(ctx->y, h, iv, iv_len);
        rv32_ghash_update(ctx->y, h, len_block, 16);
    }

    return gcm_encrypt_block(ctx, ctx->y, ctx->base_ectr);
}

int mbedtls_gcm_update_ad(mbedtls_gcm_context *ctx,
                          const unsigned char *add,
                          size_t add_len)
{
    if (add_len == 0u) {
        return 0;
    }
    gcm_rv32_state_t *st = gcm_rv32_state(ctx);
    if (st->in_payload) {
        return MBEDTLS_ERR_GCM_BAD_INPUT;
    }
    ctx->add_len += add_len;
    gcm_ghash_feed(ctx, add, add_len);
    return 0;
}

int mbedtls_gcm_update(mbedtls_gcm_context *ctx,
                       const unsigned char *input, size_t input_length,
                       unsigned char *output, size_t output_size,
                       size_t *output_length)
{
    if (output_size < input_length) {
        return MBEDTLS_ERR_GCM_BUFFER_TOO_SMALL;
    }
    *output_length = input_length;
    if (input_length == 0u) {
        return 0;
    }

    gcm_rv32_state_t *st = gcm_rv32_state(ctx);
    if (!st->in_payload) {
        gcm_ghash_pad_flush(ctx);
        st->in_payload = 1u;
    }
    ctx->len += input_length;

    if (ctx->mode == MBEDTLS_GCM_DECRYPT) {
        gcm_ghash_feed(ctx, input, input_length);
    }

    const uint8_t *in = input;
    uint8_t *out = output;
    size_t rem = input_length;

    while (rem > 0u && st->ectr_used < 16u) {
        *out++ = *in++ ^ st->ectr[st->ectr_used++];
        rem--;
    }

    uint8_t ectr[16];
    while (rem >= 16u) {
        gcm_inc32(ctx->y);
        int ret = gcm_encrypt_block(ctx, ctx->y, ectr);
        if (ret != 0) {
            return ret;
        }
        rv32_xor_block16(out, in, ectr);
        in += 16u;
        out += 16u;
        rem -= 16u;
    }

    if (rem > 0u) {
        gcm_inc32(ctx->y);
        int ret = gcm_encrypt_block(ctx, ctx->y, st->ectr);
        if (ret != 0) {
            return ret;
        }
        for (size_t i = 0; i < rem; i++) {
            out[i] = in[i] ^ st->ectr[i];
        }
        st->ectr_used = (uint8_t)rem;
    }

    if (ctx->mode == MBEDTLS_GCM_ENCRYPT) {
        gcm_ghash_feed(ctx, output, input_length);
    }

    return 0;
}

int mbedtls_gcm_finish(mbedtls_gcm_context *ctx,
                       unsigned char *output, size_t output_size,
                       size_t *output_length,
                       unsigned char *tag, size_t tag_len)
{
    (void)output;
    (void)output_size;
    *output_length = 0;

    if (tag_len > 16 || tag_len < 4) {
        return MBEDTLS_ERR_GCM_BAD_INPUT;
    }

    gcm_ghash_pad_flush(ctx);

    uint8_t len_block[16];
    rv32_store64_be(len_block + 0, ctx->add_len * 8);
    rv32_store64_be(len_block + 8, ctx->len * 8);
    rv32_ghash_update(ctx->buf, (const uint8_t *)ctx->H, len_block, 16);

    for (size_t i = 0; i < tag_len; i++) {
        tag[i] = ctx->buf[i] ^ ctx->base_ectr[i];
    }
    return 0;
}

int mbedtls_gcm_crypt_and_tag(mbedtls_gcm_context *ctx,
                              int mode,
                              size_t length,
                              const unsigned char *iv,
                              size_t iv_len,
                              const unsigned char *add,
                              size_t add_len,
                              const unsigned char *input,
                              unsigned char *output,
                              size_t tag_len,
                              unsigned char *tag)
{
    int ret;
    size_t olen;

    if ((ret = mbedtls_gcm_starts(ctx, mode, iv, iv_len)) != 0 ||
        (ret = mbedtls_gcm_update_ad(ctx, add, add_len)) != 0 ||
        (ret = mbedtls_gcm_update(ctx, input, length, output, length, &olen)) != 0) {
        return ret;
    }
    return mbedtls_gcm_finish(ctx, NULL, 0, &olen, tag, tag_len);
}

int mbedtls_gcm_auth_decrypt(mbedtls_gcm_context *ctx,
                             size_t length,
                             const unsigned char *iv,
                             size_t iv_len,
                             const unsigned char *add,
                             size_t add_len,
                             const unsigned char *tag,
                             size_t tag_len,
                             const unsigned char *input,
                             unsigned char *output)
{
    unsigned char check_tag[16];
    int ret = mbedtls_gcm_crypt_and_tag(ctx, MBEDTLS_GCM_DECRYPT, length,
                                        iv, iv_len, add, add_len,
                                        input, output, tag_len, check_tag);
    if (ret != 0) {
        return ret;
    }

    unsigned char diff = 0;
    for (size_t i = 0; i < tag_len; i++) {
        diff |= (unsigned char)(tag[i] ^ check_tag[i]);
    }
    mbedtls_platform_zeroize(check_tag, sizeof(check_tag));
    if (diff != 0) {
        mbedtls_platform_zeroize(output, length);
        return MBEDTLS_ERR_GCM_AUTH_FAILED;
    }
    return 0;
}

void mbedtls_gcm_free(mbedtls_gcm_context *ctx)
{
    if (ctx != NULL) {
        mbedtls_cipher_free(&ctx->cipher_ctx);
        mbedtls_platform_zeroize(ctx, sizeof(*ctx));
    }
}

#endif /* MBEDTLS_GCM_C */
