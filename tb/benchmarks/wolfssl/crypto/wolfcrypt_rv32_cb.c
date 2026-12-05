#include <wolfssl/wolfcrypt/settings.h>

#ifdef WOLF_CRYPTO_CB

#include "wolfcrypt_rv32_cb.h"

#include <wolfssl/wolfcrypt/cryptocb.h>
#include <wolfssl/wolfcrypt/error-crypt.h>
#include <wolfssl/wolfcrypt/aes.h>
#include <wolfssl/wolfcrypt/sha256.h>
#include <wolfssl/wolfcrypt/sha512.h>
#include <wolfssl/wolfcrypt/poly1305.h>
#include <wolfssl/wolfcrypt/cmac.h>
#include <wolfssl/wolfcrypt/sm3.h>
#include <wolfssl/wolfcrypt/sm4.h>

#include "rv32_zkn.h"
#include "rv32_zks.h"

#include <stdint.h>
#include <string.h>

static inline unsigned aes_rounds(const Aes *aes)
{
    return (unsigned)(uintptr_t)aes->devCtx;
}

static void aes_block_enc(const Aes *aes, const uint8_t in[16], uint8_t out[16])
{
    uint32_t s[4];
    s[0] = rv32_load32_le(in + 0);
    s[1] = rv32_load32_le(in + 4);
    s[2] = rv32_load32_le(in + 8);
    s[3] = rv32_load32_le(in + 12);
    rv32_aes_encrypt_block(aes_rounds(aes), (const uint32_t *)aes->key, s);
    rv32_store32_le(out + 0,  s[0]);
    rv32_store32_le(out + 4,  s[1]);
    rv32_store32_le(out + 8,  s[2]);
    rv32_store32_le(out + 12, s[3]);
}

static void aes_block_dec(const Aes *aes, const uint8_t in[16], uint8_t out[16])
{
    uint32_t s[4];
    s[0] = rv32_load32_le(in + 0);
    s[1] = rv32_load32_le(in + 4);
    s[2] = rv32_load32_le(in + 8);
    s[3] = rv32_load32_le(in + 12);
    rv32_aes_decrypt_block(aes_rounds(aes), (const uint32_t *)aes->key, s);
    rv32_store32_le(out + 0,  s[0]);
    rv32_store32_le(out + 4,  s[1]);
    rv32_store32_le(out + 8,  s[2]);
    rv32_store32_le(out + 12, s[3]);
}

static void inc_be128(uint8_t ctr[16])
{
    for (int i = 15; i >= 0; i--) {
        if (++ctr[i] != 0u) {
            break;
        }
    }
}

static void sm4_ensure_rk(wc_Sm4 *sm4, int dec)
{
    enum wc_Sm4KeySchedule schedule = dec ? SM4_RK_RV32_DECRYPT : SM4_RK_RV32_ENCRYPT;
    if (sm4->rk_schedule != schedule) {
        if (dec) {
            rv32_sm4_keysched_dec((uint32_t *)sm4->rk, sm4->key);
        } else {
            rv32_sm4_keysched_enc((uint32_t *)sm4->rk, sm4->key);
        }
        sm4->rk_schedule = schedule;
    }
}

static int poly1305_aead_tag(const byte *poly_key,
                             const byte *aad, word32 aadSz,
                             const byte *ct, word32 ctSz,
                             byte tag_out[16])
{
    static const uint8_t pad[16] = { 0 };
    uint8_t len_blk[16];
    Poly1305 poly;

    int ret = wc_Poly1305SetKey(&poly, poly_key, 32u);
    if (ret != 0) {
        return ret;
    }
    if (aadSz > 0u) {
        ret = wc_Poly1305Update(&poly, aad, aadSz);
        if (ret != 0) {
            return ret;
        }
        if ((aadSz & 15u) != 0u) {
            ret = wc_Poly1305Update(&poly, pad, 16u - (aadSz & 15u));
            if (ret != 0) {
                return ret;
            }
        }
    }
    if (ctSz > 0u) {
        ret = wc_Poly1305Update(&poly, ct, ctSz);
        if (ret != 0) {
            return ret;
        }
        if ((ctSz & 15u) != 0u) {
            ret = wc_Poly1305Update(&poly, pad, 16u - (ctSz & 15u));
            if (ret != 0) {
                return ret;
            }
        }
    }
    rv32_store32_le(len_blk + 0,  aadSz);
    rv32_store32_le(len_blk + 4,  0u);
    rv32_store32_le(len_blk + 8,  ctSz);
    rv32_store32_le(len_blk + 12, 0u);
    ret = wc_Poly1305Update(&poly, len_blk, 16u);
    if (ret != 0) {
        return ret;
    }
    return wc_Poly1305Final(&poly, tag_out);
}

