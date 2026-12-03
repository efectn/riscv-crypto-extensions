#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "bench.h"
#include "wolfssl_baremetal.h"

#include <wolfssl/wolfcrypt/aes.h>
#include <wolfssl/wolfcrypt/sha256.h>
#include <wolfssl/wolfcrypt/sha512.h>
#include <wolfssl/wolfcrypt/hmac.h>
#include <wolfssl/wolfcrypt/cmac.h>
#include <wolfssl/wolfcrypt/pwdbased.h>
#include <wolfssl/wolfcrypt/chacha.h>
#include <wolfssl/wolfcrypt/chacha20_poly1305.h>
#include <wolfssl/wolfcrypt/random.h>
#include <wolfssl/wolfcrypt/ed25519.h>
#include <wolfssl/wolfcrypt/sm3.h>
#include <wolfssl/wolfcrypt/sm4.h>

static uint8_t in_buf[1024];
static uint8_t out_buf[1024 + 32];
static const size_t SIZES[] = { 64, 1024 };

static Aes    g_aes;
static XtsAes g_xts;
static wc_Sm4 g_sm4;
static WC_RNG g_rng;
static ed25519_key g_ed;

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

static int bench_aes_cbc(const char *name, size_t key_len, int encrypt)
{
    int failed = 0;
    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        size_t len = SIZES[i];
        reset_buf(len);

        counters s = bench_start();
        int ret = wc_AesInit(&g_aes, NULL, INVALID_DEVID);
        if (ret == 0) {
            ret = wc_AesSetKey(&g_aes, KEY32, (word32)key_len, IV16,
                               encrypt ? AES_ENCRYPTION : AES_DECRYPTION);
        }
        if (ret == 0) {
            ret = encrypt
                ? wc_AesCbcEncrypt(&g_aes, out_buf, in_buf, (word32)len)
                : wc_AesCbcDecrypt(&g_aes, out_buf, in_buf, (word32)len);
        }
        counters c = bench_stop(s);
        wc_AesFree(&g_aes);
        failed |= report_status(name, len, c, ret == 0);
    }
    return failed;
}

static int bench_aes_ctr(const char *name, size_t key_len)
{
    int failed = 0;
    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        size_t len = SIZES[i];
        reset_buf(len);

        counters s = bench_start();
        int ret = wc_AesInit(&g_aes, NULL, INVALID_DEVID);
        if (ret == 0) {
            ret = wc_AesSetKeyDirect(&g_aes, KEY32, (word32)key_len, IV16, AES_ENCRYPTION);
        }
        if (ret == 0) {
            ret = wc_AesCtrEncrypt(&g_aes, out_buf, in_buf, (word32)len);
        }
        counters c = bench_stop(s);
        wc_AesFree(&g_aes);
        failed |= report_status(name, len, c, ret == 0);
    }
    return failed;
}

static int bench_aes_gcm(const char *name, size_t key_len)
{
    int failed = 0;
    uint8_t tag[16];
    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        size_t len = SIZES[i];
        reset_buf(len);

        counters s = bench_start();
        int ret = wc_AesInit(&g_aes, NULL, INVALID_DEVID);
        if (ret == 0) {
            ret = wc_AesGcmSetKey(&g_aes, KEY32, (word32)key_len);
        }
        if (ret == 0) {
            ret = wc_AesGcmEncrypt(&g_aes, out_buf, in_buf, (word32)len,
                                   IV16, 12, tag, 16, AAD16, sizeof(AAD16));
        }
        counters c = bench_stop(s);
        wc_AesFree(&g_aes);
        failed |= report_status(name, len, c, ret == 0);
    }
    return failed;
}

