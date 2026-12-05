#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "bench.h"
#include "kat_vectors.h"
#include "wolfssl_baremetal.h"

#include <wolfssl/wolfcrypt/aes.h>
#include <wolfssl/wolfcrypt/sha256.h>
#include <wolfssl/wolfcrypt/sha512.h>
#include <wolfssl/wolfcrypt/hmac.h>
#include <wolfssl/wolfcrypt/cmac.h>
#include <wolfssl/wolfcrypt/pwdbased.h>
#include <wolfssl/wolfcrypt/chacha20_poly1305.h>
#include <wolfssl/wolfcrypt/sm3.h>
#include <wolfssl/wolfcrypt/sm4.h>

static uint8_t pt_buf[1024];
static uint8_t ct_sw[1024];
static uint8_t ct_hw[1024];
static uint8_t dec_buf[1024];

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

static void put_str(const char *s)
{
    while (*s) {
        *(volatile uint32_t *)0x10000004u = (uint32_t)(uint8_t)*s++;
    }
}

static int report_test(const char *name, int pass)
{
    put_str("TEST ");
    put_str(name);
    put_str(pass ? " PASS\n" : " FAIL\n");
    return pass ? 0 : 1;
}

static void fill_pattern(uint8_t *dst, size_t len, uint8_t seed)
{
    for (size_t i = 0; i < len; i++) {
        dst[i] = (uint8_t)((i * 37u + seed) & 0xFFu);
    }
}

static int test_aes_cbc(const char *name, const uint8_t *key, size_t key_len,
                        const uint8_t *iv, const uint8_t *pt,
                        const uint8_t *expected_ct, size_t len)
{
    Aes aes;
    uint8_t out[64], dec[64];

    if (wc_AesInit(&aes, NULL, RV32_CRYPTO_DEVID) != 0) return report_test(name, 0);
    if (wc_AesSetKey(&aes, key, (word32)key_len, iv, AES_ENCRYPTION) != 0) return report_test(name, 0);
    if (wc_AesCbcEncrypt(&aes, out, pt, (word32)len) != 0) return report_test(name, 0);
    wc_AesFree(&aes);

    if (memcmp(out, expected_ct, len) != 0) return report_test(name, 0);

    if (wc_AesInit(&aes, NULL, RV32_CRYPTO_DEVID) != 0) return report_test(name, 0);
    if (wc_AesSetKey(&aes, key, (word32)key_len, iv, AES_DECRYPTION) != 0) return report_test(name, 0);
    if (wc_AesCbcDecrypt(&aes, dec, out, (word32)len) != 0) return report_test(name, 0);
    wc_AesFree(&aes);

    return report_test(name, memcmp(dec, pt, len) == 0);
}

static int test_aes_ctr_sw_vs_hw(void)
{
    static const size_t LENS[] = { 1, 15, 16, 17, 64, 257 };
    Aes sw, hw;
    int ok = 1;

    for (size_t i = 0; i < sizeof(LENS) / sizeof(LENS[0]); i++) {
        size_t len = LENS[i];
        fill_pattern(pt_buf, len, (uint8_t)(i + 5u));

        wc_AesInit(&sw, NULL, INVALID_DEVID);
        wc_AesInit(&hw, NULL, RV32_CRYPTO_DEVID);
        wc_AesSetKeyDirect(&sw, KEY32, 16, IV16, AES_ENCRYPTION);
        wc_AesSetKeyDirect(&hw, KEY32, 16, IV16, AES_ENCRYPTION);

        /* Split into two calls to exercise partial-block buffering */
        size_t p1 = len / 3u;
        size_t p2 = len - p1;
        if (wc_AesCtrEncrypt(&sw, ct_sw, pt_buf, (word32)p1) != 0 ||
            wc_AesCtrEncrypt(&sw, ct_sw + p1, pt_buf + p1, (word32)p2) != 0 ||
            wc_AesCtrEncrypt(&hw, ct_hw, pt_buf, (word32)p1) != 0 ||
            wc_AesCtrEncrypt(&hw, ct_hw + p1, pt_buf + p1, (word32)p2) != 0 ||
            memcmp(ct_sw, ct_hw, len) != 0) {
            ok = 0;
        }
        wc_AesFree(&sw);
        wc_AesFree(&hw);
    }
    return report_test("aes-ctr-sw-vs-hw", ok);
}