static int handle_chacha20_poly1305(int enc, wc_CryptoInfo *info)
{
    const byte *key   = enc ? info->cipher.chacha20_poly1305_enc.inKey   : info->cipher.chacha20_poly1305_dec.inKey;
    const byte *iv    = enc ? info->cipher.chacha20_poly1305_enc.inIV    : info->cipher.chacha20_poly1305_dec.inIV;
    const byte *aad   = enc ? info->cipher.chacha20_poly1305_enc.inAAD   : info->cipher.chacha20_poly1305_dec.inAAD;
    word32      aadSz = enc ? info->cipher.chacha20_poly1305_enc.inAADSz : info->cipher.chacha20_poly1305_dec.inAADSz;
    const byte *in    = enc ? info->cipher.chacha20_poly1305_enc.in      : info->cipher.chacha20_poly1305_dec.in;
    word32      inSz  = enc ? info->cipher.chacha20_poly1305_enc.inSz    : info->cipher.chacha20_poly1305_dec.inSz;
    byte       *out   = enc ? info->cipher.chacha20_poly1305_enc.out     : info->cipher.chacha20_poly1305_dec.out;

    uint8_t poly_key[32] = { 0 };
    uint8_t tag[16];

    rv32_chacha20_crypt(key, iv, 0u, poly_key, poly_key, 32u);

    if (enc) {
        if (inSz > 0u) {
            rv32_chacha20_crypt(key, iv, 1u, in, out, inSz);
        }
        return poly1305_aead_tag(poly_key, aad, aadSz, out, inSz,
                                 info->cipher.chacha20_poly1305_enc.outAuthTag);
    }

    int ret = poly1305_aead_tag(poly_key, aad, aadSz, in, inSz, tag);
    if (ret != 0) {
        return ret;
    }

    uint8_t diff = 0;
    for (int i = 0; i < 16; i++) {
        diff |= (uint8_t)(tag[i] ^ info->cipher.chacha20_poly1305_dec.inAuthTag[i]);
    }
    if (diff != 0u) {
        if (inSz > 0u) {
            XMEMSET(out, 0, inSz);
        }
        return MAC_CMP_FAILED_E;
    }
    if (inSz > 0u) {
        rv32_chacha20_crypt(key, iv, 1u, in, out, inSz);
    }
    return 0;
}

static int handle_sha256(wc_Sha256 *sha, int is224,
                         const byte *in, word32 inSz, byte *digest)
{
    uint8_t *buf = (uint8_t *)sha->buffer;
    if (in != NULL && inSz > 0u) {
        size_t used = (size_t)sha->buffLen;
        rv32_sha256_update((uint32_t *)sha->digest, buf, used, in, inSz);
        uint32_t old_lo = sha->loLen;
        sha->loLen += inSz;
        if (sha->loLen < old_lo) {
            sha->hiLen++;
        }
        sha->buffLen = (word32)((used + inSz) & 63u);
    }
    if (digest != NULL) {
        uint64_t total = ((uint64_t)sha->hiLen << 32) | sha->loLen;
        rv32_sha256_finish((const uint32_t *)sha->digest, buf, total, digest, is224 ? 7u : 8u);
        rv32_sha256_init((uint32_t *)sha->digest, is224);
        sha->buffLen = 0;
        sha->loLen = 0;
        sha->hiLen = 0;
    }
    return 0;
}

static int handle_sha512(wc_Sha512 *sha, int is384,
                         const byte *in, word32 inSz, byte *digest)
{
    uint8_t *buf = (uint8_t *)sha->buffer;
    if (in != NULL && inSz > 0u) {
        size_t used = (size_t)sha->buffLen;
        rv32_sha512_update(sha->digest, buf, used, in, inSz);
        uint64_t old_lo = sha->loLen;
        sha->loLen += inSz;
        if (sha->loLen < old_lo) {
            sha->hiLen++;
        }
        sha->buffLen = (word32)((used + inSz) & 127u);
    }
    if (digest != NULL) {
        rv32_sha512_finish(sha->digest, buf, sha->loLen, sha->hiLen,
                           digest, is384 ? 6u : 8u);
        rv32_sha512_init(sha->digest, is384);
        sha->buffLen = 0;
        sha->loLen = 0;
        sha->hiLen = 0;
    }
    return 0;
}

