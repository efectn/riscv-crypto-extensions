#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "bearssl.h"
#include "bearssl_rv32zkn.h"
#include "kat_vectors.h"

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

static uint8_t buf_a[1024];
static uint8_t buf_b[1024];

static void fill_pattern(uint8_t *dst, size_t len, uint8_t seed)
{
    for (size_t i = 0; i < len; i++) {
        dst[i] = (uint8_t)((i * 37u + seed * 13u + 7u) & 0xFFu);
    }
}

static int test_aes_cbc_kat(const char *name,
                            const uint8_t *key, size_t key_len,
                            const uint8_t *expected_ct)
{
    br_aes_rv32zkn_cbcenc_keys enc;
    br_aes_rv32zkn_cbcdec_keys dec;
    uint8_t iv[16];
    uint8_t data[64];
    int ok = 1;

    memcpy(iv, KAT_AES_CBC_IV, 16);
    memcpy(data, KAT_AES_CBC_PT, 64);
    br_aes_rv32zkn_cbcenc_init(&enc, key, key_len);
    br_aes_rv32zkn_cbcenc_run(&enc, iv, data, 64);
    if (memcmp(data, expected_ct, 64) != 0) ok = 0;
    if (memcmp(iv, expected_ct + 48, 16) != 0) ok = 0;

    memcpy(iv, KAT_AES_CBC_IV, 16);
    br_aes_rv32zkn_cbcdec_init(&dec, key, key_len);
    br_aes_rv32zkn_cbcdec_run(&dec, iv, data, 64);
    if (memcmp(data, KAT_AES_CBC_PT, 64) != 0) ok = 0;
    if (memcmp(iv, expected_ct + 48, 16) != 0) ok = 0;

    return report_test(name, ok);
}

static int test_aes_ctr_kat(void)
{
    br_aes_rv32zkn_ctr_keys ctx;
    uint8_t data[64];
    uint32_t cc;
    int ok = 1;

    br_aes_rv32zkn_ctr_init(&ctx, KAT_AES128_KEY, 16);
    memcpy(data, KAT_AES_CBC_PT, 64);
    cc = br_aes_rv32zkn_ctr_run(&ctx, KAT_AES_CTR_IV, KAT_AES_CTR_CC, data, 64);
    if (memcmp(data, KAT_AES128_CTR_CT, 64) != 0) ok = 0;
    if (cc != KAT_AES_CTR_CC + 4u) ok = 0;

    /* Partial block decrypt check (37 bytes) */
    memcpy(data, KAT_AES128_CTR_CT, 37);
    cc = br_aes_rv32zkn_ctr_run(&ctx, KAT_AES_CTR_IV, KAT_AES_CTR_CC, data, 37);
    if (memcmp(data, KAT_AES_CBC_PT, 37) != 0) ok = 0;
    if (cc != KAT_AES_CTR_CC + 3u) ok = 0;

    return report_test("aes128-ctr-kat", ok);
}

static int test_aes_cross(void)
{
    static const size_t key_lens[3] = { 16, 24, 32 };
    int ok = 1;

    for (size_t k = 0; k < 3; k++) {
        uint8_t key[32];
        uint8_t iv_a[16], iv_b[16];
        br_aes_ct_cbcenc_keys sw_enc;
        br_aes_rv32zkn_cbcenc_keys hw_enc;
        br_aes_ct_cbcdec_keys sw_dec;
        br_aes_rv32zkn_cbcdec_keys hw_dec;
        br_aes_ct_ctr_keys sw_ctr;
        br_aes_rv32zkn_ctr_keys hw_ctr;

        fill_pattern(key, key_lens[k], (uint8_t)(k + 1));
        fill_pattern(iv_a, 16, (uint8_t)(k + 10));
        memcpy(iv_b, iv_a, 16);
        fill_pattern(buf_a, 256, (uint8_t)(k + 20));
        memcpy(buf_b, buf_a, 256);

        br_aes_ct_cbcenc_init(&sw_enc, key, key_lens[k]);
        br_aes_rv32zkn_cbcenc_init(&hw_enc, key, key_lens[k]);
        br_aes_ct_cbcenc_run(&sw_enc, iv_a, buf_a, 256);
        br_aes_rv32zkn_cbcenc_run(&hw_enc, iv_b, buf_b, 256);
        if (memcmp(buf_a, buf_b, 256) != 0 || memcmp(iv_a, iv_b, 16) != 0) ok = 0;

        fill_pattern(iv_a, 16, (uint8_t)(k + 10));
        memcpy(iv_b, iv_a, 16);
        br_aes_ct_cbcdec_init(&sw_dec, key, key_lens[k]);
        br_aes_rv32zkn_cbcdec_init(&hw_dec, key, key_lens[k]);
        br_aes_ct_cbcdec_run(&sw_dec, iv_a, buf_a, 256);
        br_aes_rv32zkn_cbcdec_run(&hw_dec, iv_b, buf_b, 256);
        if (memcmp(buf_a, buf_b, 256) != 0 || memcmp(iv_a, iv_b, 16) != 0) ok = 0;

        fill_pattern(buf_a, 257, (uint8_t)(k + 30));
        memcpy(buf_b, buf_a, 257);
        br_aes_ct_ctr_init(&sw_ctr, key, key_lens[k]);
        br_aes_rv32zkn_ctr_init(&hw_ctr, key, key_lens[k]);
        uint32_t c1 = br_aes_ct_ctr_run(&sw_ctr, iv_a, 5, buf_a, 257);
        uint32_t c2 = br_aes_rv32zkn_ctr_run(&hw_ctr, iv_a, 5, buf_b, 257);
        if (c1 != c2 || memcmp(buf_a, buf_b, 257) != 0) ok = 0;
    }

    return report_test("aes-cross-sw", ok);
}

