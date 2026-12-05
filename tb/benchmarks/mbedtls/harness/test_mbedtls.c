#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define MBEDTLS_DECLARE_PRIVATE_IDENTIFIERS
#include "kat_vectors.h"
#include "mbedtls_baremetal.h"
#include "mbedtls/private/chacha20.h"

static void puts_uart(const char *s)
{
    while (*s) {
        *(volatile uint32_t *)0x10000004u = (uint8_t)*s++;
    }
}

static int report_test(const char *name, int ok)
{
    puts_uart("TEST ");
    puts_uart(name);
    puts_uart(ok ? " PASS\n" : " FAIL\n");
    return !ok;
}

static psa_key_id_t import_key(psa_key_type_t type, psa_algorithm_t alg,
                               psa_key_usage_t usage,
                               const uint8_t *key, size_t key_len)
{
    psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
    psa_key_id_t id = 0;

    psa_set_key_type(&attr, type);
    psa_set_key_algorithm(&attr, alg);
    psa_set_key_usage_flags(&attr, usage);
    if (psa_import_key(&attr, key, key_len, &id) != PSA_SUCCESS) {
        return 0;
    }
    return id;
}

static int test_aes_cbc_kat(const char *name,
                            const uint8_t *key, size_t key_len,
                            const uint8_t *expected_ct)
{
    psa_cipher_operation_t op = PSA_CIPHER_OPERATION_INIT;
    uint8_t out[64], dec[64];
    size_t len = 0, flen = 0;
    int ok = 1;

    psa_key_id_t kid = import_key(PSA_KEY_TYPE_AES, PSA_ALG_CBC_NO_PADDING,
                                  PSA_KEY_USAGE_ENCRYPT | PSA_KEY_USAGE_DECRYPT,
                                  key, key_len);
    if (kid == 0) {
        return report_test(name, 0);
    }

    if (psa_cipher_encrypt_setup(&op, kid, PSA_ALG_CBC_NO_PADDING) != PSA_SUCCESS ||
        psa_cipher_set_iv(&op, KAT_AES_CBC_IV, 16) != PSA_SUCCESS ||
        psa_cipher_update(&op, KAT_AES_CBC_PT, 64, out, sizeof(out), &len) != PSA_SUCCESS ||
        psa_cipher_finish(&op, out + len, sizeof(out) - len, &flen) != PSA_SUCCESS ||
        len + flen != 64 || memcmp(out, expected_ct, 64) != 0) {
        ok = 0;
    }
    psa_cipher_abort(&op);

    op = psa_cipher_operation_init();
    if (psa_cipher_decrypt_setup(&op, kid, PSA_ALG_CBC_NO_PADDING) != PSA_SUCCESS ||
        psa_cipher_set_iv(&op, KAT_AES_CBC_IV, 16) != PSA_SUCCESS ||
        psa_cipher_update(&op, out, 64, dec, sizeof(dec), &len) != PSA_SUCCESS ||
        psa_cipher_finish(&op, dec + len, sizeof(dec) - len, &flen) != PSA_SUCCESS ||
        len + flen != 64 || memcmp(dec, KAT_AES_CBC_PT, 64) != 0) {
        ok = 0;
    }
    psa_cipher_abort(&op);
    psa_destroy_key(kid);

    return report_test(name, ok);
}

