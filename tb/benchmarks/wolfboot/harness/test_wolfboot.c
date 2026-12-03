#include <string.h>

#include "wolfboot_harness.h"

static struct wolfBoot_image g_img;
static uint8_t g_dec_buf[16384U + 512U] __attribute__((aligned(16)));
static int g_failures = 0;

static void uart_puts(const char *s)
{
    while (*s) {
        *(volatile uint32_t *)0x10000004U = (uint32_t)(uint8_t)(*s++);
    }
}

static void report_test(const char *name, int pass)
{
    uart_puts("TEST ");
    uart_puts(name);
    uart_puts(pass ? " PASS\n" : " FAIL\n");
    if (!pass) {
        g_failures++;
    }
}

static int check_auth_valid(const uint8_t *img, uint32_t len)
{
    return wolfboot_sim_load_boot(img, len) == 0 &&
           wolfBoot_open_image(&g_img, PART_BOOT) == 0 &&
           wolfBoot_verify_integrity(&g_img) == 0 &&
           wolfBoot_verify_authenticity(&g_img) == 0;
}

static int check_auth_badsig(const uint8_t *img, uint32_t len)
{
    uint8_t *sig = NULL;
    if (wolfboot_sim_load_boot(img, len) != 0) {
        return 0;
    }
    uint16_t sig_sz = wolfBoot_find_header(
        wolfboot_sim_boot_ptr() + IMAGE_HEADER_OFFSET, HDR_SIGNATURE, &sig);
    if (sig == NULL || sig_sz == 0U) {
        return 0;
    }
    sig[0] ^= 0x01U;
    return wolfBoot_open_image(&g_img, PART_BOOT) == 0 &&
           wolfBoot_verify_integrity(&g_img) == 0 &&
           wolfBoot_verify_authenticity(&g_img) != 0;
}

static int check_ota_decrypt(const uint8_t *enc_img, uint32_t enc_len,
                             const uint8_t *plain_img, uint32_t plain_len)
{
    if (enc_len != plain_len || enc_len > sizeof(g_dec_buf)) {
        return 0;
    }
    if (wolfboot_sim_load_update(enc_img, enc_len) != 0) {
        return 0;
    }
    memset(g_dec_buf, 0, enc_len);
    if (wb_ext_decrypt_chunked(WOLFBOOT_PARTITION_UPDATE_ADDRESS, g_dec_buf, enc_len) != 0) {
        return 0;
    }
    return memcmp(g_dec_buf, plain_img, plain_len) == 0;
}

int main(void)
{
    if (wb_harness_init() != 0) {
        report_test("wolfboot-init", 0);
        return 1;
    }

#if defined(WB_PROFILE_ED25519_SHA256_AES128)
    /* 1. Valid SHA-256 integrity */
    report_test("boot-integrity-sha256-valid",
        wolfboot_sim_load_boot(wb_img_ed25519_sha256_16k, WB_IMG_ED25519_SHA256_16K_LEN) == 0 &&
        wolfBoot_open_image(&g_img, PART_BOOT) == 0 &&
        wolfBoot_verify_integrity(&g_img) == 0);

    /* 2. 1-bit payload tamper must be rejected */
    {
        int ok = 0;
        if (wolfboot_sim_load_boot(wb_img_ed25519_sha256_16k, WB_IMG_ED25519_SHA256_16K_LEN) == 0) {
            wolfboot_sim_boot_ptr()[IMAGE_HEADER_SIZE + 123U] ^= 0x01U;
            ok = wolfBoot_open_image(&g_img, PART_BOOT) == 0 &&
                 wolfBoot_verify_integrity(&g_img) != 0;
        }
        report_test("boot-integrity-sha256-tamper", ok);
    }

    /* 3 & 4. Valid Ed25519 authenticity and 1-bit bad signature rejection */
    report_test("boot-auth-ed25519-valid",
        check_auth_valid(wb_img_ed25519_sha256_16k, WB_IMG_ED25519_SHA256_16K_LEN));
    report_test("boot-auth-ed25519-badsig",
        check_auth_badsig(wb_img_ed25519_sha256_16k, WB_IMG_ED25519_SHA256_16K_LEN));

    /* 5. Encrypted OTA AES-128-CTR decrypt matches plaintext */
    report_test("ota-decrypt-aes128",
        check_ota_decrypt(wb_img_aes128_16k, WB_IMG_AES128_16K_LEN,
                          wb_img_ed25519_sha256_16k, WB_IMG_ED25519_SHA256_16K_LEN));

#elif defined(WB_PROFILE_ECC256_SHA384_AES256)
    /* 6 & 7. Valid ECC P-256 authenticity and 1-bit bad signature rejection */
    report_test("boot-auth-ecc256-valid",
        check_auth_valid(wb_img_ecc256_sha384_16k, WB_IMG_ECC256_SHA384_16K_LEN));
    report_test("boot-auth-ecc256-badsig",
        check_auth_badsig(wb_img_ecc256_sha384_16k, WB_IMG_ECC256_SHA384_16K_LEN));

#elif defined(WB_PROFILE_ED25519_SHA256_CHACHA)
    /* 8. Encrypted OTA ChaCha20 decrypt matches plaintext */
    report_test("ota-decrypt-chacha20",
        check_ota_decrypt(wb_img_chacha_16k, WB_IMG_CHACHA_16K_LEN,
                          wb_img_chacha_plain_16k, WB_IMG_CHACHA_PLAIN_16K_LEN));
#endif

    return g_failures ? 1 : 0;
}