static int bench_aes_ccm(const char *name, size_t key_len)
{
    int failed = 0;
    uint8_t tag[16];
    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        size_t len = SIZES[i];
        reset_buf(len);

        counters s = bench_start();
        int ret = wc_AesInit(&g_aes, NULL, INVALID_DEVID);
        if (ret == 0) {
            ret = wc_AesCcmSetKey(&g_aes, KEY32, (word32)key_len);
        }
        if (ret == 0) {
            ret = wc_AesCcmEncrypt(&g_aes, out_buf, in_buf, (word32)len,
                                   IV16, 12, tag, 16, AAD16, sizeof(AAD16));
        }
        counters c = bench_stop(s);
        wc_AesFree(&g_aes);
        failed |= report_status(name, len, c, ret == 0);
    }
    return failed;
}

static int bench_aes_ecb(const char *name, size_t key_len)
{
    int failed = 0;
    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        size_t len = SIZES[i];
        reset_buf(len);

        counters s = bench_start();
        int ret = wc_AesInit(&g_aes, NULL, INVALID_DEVID);
        if (ret == 0) {
            ret = wc_AesSetKey(&g_aes, KEY32, (word32)key_len, NULL, AES_ENCRYPTION);
        }
        if (ret == 0) {
            ret = wc_AesEcbEncrypt(&g_aes, out_buf, in_buf, (word32)len);
        }
        counters c = bench_stop(s);
        wc_AesFree(&g_aes);
        failed |= report_status(name, len, c, ret == 0);
    }
    return failed;
}

static int bench_sha256(void)
{
    int failed = 0;
    uint8_t digest[32];
    wc_Sha256 sha;
    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        size_t len = SIZES[i];
        reset_buf(len);

        counters s = bench_start();
        int ret = wc_InitSha256(&sha);
        if (ret == 0) ret = wc_Sha256Update(&sha, in_buf, (word32)len);
        if (ret == 0) ret = wc_Sha256Final(&sha, digest);
        counters c = bench_stop(s);
        wc_Sha256Free(&sha);
        failed |= report_status("sha256", len, c, ret == 0);
    }
    return failed;
}

static int bench_sha512(void)
{
    int failed = 0;
    uint8_t digest[64];
    wc_Sha512 sha;
    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        size_t len = SIZES[i];
        reset_buf(len);

        counters s = bench_start();
        int ret = wc_InitSha512(&sha);
        if (ret == 0) ret = wc_Sha512Update(&sha, in_buf, (word32)len);
        if (ret == 0) ret = wc_Sha512Final(&sha, digest);
        counters c = bench_stop(s);
        wc_Sha512Free(&sha);
        failed |= report_status("sha512", len, c, ret == 0);
    }
    return failed;
}

static int bench_sm3(void)
{
    int failed = 0;
    uint8_t digest[32];
    wc_Sm3 sm3;
    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        size_t len = SIZES[i];
        reset_buf(len);

        counters s = bench_start();
        int ret = wc_InitSm3(&sm3, NULL, INVALID_DEVID);
        if (ret == 0) ret = wc_Sm3Update(&sm3, in_buf, (word32)len);
        if (ret == 0) ret = wc_Sm3Final(&sm3, digest);
        counters c = bench_stop(s);
        wc_Sm3Free(&sm3);
        failed |= report_status("sm3", len, c, ret == 0);
    }
    return failed;
}

static int bench_hmac(const char *name, int type)
{
    int failed = 0;
    uint8_t mac[64];
    Hmac hmac;
    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        size_t len = SIZES[i];
        reset_buf(len);

        counters s = bench_start();
        int ret = wc_HmacInit(&hmac, NULL, INVALID_DEVID);
        if (ret == 0) ret = wc_HmacSetKey(&hmac, type, KEY32, 32);
        if (ret == 0) ret = wc_HmacUpdate(&hmac, in_buf, (word32)len);
        if (ret == 0) ret = wc_HmacFinal(&hmac, mac);
        counters c = bench_stop(s);
        wc_HmacFree(&hmac);
        failed |= report_status(name, len, c, ret == 0);
    }
    return failed;
}