static int test_aes_ctr_kat(void)
{
    psa_cipher_operation_t op = PSA_CIPHER_OPERATION_INIT;
    uint8_t iv16[16];
    uint8_t out[64], dec[64];
    size_t len = 0, flen = 0;
    int ok = 1;

    memcpy(iv16, KAT_AES_CTR_IV, 12);
    iv16[12] = (uint8_t)(KAT_AES_CTR_CC >> 24);
    iv16[13] = (uint8_t)(KAT_AES_CTR_CC >> 16);
    iv16[14] = (uint8_t)(KAT_AES_CTR_CC >> 8);
    iv16[15] = (uint8_t)(KAT_AES_CTR_CC);

    psa_key_id_t kid = import_key(PSA_KEY_TYPE_AES, PSA_ALG_CTR,
                                  PSA_KEY_USAGE_ENCRYPT | PSA_KEY_USAGE_DECRYPT,
                                  KAT_AES128_KEY, 16);
    if (kid == 0) {
        return report_test("aes128-ctr-kat", 0);
    }

    if (psa_cipher_encrypt_setup(&op, kid, PSA_ALG_CTR) != PSA_SUCCESS ||
        psa_cipher_set_iv(&op, iv16, 16) != PSA_SUCCESS ||
        psa_cipher_update(&op, KAT_AES_CBC_PT, 64, out, sizeof(out), &len) != PSA_SUCCESS ||
        psa_cipher_finish(&op, out + len, sizeof(out) - len, &flen) != PSA_SUCCESS ||
        len + flen != 64 || memcmp(out, KAT_AES128_CTR_CT, 64) != 0) {
        ok = 0;
    }
    psa_cipher_abort(&op);

    /* Partial block decrypt (37 bytes) */
    op = psa_cipher_operation_init();
    if (psa_cipher_decrypt_setup(&op, kid, PSA_ALG_CTR) != PSA_SUCCESS ||
        psa_cipher_set_iv(&op, iv16, 16) != PSA_SUCCESS ||
        psa_cipher_update(&op, KAT_AES128_CTR_CT, 37, dec, sizeof(dec), &len) != PSA_SUCCESS ||
        psa_cipher_finish(&op, dec + len, sizeof(dec) - len, &flen) != PSA_SUCCESS ||
        len + flen != 37 || memcmp(dec, KAT_AES_CBC_PT, 37) != 0) {
        ok = 0;
    }
    psa_cipher_abort(&op);
    psa_destroy_key(kid);

    return report_test("aes128-ctr-kat", ok);
}

static int test_aes_gcm_kat(void)
{
    uint8_t ct_tag[60 + 16];
    uint8_t dec[60];
    size_t olen = 0;
    int ok = 1;

    psa_key_id_t kid = import_key(PSA_KEY_TYPE_AES, PSA_ALG_GCM,
                                  PSA_KEY_USAGE_ENCRYPT | PSA_KEY_USAGE_DECRYPT,
                                  KAT_GCM128_KEY, 16);
    if (kid == 0) {
        return report_test("aes128-gcm-kat", 0);
    }

    if (psa_aead_encrypt(kid, PSA_ALG_GCM,
                         KAT_GCM128_IV, 12,
                         KAT_GCM128_AAD, 20,
                         KAT_GCM128_PT, 60,
                         ct_tag, sizeof(ct_tag), &olen) != PSA_SUCCESS ||
        olen != 76 ||
        memcmp(ct_tag, KAT_GCM128_CT, 60) != 0 ||
        memcmp(ct_tag + 60, KAT_GCM128_TAG, 16) != 0) {
        ok = 0;
    }

    if (psa_aead_decrypt(kid, PSA_ALG_GCM,
                         KAT_GCM128_IV, 12,
                         KAT_GCM128_AAD, 20,
                         ct_tag, 76,
                         dec, sizeof(dec), &olen) != PSA_SUCCESS ||
        olen != 60 || memcmp(dec, KAT_GCM128_PT, 60) != 0) {
        ok = 0;
    }

    /* Fresh tampered tag must fail */
    ct_tag[60] ^= 0x01;
    if (psa_aead_decrypt(kid, PSA_ALG_GCM,
                         KAT_GCM128_IV, 12,
                         KAT_GCM128_AAD, 20,
                         ct_tag, 76,
                         dec, sizeof(dec), &olen) != PSA_ERROR_INVALID_SIGNATURE) {
        ok = 0;
    }

    psa_destroy_key(kid);
    return report_test("aes128-gcm-kat", ok);
}

