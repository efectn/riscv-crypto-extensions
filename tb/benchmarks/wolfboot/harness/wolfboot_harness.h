#ifndef WOLFBOOT_HARNESS_H
#define WOLFBOOT_HARNESS_H

#include <stdint.h>
#include <stddef.h>

#define WOLFSSL_BAREMETAL_HEAP_SIZE 65536
#include "wolfssl_baremetal.h"

#include "target.h"
#include "wolfboot/wolfboot.h"
#include "image.h"
#include "encrypt.h"
#include "hal_rv32_sim.h"
#include "boot_images_gen.h"

static inline int wb_harness_init(void)
{
    int use_hw = 0;
#ifdef WOLF_CRYPTO_CB
    use_hw = 1;
#endif
    if (wolfssl_baremetal_init(use_hw) != 0) {
        return -1;
    }
    hal_init();
    wolfboot_sim_reset_flash();

#if defined(WB_PROFILE_ED25519_SHA256_AES128)
    wolfboot_sim_set_pubkey(wb_pubkey_ed25519, WB_PUBKEY_ED25519_LEN, AUTH_KEY_ED25519);
    wolfboot_sim_set_encrypt_key(wb_aes128_key, WB_AES128_KEY_LEN,
                                 wb_aes128_nonce, WB_AES128_NONCE_LEN);
#elif defined(WB_PROFILE_ECC256_SHA384_AES256)
    wolfboot_sim_set_pubkey(wb_pubkey_ecc256, WB_PUBKEY_ECC256_LEN, AUTH_KEY_ECC256);
    wolfboot_sim_set_encrypt_key(wb_aes256_key, WB_AES256_KEY_LEN,
                                 wb_aes256_nonce, WB_AES256_NONCE_LEN);
#elif defined(WB_PROFILE_ED25519_SHA256_CHACHA)
    wolfboot_sim_set_pubkey(wb_pubkey_ed25519, WB_PUBKEY_ED25519_LEN, AUTH_KEY_ED25519);
    wolfboot_sim_set_encrypt_key(wb_chacha_key, WB_CHACHA_KEY_LEN,
                                 wb_chacha_nonce, WB_CHACHA_NONCE_LEN);
#endif
    return 0;
}

static inline int wb_ext_decrypt_chunked(uintptr_t addr, uint8_t *dst, uint32_t len)
{
    for (uint32_t off = 0; off < len; off += WOLFBOOT_SECTOR_SIZE) {
        uint32_t chunk = len - off;
        if (chunk > WOLFBOOT_SECTOR_SIZE) {
            chunk = WOLFBOOT_SECTOR_SIZE;
        }
        if (ext_flash_decrypt_read(addr + off, dst + off, (int)chunk) != (int)chunk) {
            return -1;
        }
    }
    return 0;
}

#endif /* WOLFBOOT_HARNESS_H */
