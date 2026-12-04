#ifndef MCUBOOT_PSA_CONFIG_H
#define MCUBOOT_PSA_CONFIG_H

/* Bare-metal platform: static buffer allocator, external deterministic test RNG */
#define MBEDTLS_PLATFORM_C
#define MBEDTLS_PLATFORM_NO_STD_FUNCTIONS
#define MBEDTLS_PLATFORM_MEMORY
#define MBEDTLS_MEMORY_BUFFER_ALLOC_C

/* ASN.1 parsing needed by MCUboot key parsers */
#define MBEDTLS_ASN1_PARSE_C

/* PSA Crypto core */
#define MBEDTLS_PSA_CRYPTO_C
#define MBEDTLS_PSA_CRYPTO_EXTERNAL_RNG

/* Hash algorithms */
#define PSA_WANT_ALG_SHA_256                1
#define PSA_WANT_ALG_SHA_384                1
#define PSA_WANT_ALG_SHA_512                1

/* Symmetric ciphers (AES-CTR for image payload, AES-ECB for RFC 3394 AES-KW) */
#define PSA_WANT_KEY_TYPE_AES               1
#define PSA_WANT_ALG_CTR                    1
#define PSA_WANT_ALG_ECB_NO_PADDING         1

/* MAC & KDF (needed for ECIES-P256 key unwrap) */
#define PSA_WANT_KEY_TYPE_HMAC              1
#define PSA_WANT_KEY_TYPE_RAW_DATA          1
#define PSA_WANT_KEY_TYPE_DERIVE            1
#define PSA_WANT_ALG_HMAC                   1
#define PSA_WANT_ALG_HKDF                   1
#define PSA_WANT_ALG_HKDF_EXTRACT           1
#define PSA_WANT_ALG_HKDF_EXPAND            1

/* ECDSA (P-256 and P-384) & ECDH (P-256 for ECIES) */
#define MBEDTLS_ECP_NIST_OPTIM
#define MBEDTLS_ECP_FIXED_POINT_OPTIM       1
#define PSA_WANT_ALG_ECDSA                  1
#define PSA_WANT_ALG_ECDH                   1
#define PSA_WANT_ECC_SECP_R1_256            1
#define PSA_WANT_ECC_SECP_R1_384            1
#define PSA_WANT_KEY_TYPE_ECC_PUBLIC_KEY    1
#define PSA_WANT_KEY_TYPE_ECC_KEY_PAIR_BASIC  1
#define PSA_WANT_KEY_TYPE_ECC_KEY_PAIR_IMPORT 1
#define PSA_WANT_KEY_TYPE_ECC_KEY_PAIR_DERIVE 1

/* RSA-PSS verification (RSA-2048) */
#define PSA_WANT_ALG_RSA_PSS                1
#define PSA_WANT_KEY_TYPE_RSA_PUBLIC_KEY    1

#endif /* MCUBOOT_PSA_CONFIG_H */