static int test_aes_gcm_multipart(void)
{
    uint8_t ct[60], dec[60], tag[16];
    size_t off = 0, olen = 0, flen = 0, tlen = 0;
    int ok = 1;

    psa_key_id_t kid = import_key(PSA_KEY_TYPE_AES, PSA_ALG_GCM,
                                  PSA_KEY_USAGE_ENCRYPT | PSA_KEY_USAGE_DECRYPT,
                                  KAT_GCM128_KEY, 16);
    if (kid == 0) {
        return report_test("aes128-gcm-multipart", 0);
    }

    /* Multipart encrypt: unaligned AAD (5+7+8=20) and payload (1+17+15+27=60) */
    psa_aead_operation_t op = PSA_AEAD_OPERATION_INIT;
    static const size_t aad_enc_splits[] = { 5, 7, 8 };
    static const size_t pt_enc_splits[]  = { 1, 17, 15, 27 };
    if (psa_aead_encrypt_setup(&op, kid, PSA_ALG_GCM) != PSA_SUCCESS ||
        psa_aead_set_nonce(&op, KAT_GCM128_IV, 12) != PSA_SUCCESS) {
        ok = 0;
    }
    size_t aoff = 0;
    for (size_t i = 0; ok && i < sizeof(aad_enc_splits) / sizeof(aad_enc_splits[0]); i++) {
        if (psa_aead_update_ad(&op, KAT_GCM128_AAD + aoff, aad_enc_splits[i]) != PSA_SUCCESS) {
            ok = 0;
        }
        aoff += aad_enc_splits[i];
    }
    for (size_t i = 0; ok && i < sizeof(pt_enc_splits) / sizeof(pt_enc_splits[0]); i++) {
        if (psa_aead_update(&op, KAT_GCM128_PT + off, pt_enc_splits[i],
                            ct + off, sizeof(ct) - off, &olen) != PSA_SUCCESS) {
            ok = 0;
        }
        off += olen;
    }
    if (ok) {
        if (psa_aead_finish(&op, ct + off, sizeof(ct) - off, &flen,
                            tag, sizeof(tag), &tlen) != PSA_SUCCESS ||
            off + flen != 60 || tlen != 16 ||
            memcmp(ct, KAT_GCM128_CT, 60) != 0 ||
            memcmp(tag, KAT_GCM128_TAG, 16) != 0) {
            ok = 0;
        }
    }
    psa_aead_abort(&op);

    /* Multipart decrypt: different unaligned AAD (3+17) and payload (13+19+28) */
    op = psa_aead_operation_init();
    off = 0;
    if (ok) {
        if (psa_aead_decrypt_setup(&op, kid, PSA_ALG_GCM) != PSA_SUCCESS ||
            psa_aead_set_nonce(&op, KAT_GCM128_IV, 12) != PSA_SUCCESS ||
            psa_aead_update_ad(&op, KAT_GCM128_AAD, 3) != PSA_SUCCESS ||
            psa_aead_update_ad(&op, KAT_GCM128_AAD + 3, 17) != PSA_SUCCESS) {
            ok = 0;
        }
    }
    static const size_t ct_dec_splits[] = { 13, 19, 28 };
    for (size_t i = 0; ok && i < sizeof(ct_dec_splits) / sizeof(ct_dec_splits[0]); i++) {
        if (psa_aead_update(&op, ct + off, ct_dec_splits[i],
                            dec + off, sizeof(dec) - off, &olen) != PSA_SUCCESS) {
            ok = 0;
        }
        off += olen;
    }
    if (ok) {
        if (psa_aead_verify(&op, dec + off, sizeof(dec) - off, &flen,
                            tag, 16) != PSA_SUCCESS ||
            off + flen != 60 ||
            memcmp(dec, KAT_GCM128_PT, 60) != 0) {
            ok = 0;
        }
    }
    psa_aead_abort(&op);
    psa_destroy_key(kid);

    return report_test("aes128-gcm-multipart", ok);
}

