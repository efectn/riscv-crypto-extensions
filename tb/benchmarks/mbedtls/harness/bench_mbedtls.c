#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "bench.h"
#include "mbedtls_baremetal.h"

static uint8_t in_buf[1024];
static uint8_t out_buf[1024 + 32];
static const size_t SIZES[] = { 64, 1024 };

static const uint8_t KEY32[32] = {
    0x60, 0x3d, 0xeb, 0x10, 0x15, 0xca, 0x71, 0xbe,
    0x2b, 0x73, 0xae, 0xf0, 0x85, 0x7d, 0x77, 0x81,
    0x1f, 0x35, 0x2c, 0x07, 0x3b, 0x61, 0x08, 0xd7,
    0x2d, 0x98, 0x10, 0xa3, 0x09, 0x14, 0xdf, 0xf4
};
static const uint8_t IV16[16] = {
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
    0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f
};
static const uint8_t AAD16[16] = {
    0xfe, 0xed, 0xfa, 0xce, 0xde, 0xad, 0xbe, 0xef,
    0xfe, 0xed, 0xfa, 0xce, 0xde, 0xad, 0xbe, 0xef
};

static void reset_buf(size_t len)
{
    for (size_t i = 0; i < len; i++) {
        in_buf[i] = (uint8_t)((i * 29u + 11u) & 0xFFu);
    }
}

static psa_key_id_t import_key(psa_key_type_t type, psa_algorithm_t alg,
                               psa_key_usage_t usage, size_t key_len)
{
    psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
    psa_key_id_t id = 0;

    psa_set_key_type(&attr, type);
    psa_set_key_algorithm(&attr, alg);
    psa_set_key_usage_flags(&attr, usage);
    if (psa_import_key(&attr, KEY32, key_len, &id) != PSA_SUCCESS) {
        return 0;
    }
    return id;
}

static int bench_cipher(const char *name, psa_key_type_t type,
                        psa_algorithm_t alg, size_t key_len,
                        size_t iv_len, int encrypt)
{
    int failed = 0;
    psa_key_id_t kid = import_key(type, alg,
                                  encrypt ? PSA_KEY_USAGE_ENCRYPT : PSA_KEY_USAGE_DECRYPT,
                                  key_len);
    if (kid == 0) {
        return 1;
    }

    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        size_t len = SIZES[i];
        size_t olen = 0, flen = 0;
        psa_cipher_operation_t op = PSA_CIPHER_OPERATION_INIT;
        reset_buf(len);

        counters s = bench_start();
        psa_status_t st = encrypt
            ? psa_cipher_encrypt_setup(&op, kid, alg)
            : psa_cipher_decrypt_setup(&op, kid, alg);
        if (st == PSA_SUCCESS) st = psa_cipher_set_iv(&op, IV16, iv_len);
        if (st == PSA_SUCCESS) st = psa_cipher_update(&op, in_buf, len, out_buf, sizeof(out_buf), &olen);
        if (st == PSA_SUCCESS) st = psa_cipher_finish(&op, out_buf + olen, sizeof(out_buf) - olen, &flen);
        counters c = bench_stop(s);

        psa_cipher_abort(&op);
        failed |= report_status(name, len, c, st == PSA_SUCCESS && (olen + flen) == len);
    }

    psa_destroy_key(kid);
    return failed;
}

static int bench_aead(const char *name, psa_key_type_t type,
                      psa_algorithm_t alg, size_t key_len)
{
    int failed = 0;
    psa_key_id_t kid = import_key(type, alg, PSA_KEY_USAGE_ENCRYPT, key_len);
    if (kid == 0) {
        return 1;
    }

    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        size_t len = SIZES[i];
        size_t olen = 0;
        reset_buf(len);

        counters s = bench_start();
        psa_status_t st = psa_aead_encrypt(kid, alg, IV16, 12,
                                           AAD16, sizeof(AAD16),
                                           in_buf, len,
                                           out_buf, sizeof(out_buf), &olen);
        counters c = bench_stop(s);

        failed |= report_status(name, len, c, st == PSA_SUCCESS && olen == len + 16);
    }

    psa_destroy_key(kid);
    return failed;
}

static int bench_hash(const char *name, psa_algorithm_t alg, size_t digest_len)
{
    int failed = 0;
    uint8_t digest[64];

    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        size_t len = SIZES[i];
        size_t olen = 0;
        reset_buf(len);

        counters s = bench_start();
        psa_status_t st = psa_hash_compute(alg, in_buf, len, digest, sizeof(digest), &olen);
        counters c = bench_stop(s);

        failed |= report_status(name, len, c, st == PSA_SUCCESS && olen == digest_len);
    }
    return failed;
}

