#include <string.h>

#include "mcuboot_harness.h"
#include "bootutil/enc_key.h"
#include "bootutil_priv.h"
#include "flash_map_backend/flash_map_backend.h"
#include "sysflash/sysflash.h"
#include "bench.h"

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
static uint8_t g_work_buf[65536U] __attribute__((aligned(16)));
static uint8_t g_hash_tmp[1024U] __attribute__((aligned(16)));

static void bench_cold_boot(const char *name, const mcuboot_sim_image_t *img,
                            uint32_t payload_bytes, uint32_t nv_cnt)
{
    struct boot_rsp rsp;
    counters dt = { 0, 0 };
    int ok = 0;

    mcuboot_sim_flash_reset();
    mcuboot_sim_set_security_counter(nv_cnt);
    if (mcuboot_sim_load_primary_img(img) == 0) {
        counters t0 = bench_start();
        int rc = boot_go(&rsp);
        dt = bench_stop(t0);
        ok = (rc == 0);
    }
    report_status(name, payload_bytes, dt, ok);
    if (!ok) {
        g_failures++;
    }
}

static void bench_ota_upgrade(const char *name,
                              const mcuboot_sim_image_t *primary_img,
                              const mcuboot_sim_image_t *secondary_enc_img,
                              const uint8_t *expected_v2_payload,
                              uint32_t payload_bytes,
                              uint32_t nv_cnt)
{
    struct boot_rsp rsp;
    counters dt = { 0, 0 };
    int ok = 0;

    mcuboot_sim_flash_reset();
    mcuboot_sim_set_security_counter(nv_cnt);
    if (mcuboot_sim_load_primary_img(primary_img) == 0 &&
        mcuboot_sim_load_secondary_img(secondary_enc_img) == 0) {
        counters t0 = bench_start();
        int rc = boot_go(&rsp);
        dt = bench_stop(t0);
        ok = (rc == 0) &&
             mcuboot_sim_primary_payload_matches(expected_v2_payload, payload_bytes);
    }
    report_status(name, payload_bytes, dt, ok);
    if (!ok) {
        g_failures++;
    }
}

static void bench_img_hash(const char *name, const mcuboot_sim_image_t *plain_img,
                           uint16_t hash_tlv_type, uint32_t hash_len,
                           uint32_t payload_bytes)
{
    counters dt = { 0, 0 };
    int ok = 0;
    uint8_t digest[64];
    uint16_t hlen = 0;

    mcuboot_sim_flash_reset();
    if (mcuboot_sim_load_primary_img(plain_img) == 0) {
        uint8_t *exp_hash = mcuboot_sim_find_tlv(mcuboot_sim_primary_ptr(),
                                                 hash_tlv_type, &hlen);
        const struct flash_area *fa = NULL;
        struct image_header hdr;
        memcpy(&hdr, mcuboot_sim_primary_ptr(), sizeof(hdr));
        hdr.ih_flags &= ~IMAGE_F_ENCRYPTED_AES128;
        hdr.ih_flags &= ~IMAGE_F_ENCRYPTED_AES256;
        if (exp_hash != NULL && hlen == hash_len &&
            flash_area_open(FLASH_AREA_IMAGE_PRIMARY(0), &fa) == 0) {
            counters t0 = bench_start();
            int rc = bootutil_img_hash(NULL, &hdr, fa, g_hash_tmp, sizeof(g_hash_tmp),
                                       digest, NULL, 0);
            dt = bench_stop(t0);
            flash_area_close(fa);
            ok = (rc == 0) && (memcmp(digest, exp_hash, hash_len) == 0);
        }
    }
    report_status(name, payload_bytes, dt, ok);
    if (!ok) {
        g_failures++;
    }
}

static void bench_key_unwrap(const char *name, const mcuboot_sim_image_t *enc_img,
                             uint16_t enc_tlv_type)
{
    counters dt = { 0, 0 };
    int ok = 0;
    uint16_t len = 0;
    uint8_t enckey[BOOT_ENC_KEY_SIZE];

    mcuboot_sim_flash_reset();
    if (mcuboot_sim_load_secondary_img(enc_img) == 0) {
        uint8_t *tlv = mcuboot_sim_find_tlv(mcuboot_sim_secondary_ptr(),
                                            enc_tlv_type, &len);
        if (tlv != NULL && len == BOOT_ENC_TLV_SIZE) {
            counters t0 = bench_start();
            int rc = boot_decrypt_key(tlv, enckey);
            dt = bench_stop(t0);
            ok = (rc == 0);
        }
    }
    report_status(name, 0U, dt, ok);
    if (!ok) {
        g_failures++;
    }
}

