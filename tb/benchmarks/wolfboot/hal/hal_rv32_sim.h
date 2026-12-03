#ifndef HAL_RV32_SIM_H
#define HAL_RV32_SIM_H

#include <stdint.h>
#include <stddef.h>

void wolfboot_sim_reset_flash(void);
int  wolfboot_sim_load_boot(const uint8_t *img, uint32_t len);
int  wolfboot_sim_load_update(const uint8_t *img, uint32_t len);
uint8_t *wolfboot_sim_boot_ptr(void);

void wolfboot_sim_set_pubkey(const uint8_t *pub, uint32_t sz, uint32_t key_type);
void wolfboot_sim_set_encrypt_key(const uint8_t *key, uint32_t key_sz,
                                  const uint8_t *nonce, uint32_t nonce_sz);

#endif /* HAL_RV32_SIM_H */
