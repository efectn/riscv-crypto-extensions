#include <stdint.h>

#include "mcuboot_config/mcuboot_config.h"
#include "bootutil/sign_key.h"
#include "bootutil/security_cnt.h"
#include "hal_mcuboot_sim.h"
#include "mcuboot_keys.h"

#if defined(MCUBOOT_SIGN_EC256)
const struct bootutil_key bootutil_keys[] = {
    {
        .key = mcuboot_ec256_pub_der,
        .len = &mcuboot_ec256_pub_der_len,
    },
};
#elif defined(MCUBOOT_SIGN_EC384)
const struct bootutil_key bootutil_keys[] = {
    {
        .key = mcuboot_ec384_pub_der,
        .len = &mcuboot_ec384_pub_der_len,
    },
};
#elif defined(MCUBOOT_SIGN_RSA)
const struct bootutil_key bootutil_keys[] = {
    {
        .key = mcuboot_rsa2048_pub_der,
        .len = &mcuboot_rsa2048_pub_der_len,
    },
};
#else
#error "No MCUboot signing profile selected"
#endif

const int bootutil_key_cnt = (int)(sizeof(bootutil_keys) / sizeof(bootutil_keys[0]));

#if defined(MCUBOOT_ENC_IMAGES)
#if defined(MCUBOOT_ENCRYPT_KW) && !defined(MCUBOOT_AES_256)
const struct bootutil_key bootutil_enc_key = {
    .key = mcuboot_enc_kw128_key,
    .len = &mcuboot_enc_kw128_key_len,
};
#elif defined(MCUBOOT_ENCRYPT_KW) && defined(MCUBOOT_AES_256)
const struct bootutil_key bootutil_enc_key = {
    .key = mcuboot_enc_kw256_key,
    .len = &mcuboot_enc_kw256_key_len,
};
#elif defined(MCUBOOT_ENCRYPT_EC256)
const struct bootutil_key bootutil_enc_key = {
    .key = mcuboot_enc_ec256_priv_der,
    .len = &mcuboot_enc_ec256_priv_der_len,
};
#else
#error "No MCUboot encryption key profile selected"
#endif
#endif /* MCUBOOT_ENC_IMAGES */

static uint32_t g_nv_security_counter = 0U;

void mcuboot_sim_set_security_counter(uint32_t val)
{
    g_nv_security_counter = val;
}

uint32_t mcuboot_sim_get_security_counter(void)
{
    return g_nv_security_counter;
}

#if defined(MCUBOOT_HW_ROLLBACK_PROT)
fih_ret boot_nv_security_counter_init(void)
{
    FIH_RET(FIH_SUCCESS);
}

fih_ret boot_nv_security_counter_get(uint32_t image_id, fih_int *security_cnt)
{
    (void)image_id;
    if (security_cnt == NULL) {
        FIH_RET(FIH_FAILURE);
    }
    *security_cnt = fih_int_encode((int32_t)g_nv_security_counter);
    FIH_RET(FIH_SUCCESS);
}

int32_t boot_nv_security_counter_update(uint32_t image_id, uint32_t img_security_cnt)
{
    (void)image_id;
    if (img_security_cnt < g_nv_security_counter) {
        return -1;
    }
    g_nv_security_counter = img_security_cnt;
    return 0;
}

fih_ret boot_nv_security_counter_is_update_possible(uint32_t image_id, uint32_t img_security_cnt)
{
    (void)image_id;
    (void)img_security_cnt;
    FIH_RET(FIH_SUCCESS);
}
#endif /* MCUBOOT_HW_ROLLBACK_PROT */