static void bench_aes_ctr_decrypt(const char *name, const mcuboot_sim_image_t *enc_img,
                                  uint16_t enc_tlv_type,
                                  const uint8_t *expected_payload,
                                  uint32_t payload_bytes)
{
    counters dt = { 0, 0 };
    int ok = 0;
    uint16_t len = 0;
    uint8_t enckey[BOOT_ENC_KEY_SIZE];
    struct enc_key_data enc_state;

    mcuboot_sim_flash_reset();
    if (mcuboot_sim_load_secondary_img(enc_img) == 0) {
        uint8_t *tlv = mcuboot_sim_find_tlv(mcuboot_sim_secondary_ptr(),
                                            enc_tlv_type, &len);
        if (tlv != NULL && len == BOOT_ENC_TLV_SIZE &&
            boot_decrypt_key(tlv, enckey) == 0) {
            memset(&enc_state, 0, sizeof(enc_state));
            boot_enc_init(&enc_state);
            if (boot_enc_set_key(&enc_state, enckey) == 0) {
                memcpy(g_work_buf,
                       mcuboot_sim_secondary_ptr() + MCUBOOT_SIM_HEADER_SIZE,
                       payload_bytes);
                counters t0 = bench_start();
                int rc = 0;
                for (uint32_t off = 0; off < payload_bytes; off += MCUBOOT_SIM_SECTOR_SIZE) {
                    uint32_t chunk = payload_bytes - off;
                    if (chunk > MCUBOOT_SIM_SECTOR_SIZE) {
                        chunk = MCUBOOT_SIM_SECTOR_SIZE;
                    }
                    rc = boot_enc_decrypt(&enc_state, off, chunk, 0U, g_work_buf + off);
                    if (rc != 0) {
                        break;
                    }
                }
                dt = bench_stop(t0);
                ok = (rc == 0) && (memcmp(g_work_buf, expected_payload, payload_bytes) == 0);
            }
            boot_enc_drop(&enc_state);
        }
    }
    report_status(name, payload_bytes, dt, ok);
    if (!ok) {
        g_failures++;
    }
}

#if defined(MCUBOOT_PROFILE_RSA2048_KW_SWAP)
static void bench_ota_revert(const char *name,
                             const mcuboot_sim_image_t *primary_img,
                             const mcuboot_sim_image_t *secondary_enc_img,
                             const uint8_t *expected_v1_payload,
                             uint32_t payload_bytes,
                             uint32_t nv_cnt)
{
    struct boot_rsp rsp;
    counters dt = { 0, 0 };
    int ok = 0;

    mcuboot_sim_flash_reset();
    mcuboot_sim_set_security_counter(nv_cnt);
    if (mcuboot_sim_load_primary_img(primary_img) == 0 &&
        mcuboot_sim_load_secondary_img(secondary_enc_img) == 0 &&
        boot_go(&rsp) == 0) {
        counters t0 = bench_start();
        int rc = boot_go(&rsp);
        dt = bench_stop(t0);
        ok = (rc == 0) &&
             mcuboot_sim_primary_payload_matches(expected_v1_payload, payload_bytes);
    }
    report_status(name, payload_bytes, dt, ok);
    if (!ok) {
        g_failures++;
    }
}
#endif

