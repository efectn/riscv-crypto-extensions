#ifndef WOLF_CRYPT_SM3_H
#define WOLF_CRYPT_SM3_H

#include <wolfssl/wolfcrypt/types.h>

#ifdef WOLFSSL_SM3

#ifdef __cplusplus
extern "C" {
#endif

enum {
    WC_SM3              = WC_HASH_TYPE_SM3,
    WC_SM3_BLOCK_SIZE   = 64,
    WC_SM3_DIGEST_SIZE  = 32,
    WC_SM3_PAD_SIZE     = 56
};

typedef struct wc_Sm3 {
    word32  digest[WC_SM3_DIGEST_SIZE / sizeof(word32)];
    word32  buffer[WC_SM3_BLOCK_SIZE  / sizeof(word32)];
    word32  buffLen;
    word32  loLen;
    word32  hiLen;
    word32  flags;
    void*   heap;
#ifdef WOLF_CRYPTO_CB
    int     devId;
    void*   devCtx;
#endif
} wc_Sm3;

WOLFSSL_API int  wc_InitSm3(wc_Sm3* sm3, void* heap, int devId);
WOLFSSL_API int  wc_Sm3Update(wc_Sm3* sm3, const byte* data, word32 len);
WOLFSSL_API int  wc_Sm3Final(wc_Sm3* sm3, byte* hash);
WOLFSSL_API int  wc_Sm3FinalRaw(wc_Sm3* sm3, byte* hash);
WOLFSSL_API int  wc_Sm3GetHash(wc_Sm3* sm3, byte* hash);
WOLFSSL_API int  wc_Sm3Copy(wc_Sm3* src, wc_Sm3* dst);
WOLFSSL_API void wc_Sm3Free(wc_Sm3* sm3);
WOLFSSL_API int  wc_Sm3SetFlags(wc_Sm3* sm3, word32 flags);
WOLFSSL_API int  wc_Sm3GetFlags(wc_Sm3* sm3, word32* flags);
WOLFSSL_API int  wc_Sm3Hash_ex(const byte* data, word32 len, byte* hash,
                               void* heap, int devId);
WOLFSSL_API int  wc_Sm3Hash(const byte* data, word32 len, byte* hash);

#ifdef __cplusplus
}
#endif

#endif /* WOLFSSL_SM3 */
#endif /* WOLF_CRYPT_SM3_H */
