#include <string.h>

#include "wolfboot_harness.h"
#include "bench.h"

static struct wolfBoot_image g_img;
static uint8_t g_hdr_buf[IMAGE_HEADER_SIZE] __attribute__((aligned(16)));
static uint8_t g_dec_buf[65536U] __attribute__((aligned(16)));
static int g_failures = 0;

static void bench_integrity(const char *name, const uint8_t *img, uint32_t img_len, uint32_t payload_bytes)
{
    counters dt = { 0, 0 };
    int ok = 0;

    if (wolfboot_sim_load_boot(img, img_len) == 0 &&
        wolfBoot_open_image(&g_img, PART_BOOT) == 0) {
        counters t0 = bench_start();
        int rc = wolfBoot_verify_integrity(&g_img);
        dt = bench_stop(t0);
        ok = (rc == 0);
    }
    report_status(name, payload_bytes, dt, ok);
    if (!ok) {
        g_failures++;
    }
}

static void bench_auth(const char *name, const uint8_t *img, uint32_t img_len)
{
    counters dt = { 0, 0 };
    int ok = 0;

    /* Run integrity check outside the timed interval so authenticity measures
     * signature verification (and its internal hashing, e.g. SHA-512 for Ed25519). */
    if (wolfboot_sim_load_boot(img, img_len) == 0 &&
        wolfBoot_open_image(&g_img, PART_BOOT) == 0 &&
        wolfBoot_verify_integrity(&g_img) == 0) {
        counters t0 = bench_start();
        int rc = wolfBoot_verify_authenticity(&g_img);
        dt = bench_stop(t0);
        ok = (rc == 0);
    }
    report_status(name, 0U, dt, ok);
    if (!ok) {
        g_failures++;
    }
}

static void bench_ota_decrypt(const char *name,
                              const uint8_t *enc_img, uint32_t enc_len,
                              const uint8_t *plain_img, uint32_t payload_bytes)
{
    counters dt = { 0, 0 };
    int ok = 0;

    if (wolfboot_sim_load_update(enc_img, enc_len) == 0 &&
        ext_flash_decrypt_read(WOLFBOOT_PARTITION_UPDATE_ADDRESS,
                               g_hdr_buf, IMAGE_HEADER_SIZE) == IMAGE_HEADER_SIZE) {
        counters t0 = bench_start();
        int io_rc = wb_ext_decrypt_chunked(
            WOLFBOOT_PARTITION_UPDATE_ADDRESS + IMAGE_HEADER_SIZE, g_dec_buf, payload_bytes);
        dt = bench_stop(t0);

        ok = (io_rc == 0 &&
              memcmp(g_hdr_buf, plain_img, IMAGE_HEADER_SIZE) == 0 &&
              memcmp(g_dec_buf, plain_img + IMAGE_HEADER_SIZE, payload_bytes) == 0);
    }
    report_status(name, payload_bytes, dt, ok);
    if (!ok) {
        g_failures++;
    }
}

int main(void)
{
    if (wb_harness_init() != 0) {
        return 1;
    }
    bench_init();

#if defined(WB_PROFILE_ED25519_SHA256_AES128)
    bench_integrity("boot-sha256-16k", wb_img_ed25519_sha256_16k, WB_IMG_ED25519_SHA256_16K_LEN, 16384U);
    bench_integrity("boot-sha256-64k", wb_img_ed25519_sha256_64k, WB_IMG_ED25519_SHA256_64K_LEN, 65536U);
    bench_auth("boot-auth-ed25519", wb_img_ed25519_sha256_16k, WB_IMG_ED25519_SHA256_16K_LEN);
    bench_ota_decrypt("ota-aes128-16k", wb_img_aes128_16k, WB_IMG_AES128_16K_LEN,
                      wb_img_ed25519_sha256_16k, 16384U);
    bench_ota_decrypt("ota-aes128-64k", wb_img_aes128_64k, WB_IMG_AES128_64K_LEN,
                      wb_img_ed25519_sha256_64k, 65536U);

#elif defined(WB_PROFILE_ECC256_SHA384_AES256)
    bench_integrity("boot-sha384-16k", wb_img_ecc256_sha384_16k, WB_IMG_ECC256_SHA384_16K_LEN, 16384U);
    bench_integrity("boot-sha384-64k", wb_img_ecc256_sha384_64k, WB_IMG_ECC256_SHA384_64K_LEN, 65536U);
    bench_auth("boot-auth-ecc256", wb_img_ecc256_sha384_16k, WB_IMG_ECC256_SHA384_16K_LEN);
    bench_ota_decrypt("ota-aes256-16k", wb_img_aes256_16k, WB_IMG_AES256_16K_LEN,
                      wb_img_ecc256_sha384_16k, 16384U);
    bench_ota_decrypt("ota-aes256-64k", wb_img_aes256_64k, WB_IMG_AES256_64K_LEN,
                      wb_img_ecc256_sha384_64k, 65536U);

#elif defined(WB_PROFILE_ED25519_SHA256_CHACHA)
    bench_ota_decrypt("ota-chacha20-16k", wb_img_chacha_16k, WB_IMG_CHACHA_16K_LEN,
                      wb_img_chacha_plain_16k, 16384U);
    bench_ota_decrypt("ota-chacha20-64k", wb_img_chacha_64k, WB_IMG_CHACHA_64K_LEN,
                      wb_img_chacha_plain_64k, 65536U);
#endif

    return g_failures ? 1 : 0;
}
