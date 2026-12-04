#include <string.h>

#include "mcuboot_harness.h"
#include "bootutil/enc_key.h"
#include "bootutil_priv.h"
#include "flash_map_backend/flash_map_backend.h"
#include "sysflash/sysflash.h"

#if defined(MCUBOOT_PROFILE_RSA2048_KW_SWAP)
#include "mcuboot_fixtures_rsa2048_swap.h"
#elif defined(MCUBOOT_PROFILE_RSA2048_KW_OVERWRITE)
#include "mcuboot_fixtures_rsa2048_overwrite.h"
#elif defined(MCUBOOT_PROFILE_EC384_KW256_SWAP)
#include "mcuboot_fixtures_ec384_kw256.h"
#elif defined(MCUBOOT_PROFILE_EC256_ECIES_SWAP)
#include "mcuboot_fixtures_ec256_ecies.h"
#else
#error "No MCUBOOT_PROFILE_* defined"
#endif

static int g_failures = 0;
static uint8_t g_work_buf[16384U] __attribute__((aligned(16)));
static uint8_t g_hash_tmp[1024U] __attribute__((aligned(16)));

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

static int run_cold_boot_valid(const mcuboot_sim_image_t *img, uint32_t nv_cnt)
{
    struct boot_rsp rsp;
    mcuboot_sim_flash_reset();
    mcuboot_sim_set_security_counter(nv_cnt);
    if (mcuboot_sim_load_primary_img(img) != 0) {
        return 0;
    }
    return boot_go(&rsp) == 0;
}

static int run_cold_boot_badsig(const mcuboot_sim_image_t *img, uint16_t sig_tlv,
                                uint32_t nv_cnt)
{
    struct boot_rsp rsp;
    uint16_t len = 0;
    mcuboot_sim_flash_reset();
    mcuboot_sim_set_security_counter(nv_cnt);
    if (mcuboot_sim_load_primary_img(img) != 0) {
        return 0;
    }
    uint8_t *sig = mcuboot_sim_find_tlv(mcuboot_sim_primary_ptr(), sig_tlv, &len);
    if (sig == NULL || len == 0U) {
        return 0;
    }
    sig[len / 2U] ^= 0x01U;
    return boot_go(&rsp) != 0;
}

/* Verify TLV key unwrap + AES-CTR payload decryption + hash match directly. */
static int check_enc_unwrap_and_decrypt(const mcuboot_sim_image_t *enc_img,
                                        uint16_t enc_tlv_type,
                                        uint16_t hash_tlv_type,
                                        uint32_t hash_len,
                                        const uint8_t *expected_payload,
                                        uint32_t payload_len)
{
    uint16_t tlv_len = 0;
    uint8_t enckey[BOOT_ENC_KEY_SIZE];
    struct enc_key_data enc_state;
    uint8_t digest[64];

    mcuboot_sim_flash_reset();
    if (mcuboot_sim_load_secondary_img(enc_img) != 0) {
        return 0;
    }
    uint8_t *enc_tlv = mcuboot_sim_find_tlv(mcuboot_sim_secondary_ptr(),
                                            enc_tlv_type, &tlv_len);
    if (enc_tlv == NULL || tlv_len != BOOT_ENC_TLV_SIZE) {
        return 0;
    }
    if (boot_decrypt_key(enc_tlv, enckey) != 0) {
        return 0;
    }
    memset(&enc_state, 0, sizeof(enc_state));
    boot_enc_init(&enc_state);
    if (boot_enc_set_key(&enc_state, enckey) != 0) {
        return 0;
    }
    memcpy(g_work_buf, mcuboot_sim_secondary_ptr() + MCUBOOT_SIM_HEADER_SIZE, payload_len);
    int dec_rc = boot_enc_decrypt(&enc_state, 0U, payload_len, 0U, g_work_buf);
    boot_enc_drop(&enc_state);
    if (dec_rc != 0 || memcmp(g_work_buf, expected_payload, payload_len) != 0) {
        return 0;
    }

    /* Also verify image hash TLV matches SHA-256 / SHA-384 of decrypted image */
    uint16_t hlen = 0;
    uint8_t *exp_hash = mcuboot_sim_find_tlv(mcuboot_sim_secondary_ptr(),
                                             hash_tlv_type, &hlen);
    if (exp_hash == NULL || hlen != hash_len) {
        return 0;
    }
    /* Copy decrypted payload into primary slot (plaintext) and run bootutil_img_hash */
    memcpy(mcuboot_sim_primary_ptr(), mcuboot_sim_secondary_ptr(), enc_img->head_len);
    memcpy(mcuboot_sim_primary_ptr() + MCUBOOT_SIM_HEADER_SIZE, g_work_buf, payload_len);
    struct image_header hdr;
    memcpy(&hdr, mcuboot_sim_primary_ptr(), sizeof(hdr));
    hdr.ih_flags &= ~IMAGE_F_ENCRYPTED_AES128;
    hdr.ih_flags &= ~IMAGE_F_ENCRYPTED_AES256;
    const struct flash_area *fa = NULL;
    if (flash_area_open(FLASH_AREA_IMAGE_PRIMARY(0), &fa) != 0) {
        return 0;
    }
    int hrc = bootutil_img_hash(NULL, &hdr, fa, g_hash_tmp, sizeof(g_hash_tmp),
                                digest, NULL, 0);
    flash_area_close(fa);
    return (hrc == 0) && (memcmp(digest, exp_hash, hash_len) == 0);
}