static int handle_sm3(wc_Sm3 *sm3, const byte *in, word32 inSz, byte *digest)
{
    uint8_t *buf = (uint8_t *)sm3->buffer;
    if (in != NULL && inSz > 0u) {
        size_t used = (size_t)sm3->buffLen;
        rv32_sm3_update((uint32_t *)sm3->digest, buf, used, in, inSz);
        uint32_t old_lo = sm3->loLen;
        sm3->loLen += inSz;
        if (sm3->loLen < old_lo) {
            sm3->hiLen++;
        }
        sm3->buffLen = (word32)((used + inSz) & 63u);
    }
    if (digest != NULL) {
        uint64_t total = ((uint64_t)sm3->hiLen << 32) | sm3->loLen;
        rv32_sm3_finish((const uint32_t *)sm3->digest, buf, total, digest);
        rv32_sm3_init((uint32_t *)sm3->digest);
        sm3->buffLen = 0;
        sm3->loLen = 0;
        sm3->hiLen = 0;
    }
    return 0;
}

static int rv32_wolfcrypt_cb(int devId, wc_CryptoInfo *info, void *ctx)
{
    (void)devId;
    (void)ctx;

    if (info == NULL) {
        return BAD_FUNC_ARG;
    }

    if (info->algo_type == WC_ALGO_TYPE_SETKEY) {
        if (info->setkey.type == WC_SETKEY_AES) {
            Aes *aes = (Aes *)info->setkey.obj;
            const uint8_t *key = (const uint8_t *)info->setkey.key;
            word32 keySz = info->setkey.keySz;
            if (aes == NULL || key == NULL ||
                (keySz != 16u && keySz != 24u && keySz != 32u)) {
                return BAD_FUNC_ARG;
            }
            unsigned nr = (info->setkey.flags == AES_DECRYPTION)
                ? rv32_aes_keysched_dec((uint32_t *)aes->key, key, keySz)
                : rv32_aes_keysched_enc((uint32_t *)aes->key, key, keySz);
            aes->devCtx = (void *)(uintptr_t)nr;
            aes->rounds = nr;
            return 0;
        }
    return CRYPTOCB_UNAVAILABLE;
    }

    if (info->algo_type == WC_ALGO_TYPE_CIPHER) {
        switch (info->cipher.type) {
            case WC_CIPHER_AES:
            case WC_CIPHER_AES_ECB: {
                Aes *aes = info->cipher.aesecb.aes;
                const byte *in = info->cipher.aesecb.in;
                byte *out = info->cipher.aesecb.out;
                word32 sz = info->cipher.aesecb.sz;
                if (aes == NULL || aes_rounds(aes) == 0u) {
                return CRYPTOCB_UNAVAILABLE;
                }
                for (word32 i = 0; i < sz; i += 16u) {
                    if (info->cipher.enc) {
                        aes_block_enc(aes, in + i, out + i);
                    } else {
                        aes_block_dec(aes, in + i, out + i);
                    }
                }
                return 0;
            }
            case WC_CIPHER_AES_CBC: {
                Aes *aes = info->cipher.aescbc.aes;
                if (aes == NULL || aes_rounds(aes) == 0u) {
                return CRYPTOCB_UNAVAILABLE;
                }
                if (info->cipher.enc) {
                    rv32_aes_cbc_encrypt(aes_rounds(aes), (const uint32_t *)aes->key,
                                         (uint8_t *)aes->reg,
                                         info->cipher.aescbc.in,
                                         info->cipher.aescbc.out,
                                         info->cipher.aescbc.sz);
                } else {
                    rv32_aes_cbc_decrypt(aes_rounds(aes), (const uint32_t *)aes->key,
                                         (uint8_t *)aes->reg,
                                         info->cipher.aescbc.in,
                                         info->cipher.aescbc.out,
                                         info->cipher.aescbc.sz);
                }
                return 0;
            }
            case WC_CIPHER_AES_CTR: {
                Aes *aes = info->cipher.aesctr.aes;
                const byte *in = info->cipher.aesctr.in;
                byte *out = info->cipher.aesctr.out;
                word32 sz = info->cipher.aesctr.sz;
                if (aes == NULL || aes_rounds(aes) == 0u) {
                return CRYPTOCB_UNAVAILABLE;
                }
                uint8_t *tmp = (uint8_t *)aes->tmp;
                uint8_t *reg = (uint8_t *)aes->reg;
                while (sz > 0u && aes->left > 0u) {
                    word32 used = 16u - aes->left;
                    *out++ = *in++ ^ tmp[used];
                    aes->left--;
                    sz--;
                }
                if (sz >= 16u) {
                    size_t nblk = sz / 16u;
                    rv32_aes_ctr_blocks(aes_rounds(aes), (const uint32_t *)aes->key,
                                        reg, in, out, nblk);
                    in += nblk * 16u;
                    out += nblk * 16u;
                    sz -= (word32)(nblk * 16u);
                }
                if (sz > 0u) {
                    aes_block_enc(aes, reg, tmp);
                    inc_be128(reg);
                    for (word32 i = 0; i < sz; i++) {
                        out[i] = in[i] ^ tmp[i];
                    }
                    aes->left = 16u - sz;
                }
                return 0;
            }
            case WC_CIPHER_AES_GCM: {
                int r;
                if (info->cipher.enc) {
                    const wc_CryptoCb_AesAuthEnc *p = &info->cipher.aesgcm_enc;
                    r = rv32_aes_gcm_encrypt(aes_rounds(p->aes), (const uint32_t *)p->aes->key,
                                             p->iv, p->ivSz, p->authIn, p->authInSz,
                                             p->in, p->out, p->sz, p->authTag, p->authTagSz);
                } else {
                    const wc_CryptoCb_AesAuthDec *p = &info->cipher.aesgcm_dec;
                    r = rv32_aes_gcm_decrypt(aes_rounds(p->aes), (const uint32_t *)p->aes->key,
                                             p->iv, p->ivSz, p->authIn, p->authInSz,
                                             p->in, p->out, p->sz, p->authTag, p->authTagSz);
                }
                return (r == 0) ? 0 : (r == -2 ? AES_GCM_AUTH_E : BAD_FUNC_ARG);
            }
            case WC_CIPHER_AES_CCM: {
                int r;
                if (info->cipher.enc) {
                    const wc_CryptoCb_AesAuthEnc *p = &info->cipher.aesccm_enc;
                    r = rv32_aes_ccm_encrypt(aes_rounds(p->aes), (const uint32_t *)p->aes->key,
                                             p->nonce, p->nonceSz, p->authIn, p->authInSz,
                                             p->in, p->out, p->sz, p->authTag, p->authTagSz);
                } else {
                    const wc_CryptoCb_AesAuthDec *p = &info->cipher.aesccm_dec;
                    r = rv32_aes_ccm_decrypt(aes_rounds(p->aes), (const uint32_t *)p->aes->key,
                                             p->nonce, p->nonceSz, p->authIn, p->authInSz,
                                             p->in, p->out, p->sz, p->authTag, p->authTagSz);
                }
                return (r == 0) ? 0 : (r == -2 ? AES_CCM_AUTH_E : BAD_FUNC_ARG);
            }
            case WC_CIPHER_CHACHA:
                return handle_chacha20_poly1305(info->cipher.enc, info);

            case WC_CIPHER_SM4_ECB: {
                wc_Sm4 *sm4 = info->cipher.sm4ecb.sm4;
                sm4_ensure_rk(sm4, !info->cipher.enc);
                rv32_sm4_ecb_crypt((const uint32_t *)sm4->rk, info->cipher.sm4ecb.in,
                                   info->cipher.sm4ecb.out, info->cipher.sm4ecb.sz);
                return 0;
            }
            case WC_CIPHER_SM4_CBC: {
                wc_Sm4 *sm4 = info->cipher.sm4cbc.sm4;
                sm4_ensure_rk(sm4, !info->cipher.enc);
                if (info->cipher.enc) {
                    rv32_sm4_cbc_encrypt((const uint32_t *)sm4->rk, sm4->iv,
                                         info->cipher.sm4cbc.in, info->cipher.sm4cbc.out,
                                         info->cipher.sm4cbc.sz);
                } else {
                    rv32_sm4_cbc_decrypt((const uint32_t *)sm4->rk, sm4->iv,
                                         info->cipher.sm4cbc.in, info->cipher.sm4cbc.out,
                                         info->cipher.sm4cbc.sz);
                }
                return 0;
            }
            case WC_CIPHER_SM4_CTR: {
                wc_Sm4 *sm4 = info->cipher.sm4ctr.sm4;
                const byte *in = info->cipher.sm4ctr.in;
                byte *out = info->cipher.sm4ctr.out;
                word32 sz = info->cipher.sm4ctr.sz;
                sm4_ensure_rk(sm4, 0);
                while (sz > 0u && sm4->left > 0u) {
                    word32 used = 16u - sm4->left;
                    *out++ = *in++ ^ sm4->tmp[used];
                    sm4->left--;
                    sz--;
                }
                if (sz >= 16u) {
                    word32 aligned = sz & ~15u;
                    rv32_sm4_ctr_crypt((const uint32_t *)sm4->rk, sm4->iv, in, out, aligned);
                    in += aligned;
                    out += aligned;
                    sz -= aligned;
                }
                if (sz > 0u) {
                    rv32_sm4_crypt_block((const uint32_t *)sm4->rk, sm4->iv, sm4->tmp);
                    inc_be128(sm4->iv);
                    for (word32 i = 0; i < sz; i++) {
                        out[i] = in[i] ^ sm4->tmp[i];
                    }
                    sm4->left = 16u - sz;
                }
                return 0;
            }
            case WC_CIPHER_SM4_GCM: {
                int r;
                if (info->cipher.enc) {
                    wc_CryptoCb_Sm4AuthEnc *p = &info->cipher.sm4gcm_enc;
                    sm4_ensure_rk(p->sm4, 0);
                    r = rv32_sm4_gcm_encrypt((const uint32_t *)p->sm4->rk,
                                             p->nonce, p->nonceSz, p->authIn, p->authInSz,
                                             p->in, p->out, p->sz, p->authTag, p->authTagSz);
                } else {
                    wc_CryptoCb_Sm4AuthDec *p = &info->cipher.sm4gcm_dec;
                    sm4_ensure_rk(p->sm4, 0);
                    r = rv32_sm4_gcm_decrypt((const uint32_t *)p->sm4->rk,
                                             p->nonce, p->nonceSz, p->authIn, p->authInSz,
                                             p->in, p->out, p->sz, p->authTag, p->authTagSz);
                }
                return (r == 0) ? 0 : (r == -2 ? AES_GCM_AUTH_E : BAD_FUNC_ARG);
            }
            default:
            return CRYPTOCB_UNAVAILABLE;
        }
    }

    if (info->algo_type == WC_ALGO_TYPE_HASH) {
        switch (info->hash.type) {
            case WC_HASH_TYPE_SHA224:
                return handle_sha256(info->hash.sha224, 1,
                                     info->hash.in, info->hash.inSz, info->hash.digest);
            case WC_HASH_TYPE_SHA256:
                return handle_sha256(info->hash.sha256, 0,
                                     info->hash.in, info->hash.inSz, info->hash.digest);
            case WC_HASH_TYPE_SHA384:
                return handle_sha512(info->hash.sha384, 1,
                                     info->hash.in, info->hash.inSz, info->hash.digest);
            case WC_HASH_TYPE_SHA512:
                return handle_sha512(info->hash.sha512, 0,
                                     info->hash.in, info->hash.inSz, info->hash.digest);
            case WC_HASH_TYPE_SM3:
                return handle_sm3(info->hash.sm3,
                                  info->hash.in, info->hash.inSz, info->hash.digest);
            default:
                return CRYPTOCB_UNAVAILABLE;
        }
    }

    if (info->algo_type == WC_ALGO_TYPE_CMAC) {
        if (info->cmac.type == WC_CMAC_AES &&
            info->cmac.key != NULL && info->cmac.out != NULL && info->cmac.outSz != NULL) {
            word32 want = *info->cmac.outSz;
            if (want == 0u || want > 16u) {
                return BAD_FUNC_ARG;
            }
            int r = rv32_aes_cmac(info->cmac.key, info->cmac.keySz,
                                  info->cmac.in, info->cmac.inSz,
                                  info->cmac.out, want);
            return (r == 0) ? 0 : BAD_FUNC_ARG;
        }
        return CRYPTOCB_UNAVAILABLE;
    }

    return CRYPTOCB_UNAVAILABLE;
}

#ifdef WOLF_CRYPTO_CB_FIND
static int rv32_find_dev_cb(int devId, int algoType)
{
    (void)algoType;
    return (devId == INVALID_DEVID) ? RV32_CRYPTO_DEVID : devId;
}
#endif

int rv32_wolfcrypt_cb_register(void)
{
    int ret = wc_CryptoCb_RegisterDevice(RV32_CRYPTO_DEVID, rv32_wolfcrypt_cb, NULL);
#ifdef WOLF_CRYPTO_CB_FIND
    if (ret == 0) {
        wc_CryptoCb_SetDeviceFindCb(rv32_find_dev_cb);
    }
#endif
    return ret;
}

void rv32_wolfcrypt_cb_unregister(void)
{
#ifdef WOLF_CRYPTO_CB_FIND
    wc_CryptoCb_SetDeviceFindCb(NULL);
#endif
    wc_CryptoCb_UnRegisterDevice(RV32_CRYPTO_DEVID);
}

#endif /* WOLF_CRYPTO_CB */