static int test_chacha20_counter_wrap(void)
{
    uint8_t in[65], out[65];
    mbedtls_chacha20_context ctx;
    int ok = 1;

    memset(in, 0x5A, sizeof(in));

    /* Case 1: full 64-byte final block at counter=0xFFFFFFFF, then +1 byte must fail */
    mbedtls_chacha20_init(&ctx);
    if (mbedtls_chacha20_setkey(&ctx, KAT_CHACHA_KEY) != 0 ||
        mbedtls_chacha20_starts(&ctx, KAT_CHACHA_IV, 0xFFFFFFFFu) != 0 ||
        mbedtls_chacha20_update(&ctx, 64, in, out) != 0 ||
        mbedtls_chacha20_update(&ctx, 0, in, out) != 0 ||
        mbedtls_chacha20_update(&ctx, 1, in, out) != MBEDTLS_ERR_CHACHA20_BAD_INPUT_DATA) {
        ok = 0;
    }
    mbedtls_chacha20_free(&ctx);

    /* Case 2: partial final block (20 + 44 = 64), then +1 byte must fail */
    mbedtls_chacha20_init(&ctx);
    if (mbedtls_chacha20_setkey(&ctx, KAT_CHACHA_KEY) != 0 ||
        mbedtls_chacha20_starts(&ctx, KAT_CHACHA_IV, 0xFFFFFFFFu) != 0 ||
        mbedtls_chacha20_update(&ctx, 20, in, out) != 0 ||
        mbedtls_chacha20_update(&ctx, 44, in + 20, out + 20) != 0 ||
        mbedtls_chacha20_update(&ctx, 1, in, out) != MBEDTLS_ERR_CHACHA20_BAD_INPUT_DATA) {
        ok = 0;
    }
    mbedtls_chacha20_free(&ctx);

    /* Case 3: partial final block (20) followed by 45 bytes (>44 remaining) must fail */
    mbedtls_chacha20_init(&ctx);
    if (mbedtls_chacha20_setkey(&ctx, KAT_CHACHA_KEY) != 0 ||
        mbedtls_chacha20_starts(&ctx, KAT_CHACHA_IV, 0xFFFFFFFFu) != 0 ||
        mbedtls_chacha20_update(&ctx, 20, in, out) != 0 ||
        mbedtls_chacha20_update(&ctx, 45, in, out) != MBEDTLS_ERR_CHACHA20_BAD_INPUT_DATA) {
        ok = 0;
    }
    mbedtls_chacha20_free(&ctx);

    /* Case 4: single-shot mbedtls_chacha20_crypt rejects 65 bytes at counter=0xFFFFFFFF */
    if (mbedtls_chacha20_crypt(KAT_CHACHA_KEY, KAT_CHACHA_IV, 0xFFFFFFFFu,
                               64, in, out) != 0 ||
        mbedtls_chacha20_crypt(KAT_CHACHA_KEY, KAT_CHACHA_IV, 0xFFFFFFFFu,
                               65, in, out) != MBEDTLS_ERR_CHACHA20_BAD_INPUT_DATA) {
        ok = 0;
    }

    return report_test("chacha20-counter-wrap", ok);
}

static int test_sha2_kat(void)
{
    uint8_t out[64];
    size_t olen = 0;
    int ok = 1;

    if (psa_hash_compute(PSA_ALG_SHA_256, (const uint8_t *)"abc", 3,
                         out, 32, &olen) != PSA_SUCCESS ||
        olen != 32 || memcmp(out, KAT_SHA256_ABC, 32) != 0) {
        ok = 0;
    }

    /* Multipart SHA-256 */
    psa_hash_operation_t hop = PSA_HASH_OPERATION_INIT;
    if (psa_hash_setup(&hop, PSA_ALG_SHA_256) != PSA_SUCCESS ||
        psa_hash_update(&hop, (const uint8_t *)"a", 1) != PSA_SUCCESS ||
        psa_hash_update(&hop, (const uint8_t *)"bc", 2) != PSA_SUCCESS ||
        psa_hash_finish(&hop, out, 32, &olen) != PSA_SUCCESS ||
        olen != 32 || memcmp(out, KAT_SHA256_ABC, 32) != 0) {
        ok = 0;
    }
    psa_hash_abort(&hop);

    if (psa_hash_compute(PSA_ALG_SHA_512, (const uint8_t *)"abc", 3,
                         out, 64, &olen) != PSA_SUCCESS ||
        olen != 64 || memcmp(out, KAT_SHA512_ABC, 64) != 0) {
        ok = 0;
    }

    hop = psa_hash_operation_init();
    if (psa_hash_setup(&hop, PSA_ALG_SHA_512) != PSA_SUCCESS ||
        psa_hash_update(&hop, (const uint8_t *)"ab", 2) != PSA_SUCCESS ||
        psa_hash_update(&hop, (const uint8_t *)"c", 1) != PSA_SUCCESS ||
        psa_hash_finish(&hop, out, 64, &olen) != PSA_SUCCESS ||
        olen != 64 || memcmp(out, KAT_SHA512_ABC, 64) != 0) {
        ok = 0;
    }
    psa_hash_abort(&hop);

    return report_test("sha256-512-kat", ok);
}