static int bench_cmac(void)
{
    int failed = 0;
    uint8_t mac[16];
    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        size_t len = SIZES[i];
        word32 mac_sz = sizeof(mac);
        reset_buf(len);

        counters s = bench_start();
        int ret = wc_AesCmacGenerate(mac, &mac_sz, in_buf, (word32)len, KEY32, 16);
        counters c = bench_stop(s);
        failed |= report_status("aes128-cmac", len, c, ret == 0 && mac_sz == 16);
    }
    return failed;
}

static int bench_hkdf_pbkdf2(void)
{
    int failed = 0;
    uint8_t okm[64];
    uint8_t dk[32];

    counters s = bench_start();
    int ret = wc_HKDF(WC_SHA256, KEY32, 32, IV16, 16, AAD16, 16, okm, sizeof(okm));
    counters c = bench_stop(s);
    failed |= report_status("hkdf-sha256", sizeof(okm), c, ret == 0);

    s = bench_start();
    ret = wc_PBKDF2(dk, KEY32, 32, IV16, 16, 64, sizeof(dk), WC_SHA256);
    c = bench_stop(s);
    failed |= report_status("pbkdf2-sha256", sizeof(dk), c, ret == 0);

    return failed;
}

static int bench_hash_drbg(void)
{
    int failed = 0;
    if (wc_InitRng(&g_rng) != 0) {
        return 1;
    }
    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        size_t len = SIZES[i];
        counters s = bench_start();
        int ret = wc_RNG_GenerateBlock(&g_rng, out_buf, (word32)len);
        counters c = bench_stop(s);
        failed |= report_status("hash-drbg-sha256", len, c, ret == 0);
    }
    wc_FreeRng(&g_rng);
    return failed;
}

static int bench_chacha(void)
{
    int failed = 0;
    ChaCha ch;
    uint8_t tag[16];

    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        size_t len = SIZES[i];
        reset_buf(len);

        counters s = bench_start();
        int ret = wc_Chacha_SetKey(&ch, KEY32, 32);
        if (ret == 0) ret = wc_Chacha_SetIV(&ch, IV16, 1);
        if (ret == 0) ret = wc_Chacha_Process(&ch, out_buf, in_buf, (word32)len);
        counters c = bench_stop(s);
        failed |= report_status("chacha20", len, c, ret == 0);
    }

    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        size_t len = SIZES[i];
        reset_buf(len);

        counters s = bench_start();
        int ret = wc_ChaCha20Poly1305_Encrypt(KEY32, IV16, AAD16, sizeof(AAD16),
                                              in_buf, (word32)len, out_buf, tag);
        counters c = bench_stop(s);
        failed |= report_status("chacha20-poly", len, c, ret == 0);
    }
    return failed;
}

static int bench_sm4_modes(void)
{
    int failed = 0;
    uint8_t tag[16];

    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        size_t len = SIZES[i];
        reset_buf(len);

        counters s = bench_start();
        int ret = wc_Sm4Init(&g_sm4, NULL, INVALID_DEVID);
        if (ret == 0) ret = wc_Sm4SetKey(&g_sm4, KEY32, 16);
        if (ret == 0) ret = wc_Sm4SetIV(&g_sm4, IV16);
        if (ret == 0) ret = wc_Sm4CbcEncrypt(&g_sm4, out_buf, in_buf, (word32)len);
        counters c = bench_stop(s);
        wc_Sm4Free(&g_sm4);
        failed |= report_status("sm4-cbcenc", len, c, ret == 0);

        s = bench_start();
        ret = wc_Sm4Init(&g_sm4, NULL, INVALID_DEVID);
        if (ret == 0) ret = wc_Sm4SetKey(&g_sm4, KEY32, 16);
        if (ret == 0) ret = wc_Sm4SetIV(&g_sm4, IV16);
        if (ret == 0) ret = wc_Sm4CbcDecrypt(&g_sm4, out_buf, in_buf, (word32)len);
        c = bench_stop(s);
        wc_Sm4Free(&g_sm4);
        failed |= report_status("sm4-cbcdec", len, c, ret == 0);

        s = bench_start();
        ret = wc_Sm4Init(&g_sm4, NULL, INVALID_DEVID);
        if (ret == 0) ret = wc_Sm4SetKey(&g_sm4, KEY32, 16);
        if (ret == 0) ret = wc_Sm4SetIV(&g_sm4, IV16);
        if (ret == 0) ret = wc_Sm4CtrEncrypt(&g_sm4, out_buf, in_buf, (word32)len);
        c = bench_stop(s);
        wc_Sm4Free(&g_sm4);
        failed |= report_status("sm4-ctr", len, c, ret == 0);

        s = bench_start();
        ret = wc_Sm4Init(&g_sm4, NULL, INVALID_DEVID);
        if (ret == 0) ret = wc_Sm4GcmSetKey(&g_sm4, KEY32, 16);
        if (ret == 0) ret = wc_Sm4GcmEncrypt(&g_sm4, out_buf, in_buf, (word32)len,
                                             IV16, 12, tag, 16, AAD16, sizeof(AAD16));
        c = bench_stop(s);
        wc_Sm4Free(&g_sm4);
        failed |= report_status("sm4-gcm", len, c, ret == 0);
    }
    return failed;
}

