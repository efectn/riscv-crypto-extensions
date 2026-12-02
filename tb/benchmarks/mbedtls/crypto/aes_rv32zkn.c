#include "tf_psa_crypto_common.h"

#if defined(MBEDTLS_AES_C)

#include "psa/crypto.h"
#include "mbedtls/private/aes.h"
#include "mbedtls/platform_util.h"
#include "rv32_zkn.h"

#include <string.h>

void mbedtls_aes_init(mbedtls_aes_context *ctx)
{
    memset(ctx, 0, sizeof(*ctx));
}

void mbedtls_aes_free(mbedtls_aes_context *ctx)
{
    if (ctx == NULL) {
        return;
    }
    mbedtls_platform_zeroize(ctx, sizeof(*ctx));
}

int mbedtls_aes_setkey_enc(mbedtls_aes_context *ctx,
                           const unsigned char *key,
                           unsigned int keybits)
{
    if (keybits != 128 && keybits != 192 && keybits != 256) {
        return MBEDTLS_ERR_AES_INVALID_KEY_LENGTH;
    }
    ctx->rk_offset = 0;
    ctx->nr = (int)rv32_aes_keysched_enc(ctx->buf, key, keybits / 8);
    return ctx->nr ? 0 : MBEDTLS_ERR_AES_INVALID_KEY_LENGTH;
}

int mbedtls_aes_setkey_dec(mbedtls_aes_context *ctx,
                           const unsigned char *key,
                           unsigned int keybits)
{
    if (keybits != 128 && keybits != 192 && keybits != 256) {
        return MBEDTLS_ERR_AES_INVALID_KEY_LENGTH;
    }
    ctx->rk_offset = 0;
    ctx->nr = (int)rv32_aes_keysched_dec(ctx->buf, key, keybits / 8);
    return ctx->nr ? 0 : MBEDTLS_ERR_AES_INVALID_KEY_LENGTH;
}

int mbedtls_internal_aes_encrypt(mbedtls_aes_context *ctx,
                                 const unsigned char input[16],
                                 unsigned char output[16])
{
    uint32_t s[4] = {
        rv32_load32_le(input + 0),
        rv32_load32_le(input + 4),
        rv32_load32_le(input + 8),
        rv32_load32_le(input + 12)
    };
    rv32_aes_encrypt_block((unsigned)ctx->nr, ctx->buf, s);
    rv32_store32_le(output + 0, s[0]);
    rv32_store32_le(output + 4, s[1]);
    rv32_store32_le(output + 8, s[2]);
    rv32_store32_le(output + 12, s[3]);
    return 0;
}

int mbedtls_internal_aes_decrypt(mbedtls_aes_context *ctx,
                                 const unsigned char input[16],
                                 unsigned char output[16])
{
    uint32_t s[4] = {
        rv32_load32_le(input + 0),
        rv32_load32_le(input + 4),
        rv32_load32_le(input + 8),
        rv32_load32_le(input + 12)
    };
    rv32_aes_decrypt_block((unsigned)ctx->nr, ctx->buf, s);
    rv32_store32_le(output + 0, s[0]);
    rv32_store32_le(output + 4, s[1]);
    rv32_store32_le(output + 8, s[2]);
    rv32_store32_le(output + 12, s[3]);
    return 0;
}

int mbedtls_aes_crypt_ecb(mbedtls_aes_context *ctx,
                          int mode,
                          const unsigned char input[16],
                          unsigned char output[16])
{
    if (mode == MBEDTLS_AES_ENCRYPT) {
        return mbedtls_internal_aes_encrypt(ctx, input, output);
    }
    return mbedtls_internal_aes_decrypt(ctx, input, output);
}

#if defined(MBEDTLS_CIPHER_MODE_CBC)
int mbedtls_aes_crypt_cbc(mbedtls_aes_context *ctx,
                          int mode,
                          size_t length,
                          unsigned char iv[16],
                          const unsigned char *input,
                          unsigned char *output)
{
    if (length % 16 != 0) {
        return MBEDTLS_ERR_AES_INVALID_INPUT_LENGTH;
    }

    if (mode == MBEDTLS_AES_ENCRYPT) {
        rv32_aes_cbc_encrypt((unsigned)ctx->nr, ctx->buf, iv, input, output, length);
    } else {
        rv32_aes_cbc_decrypt((unsigned)ctx->nr, ctx->buf, iv, input, output, length);
    }
    return 0;
}
#endif /* MBEDTLS_CIPHER_MODE_CBC */

#if defined(MBEDTLS_CIPHER_MODE_CTR)
int mbedtls_aes_crypt_ctr(mbedtls_aes_context *ctx,
                          size_t length,
                          size_t *nc_off,
                          unsigned char nonce_counter[16],
                          unsigned char stream_block[16],
                          const unsigned char *input,
                          unsigned char *output)
{
    size_t n = *nc_off;
    if (n > 15) {
        return MBEDTLS_ERR_AES_BAD_INPUT_DATA;
    }

    while (length > 0 && n != 0) {
        *output++ = (unsigned char)(*input++ ^ stream_block[n]);
        n = (n + 1) & 0x0F;
        length--;
    }

    if (length >= 16) {
        size_t nblocks = length >> 4;
        rv32_aes_ctr_blocks((unsigned)ctx->nr, ctx->buf, nonce_counter,
                            input, output, nblocks);
        size_t done = nblocks << 4;
        input += done;
        output += done;
        length -= done;
    }

    if (length > 0) {
        mbedtls_internal_aes_encrypt(ctx, nonce_counter, stream_block);
        for (int i = 15; i >= 0; i--) {
            if (++nonce_counter[i] != 0) {
                break;
            }
        }
        while (length--) {
            *output++ = (unsigned char)(*input++ ^ stream_block[n++]);
        }
    }

    *nc_off = n;
    return 0;
}
#endif /* MBEDTLS_CIPHER_MODE_CTR */

#endif /* MBEDTLS_AES_C */