static int test_ghash_cross(void)
{
    static const size_t lens[] = { 0, 1, 13, 16, 31, 64, 257 };
    uint8_t h[16], y_sw[16], y_hw[16];
    int ok = 1;

    fill_pattern(h, 16, 42);
    for (size_t i = 0; i < sizeof(lens) / sizeof(lens[0]); i++) {
        fill_pattern(y_sw, 16, (uint8_t)(i + 3));
        memcpy(y_hw, y_sw, 16);
        fill_pattern(buf_a, lens[i], (uint8_t)(i + 17));
        br_ghash_ctmul32(y_sw, h, buf_a, lens[i]);
        br_ghash_rv32zbkc(y_hw, h, buf_a, lens[i]);
        if (memcmp(y_sw, y_hw, 16) != 0) ok = 0;
    }

    return report_test("ghash-cross-sw", ok);
}

static int test_aes_gcm(void)
{
    br_aes_rv32zkn_ctr_keys ctr;
    br_gcm_context gc;
    uint8_t data[60];
    uint8_t tag[16];
    int ok = 1;

    br_aes_rv32zkn_ctr_init(&ctr, KAT_GCM128_KEY, 16);
    br_gcm_init(&gc, &ctr.vtable, &br_ghash_rv32zbkc);

    /* Encrypt + tag */
    memcpy(data, KAT_GCM128_PT, 60);
    br_gcm_reset(&gc, KAT_GCM128_IV, 12);
    br_gcm_aad_inject(&gc, KAT_GCM128_AAD, 20);
    br_gcm_flip(&gc);
    br_gcm_run(&gc, 1, data, 60);
    br_gcm_get_tag(&gc, tag);
    if (memcmp(data, KAT_GCM128_CT, 60) != 0) ok = 0;
    if (memcmp(tag, KAT_GCM128_TAG, 16) != 0) ok = 0;

    /* Decrypt + verify valid tag */
    br_gcm_reset(&gc, KAT_GCM128_IV, 12);
    br_gcm_aad_inject(&gc, KAT_GCM128_AAD, 20);
    br_gcm_flip(&gc);
    br_gcm_run(&gc, 0, data, 60);
    if (memcmp(data, KAT_GCM128_PT, 60) != 0) ok = 0;
    if (br_gcm_check_tag(&gc, tag) != 1) ok = 0;

    /* Tampered tag must fail on a fresh decrypt pass */
    memcpy(data, KAT_GCM128_CT, 60);
    br_gcm_reset(&gc, KAT_GCM128_IV, 12);
    br_gcm_aad_inject(&gc, KAT_GCM128_AAD, 20);
    br_gcm_flip(&gc);
    br_gcm_run(&gc, 0, data, 60);
    tag[0] ^= 0x01;
    if (br_gcm_check_tag(&gc, tag) != 0) ok = 0;

    return report_test("aes128-gcm-kat", ok);
}

static int test_sha256(void)
{
    br_sha256_context sw, hw;
    uint8_t d_sw[32], d_hw[32];
    int ok = 1;

    br_sha256_rv32zknh_init(&hw);
    br_sha256_rv32zknh_update(&hw, "abc", 3);
    br_sha256_rv32zknh_out(&hw, d_hw);
    if (memcmp(d_hw, KAT_SHA256_ABC, 32) != 0) ok = 0;

    static const size_t lens[] = { 0, 55, 56, 64, 127, 513 };
    for (size_t i = 0; i < sizeof(lens) / sizeof(lens[0]); i++) {
        fill_pattern(buf_a, lens[i], (uint8_t)(i + 5));
        br_sha256_init(&sw);
        br_sha256_update(&sw, buf_a, lens[i]);
        br_sha256_out(&sw, d_sw);

        br_sha256_rv32zknh_init(&hw);
        /* Split update to exercise partial block buffering */
        size_t split = lens[i] / 3;
        br_sha256_rv32zknh_update(&hw, buf_a, split);
        br_sha256_rv32zknh_update(&hw, buf_a + split, lens[i] - split);
        br_sha256_rv32zknh_out(&hw, d_hw);
        if (memcmp(d_sw, d_hw, 32) != 0) ok = 0;
    }

    return report_test("sha256-kat-cross", ok);
}

