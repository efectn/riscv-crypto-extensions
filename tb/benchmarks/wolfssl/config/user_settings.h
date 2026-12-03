#ifndef WOLFSSL_RV32_USER_SETTINGS_H
#define WOLFSSL_RV32_USER_SETTINGS_H

#include <stdint.h>
#include <stddef.h>

/* --- Bare-metal RV32 environment --- */
#define SINGLE_THREADED
#define NO_FILESYSTEM
#define NO_WOLFSSL_DIR
#define NO_WRITEV
#define NO_MAIN_DRIVER
#define NO_DEV_RANDOM
#define NO_ASN_TIME
#define NO_ERROR_STRINGS
#define WOLFSSL_USER_IO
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
#define WC_NO_CACHE_RESISTANT
#define HAVE_AES_CBC
#define HAVE_AES_ECB
#define HAVE_AESGCM
#define GCM_TABLE_4BIT
#define HAVE_AESCCM
#define WOLFSSL_AES_COUNTER
#define WOLFSSL_AES_DIRECT
#define WOLFSSL_AES_XTS
#define WOLFSSL_CMAC
#define HAVE_CHACHA
#define HAVE_POLY1305
#define HAVE_ONE_TIME_AUTH

/* --- Hashes, MACs, KDFs, DRBG --- */
#define WOLFSSL_SHA224
#define WOLFSSL_SHA384
#define WOLFSSL_SHA512
#define HAVE_HKDF
#define HAVE_PBKDF2
#define HAVE_HASHDRBG

/* --- ShangMi (SM3 + SM4) --- */
#define WOLFSSL_SM3
#define WOLFSSL_SM4
#define WOLFSSL_SM4_ECB
#define WOLFSSL_SM4_CBC
#define WOLFSSL_SM4_CTR
#define WOLFSSL_SM4_GCM

/* --- TLS 1.2, TLS 1.3 & DTLS 1.3 --- */
#define WOLFSSL_TLS13
#define WOLFSSL_DTLS
#define WOLFSSL_DTLS13
#define WOLFSSL_SEND_HRR_COOKIE
#define HAVE_TLS_EXTENSIONS
#define HAVE_SUPPORTED_CURVES
#define HAVE_EXTENDED_MASTER
#define HAVE_ENCRYPT_THEN_MAC
#define HAVE_PSK
#define WOLFSSL_STATIC_PSK
#define NO_OLD_TLS
#define NO_SESSION_CACHE

/* --- RV32 Crypto Callback hook (enabled for crypto & test builds) --- */
#if defined(WOLFSSL_RV32_CRYPTO) || defined(WOLFSSL_RV32_TEST)
#define WOLF_CRYPTO_CB
#define WOLF_CRYPTO_CB_SETKEY
#define WOLF_CRYPTO_CB_FIND
#define WC_AES_DIRECT_CRYPTO_CB
#endif

/* Avoid 64-bit assumption on RV32 */
#define SIZEOF_LONG 4
#define SIZEOF_LONG_LONG 8

#endif /* WOLFSSL_RV32_USER_SETTINGS_H */