static int test_aes_gcm(void)
{
    Aes aes;
    uint8_t out[64], dec[64], tag[16];
    int ok = 1;

    /* NIST SP 800-38D Test Case 4 (AES-128-GCM) */
    if (wc_AesInit(&aes, NULL, RV32_CRYPTO_DEVID) != 0 ||
        wc_AesGcmSetKey(&aes, KAT_GCM128_KEY, 16) != 0 ||
        wc_AesGcmEncrypt(&aes, out, KAT_GCM128_PT, sizeof(KAT_GCM128_PT),
                         KAT_GCM128_IV, sizeof(KAT_GCM128_IV),
                         tag, 16, KAT_GCM128_AAD, sizeof(KAT_GCM128_AAD)) != 0 ||
        memcmp(out, KAT_GCM128_CT, sizeof(KAT_GCM128_CT)) != 0 ||
        memcmp(tag, KAT_GCM128_TAG, 16) != 0) {
        ok = 0;
    }

    if (ok && (wc_AesGcmDecrypt(&aes, dec, out, sizeof(KAT_GCM128_PT),
                                KAT_GCM128_IV, sizeof(KAT_GCM128_IV),
                                tag, 16, KAT_GCM128_AAD, sizeof(KAT_GCM128_AAD)) != 0 ||
               memcmp(dec, KAT_GCM128_PT, sizeof(KAT_GCM128_PT)) != 0)) {
        ok = 0;
    }

    /* Tampered tag must fail */
    tag[0] ^= 0x01u;
    if (ok && wc_AesGcmDecrypt(&aes, dec, out, sizeof(KAT_GCM128_PT),
                               KAT_GCM128_IV, sizeof(KAT_GCM128_IV),
                               tag, 16, KAT_GCM128_AAD, sizeof(KAT_GCM128_AAD)) == 0) {
        ok = 0;
    }
    wc_AesFree(&aes);
    return report_test("aes128-gcm-kat", ok);
}

static int test_aes_ccm_sw_vs_hw(void)
{
    Aes sw, hw;
    uint8_t tag_sw[16], tag_hw[16];
    int ok = 1;

    fill_pattern(pt_buf, 113, 0x21u);
    wc_AesInit(&sw, NULL, INVALID_DEVID);
    wc_AesInit(&hw, NULL, RV32_CRYPTO_DEVID);
    wc_AesCcmSetKey(&sw, KEY32, 16);
    wc_AesCcmSetKey(&hw, KEY32, 16);

    if (wc_AesCcmEncrypt(&sw, ct_sw, pt_buf, 113, IV16, 12, tag_sw, 16, AAD16, sizeof(AAD16)) != 0 ||
        wc_AesCcmEncrypt(&hw, ct_hw, pt_buf, 113, IV16, 12, tag_hw, 16, AAD16, sizeof(AAD16)) != 0 ||
        memcmp(ct_sw, ct_hw, 113) != 0 ||
        memcmp(tag_sw, tag_hw, 16) != 0) {
        ok = 0;
    }
    if (ok && (wc_AesCcmDecrypt(&hw, dec_buf, ct_hw, 113, IV16, 12, tag_hw, 16, AAD16, sizeof(AAD16)) != 0 ||
               memcmp(dec_buf, pt_buf, 113) != 0)) {
        ok = 0;
    }
    tag_hw[15] ^= 0x80u;
    if (ok && wc_AesCcmDecrypt(&hw, dec_buf, ct_hw, 113, IV16, 12, tag_hw, 16, AAD16, sizeof(AAD16)) == 0) {
        ok = 0;
    }
    wc_AesFree(&sw);
    wc_AesFree(&hw);
    return report_test("aes128-ccm-sw-vs-hw", ok);
}

