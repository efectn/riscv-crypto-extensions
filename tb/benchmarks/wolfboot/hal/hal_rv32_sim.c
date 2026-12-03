#include <stdint.h>
#include <string.h>

#include "target.h"
#include "hal.h"
#include "wolfboot/wolfboot.h"
#include "keystore.h"
#include "hal_rv32_sim.h"

/* Virtual internal and external flash partitions in static .bss */
uint8_t wb_sim_boot_part[WOLFBOOT_PARTITION_SIZE] __attribute__((aligned(16)));
static uint8_t wb_sim_update_part[WOLFBOOT_PARTITION_SIZE] __attribute__((aligned(16)));
static uint8_t wb_sim_swap_part[WOLFBOOT_SECTOR_SIZE] __attribute__((aligned(16)));

/* Single-slot runtime keystore populated by the test/benchmark harness */
static uint8_t  wb_sim_pubkey[128] __attribute__((aligned(4)));
static uint32_t wb_sim_pubkey_sz = 0;
static uint32_t wb_sim_pubkey_type = 0;

/* Custom symmetric encryption key + nonce for EXT_ENCRYPTED */
static uint8_t  wb_sim_enc_key[32] __attribute__((aligned(4)));
static uint32_t wb_sim_enc_key_sz = 0;
static uint8_t  wb_sim_enc_nonce[16] __attribute__((aligned(4)));
static uint32_t wb_sim_enc_nonce_sz = 0;

void wolfboot_sim_reset_flash(void)
{
    memset(wb_sim_boot_part, 0xFF, sizeof(wb_sim_boot_part));
    memset(wb_sim_update_part, 0xFF, sizeof(wb_sim_update_part));
    memset(wb_sim_swap_part, 0xFF, sizeof(wb_sim_swap_part));
}

int wolfboot_sim_load_boot(const uint8_t *img, uint32_t len)
{
    if (img == NULL || len > sizeof(wb_sim_boot_part)) {
        return -1;
    }
    memset(wb_sim_boot_part, 0xFF, sizeof(wb_sim_boot_part));
    memcpy(wb_sim_boot_part, img, len);
    return 0;
}

int wolfboot_sim_load_update(const uint8_t *img, uint32_t len)
{
    if (img == NULL || len > sizeof(wb_sim_update_part)) {
        return -1;
    }
    memset(wb_sim_update_part, 0xFF, sizeof(wb_sim_update_part));
    memcpy(wb_sim_update_part, img, len);
    return 0;
}

uint8_t *wolfboot_sim_boot_ptr(void)
{
    return wb_sim_boot_part;
}

void wolfboot_sim_set_pubkey(const uint8_t *pub, uint32_t sz, uint32_t key_type)
{
    if (pub == NULL || sz > sizeof(wb_sim_pubkey)) {
        wb_sim_pubkey_sz = 0;
        wb_sim_pubkey_type = 0;
        return;
    }
    memcpy(wb_sim_pubkey, pub, sz);
    wb_sim_pubkey_sz = sz;
    wb_sim_pubkey_type = key_type;
}

void wolfboot_sim_set_encrypt_key(const uint8_t *key, uint32_t key_sz,
                                  const uint8_t *nonce, uint32_t nonce_sz)
{
    if (key != NULL && key_sz <= sizeof(wb_sim_enc_key)) {
        memcpy(wb_sim_enc_key, key, key_sz);
        wb_sim_enc_key_sz = key_sz;
    }
    if (nonce != NULL && nonce_sz <= sizeof(wb_sim_enc_nonce)) {
        memcpy(wb_sim_enc_nonce, nonce, nonce_sz);
        wb_sim_enc_nonce_sz = nonce_sz;
    }
}

/* --- wolfBoot KeyStore API --- */

int keystore_num_pubkeys(void)
{
    return (wb_sim_pubkey_sz > 0U) ? 1 : 0;
}

uint8_t *keystore_get_buffer(int id)
{
    if (id != 0 || wb_sim_pubkey_sz == 0U) {
        return NULL;
    }
    return wb_sim_pubkey;
}

