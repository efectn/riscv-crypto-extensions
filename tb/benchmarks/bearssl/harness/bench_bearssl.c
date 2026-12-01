#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "bearssl.h"
#include "bench.h"

#if BEARSSL_BENCH_CRYPTO
#include "bearssl_rv32zkn.h"
#endif

typedef union {
    const br_block_cbcenc_class *vtable;
    br_aes_gen_cbcenc_keys sw;
#if BEARSSL_BENCH_CRYPTO
    br_aes_rv32zkn_cbcenc_keys hw;
#endif
} aes_cbcenc_ctx;

typedef union {
    const br_block_cbcdec_class *vtable;
    br_aes_gen_cbcdec_keys sw;
#if BEARSSL_BENCH_CRYPTO
    br_aes_rv32zkn_cbcdec_keys hw;
#endif
} aes_cbcdec_ctx;

typedef union {
    const br_block_ctr_class *vtable;
    br_aes_gen_ctr_keys sw;
#if BEARSSL_BENCH_CRYPTO
    br_aes_rv32zkn_ctr_keys hw;
#endif
} aes_ctr_ctx;

/* Keep large buffers in .bss (4 KiB stack limit in linker.ld) */
static uint8_t work_buf[1024];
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
        work_buf[i] = (uint8_t)((i * 29u + 11u) & 0xFFu);
    }
}

static int bench_aes_cbcenc(const char *ks_name, const char *run_name,
                            const br_block_cbcenc_class *vt,
                            size_t key_len)
{
    aes_cbcenc_ctx ctx;
    uint8_t iv[16];
    int failed = 0;

    counters s = bench_start();
    vt->init(&ctx.vtable, KEY32, key_len);
    counters c = bench_stop(s);
    failed |= report_status(ks_name, 0, c, 1);

    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        size_t len = SIZES[i];
        reset_buf(len);
        memcpy(iv, IV16, 16);
        s = bench_start();
        vt->run(&ctx.vtable, iv, work_buf, len);
        c = bench_stop(s);
        failed |= report_status(run_name, len, c, 1);
    }
    return failed;
}

static int bench_aes_cbcdec(const char *ks_name, const char *run_name,
                            const br_block_cbcdec_class *vt,
                            size_t key_len)
{
    aes_cbcdec_ctx ctx;
    uint8_t iv[16];
    int failed = 0;

    counters s = bench_start();
    vt->init(&ctx.vtable, KEY32, key_len);
    counters c = bench_stop(s);
    failed |= report_status(ks_name, 0, c, 1);

    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        size_t len = SIZES[i];
        reset_buf(len);
        memcpy(iv, IV16, 16);
        s = bench_start();
        vt->run(&ctx.vtable, iv, work_buf, len);
        c = bench_stop(s);
        failed |= report_status(run_name, len, c, 1);
    }
    return failed;
}

static int bench_aes_ctr(const char *name, const br_block_ctr_class *vt,
                         size_t key_len)
{
    aes_ctr_ctx ctx;
    int failed = 0;

    vt->init(&ctx.vtable, KEY32, key_len);
    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        size_t len = SIZES[i];
        reset_buf(len);
        counters s = bench_start();
        vt->run(&ctx.vtable, IV16, 1, work_buf, len);
        counters c = bench_stop(s);
        failed |= report_status(name, len, c, 1);
    }
    return failed;
}

static int bench_ghash(const char *name, br_ghash gh)
{
    uint8_t y[16];
    int failed = 0;

    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        size_t len = SIZES[i];
        reset_buf(len);
        memset(y, 0, 16);
        counters s = bench_start();
        gh(y, KEY32, work_buf, len);
        counters c = bench_stop(s);
        failed |= report_status(name, len, c, 1);
    }
    return failed;
}

static int bench_aes_gcm(const char *name, const br_block_ctr_class *vt,
                         br_ghash gh, size_t key_len)
{
    aes_ctr_ctx ctx;
    br_gcm_context gc;
    uint8_t tag[16];
    int failed = 0;

    vt->init(&ctx.vtable, KEY32, key_len);
    br_gcm_init(&gc, &ctx.vtable, gh);

    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        size_t len = SIZES[i];
        reset_buf(len);
        counters s = bench_start();
        br_gcm_reset(&gc, IV16, 12);
        br_gcm_aad_inject(&gc, AAD16, sizeof(AAD16));
        br_gcm_flip(&gc);
        br_gcm_run(&gc, 1, work_buf, len);
        br_gcm_get_tag(&gc, tag);
        counters c = bench_stop(s);
        failed |= report_status(name, len, c, 1);
    }
    return failed;
}

static int bench_hash(const char *name, const br_hash_class *vt)
{
    br_hash_compat_context hc;
    uint8_t out[64];
    int failed = 0;

    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        size_t len = SIZES[i];
        reset_buf(len);
        counters s = bench_start();
        vt->init(&hc.vtable);
        vt->update(&hc.vtable, work_buf, len);
        vt->out(&hc.vtable, out);
        counters c = bench_stop(s);
        failed |= report_status(name, len, c, 1);
    }
    return failed;
}

static int bench_hmac(const char *name, const br_hash_class *vt)
{
    br_hmac_key_context kc;
    br_hmac_context hc;
    uint8_t out[64];
    int failed = 0;

    br_hmac_key_init(&kc, vt, KEY32, 32);
    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        size_t len = SIZES[i];
        reset_buf(len);
        counters s = bench_start();
        br_hmac_init(&hc, &kc, 0);
        br_hmac_update(&hc, work_buf, len);
        br_hmac_out(&hc, out);
        counters c = bench_stop(s);
        failed |= report_status(name, len, c, 1);
    }
    return failed;
}