static int test_aes_ecb_sw_vs_hw(void)
{
    Aes sw, hw;
    int ok = 1;
    fill_pattern(pt_buf, 128, 0x44u);

    rv32_wolfcrypt_cb_unregister();
    wc_AesInit(&sw, NULL, INVALID_DEVID);
    wc_AesSetKey(&sw, KEY32, 16, NULL, AES_ENCRYPTION);
    if (wc_AesEcbEncrypt(&sw, ct_sw, pt_buf, 128) != 0) ok = 0;
    wc_AesFree(&sw);
    rv32_wolfcrypt_cb_register();

    wc_AesInit(&hw, NULL, RV32_CRYPTO_DEVID);
    wc_AesSetKey(&hw, KEY32, 16, NULL, AES_ENCRYPTION);
    if (wc_AesEcbEncrypt(&hw, ct_hw, pt_buf, 128) != 0 ||
        memcmp(ct_sw, ct_hw, 128) != 0) {
        ok = 0;
    }
    wc_AesFree(&hw);

    wc_AesInit(&hw, NULL, RV32_CRYPTO_DEVID);
    wc_AesSetKey(&hw, KEY32, 16, NULL, AES_DECRYPTION);
    if (ok && (wc_AesEcbDecrypt(&hw, dec_buf, ct_hw, 128) != 0 ||
               memcmp(dec_buf, pt_buf, 128) != 0)) {
        ok = 0;
    }
    wc_AesFree(&hw);
    return report_test("aes128-ecb-sw-vs-hw", ok);
}

static int test_sha256_kat_and_cross(void)
{
    wc_Sha256 sw, hw;
    uint8_t d_sw[32], d_hw[32];
    int ok = 1;

    wc_InitSha256_ex(&hw, NULL, RV32_CRYPTO_DEVID);
    wc_Sha256Update(&hw, (const byte *)"abc", 3);
    wc_Sha256Final(&hw, d_hw);
    if (memcmp(d_hw, KAT_SHA256_ABC, 32) != 0) ok = 0;

    fill_pattern(pt_buf, 300, 0x73u);
    wc_InitSha256_ex(&sw, NULL, INVALID_DEVID);
    wc_Sha256Update(&sw, pt_buf, 17);
    wc_Sha256Update(&sw, pt_buf + 17, 128);
    wc_Sha256Update(&sw, pt_buf + 145, 155);
    wc_Sha256Final(&sw, d_sw);

    wc_Sha256Update(&hw, pt_buf, 17);
    wc_Sha256Update(&hw, pt_buf + 17, 128);
    wc_Sha256Update(&hw, pt_buf + 145, 155);
    wc_Sha256Final(&hw, d_hw);

    if (memcmp(d_sw, d_hw, 32) != 0) ok = 0;
    wc_Sha256Free(&sw);
    wc_Sha256Free(&hw);
    return report_test("sha256-kat-cross", ok);
}

static int test_sha512_kat_and_cross(void)
{
    wc_Sha512 sw, hw;
    uint8_t d_sw[64], d_hw[64];
    int ok = 1;

    wc_InitSha512_ex(&hw, NULL, RV32_CRYPTO_DEVID);
    wc_Sha512Update(&hw, (const byte *)"abc", 3);
    wc_Sha512Final(&hw, d_hw);
    if (memcmp(d_hw, KAT_SHA512_ABC, 64) != 0) ok = 0;

    fill_pattern(pt_buf, 400, 0x91u);
    wc_InitSha512_ex(&sw, NULL, INVALID_DEVID);
    wc_Sha512Update(&sw, pt_buf, 33);
    wc_Sha512Update(&sw, pt_buf + 33, 256);
    wc_Sha512Update(&sw, pt_buf + 289, 111);
    wc_Sha512Final(&sw, d_sw);

    wc_Sha512Update(&hw, pt_buf, 33);
    wc_Sha512Update(&hw, pt_buf + 33, 256);
    wc_Sha512Update(&hw, pt_buf + 289, 111);
    wc_Sha512Final(&hw, d_hw);

    if (memcmp(d_sw, d_hw, 64) != 0) ok = 0;
    wc_Sha512Free(&sw);
    wc_Sha512Free(&hw);
    return report_test("sha512-kat-cross", ok);
}

