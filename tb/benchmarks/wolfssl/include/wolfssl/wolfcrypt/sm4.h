#ifndef WOLF_CRYPT_SM4_H
#define WOLF_CRYPT_SM4_H

#include <wolfssl/wolfcrypt/types.h>

#ifdef WOLFSSL_SM4

#ifdef __cplusplus
extern "C" {
#endif

enum {
    SM4_BLOCK_SIZE  = 16,
    SM4_KEY_SIZE    = 16,
    SM4_IV_SIZE     = 16,
    SM4_ENC_TYPE    = 1,
    SM4_DEC_TYPE    = 0
};

enum wc_Sm4KeySchedule {
    SM4_RK_EMPTY,
    SM4_RK_SOFTWARE,
    SM4_RK_RV32_ENCRYPT,
    SM4_RK_RV32_DECRYPT
};

typedef struct wc_Sm4 {
    word32  rk[32];
    byte    key[SM4_KEY_SIZE];
    byte    iv[SM4_IV_SIZE];
    word32  left;
    byte    tmp[SM4_BLOCK_SIZE];
    enum wc_Sm4KeySchedule rk_schedule;
    void*   heap;
#ifdef WOLF_CRYPTO_CB
    int     devId;
#endif
} wc_Sm4;

WOLFSSL_API int  wc_Sm4Init(wc_Sm4* sm4, void* heap, int devId);
WOLFSSL_API void wc_Sm4Free(wc_Sm4* sm4);
WOLFSSL_API int  wc_Sm4SetKey(wc_Sm4* sm4, const byte* key, word32 len);
WOLFSSL_API int  wc_Sm4SetIV(wc_Sm4* sm4, const byte* iv);

#ifdef WOLFSSL_SM4_ECB
WOLFSSL_API int  wc_Sm4EcbEncrypt(wc_Sm4* sm4, byte* out, const byte* in, word32 sz);
WOLFSSL_API int  wc_Sm4EcbDecrypt(wc_Sm4* sm4, byte* out, const byte* in, word32 sz);
#endif

#ifdef WOLFSSL_SM4_CBC
WOLFSSL_API int  wc_Sm4CbcEncrypt(wc_Sm4* sm4, byte* out, const byte* in, word32 sz);
WOLFSSL_API int  wc_Sm4CbcDecrypt(wc_Sm4* sm4, byte* out, const byte* in, word32 sz);
#endif

#ifdef WOLFSSL_SM4_CTR
WOLFSSL_API int  wc_Sm4CtrEncrypt(wc_Sm4* sm4, byte* out, const byte* in, word32 sz);
#endif

#ifdef WOLFSSL_SM4_GCM
WOLFSSL_API int  wc_Sm4GcmSetKey(wc_Sm4* sm4, const byte* key, word32 len);
WOLFSSL_API int  wc_Sm4GcmEncrypt(wc_Sm4* sm4, byte* out, const byte* in, word32 sz,
                                  const byte* iv, word32 ivSz,
                                  byte* authTag, word32 authTagSz,
                                  const byte* authIn, word32 authInSz);
WOLFSSL_API int  wc_Sm4GcmDecrypt(wc_Sm4* sm4, byte* out, const byte* in, word32 sz,
                                  const byte* iv, word32 ivSz,
                                  const byte* authTag, word32 authTagSz,
                                  const byte* authIn, word32 authInSz);
#endif

#ifdef __cplusplus
}
#endif

#endif /* WOLFSSL_SM4 */
#endif /* WOLF_CRYPT_SM4_H */
