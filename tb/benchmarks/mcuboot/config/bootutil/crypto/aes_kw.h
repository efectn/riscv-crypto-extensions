/*
 * RFC 3394 AES Key Unwrap over PSA Crypto (PSA_ALG_ECB_NO_PADDING).
 *
 * TF-PSA-Crypto 1.0 (Mbed TLS 4.3) does not implement draft psa_unwrap_key(),
 * so this local override implements standard RFC 3394 Section 2.2.2 unwrap
 * using psa_cipher_decrypt(..., PSA_ALG_ECB_NO_PADDING, ...).
 *
 * In crypto builds, PSA_ALG_ECB_NO_PADDING routes through aes_rv32zkn.c and
 * rv32_zkn_aes_decrypt_block() (Zknd: aes32dsmi / aes32dsi).
 */

#ifndef __BOOTUTIL_CRYPTO_AES_KW_H_
#define __BOOTUTIL_CRYPTO_AES_KW_H_

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <psa/crypto.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    psa_key_id_t key_id;
} bootutil_aes_kw_context;

static inline void bootutil_aes_kw_init(bootutil_aes_kw_context *ctx)
{
    (void)psa_crypto_init();
    ctx->key_id = PSA_KEY_ID_NULL;
}

static inline void bootutil_aes_kw_drop(bootutil_aes_kw_context *ctx)
{
    if (ctx->key_id != PSA_KEY_ID_NULL) {
        (void)psa_destroy_key(ctx->key_id);
        ctx->key_id = PSA_KEY_ID_NULL;
    }
}

static inline int bootutil_aes_kw_set_unwrap_key(bootutil_aes_kw_context *ctx,
                                                 const uint8_t *k,
                                                 uint32_t klen)
{
    psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
    psa_status_t status;

    psa_set_key_type(&attributes, PSA_KEY_TYPE_AES);
    psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_DECRYPT);
    psa_set_key_algorithm(&attributes, PSA_ALG_ECB_NO_PADDING);
    psa_set_key_bits(&attributes, (size_t)klen * 8U);

    status = psa_import_key(&attributes, k, klen, &ctx->key_id);
    return (status == PSA_SUCCESS) ? 0 : -1;
}

static inline int bootutil_aes_kw_unwrap(bootutil_aes_kw_context *ctx,
                                         const uint8_t *wrapped_key,
                                         uint32_t wrapped_key_len,
                                         uint8_t *key,
                                         uint32_t key_len)
{
    uint8_t a[8];
    uint8_t b[16];
    uint8_t in[16];
    uint32_t n;
    size_t olen = 0;
    uint8_t diff = 0;

    if ((key_len != 16U && key_len != 24U && key_len != 32U) ||
        wrapped_key_len != key_len + 8U) {
        return -1;
    }

    n = key_len / 8U;
    memcpy(a, wrapped_key, 8U);
    memcpy(key, wrapped_key + 8U, key_len);

    for (int j = 5; j >= 0; j--) {
        for (uint32_t i = n; i >= 1U; i--) {
            uint64_t t = (uint64_t)n * (uint64_t)j + (uint64_t)i;
            uint8_t *ri = key + (i - 1U) * 8U;

            memcpy(in, a, 8U);
            for (int k = 7; k >= 0; k--) {
                in[k] ^= (uint8_t)(t & 0xFFU);
                t >>= 8;
            }
            memcpy(in + 8U, ri, 8U);

            if (psa_cipher_decrypt(ctx->key_id, PSA_ALG_ECB_NO_PADDING,
                                   in, sizeof(in), b, sizeof(b), &olen) != PSA_SUCCESS ||
                olen != 16U) {
                memset(key, 0, key_len);
                return -1;
            }

            memcpy(a, b, 8U);
            memcpy(ri, b + 8U, 8U);
        }
    }

    for (size_t k = 0; k < 8U; k++) {
        diff |= (uint8_t)(a[k] ^ 0xA6U);
    }
    if (diff != 0U) {
        memset(key, 0, key_len);
        return -1;
    }

    return 0;
}

#ifdef __cplusplus
}
#endif

#endif /* __BOOTUTIL_CRYPTO_AES_KW_H_ */