static int test_chacha20_poly1305(void)
{
    uint8_t out[128], dec[128], tag[16];
    int ok = 1;

    /* RFC 8439 Section 2.8.2 */
    if (wc_ChaCha20Poly1305_Encrypt(KAT_CHACHA_KEY, KAT_CHACHA_IV,
                                    KAT_CHACHA_AAD, sizeof(KAT_CHACHA_AAD),
                                    KAT_CHACHA_PT, sizeof(KAT_CHACHA_PT),
                                    out, tag) != 0 ||
        memcmp(out, KAT_CHACHA_CT, sizeof(KAT_CHACHA_CT)) != 0 ||
        memcmp(tag, KAT_CHACHA_TAG, 16) != 0) {
        ok = 0;
    }

    if (ok && (wc_ChaCha20Poly1305_Decrypt(KAT_CHACHA_KEY, KAT_CHACHA_IV,
                                           KAT_CHACHA_AAD, sizeof(KAT_CHACHA_AAD),
                                           out, sizeof(KAT_CHACHA_CT),
                                           tag, dec) != 0 ||
               memcmp(dec, KAT_CHACHA_PT, sizeof(KAT_CHACHA_PT)) != 0)) {
        ok = 0;
    }

    tag[7] ^= 0x04u;
    if (ok && wc_ChaCha20Poly1305_Decrypt(KAT_CHACHA_KEY, KAT_CHACHA_IV,
                                          KAT_CHACHA_AAD, sizeof(KAT_CHACHA_AAD),
                                          out, sizeof(KAT_CHACHA_CT),
                                          tag, dec) == 0) {
        ok = 0;
    }
    return report_test("chacha20-poly1305-kat", ok);
}

static int test_sm3_kat_and_cross(void)
{
    /* GB/T 32905-2016: SM3("abc") */
    static const uint8_t SM3_ABC[32] = {
        0x66,0xc7,0xf0,0xf4,0x62,0xee,0xed,0xd9,0xd1,0xf2,0xd4,0x6b,0xdc,0x10,0xe4,0xe2,
        0x41,0x67,0xc4,0x87,0x5c,0xf2,0xf7,0xa2,0x29,0x7d,0xa0,0x2b,0x8f,0x4b,0xa8,0xe0
    };
    wc_Sm3 sw, hw;
    uint8_t d_sw[32], d_hw[32];
    int ok = 1;

    wc_InitSm3(&hw, NULL, RV32_CRYPTO_DEVID);
    wc_Sm3Update(&hw, (const byte *)"abc", 3);
    wc_Sm3Final(&hw, d_hw);
    if (memcmp(d_hw, SM3_ABC, 32) != 0) ok = 0;

    fill_pattern(pt_buf, 317, 0x55u);
    /* Temporarily unregister to test explicit SW path cleanly */
    rv32_wolfcrypt_cb_unregister();
    wc_InitSm3(&sw, NULL, INVALID_DEVID);
    wc_Sm3Update(&sw, pt_buf, 19);
    wc_Sm3Update(&sw, pt_buf + 19, 128);
    wc_Sm3Update(&sw, pt_buf + 147, 170);
    wc_Sm3Final(&sw, d_sw);
    rv32_wolfcrypt_cb_register();

    wc_Sm3Update(&hw, pt_buf, 19);
    wc_Sm3Update(&hw, pt_buf + 19, 128);
    wc_Sm3Update(&hw, pt_buf + 147, 170);
    wc_Sm3Final(&hw, d_hw);

    if (memcmp(d_sw, d_hw, 32) != 0) ok = 0;
    wc_Sm3Free(&sw);
    wc_Sm3Free(&hw);
    return report_test("sm3-kat-cross", ok);
}