static int bench_hmac(const char *name, psa_algorithm_t hash_alg, size_t mac_len)
{
    int failed = 0;
    uint8_t mac[64];
    psa_algorithm_t alg = PSA_ALG_HMAC(hash_alg);
    psa_key_id_t kid = import_key(PSA_KEY_TYPE_HMAC, alg, PSA_KEY_USAGE_SIGN_MESSAGE, 32);
    if (kid == 0) {
        return 1;
    }

    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        size_t len = SIZES[i];
        size_t olen = 0;
        reset_buf(len);

        counters s = bench_start();
        psa_status_t st = psa_mac_compute(kid, alg, in_buf, len, mac, sizeof(mac), &olen);
        counters c = bench_stop(s);

        failed |= report_status(name, len, c, st == PSA_SUCCESS && olen == mac_len);
    }

    psa_destroy_key(kid);
    return failed;
}

static int bench_cmac(const char *name, size_t key_len)
{
    int failed = 0;
    uint8_t mac[16];
    psa_key_id_t kid = import_key(PSA_KEY_TYPE_AES, PSA_ALG_CMAC,
                                  PSA_KEY_USAGE_SIGN_MESSAGE, key_len);
    if (kid == 0) {
        return 1;
    }

    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        size_t len = SIZES[i];
        size_t olen = 0;
        reset_buf(len);

        counters s = bench_start();
        psa_status_t st = psa_mac_compute(kid, PSA_ALG_CMAC, in_buf, len,
                                          mac, sizeof(mac), &olen);
        counters c = bench_stop(s);

        failed |= report_status(name, len, c, st == PSA_SUCCESS && olen == 16);
    }

    psa_destroy_key(kid);
    return failed;
}

static int bench_hkdf_sha256(void)
{
    uint8_t okm[64];
    psa_key_id_t kid = import_key(PSA_KEY_TYPE_DERIVE, PSA_ALG_HKDF(PSA_ALG_SHA_256),
                                  PSA_KEY_USAGE_DERIVE, 32);
    if (kid == 0) {
        return 1;
    }

    psa_key_derivation_operation_t op = PSA_KEY_DERIVATION_OPERATION_INIT;
    counters s = bench_start();
    psa_status_t st = psa_key_derivation_setup(&op, PSA_ALG_HKDF(PSA_ALG_SHA_256));
    if (st == PSA_SUCCESS) st = psa_key_derivation_input_bytes(&op, PSA_KEY_DERIVATION_INPUT_SALT, IV16, 16);
    if (st == PSA_SUCCESS) st = psa_key_derivation_input_key(&op, PSA_KEY_DERIVATION_INPUT_SECRET, kid);
    if (st == PSA_SUCCESS) st = psa_key_derivation_input_bytes(&op, PSA_KEY_DERIVATION_INPUT_INFO, AAD16, 16);
    if (st == PSA_SUCCESS) st = psa_key_derivation_output_bytes(&op, okm, sizeof(okm));
    counters c = bench_stop(s);

    psa_key_derivation_abort(&op);
    psa_destroy_key(kid);
    return report_status("hkdf-sha256", sizeof(okm), c, st == PSA_SUCCESS);
}

int main(void)
{
    int failed = 0;

    bench_init();
    if (mbedtls_baremetal_init() != 0) {
        return 1;
    }

    failed |= bench_cipher("aes128-cbcenc", PSA_KEY_TYPE_AES, PSA_ALG_CBC_NO_PADDING, 16, 16, 1);
    failed |= bench_cipher("aes128-cbcdec", PSA_KEY_TYPE_AES, PSA_ALG_CBC_NO_PADDING, 16, 16, 0);
    failed |= bench_cipher("aes128-ctr",    PSA_KEY_TYPE_AES, PSA_ALG_CTR,            16, 16, 1);

    failed |= bench_cipher("aes256-cbcenc", PSA_KEY_TYPE_AES, PSA_ALG_CBC_NO_PADDING, 32, 16, 1);
    failed |= bench_cipher("aes256-cbcdec", PSA_KEY_TYPE_AES, PSA_ALG_CBC_NO_PADDING, 32, 16, 0);
    failed |= bench_cipher("aes256-ctr",    PSA_KEY_TYPE_AES, PSA_ALG_CTR,            32, 16, 1);

    failed |= bench_aead("aes128-gcm", PSA_KEY_TYPE_AES, PSA_ALG_GCM, 16);
    failed |= bench_aead("aes256-gcm", PSA_KEY_TYPE_AES, PSA_ALG_GCM, 32);

    failed |= bench_hash("sha256", PSA_ALG_SHA_256, 32);
    failed |= bench_hash("sha512", PSA_ALG_SHA_512, 64);
    failed |= bench_hmac("hmac-sha256", PSA_ALG_SHA_256, 32);
    failed |= bench_hmac("hmac-sha512", PSA_ALG_SHA_512, 64);
    failed |= bench_cmac("aes128-cmac", 16);
    failed |= bench_hkdf_sha256();

    failed |= bench_cipher("chacha20", PSA_KEY_TYPE_CHACHA20, PSA_ALG_STREAM_CIPHER, 32, 12, 1);
    failed |= bench_aead("chacha20-poly", PSA_KEY_TYPE_CHACHA20, PSA_ALG_CHACHA20_POLY1305, 32);

    return failed;
}