int main(void)
{
    if (mcuboot_harness_init() != 0) {
        return 1;
    }
    bench_init();

#if defined(MCUBOOT_PROFILE_RSA2048_KW_SWAP)
    /* Isolated MCUboot crypto phases (Zknh, Zknd, Zkne) */
    bench_img_hash("boot-hash-sha256-16k", &mcuboot_rsa_v1_clear_16k, IMAGE_TLV_SHA256, 32U, 16384U);
    bench_img_hash("boot-hash-sha256-64k", &mcuboot_rsa_v1_clear_64k, IMAGE_TLV_SHA256, 32U, 65536U);
    bench_key_unwrap("boot-kw128-unwrap", &mcuboot_rsa_v2_enc_16k, IMAGE_TLV_ENC_KW);
    bench_aes_ctr_decrypt("boot-aes128-ctr-16k", &mcuboot_rsa_v2_enc_16k, IMAGE_TLV_ENC_KW,
                          mcuboot_payload_v2_16k, 16384U);
    bench_aes_ctr_decrypt("boot-aes128-ctr-64k", &mcuboot_rsa_v2_enc_64k, IMAGE_TLV_ENC_KW,
                          mcuboot_payload_v2_64k, 65536U);

    /* End-to-end boot_go() state machine benchmarks */
    bench_cold_boot("coldboot-rsa2048-sha256-16k", &mcuboot_rsa_v1_clear_16k, 16384U, 2U);
    bench_cold_boot("coldboot-rsa2048-sha256-64k", &mcuboot_rsa_v1_clear_64k, 65536U, 2U);
    bench_ota_upgrade("ota-swap-aes128-kw-16k",
                      &mcuboot_rsa_v1_clear_16k, &mcuboot_rsa_v2_enc_16k,
                      mcuboot_payload_v2_16k, 16384U, 2U);
    bench_ota_upgrade("ota-swap-aes128-kw-64k",
                      &mcuboot_rsa_v1_clear_64k, &mcuboot_rsa_v2_enc_64k,
                      mcuboot_payload_v2_64k, 65536U, 2U);
    bench_ota_revert("ota-revert-aes128-kw-16k",
                     &mcuboot_rsa_v1_clear_16k, &mcuboot_rsa_v2_enc_16k,
                     mcuboot_payload_v1_16k, 16384U, 2U);

#elif defined(MCUBOOT_PROFILE_RSA2048_KW_OVERWRITE)
    /* Direct strategy comparison: Overwrite-Only vs Swap-Using-Move */
    bench_ota_upgrade("ota-overwrite-aes128-kw-16k",
                      &mcuboot_rsa_ow_v1_plain_16k, &mcuboot_rsa_ow_v2_enc_16k,
                      mcuboot_payload_v2_16k, 16384U, 0U);
    bench_ota_upgrade("ota-overwrite-aes128-kw-64k",
                      &mcuboot_rsa_ow_v1_plain_64k, &mcuboot_rsa_ow_v2_enc_64k,
                      mcuboot_payload_v2_64k, 65536U, 0U);

#elif defined(MCUBOOT_PROFILE_EC384_KW256_SWAP)
    /* SHA-384 (Zknh) + AES-KW-256 (Zknd) + AES-256-CTR (Zkne) */
    bench_img_hash("boot-hash-sha384-16k", &mcuboot_ec384_v1_clear_16k, IMAGE_TLV_SHA384, 48U, 16384U);
    bench_img_hash("boot-hash-sha384-64k", &mcuboot_ec384_v1_clear_64k, IMAGE_TLV_SHA384, 48U, 65536U);
    bench_key_unwrap("boot-kw256-unwrap", &mcuboot_ec384_v2_enc_16k, IMAGE_TLV_ENC_KW);
    bench_aes_ctr_decrypt("boot-aes256-ctr-16k", &mcuboot_ec384_v2_enc_16k, IMAGE_TLV_ENC_KW,
                          mcuboot_payload_v2_16k, 16384U);
    bench_aes_ctr_decrypt("boot-aes256-ctr-64k", &mcuboot_ec384_v2_enc_64k, IMAGE_TLV_ENC_KW,
                          mcuboot_payload_v2_64k, 65536U);

#elif defined(MCUBOOT_PROFILE_EC256_ECIES_SWAP)
    /* ECIES-P256 key unwrap (ECDH+HKDF+HMAC+AES) + ECDSA-P256 cold boot (Amdahl comparison) */
    bench_key_unwrap("boot-ecies-p256-unwrap", &mcuboot_ecies_v2_enc_16k, IMAGE_TLV_ENC_EC256);
    bench_cold_boot("coldboot-ec256-sha256-16k", &mcuboot_ecies_v1_clear_16k, 16384U, 0U);
#endif

    return g_failures ? 1 : 0;
}