static int test_sm4_kat_and_modes(void)
{
    /* GB/T 32907-2016 Example 1 */
    static const uint8_t SM4_K[16] = {
        0x01,0x23,0x45,0x67,0x89,0xab,0xcd,0xef,0xfe,0xdc,0xba,0x98,0x76,0x54,0x32,0x10
    };
    static const uint8_t SM4_CT[16] = {
        0x68,0x1e,0xdf,0x34,0xd2,0x06,0x96,0x5e,0x86,0xb3,0xe9,0x4f,0x53,0x6e,0x42,0x46
    };
    wc_Sm4 sw, hw;
    uint8_t blk[16], tag_sw[16], tag_hw[16];
    int ok = 1;

    /* ECB KAT */
    wc_Sm4Init(&hw, NULL, RV32_CRYPTO_DEVID);
    wc_Sm4SetKey(&hw, SM4_K, 16);
    wc_Sm4EcbEncrypt(&hw, blk, SM4_K, 16);
    if (memcmp(blk, SM4_CT, 16) != 0) ok = 0;
    wc_Sm4EcbDecrypt(&hw, dec_buf, blk, 16);
    if (memcmp(dec_buf, SM4_K, 16) != 0) ok = 0;

    /* CBC, CTR, GCM SW vs HW */
    fill_pattern(pt_buf, 128, 0x62u);

    rv32_wolfcrypt_cb_unregister();
    wc_Sm4Init(&sw, NULL, INVALID_DEVID);
    wc_Sm4SetKey(&sw, SM4_K, 16);
    wc_Sm4SetIV(&sw, IV16);
    wc_Sm4CbcEncrypt(&sw, ct_sw, pt_buf, 128);
    rv32_wolfcrypt_cb_register();

    wc_Sm4SetIV(&hw, IV16);
    wc_Sm4CbcEncrypt(&hw, ct_hw, pt_buf, 128);
    if (memcmp(ct_sw, ct_hw, 128) != 0) ok = 0;
    wc_Sm4SetIV(&hw, IV16);
    wc_Sm4CbcDecrypt(&hw, dec_buf, ct_hw, 128);
    if (memcmp(dec_buf, pt_buf, 128) != 0) ok = 0;

    /* CTR */
    rv32_wolfcrypt_cb_unregister();
    wc_Sm4SetIV(&sw, IV16);
    wc_Sm4CtrEncrypt(&sw, ct_sw, pt_buf, 115);
    rv32_wolfcrypt_cb_register();

    wc_Sm4SetIV(&hw, IV16);
    wc_Sm4CtrEncrypt(&hw, ct_hw, pt_buf, 115);
    if (memcmp(ct_sw, ct_hw, 115) != 0) ok = 0;

    /* GCM */
    rv32_wolfcrypt_cb_unregister();
    wc_Sm4GcmEncrypt(&sw, ct_sw, pt_buf, 115, IV16, 12, tag_sw, 16, AAD16, sizeof(AAD16));
    rv32_wolfcrypt_cb_register();

    wc_Sm4GcmEncrypt(&hw, ct_hw, pt_buf, 115, IV16, 12, tag_hw, 16, AAD16, sizeof(AAD16));
    if (memcmp(ct_sw, ct_hw, 115) != 0 || memcmp(tag_sw, tag_hw, 16) != 0) ok = 0;
    if (wc_Sm4GcmDecrypt(&hw, dec_buf, ct_hw, 115, IV16, 12, tag_hw, 16, AAD16, sizeof(AAD16)) != 0 ||
        memcmp(dec_buf, pt_buf, 115) != 0) ok = 0;
    tag_hw[0] ^= 0x01u;
    if (wc_Sm4GcmDecrypt(&hw, dec_buf, ct_hw, 115, IV16, 12, tag_hw, 16, AAD16, sizeof(AAD16)) == 0) ok = 0;

    wc_Sm4Free(&sw);
    wc_Sm4Free(&hw);
    return report_test("sm4-kat-cbc-ctr-gcm", ok);
}