int keystore_get_size(int id)
{
    if (id != 0) {
        return -1;
    }
    return (int)wb_sim_pubkey_sz;
}

uint32_t keystore_get_key_type(int id)
{
    if (id != 0) {
        return 0U;
    }
    return wb_sim_pubkey_type;
}

uint32_t keystore_get_mask(int id)
{
    if (id != 0) {
        return 0U;
    }
    return 0xFFFFFFFFU;
}

/* --- wolfBoot Custom Encryption Key API --- */

#if defined(EXT_ENCRYPTED) && defined(CUSTOM_ENCRYPT_KEY)
int wolfBoot_get_encrypt_key(uint8_t *key, uint8_t *nonce)
{
    if (key == NULL || nonce == NULL ||
        wb_sim_enc_key_sz < ENCRYPT_KEY_SIZE ||
        wb_sim_enc_nonce_sz < ENCRYPT_NONCE_SIZE) {
        return -1;
    }
    memcpy(key, wb_sim_enc_key, ENCRYPT_KEY_SIZE);
    memcpy(nonce, wb_sim_enc_nonce, ENCRYPT_NONCE_SIZE);
    return 0;
}
#endif

/* --- wolfBoot Internal Flash HAL --- */

void hal_init(void)
{
}

void hal_prepare_boot(void)
{
}

void hal_flash_unlock(void)
{
}

void hal_flash_lock(void)
{
}

static uint8_t *boot_translate(haladdr_t address, int len)
{
    uintptr_t base = (uintptr_t)wb_sim_boot_part;
    if (len < 0 || (uintptr_t)address < base ||
        (uintptr_t)address + (uintptr_t)len > base + sizeof(wb_sim_boot_part)) {
        return NULL;
    }
    return (uint8_t *)(uintptr_t)address;
}

int hal_flash_write(haladdr_t address, const uint8_t *data, int len)
{
    uint8_t *dst = boot_translate(address, len);
    if (dst == NULL || data == NULL) {
        return -1;
    }
    memcpy(dst, data, (size_t)len);
    return 0;
}

int hal_flash_erase(haladdr_t address, int len)
{
    uint8_t *dst = boot_translate(address, len);
    if (dst == NULL) {
        return -1;
    }
    memset(dst, 0xFF, (size_t)len);
    return 0;
}

void do_boot(const uint32_t *app_offset)
{
    (void)app_offset;
}

void arch_reboot(void)
{
}

/* --- wolfBoot External Flash HAL --- */

static uint8_t *ext_translate(uintptr_t address, int len)
{
    if (len < 0) {
        return NULL;
    }
    if (address >= WOLFBOOT_PARTITION_UPDATE_ADDRESS &&
        address + (uintptr_t)len <= WOLFBOOT_PARTITION_UPDATE_ADDRESS + sizeof(wb_sim_update_part)) {
        return wb_sim_update_part + (address - WOLFBOOT_PARTITION_UPDATE_ADDRESS);
    }
    if (address >= WOLFBOOT_PARTITION_SWAP_ADDRESS &&
        address + (uintptr_t)len <= WOLFBOOT_PARTITION_SWAP_ADDRESS + sizeof(wb_sim_swap_part)) {
        return wb_sim_swap_part + (address - WOLFBOOT_PARTITION_SWAP_ADDRESS);
    }
    return NULL;
}

void ext_flash_unlock(void)
{
}

void ext_flash_lock(void)
{
}

int ext_flash_read(uintptr_t address, uint8_t *data, int len)
{
    uint8_t *src = ext_translate(address, len);
    if (src == NULL || data == NULL) {
        return -1;
    }
    memcpy(data, src, (size_t)len);
    return len;
}

int ext_flash_write(uintptr_t address, const uint8_t *data, int len)
{
    uint8_t *dst = ext_translate(address, len);
    if (dst == NULL || data == NULL) {
        return -1;
    }
    memcpy(dst, data, (size_t)len);
    return 0;
}

int ext_flash_erase(uintptr_t address, int len)
{
    uint8_t *dst = ext_translate(address, len);
    if (dst == NULL) {
        return -1;
    }
    memset(dst, 0xFF, (size_t)len);
    return 0;
}