static int bench_ed25519(void)
{
    uint8_t sig[ED25519_SIG_SIZE];
    word32 sig_sz = sizeof(sig);
    int stat = 0;

    if (wc_InitRng(&g_rng) != 0 ||
        wc_ed25519_init(&g_ed) != 0 ||
        wc_ed25519_make_key(&g_rng, ED25519_KEY_SIZE, &g_ed) != 0) {
        return 1;
    }

    reset_buf(64);
    counters s = bench_start();
    int ret = wc_ed25519_sign_msg(in_buf, 64, sig, &sig_sz, &g_ed);
    counters c = bench_stop(s);
    int failed = report_status("ed25519-sign", 0, c, ret == 0 && sig_sz == ED25519_SIG_SIZE);

    s = bench_start();
    ret = wc_ed25519_verify_msg(sig, sig_sz, in_buf, 64, &stat, &g_ed);
    c = bench_stop(s);
    failed |= report_status("ed25519-verify", 0, c, ret == 0 && stat == 1);

    wc_ed25519_free(&g_ed);
    wc_FreeRng(&g_rng);
    return failed;
}

int main(void)
{
    int failed = 0;

    bench_init();
#ifdef WOLFSSL_RV32_CRYPTO
    if (wolfssl_baremetal_init(1) != 0) return 1;
#else
    if (wolfssl_baremetal_init(0) != 0) return 1;
#endif

    failed |= bench_aes_cbc("aes128-cbcenc", 16, 1);
    failed |= bench_aes_cbc("aes128-cbcdec", 16, 0);
    failed |= bench_aes_ctr("aes128-ctr",    16);
    failed |= bench_aes_cbc("aes256-cbcenc", 32, 1);
    failed |= bench_aes_cbc("aes256-cbcdec", 32, 0);
    failed |= bench_aes_ctr("aes256-ctr",    32);

    failed |= bench_aes_gcm("aes128-gcm", 16);
    failed |= bench_aes_gcm("aes256-gcm", 32);
    failed |= bench_aes_ccm("aes128-ccm", 16);
    failed |= bench_aes_ccm("aes256-ccm", 32);
    failed |= bench_aes_ecb("aes128-ecb", 16);

    failed |= bench_sha256();
    failed |= bench_sha512();
    failed |= bench_hmac("hmac-sha256", WC_SHA256);
    failed |= bench_hmac("hmac-sha512", WC_SHA512);
    failed |= bench_cmac();
    failed |= bench_hkdf_pbkdf2();
    failed |= bench_hash_drbg();

    failed |= bench_chacha();

    /* ShangMi (Zks) */
    failed |= bench_sm3();
    failed |= bench_hmac("hmac-sm3", WC_SM3);
    failed |= bench_sm4_modes();

    /* Asymmetric with SHA-512 */
    failed |= bench_ed25519();

    return failed;
}