static int test_sm4_sw_fallback(void)
{
    /* Regression: valid-looking unregistered devId triggers CRYPTOCB_UNAVAILABLE
     * and must lazily initialize the software key schedule for all SM4 modes. */
    static const uint8_t SM4_K[16] = {
        0x01,0x23,0x45,0x67,0x89,0xab,0xcd,0xef,0xfe,0xdc,0xba,0x98,0x76,0x54,0x32,0x10
    };
    static const uint8_t SM4_CT[16] = {
        0x68,0x1e,0xdf,0x34,0xd2,0x06,0x96,0x5e,0x86,0xb3,0xe9,0x4f,0x53,0x6e,0x42,0x46
    };
    const int UNREGISTERED_DEVID = RV32_CRYPTO_DEVID + 99;
    wc_Sm4 fb, hw;
    uint8_t blk[16], tag_fb[16], tag_hw[16];
    int ok = 1;

    wc_Sm4Init(&fb, NULL, UNREGISTERED_DEVID);
    wc_Sm4SetKey(&fb, SM4_K, 16);
    if (wc_Sm4EcbEncrypt(&fb, blk, SM4_K, 16) != 0 ||
        memcmp(blk, SM4_CT, 16) != 0 ||
        wc_Sm4EcbDecrypt(&fb, dec_buf, blk, 16) != 0 ||
        memcmp(dec_buf, SM4_K, 16) != 0) {
        ok = 0;
    }

    fill_pattern(pt_buf, 64, 0x37u);
    wc_Sm4Init(&hw, NULL, RV32_CRYPTO_DEVID);
    wc_Sm4SetKey(&hw, SM4_K, 16);

    wc_Sm4SetIV(&fb, IV16);
    wc_Sm4SetIV(&hw, IV16);
    if (wc_Sm4CbcEncrypt(&fb, ct_sw, pt_buf, 64) != 0 ||
        wc_Sm4CbcEncrypt(&hw, ct_hw, pt_buf, 64) != 0 ||
        memcmp(ct_sw, ct_hw, 64) != 0) {
        ok = 0;
    }

    wc_Sm4SetIV(&fb, IV16);
    wc_Sm4SetIV(&hw, IV16);
    if (wc_Sm4CtrEncrypt(&fb, ct_sw, pt_buf, 53) != 0 ||
        wc_Sm4CtrEncrypt(&hw, ct_hw, pt_buf, 53) != 0 ||
        memcmp(ct_sw, ct_hw, 53) != 0) {
        ok = 0;
    }

    if (wc_Sm4GcmEncrypt(&fb, ct_sw, pt_buf, 53, IV16, 12, tag_fb, 16, AAD16, sizeof(AAD16)) != 0 ||
        wc_Sm4GcmEncrypt(&hw, ct_hw, pt_buf, 53, IV16, 12, tag_hw, 16, AAD16, sizeof(AAD16)) != 0 ||
        memcmp(ct_sw, ct_hw, 53) != 0 ||
        memcmp(tag_fb, tag_hw, 16) != 0 ||
        wc_Sm4GcmDecrypt(&fb, dec_buf, ct_hw, 53, IV16, 12, tag_hw, 16, AAD16, sizeof(AAD16)) != 0 ||
        memcmp(dec_buf, pt_buf, 53) != 0) {
        ok = 0;
    }

    /* Keep the same context while switching the owner of its round keys. */
    if (wc_Sm4EcbDecrypt(&hw, dec_buf, SM4_CT, sizeof(SM4_CT)) != 0 ||
        memcmp(dec_buf, SM4_K, sizeof(SM4_K)) != 0) {
        ok = 0;
    }
    for (unsigned i = 0; i < 2; i++) {
        rv32_wolfcrypt_cb_unregister();
        if (wc_Sm4EcbDecrypt(&hw, dec_buf, SM4_CT, sizeof(SM4_CT)) != 0 ||
            memcmp(dec_buf, SM4_K, sizeof(SM4_K)) != 0) {
            ok = 0;
        }
        if (rv32_wolfcrypt_cb_register() != 0 ||
            wc_Sm4EcbDecrypt(&hw, dec_buf, SM4_CT, sizeof(SM4_CT)) != 0 ||
            memcmp(dec_buf, SM4_K, sizeof(SM4_K)) != 0) {
            ok = 0;
        }
    }

    wc_Sm4Free(&fb);
    wc_Sm4Free(&hw);
    return report_test("sm4-sw-fallback", ok);
}

