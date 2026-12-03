#ifndef WOLFBOOT_RV32_USER_SETTINGS_H
#define WOLFBOOT_RV32_USER_SETTINGS_H

#include <stdint.h>
#include <stddef.h>

/* --- Bare-metal RV32 environment --- */
#define WOLFCRYPT_ONLY
#define NO_OLD_TLS
#define SINGLE_THREADED
#define NO_FILESYSTEM
#define NO_WOLFSSL_DIR
#define NO_WRITEV
#define NO_MAIN_DRIVER
#define NO_DEV_RANDOM
#define NO_ASN_TIME
#define NO_ERROR_STRINGS
#define NO_SIG_WRAPPER
#define WOLFSSL_NO_SOCK
#define USER_TICKS
#define BENCH_EMBEDDED

/* Keep stack usage well within sim_model/linker.ld's 4 KiB stack */
#define WOLFSSL_SMALL_STACK
#define WOLFSSL_SMALL_STACK_CACHE

/* Deterministic bare-metal RNG seed (implemented in wolfssl_baremetal.h) */
extern int rv32_wolf_rand_seed(uint8_t *output, uint32_t sz);
#define CUSTOM_RAND_GENERATE_SEED rv32_wolf_rand_seed

/* --- Math & Asymmetric (32-bit Single Precision) --- */
#define WOLFSSL_SP_MATH_ALL
#define WOLFSSL_HAVE_SP_ECC
#define WOLFSSL_SP_256
#define HAVE_ECC
#define ECC_TIMING_RESISTANT
#define HAVE_ED25519
#define HAVE_CURVE25519
#define NO_RSA
#define NO_DH
#define NO_DSA
#define NO_DES3
#define NO_RC4
#define NO_MD4
#define NO_MD5
#define NO_RABBIT
#define NO_HC128

/* --- Symmetric & AEAD --- */
/* Critical on cacheless CV32E40X: disables 4 KiB T-table scan in reference AES */
#define WC_NO_CACHE_RESISTANT
#define HAVE_AES_CBC
#define HAVE_AES_ECB
#define HAVE_AESGCM
#define GCM_TABLE_4BIT
#define HAVE_AESCCM
#define WOLFSSL_AES_COUNTER
#define WOLFSSL_AES_DIRECT
#define WOLFSSL_CMAC
#define HAVE_CHACHA
#define HAVE_POLY1305
#define HAVE_ONE_TIME_AUTH

/* --- Hashes --- */
#define WOLFSSL_SHA224
#define WOLFSSL_SHA384
#define WOLFSSL_SHA512
#define HAVE_PBKDF2

/* --- ShangMi (included for shared wolfcrypt_rv32_cb.c; GC'd if unused) --- */
#define WOLFSSL_SM3
#define WOLFSSL_SM4
#define WOLFSSL_SM4_ECB
#define WOLFSSL_SM4_CBC
#define WOLFSSL_SM4_CTR
#define WOLFSSL_SM4_GCM

/* --- RV32 Crypto Callback hook (enabled for crypto & test builds) --- */
#if defined(WOLFBOOT_RV32_CRYPTO) || defined(WOLFBOOT_RV32_TEST)
#define WOLF_CRYPTO_CB
#define WOLF_CRYPTO_CB_SETKEY
#define WOLF_CRYPTO_CB_FIND
#define WC_AES_DIRECT_CRYPTO_CB
#endif

/* Avoid 64-bit assumptions on RV32 */
#define SIZEOF_LONG 4
#define SIZEOF_LONG_LONG 8

#endif /* WOLFBOOT_RV32_USER_SETTINGS_H */