int main(void)
{
    if (mcuboot_harness_init() != 0) {
        report_test("mcuboot-init", 0);
        return 1;
    }

#if defined(MCUBOOT_PROFILE_RSA2048_KW_SWAP)
    /* 1. Valid cold boot (RSA-2048 + SHA-256 + HW rollback counter) */
    report_test("cold-boot-rsa2048-valid",
        run_cold_boot_valid(&mcuboot_rsa_v1_clear_16k, 2U));

    /* 2. 1-bit payload tamper must be rejected */
    {
        struct boot_rsp rsp;
        mcuboot_sim_flash_reset();
        mcuboot_sim_set_security_counter(2U);
        int ok = (mcuboot_sim_load_primary_img(&mcuboot_rsa_v1_clear_16k) == 0);
        mcuboot_sim_primary_ptr()[MCUBOOT_SIM_HEADER_SIZE + 321U] ^= 0x01U;
        ok = ok && (boot_go(&rsp) != 0);
        report_test("cold-boot-payload-tamper", ok);
    }

    /* 3. 1-bit Protected TLV (security counter) tamper must be rejected */
    {
        struct boot_rsp rsp;
        uint16_t len = 0;
        mcuboot_sim_flash_reset();
        mcuboot_sim_set_security_counter(2U);
        int ok = (mcuboot_sim_load_primary_img(&mcuboot_rsa_v1_clear_16k) == 0);
        uint8_t *cnt_tlv = mcuboot_sim_find_tlv(mcuboot_sim_primary_ptr(),
                                                IMAGE_TLV_SEC_CNT, &len);
        ok = ok && (cnt_tlv != NULL && len >= 1U);
        if (ok) {
            cnt_tlv[0] ^= 0x01U;
            ok = (boot_go(&rsp) != 0);
        }
        report_test("cold-boot-prot-tlv-tamper", ok);
    }

    /* 4. 1-bit RSA-2048 signature tamper must be rejected */
    report_test("cold-boot-rsa2048-badsig",
        run_cold_boot_badsig(&mcuboot_rsa_v1_clear_16k, IMAGE_TLV_RSA2048_PSS, 2U));

    /* 5. Anti-rollback: valid signed secondary with sec_cnt=1 < NV(2) rejected */
    {
        struct boot_rsp rsp;
        mcuboot_sim_flash_reset();
        mcuboot_sim_set_security_counter(2U);
        int ok = (mcuboot_sim_load_primary_img(&mcuboot_rsa_v1_clear_16k) == 0 &&
                  mcuboot_sim_load_secondary_img(&mcuboot_rsa_downgrade_enc_16k) == 0);
        ok = ok && (boot_go(&rsp) == 0);
        ok = ok && mcuboot_sim_primary_payload_matches(mcuboot_payload_v1_16k,
                                                       MCUBOOT_PAYLOAD_V1_16K_LEN);
        ok = ok && (mcuboot_sim_get_security_counter() == 2U);
        report_test("anti-rollback-downgrade-reject", ok);
    }

    /* 6. Encrypted AES-KW key TLV corruption must prevent upgrade */
    {
        struct boot_rsp rsp;
        uint16_t len = 0;
        mcuboot_sim_flash_reset();
        mcuboot_sim_set_security_counter(2U);
        int ok = (mcuboot_sim_load_primary_img(&mcuboot_rsa_v1_clear_16k) == 0 &&
                  mcuboot_sim_load_secondary_img(&mcuboot_rsa_v2_enc_16k) == 0);
        uint8_t *kw_tlv = mcuboot_sim_find_tlv(mcuboot_sim_secondary_ptr(),
                                               IMAGE_TLV_ENC_KW, &len);
        ok = ok && (kw_tlv != NULL && len >= 1U);
        if (ok) {
            kw_tlv[0] ^= 0x80U;
            ok = (boot_go(&rsp) == 0) &&
                 mcuboot_sim_primary_payload_matches(mcuboot_payload_v1_16k,
                                                     MCUBOOT_PAYLOAD_V1_16K_LEN);
        }
        report_test("enc-key-tlv-corrupt-reject", ok);
    }

    /* 7 & 8. Full Encrypted Swap-Using-Move Upgrade + Automatic Revert on Unconfirmed Boot */
    {
        struct boot_rsp rsp;
        mcuboot_sim_flash_reset();
        mcuboot_sim_set_security_counter(2U);
        int ok_up = (mcuboot_sim_load_primary_img(&mcuboot_rsa_v1_clear_16k) == 0 &&
                     mcuboot_sim_load_secondary_img(&mcuboot_rsa_v2_enc_16k) == 0);
        ok_up = ok_up && (boot_go(&rsp) == 0);
        ok_up = ok_up && mcuboot_sim_primary_payload_matches(mcuboot_payload_v2_16k,
                                                             MCUBOOT_PAYLOAD_V2_16K_LEN);
        report_test("ota-swap-move-enc-upgrade", ok_up);

        int ok_rev = ok_up && (boot_go(&rsp) == 0) &&
                     mcuboot_sim_primary_payload_matches(mcuboot_payload_v1_16k,
                                                         MCUBOOT_PAYLOAD_V1_16K_LEN);
        report_test("ota-swap-move-enc-revert", ok_rev);
    }

    /* 9. Power-Fail / Interrupted Encrypted Swap Recovery */
    {
        struct boot_rsp rsp;
        mcuboot_sim_flash_reset();
        mcuboot_sim_set_security_counter(2U);
        int ok = (mcuboot_sim_load_primary_img(&mcuboot_rsa_v1_clear_16k) == 0 &&
                  mcuboot_sim_load_secondary_img(&mcuboot_rsa_v2_enc_16k) == 0);
        mcuboot_sim_arm_write_fault(12U);
        int rc1 = boot_go(&rsp);
        int hit = mcuboot_sim_fault_triggered();
        mcuboot_sim_disarm_write_fault();
        int rc2 = boot_go(&rsp);
        ok = ok && (rc1 != 0) && (hit != 0) && (rc2 == 0) &&
             mcuboot_sim_primary_payload_matches(mcuboot_payload_v2_16k,
                                                 MCUBOOT_PAYLOAD_V2_16K_LEN);
        report_test("ota-swap-move-powerfail-recovery", ok);
    }

#elif defined(MCUBOOT_PROFILE_RSA2048_KW_OVERWRITE)
    /* 10. Encrypted Overwrite-Only OTA upgrade (RSA-2048 + AES-KW-128 + AES-128-CTR) */
    {
        struct boot_rsp rsp;
        mcuboot_sim_flash_reset();
        int ok = (mcuboot_sim_load_primary_img(&mcuboot_rsa_ow_v1_plain_16k) == 0 &&
                  mcuboot_sim_load_secondary_img(&mcuboot_rsa_ow_v2_enc_16k) == 0);
        ok = ok && (boot_go(&rsp) == 0);
        ok = ok && mcuboot_sim_primary_payload_matches(mcuboot_payload_v2_16k,
                                                       MCUBOOT_PAYLOAD_V2_16K_LEN);
        report_test("ota-overwrite-rsa2048-aes128", ok);
    }

#elif defined(MCUBOOT_PROFILE_EC384_KW256_SWAP)
    /* 11. SHA-384 integrity + AES-KW-256 unwrap + AES-256-CTR decrypt */
    report_test("ota-sha384-kw256-aes256-decrypt",
        check_enc_unwrap_and_decrypt(&mcuboot_ec384_v2_enc_16k,
                                     IMAGE_TLV_ENC_KW, IMAGE_TLV_SHA384, 48U,
                                     mcuboot_payload_v2_16k, MCUBOOT_PAYLOAD_V2_16K_LEN));

    /* 12. AES-KW-256 corrupted key TLV rejected */
    {
        uint16_t len = 0;
        uint8_t enckey[BOOT_ENC_KEY_SIZE];
        mcuboot_sim_flash_reset();
        int ok = (mcuboot_sim_load_secondary_img(&mcuboot_ec384_v2_enc_16k) == 0);
        uint8_t *kw_tlv = mcuboot_sim_find_tlv(mcuboot_sim_secondary_ptr(),
                                               IMAGE_TLV_ENC_KW, &len);
        ok = ok && (kw_tlv != NULL && len == BOOT_ENC_TLV_SIZE);
        if (ok) {
            kw_tlv[4] ^= 0x01U;
            ok = (boot_decrypt_key(kw_tlv, enckey) != 0);
        }
        report_test("enc-kw256-corrupt-reject", ok);
    }

#elif defined(MCUBOOT_PROFILE_EC256_ECIES_SWAP)
    /* 13. Valid ECDSA-P256 cold boot */
    report_test("cold-boot-ecdsa256-valid",
        run_cold_boot_valid(&mcuboot_ecies_v1_clear_16k, 0U));

    /* 14. ECIES-P256 key unwrap (ECDH+HKDF+HMAC+AES) + AES-256-CTR decrypt + SHA-256 */
    report_test("ota-ecies-p256-aes256-decrypt",
        check_enc_unwrap_and_decrypt(&mcuboot_ecies_v2_enc_16k,
                                     IMAGE_TLV_ENC_EC256, IMAGE_TLV_SHA256, 32U,
                                     mcuboot_payload_v2_16k, MCUBOOT_PAYLOAD_V2_16K_LEN));

    /* 15. ECIES-P256 corrupted MAC tag rejected */
    {
        uint16_t len = 0;
        uint8_t enckey[BOOT_ENC_KEY_SIZE];
        mcuboot_sim_flash_reset();
        int ok = (mcuboot_sim_load_secondary_img(&mcuboot_ecies_v2_enc_16k) == 0);
        uint8_t *ec_tlv = mcuboot_sim_find_tlv(mcuboot_sim_secondary_ptr(),
                                               IMAGE_TLV_ENC_EC256, &len);
        ok = ok && (ec_tlv != NULL && len == BOOT_ENC_TLV_SIZE);
        if (ok) {
            ec_tlv[EC_TAG_INDEX] ^= 0x01U;
            ok = (boot_decrypt_key(ec_tlv, enckey) != 0);
        }
        report_test("enc-ecies-mac-corrupt-reject", ok);
    }
#endif

    return g_failures ? 1 : 0;
}