static int test_hmac_kdf_cmac(void)
{
    Hmac hmac;
    Cmac cmac;
    uint8_t mac[32], dk[32], okm[32];
    word32 mac_sz = sizeof(mac);
    int ok = 1;

    if (wc_HmacInit(&hmac, NULL, RV32_CRYPTO_DEVID) != 0 ||
        wc_HmacSetKey(&hmac, WC_SM3, KEY32, 32) != 0 ||
        wc_HmacUpdate(&hmac, (const byte *)"abc", 3) != 0 ||
        wc_HmacFinal(&hmac, mac) != 0) {
        ok = 0;
    }
    wc_HmacFree(&hmac);

    if (wc_PBKDF2(dk, (const byte *)"password", 8, (const byte *)"salt", 4,
                  1, 20, WC_SHA256) != 0) {
        ok = 0;
    }
    /* RFC 6070 / PBKDF2-HMAC-SHA256 (c=1, "password", "salt", dkLen=20) */
    static const uint8_t PBKDF2_EXP[20] = {
        0x12,0x0f,0xb6,0xcf,0xfc,0xf8,0xb3,0x2c,0x43,0xe7,
        0x22,0x52,0x56,0xc4,0xf8,0x37,0xa8,0x65,0x48,0xc9
    };
    if (memcmp(dk, PBKDF2_EXP, 20) != 0) ok = 0;

    if (wc_HKDF(WC_SHA256, KEY32, 32, IV16, 16, AAD16, 16, okm, 32) != 0) {
        ok = 0;
    }

    mac_sz = 16;
    if (wc_AesCmacGenerate_ex(&cmac, mac, &mac_sz, (const byte *)"abc", 3,
                              KEY32, 16, NULL, RV32_CRYPTO_DEVID) != 0 ||
        mac_sz != 16) {
        ok = 0;
    }

    return report_test("hmac-sm3-pbkdf2-hkdf-cmac", ok);
}

int main(void)
{
    int failed = 0;

    if (wolfssl_baremetal_init(1) != 0) {
        return 1;
    }

    failed |= test_aes_cbc("aes128-cbc-kat", KAT_AES128_KEY, 16, KAT_AES_CBC_IV,
                           KAT_AES_CBC_PT, KAT_AES128_CBC_CT, sizeof(KAT_AES_CBC_PT));
    failed |= test_aes_cbc("aes192-cbc-kat", KAT_AES192_KEY, 24, KAT_AES_CBC_IV,
                           KAT_AES_CBC_PT, KAT_AES192_CBC_CT, sizeof(KAT_AES_CBC_PT));
    failed |= test_aes_cbc("aes256-cbc-kat", KAT_AES256_KEY, 32, KAT_AES_CBC_IV,
                           KAT_AES_CBC_PT, KAT_AES256_CBC_CT, sizeof(KAT_AES_CBC_PT));
    failed |= test_aes_ctr_sw_vs_hw();
    failed |= test_aes_gcm();
    failed |= test_aes_ccm_sw_vs_hw();
    failed |= test_aes_ecb_sw_vs_hw();
    failed |= test_sha256_kat_and_cross();
    failed |= test_sha512_kat_and_cross();
    failed |= test_chacha20_poly1305();
    failed |= test_sm3_kat_and_cross();
    failed |= test_sm4_kat_and_modes();
    failed |= test_sm4_sw_fallback();
    failed |= test_hmac_kdf_cmac();

    return failed;
}
