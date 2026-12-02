#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "kat_vectors.h"
#include "mbedtls_baremetal.h"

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
    failed |= test_sha2_kat();
    failed |= test_hmac_kat();
    failed |= test_chacha20_poly1305_kat();

    return failed;
}