static int test_hmac_kat(void)
{
    uint8_t out[64];
    size_t olen = 0;
    int ok = 1;

    psa_key_id_t k256 = import_key(PSA_KEY_TYPE_HMAC, PSA_ALG_HMAC(PSA_ALG_SHA_256),
                                   PSA_KEY_USAGE_SIGN_MESSAGE,
                                   (const uint8_t *)"Jefe", 4);
    if (k256 == 0 ||
        psa_mac_compute(k256, PSA_ALG_HMAC(PSA_ALG_SHA_256),
                        (const uint8_t *)"what do ya want for nothing?", 28,
                        out, 32, &olen) != PSA_SUCCESS ||
        olen != 32 || memcmp(out, KAT_HMAC_SHA256_TC2, 32) != 0) {
        ok = 0;
    }
    if (k256) psa_destroy_key(k256);

    psa_key_id_t k512 = import_key(PSA_KEY_TYPE_HMAC, PSA_ALG_HMAC(PSA_ALG_SHA_512),
                                   PSA_KEY_USAGE_SIGN_MESSAGE,
                                   (const uint8_t *)"Jefe", 4);
    if (k512 == 0 ||
        psa_mac_compute(k512, PSA_ALG_HMAC(PSA_ALG_SHA_512),
                        (const uint8_t *)"what do ya want for nothing?", 28,
                        out, 64, &olen) != PSA_SUCCESS ||
        olen != 64 || memcmp(out, KAT_HMAC_SHA512_TC2, 64) != 0) {
        ok = 0;
    }
    if (k512) psa_destroy_key(k512);

    return report_test("hmac-sha2-kat", ok);
}

static int test_chacha20_poly1305_kat(void)
{
    uint8_t ct_tag[114 + 16];
    uint8_t dec[114];
    size_t olen = 0;
    int ok = 1;

    psa_key_id_t kid = import_key(PSA_KEY_TYPE_CHACHA20, PSA_ALG_CHACHA20_POLY1305,
                                  PSA_KEY_USAGE_ENCRYPT | PSA_KEY_USAGE_DECRYPT,
                                  KAT_CHACHA_KEY, 32);
    if (kid == 0) {
        return report_test("chacha20-poly1305", 0);
    }

    if (psa_aead_encrypt(kid, PSA_ALG_CHACHA20_POLY1305,
                         KAT_CHACHA_IV, 12,
                         KAT_CHACHA_AAD, 12,
                         KAT_CHACHA_PT, 114,
                         ct_tag, sizeof(ct_tag), &olen) != PSA_SUCCESS ||
        olen != 130 ||
        memcmp(ct_tag, KAT_CHACHA_CT, 114) != 0 ||
        memcmp(ct_tag + 114, KAT_CHACHA_TAG, 16) != 0) {
        ok = 0;
    }

    if (psa_aead_decrypt(kid, PSA_ALG_CHACHA20_POLY1305,
                         KAT_CHACHA_IV, 12,
                         KAT_CHACHA_AAD, 12,
                         ct_tag, 130,
                         dec, sizeof(dec), &olen) != PSA_SUCCESS ||
        olen != 114 || memcmp(dec, KAT_CHACHA_PT, 114) != 0) {
        ok = 0;
    }

    ct_tag[114] ^= 0x80;
    if (psa_aead_decrypt(kid, PSA_ALG_CHACHA20_POLY1305,
                         KAT_CHACHA_IV, 12,
                         KAT_CHACHA_AAD, 12,
                         ct_tag, 130,
                         dec, sizeof(dec), &olen) != PSA_ERROR_INVALID_SIGNATURE) {
        ok = 0;
    }

    psa_destroy_key(kid);
    return report_test("chacha20-poly1305", ok);
}

int main(void)
{
    int failed = 0;

    if (mbedtls_baremetal_init() != 0) {
        return 1;
    }

    failed |= test_aes_cbc_kat("aes128-cbc-kat", KAT_AES128_KEY, 16, KAT_AES128_CBC_CT);
    failed |= test_aes_cbc_kat("aes192-cbc-kat", KAT_AES192_KEY, 24, KAT_AES192_CBC_CT);
    failed |= test_aes_cbc_kat("aes256-cbc-kat", KAT_AES256_KEY, 32, KAT_AES256_CBC_CT);
    failed |= test_aes_ctr_kat();
    failed |= test_aes_gcm_kat();
    failed |= test_aes_gcm_multipart();
    failed |= test_sha2_kat();
    failed |= test_hmac_kat();
    failed |= test_chacha20_poly1305_kat();
    failed |= test_chacha20_counter_wrap();

    return failed;
}
