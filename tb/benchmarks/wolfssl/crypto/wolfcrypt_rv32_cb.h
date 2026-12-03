#ifndef WOLFCRYPT_RV32_CB_H
#define WOLFCRYPT_RV32_CB_H

#ifdef WOLF_CRYPTO_CB

#define RV32_CRYPTO_DEVID 1

int rv32_wolfcrypt_cb_register(void);
void rv32_wolfcrypt_cb_unregister(void);

#endif /* WOLF_CRYPTO_CB */

#endif /* WOLFCRYPT_RV32_CB_H */