static int test_sha512(void)
{
    br_sha512_context sw, hw;
    uint8_t d_sw[64], d_hw[64];
    int ok = 1;

    br_sha512_rv32zknh_init(&hw);
    br_sha512_rv32zknh_update(&hw, "abc", 3);
    br_sha512_rv32zknh_out(&hw, d_hw);
    if (memcmp(d_hw, KAT_SHA512_ABC, 64) != 0) ok = 0;

    static const size_t lens[] = { 0, 111, 112, 128, 255, 513 };
    for (size_t i = 0; i < sizeof(lens) / sizeof(lens[0]); i++) {
        fill_pattern(buf_a, lens[i], (uint8_t)(i + 9));
        br_sha512_init(&sw);
        br_sha512_update(&sw, buf_a, lens[i]);
        br_sha512_out(&sw, d_sw);

        br_sha512_rv32zknh_init(&hw);
        size_t split = lens[i] / 3;
        br_sha512_rv32zknh_update(&hw, buf_a, split);
        br_sha512_rv32zknh_update(&hw, buf_a + split, lens[i] - split);
        br_sha512_rv32zknh_out(&hw, d_hw);
        if (memcmp(d_sw, d_hw, 64) != 0) ok = 0;
    }

    return report_test("sha512-kat-cross", ok);
}

static int test_hmac(void)
{
    br_hmac_key_context kc;
    br_hmac_context hc;
    uint8_t out[64];
    int ok = 1;

    br_hmac_key_init(&kc, &br_sha256_rv32zknh_vtable, "Jefe", 4);
    br_hmac_init(&hc, &kc, 0);
    br_hmac_update(&hc, "what do ya want for nothing?", 28);
    br_hmac_out(&hc, out);
    if (memcmp(out, KAT_HMAC_SHA256_TC2, 32) != 0) ok = 0;

    br_hmac_key_init(&kc, &br_sha512_rv32zknh_vtable, "Jefe", 4);
    br_hmac_init(&hc, &kc, 0);
    br_hmac_update(&hc, "what do ya want for nothing?", 28);
    br_hmac_out(&hc, out);
    if (memcmp(out, KAT_HMAC_SHA512_TC2, 64) != 0) ok = 0;

    return report_test("hmac-sha2-kat", ok);
}

static int test_chacha20_poly1305(void)
{
    uint8_t data[114];
    uint8_t tag[16];
    int ok = 1;

    memcpy(data, KAT_CHACHA_PT, 114);
    br_poly1305_ctmul32_run(KAT_CHACHA_KEY, KAT_CHACHA_IV,
                            data, 114, KAT_CHACHA_AAD, 12,
                            tag, &br_chacha20_rv32zbkb_run, 1);
    if (memcmp(data, KAT_CHACHA_CT, 114) != 0) ok = 0;
    if (memcmp(tag, KAT_CHACHA_TAG, 16) != 0) ok = 0;

    /* Decrypt and verify tag */
    uint8_t tag2[16];
    br_poly1305_ctmul32_run(KAT_CHACHA_KEY, KAT_CHACHA_IV,
                            data, 114, KAT_CHACHA_AAD, 12,
                            tag2, &br_chacha20_rv32zbkb_run, 0);
    if (memcmp(data, KAT_CHACHA_PT, 114) != 0) ok = 0;
    if (memcmp(tag2, KAT_CHACHA_TAG, 16) != 0) ok = 0;

    /* Cross-verify raw ChaCha20 against br_chacha20_ct_run */
    fill_pattern(buf_a, 257, 77);
    memcpy(buf_b, buf_a, 257);
    uint32_t c1 = br_chacha20_ct_run(KAT_CHACHA_KEY, KAT_CHACHA_IV, 1, buf_a, 257);
    uint32_t c2 = br_chacha20_rv32zbkb_run(KAT_CHACHA_KEY, KAT_CHACHA_IV, 1, buf_b, 257);
    if (c1 != c2 || memcmp(buf_a, buf_b, 257) != 0) ok = 0;

    return report_test("chacha20-poly1305", ok);
}

int main(void)
{
    int failed = 0;

    failed |= test_aes_cbc_kat("aes128-cbc-kat", KAT_AES128_KEY, 16, KAT_AES128_CBC_CT);
    failed |= test_aes_cbc_kat("aes192-cbc-kat", KAT_AES192_KEY, 24, KAT_AES192_CBC_CT);
    failed |= test_aes_cbc_kat("aes256-cbc-kat", KAT_AES256_KEY, 32, KAT_AES256_CBC_CT);
    failed |= test_aes_ctr_kat();
    failed |= test_aes_cross();
    failed |= test_ghash_cross();
    failed |= test_aes_gcm();
    failed |= test_sha256();
    failed |= test_sha512();
    failed |= test_hmac();
    failed |= test_chacha20_poly1305();

    return failed;
}
