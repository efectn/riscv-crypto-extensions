#ifndef MBEDTLS_BENCH_CRYPTO_CONFIG_H
#define MBEDTLS_BENCH_CRYPTO_CONFIG_H

/* Bare-metal platform: static buffer allocator, external deterministic test RNG */
#define MBEDTLS_PLATFORM_C
#define MBEDTLS_PLATFORM_NO_STD_FUNCTIONS
#define MBEDTLS_PLATFORM_MEMORY
#define MBEDTLS_MEMORY_BUFFER_ALLOC_C

/* PSA Crypto core */
#define MBEDTLS_PSA_CRYPTO_C
#define MBEDTLS_PSA_CRYPTO_EXTERNAL_RNG

/* Key types */
#define PSA_WANT_KEY_TYPE_AES               1
#define PSA_WANT_KEY_TYPE_CHACHA20          1
#define PSA_WANT_KEY_TYPE_HMAC              1
#define PSA_WANT_KEY_TYPE_RAW_DATA          1
#define PSA_WANT_KEY_TYPE_DERIVE            1

/* Hash & MAC */
#define PSA_WANT_ALG_SHA_256                1
#define PSA_WANT_ALG_SHA_384                1
#define PSA_WANT_ALG_SHA_512                1
#define PSA_WANT_ALG_HMAC                   1
#define PSA_WANT_ALG_CMAC                   1

/* Ciphers & AEAD */
#define PSA_WANT_ALG_ECB_NO_PADDING         1
#define PSA_WANT_ALG_CBC_NO_PADDING         1
#define PSA_WANT_ALG_CBC_PKCS7              1
#define PSA_WANT_ALG_CTR                    1
#define PSA_WANT_ALG_STREAM_CIPHER          1
#define PSA_WANT_ALG_GCM                    1
#define PSA_WANT_ALG_CHACHA20_POLY1305      1

/* KDFs needed for TLS 1.2 and TLS 1.3 PSK */
#define PSA_WANT_ALG_TLS12_PRF              1
#define PSA_WANT_ALG_TLS12_PSK_TO_MS        1
#define PSA_WANT_ALG_HKDF                   1
#define PSA_WANT_ALG_HKDF_EXTRACT           1
#define PSA_WANT_ALG_HKDF_EXPAND            1

#endif /* MBEDTLS_BENCH_CRYPTO_CONFIG_H */