static int bench_chacha20(const char *name, br_chacha20_run ichacha)
{
    int failed = 0;
    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        size_t len = SIZES[i];
        reset_buf(len);
        counters s = bench_start();
        ichacha(KEY32, IV16, 1, work_buf, len);
        counters c = bench_stop(s);
        failed |= report_status(name, len, c, 1);
    }
    return failed;
}

static int bench_chacha20_poly1305(const char *name, br_chacha20_run ichacha)
{
    uint8_t tag[16];
    int failed = 0;
    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        size_t len = SIZES[i];
        reset_buf(len);
        counters s = bench_start();
        br_poly1305_ctmul32_run(KEY32, IV16, work_buf, len,
                                AAD16, sizeof(AAD16), tag, ichacha, 1);
        counters c = bench_stop(s);
        failed |= report_status(name, len, c, 1);
    }
    return failed;
}

int main(void)
{
    int failed = 0;

    bench_init();

#if BEARSSL_BENCH_CRYPTO
    const br_block_cbcenc_class *aes_cbcenc_ct  = &br_aes_rv32zkn_cbcenc_vtable;
    const br_block_cbcdec_class *aes_cbcdec_ct  = &br_aes_rv32zkn_cbcdec_vtable;
    const br_block_ctr_class    *aes_ctr_ct     = &br_aes_rv32zkn_ctr_vtable;
    const br_block_cbcenc_class *aes_cbcenc_big = &br_aes_rv32zkn_cbcenc_vtable;
    const br_block_cbcdec_class *aes_cbcdec_big = &br_aes_rv32zkn_cbcdec_vtable;
    br_ghash ghash_fn                           = &br_ghash_rv32zbkc;
    const br_hash_class *sha256_vt              = &br_sha256_rv32zknh_vtable;
    const br_hash_class *sha512_vt              = &br_sha512_rv32zknh_vtable;
    br_chacha20_run chacha_fn                   = &br_chacha20_rv32zbkb_run;
#else
    const br_block_cbcenc_class *aes_cbcenc_ct  = &br_aes_ct_cbcenc_vtable;
    const br_block_cbcdec_class *aes_cbcdec_ct  = &br_aes_ct_cbcdec_vtable;
    const br_block_ctr_class    *aes_ctr_ct     = &br_aes_ct_ctr_vtable;
    const br_block_cbcenc_class *aes_cbcenc_big = &br_aes_big_cbcenc_vtable;
    const br_block_cbcdec_class *aes_cbcdec_big = &br_aes_big_cbcdec_vtable;
    br_ghash ghash_fn                           = &br_ghash_ctmul32;
    const br_hash_class *sha256_vt              = &br_sha256_vtable;
    const br_hash_class *sha512_vt              = &br_sha512_vtable;
    br_chacha20_run chacha_fn                   = &br_chacha20_ct_run;
#endif

    /* AES-128/192/256 vs constant-time aes_ct */
    failed |= bench_aes_cbcenc("aes128-ct-ek", "aes128-ct-cbcenc", aes_cbcenc_ct, 16);
    failed |= bench_aes_cbcdec("aes128-ct-dk", "aes128-ct-cbcdec", aes_cbcdec_ct, 16);
    failed |= bench_aes_ctr("aes128-ct-ctr", aes_ctr_ct, 16);

    failed |= bench_aes_cbcenc("aes192-ct-ek", "aes192-ct-cbcenc", aes_cbcenc_ct, 24);
    failed |= bench_aes_cbcdec("aes192-ct-dk", "aes192-ct-cbcdec", aes_cbcdec_ct, 24);

    failed |= bench_aes_cbcenc("aes256-ct-ek", "aes256-ct-cbcenc", aes_cbcenc_ct, 32);
    failed |= bench_aes_cbcdec("aes256-ct-dk", "aes256-ct-cbcdec", aes_cbcdec_ct, 32);
    failed |= bench_aes_ctr("aes256-ct-ctr", aes_ctr_ct, 32);

    /* AES-128 vs T-table aes_big (fast non-CT baseline) */
    failed |= bench_aes_cbcenc("aes128-big-ek", "aes128-big-cbcenc", aes_cbcenc_big, 16);
    failed |= bench_aes_cbcdec("aes128-big-dk", "aes128-big-cbcdec", aes_cbcdec_big, 16);

    /* GHASH & AES-GCM (AEAD) */
    failed |= bench_ghash("ghash", ghash_fn);
    failed |= bench_aes_gcm("aes128-gcm", aes_ctr_ct, ghash_fn, 16);
    failed |= bench_aes_gcm("aes256-gcm", aes_ctr_ct, ghash_fn, 32);

    /* SHA-256, SHA-512, HMAC-SHA256, HMAC-SHA512 */
    failed |= bench_hash("sha256", sha256_vt);
    failed |= bench_hash("sha512", sha512_vt);
    failed |= bench_hmac("hmac-sha256", sha256_vt);
    failed |= bench_hmac("hmac-sha512", sha512_vt);

    /* ChaCha20 & ChaCha20-Poly1305 (AEAD) */
    failed |= bench_chacha20("chacha20", chacha_fn);
    failed |= bench_chacha20_poly1305("chacha20-poly", chacha_fn);

    return failed;
}
