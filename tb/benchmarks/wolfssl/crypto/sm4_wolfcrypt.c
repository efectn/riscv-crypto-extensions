#include <wolfssl/wolfcrypt/settings.h>

#ifdef WOLFSSL_SM4

#include <wolfssl/wolfcrypt/sm4.h>
#include <wolfssl/wolfcrypt/error-crypt.h>
#include <wolfssl/wolfcrypt/misc.h>
#ifdef WOLF_CRYPTO_CB
#include <wolfssl/wolfcrypt/cryptocb.h>
#endif

#include <string.h>

static const uint8_t SM4_SBOX[256] = {
    0xd6,0x90,0xe9,0xfe,0xcc,0xe1,0x3d,0xb7,0x16,0xb6,0x14,0xc2,0x28,0xfb,0x2c,0x05,
    0x2b,0x67,0x9a,0x76,0x2a,0xbe,0x04,0xc3,0xaa,0x44,0x13,0x26,0x49,0x86,0x06,0x99,
    0x9c,0x42,0x50,0xf4,0x91,0xef,0x98,0x7a,0x33,0x54,0x0b,0x43,0xed,0xcf,0xac,0x62,
    0xe4,0xb3,0x1c,0xa9,0xc9,0x08,0xe8,0x95,0x80,0xdf,0x94,0xfa,0x75,0x8f,0x3f,0xa6,
    0x47,0x07,0xa7,0xfc,0xf3,0x73,0x17,0xba,0x83,0x59,0x3c,0x19,0xe6,0x85,0x4f,0xa8,
    0x68,0x6b,0x81,0xb2,0x71,0x64,0xda,0x8b,0xf8,0xeb,0x0f,0x4b,0x70,0x56,0x9d,0x35,
    0x1e,0x24,0x0e,0x5e,0x63,0x58,0xd1,0xa2,0x25,0x22,0x7c,0x3b,0x01,0x21,0x78,0x87,
    0xd4,0x00,0x46,0x57,0x9f,0xd3,0x27,0x52,0x4c,0x36,0x02,0xe7,0xa0,0xc4,0xc8,0x9e,
    0xea,0xbf,0x8a,0xd2,0x40,0xc7,0x38,0xb5,0xa3,0xf7,0xf2,0xce,0xf9,0x61,0x15,0xa1,
    0xe0,0xae,0x5d,0xa4,0x9b,0x34,0x1a,0x55,0xad,0x93,0x32,0x30,0xf5,0x8c,0xb1,0xe3,
    0x1d,0xf6,0xe2,0x2e,0x82,0x66,0xca,0x60,0xc0,0x29,0x23,0xab,0x0d,0x53,0x4e,0x6f,
    0xd5,0xdb,0x37,0x45,0xde,0xfd,0x8e,0x2f,0x03,0xff,0x6a,0x72,0x6d,0x6c,0x5b,0x51,
    0x8d,0x1b,0xaf,0x92,0xbb,0xdd,0xbc,0x7f,0x11,0xd9,0x5c,0x41,0x1f,0x10,0x5a,0xd8,
    0x0a,0xc1,0x31,0x88,0xa5,0xcd,0x7b,0xbd,0x2d,0x74,0xd0,0x12,0xb8,0xe5,0xb4,0xb0,
    0x89,0x69,0x97,0x4a,0x0c,0x96,0x77,0x7e,0x65,0xb9,0xf1,0x09,0xc5,0x6e,0xc6,0x84,
    0x18,0xf0,0x7d,0xec,0x3a,0xdc,0x4d,0x20,0x79,0xee,0x5f,0x3e,0xd7,0xcb,0x39,0x48
};

static const uint32_t SM4_SW_FK[4] = {
    0xA3B1BAC6u, 0x56AA3350u, 0x677D9197u, 0xB27022DCu
};

static const uint32_t SM4_SW_CK[32] = {
    0x00070E15u, 0x1C232A31u, 0x383F464Du, 0x545B6269u,
    0x70777E85u, 0x8C939AA1u, 0xA8AFB6BDu, 0xC4CBD2D9u,
    0xE0E7EEF5u, 0xFC030A11u, 0x181F262Du, 0x343B4249u,
    0x50575E65u, 0x6C737A81u, 0x888F969Du, 0xA4ABB2B9u,
    0xC0C7CED5u, 0xDCE3EAF1u, 0xF8FF060Du, 0x141B2229u,
    0x30373E45u, 0x4C535A61u, 0x686F767Du, 0x848B9299u,
    0xA0A7AEB5u, 0xBCC3CAD1u, 0xD8DFE6EDu, 0xF4FB0209u,
    0x10171E25u, 0x2C333A41u, 0x484F565Du, 0x646B7279u
};

static inline uint32_t sm4_sw_rol32(uint32_t x, unsigned n)
{
    return (x << n) | (x >> (32u - n));
}

static inline uint32_t sm4_sw_load_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16)
         | ((uint32_t)p[2] << 8)  |  (uint32_t)p[3];
}

static inline void sm4_sw_store_be32(uint8_t *p, uint32_t x)
{
    p[0] = (uint8_t)(x >> 24);
    p[1] = (uint8_t)(x >> 16);
    p[2] = (uint8_t)(x >> 8);
    p[3] = (uint8_t)x;
}

static inline uint32_t sm4_sw_tau(uint32_t a)
{
    return ((uint32_t)SM4_SBOX[(a >> 24) & 0xFFu] << 24)
         | ((uint32_t)SM4_SBOX[(a >> 16) & 0xFFu] << 16)
         | ((uint32_t)SM4_SBOX[(a >> 8)  & 0xFFu] << 8)
         |  (uint32_t)SM4_SBOX[a & 0xFFu];
}

static inline uint32_t sm4_sw_t_enc(uint32_t x)
{
    uint32_t b = sm4_sw_tau(x);
    return b ^ sm4_sw_rol32(b, 2) ^ sm4_sw_rol32(b, 10)
             ^ sm4_sw_rol32(b, 18) ^ sm4_sw_rol32(b, 24);
}

static inline uint32_t sm4_sw_t_ks(uint32_t x)
{
    uint32_t b = sm4_sw_tau(x);
    return b ^ sm4_sw_rol32(b, 13) ^ sm4_sw_rol32(b, 23);
}

static void sm4_sw_keysched(word32 rk[32], const uint8_t key[16])
{
    uint32_t k0 = sm4_sw_load_be32(key + 0)  ^ SM4_SW_FK[0];
    uint32_t k1 = sm4_sw_load_be32(key + 4)  ^ SM4_SW_FK[1];
    uint32_t k2 = sm4_sw_load_be32(key + 8)  ^ SM4_SW_FK[2];
    uint32_t k3 = sm4_sw_load_be32(key + 12) ^ SM4_SW_FK[3];

    for (unsigned i = 0; i < 32u; i += 4u) {
        k0 ^= sm4_sw_t_ks(k1 ^ k2 ^ k3 ^ SM4_SW_CK[i + 0]);
        k1 ^= sm4_sw_t_ks(k2 ^ k3 ^ k0 ^ SM4_SW_CK[i + 1]);
        k2 ^= sm4_sw_t_ks(k3 ^ k0 ^ k1 ^ SM4_SW_CK[i + 2]);
        k3 ^= sm4_sw_t_ks(k0 ^ k1 ^ k2 ^ SM4_SW_CK[i + 3]);
        rk[i + 0] = k0;
        rk[i + 1] = k1;
        rk[i + 2] = k2;
        rk[i + 3] = k3;
    }
}

static void sm4_sw_crypt_block(const word32 rk[32], int dec,
                               const uint8_t in[16], uint8_t out[16])
{
    uint32_t x0 = sm4_sw_load_be32(in + 0);
    uint32_t x1 = sm4_sw_load_be32(in + 4);
    uint32_t x2 = sm4_sw_load_be32(in + 8);
    uint32_t x3 = sm4_sw_load_be32(in + 12);

    for (unsigned i = 0; i < 32u; i += 4u) {
        uint32_t r0 = dec ? rk[31u - (i + 0u)] : rk[i + 0u];
        uint32_t r1 = dec ? rk[31u - (i + 1u)] : rk[i + 1u];
        uint32_t r2 = dec ? rk[31u - (i + 2u)] : rk[i + 2u];
        uint32_t r3 = dec ? rk[31u - (i + 3u)] : rk[i + 3u];
        x0 ^= sm4_sw_t_enc(x1 ^ x2 ^ x3 ^ r0);
        x1 ^= sm4_sw_t_enc(x2 ^ x3 ^ x0 ^ r1);
        x2 ^= sm4_sw_t_enc(x3 ^ x0 ^ x1 ^ r2);
        x3 ^= sm4_sw_t_enc(x0 ^ x1 ^ x2 ^ r3);
    }

    sm4_sw_store_be32(out + 0,  x3);
    sm4_sw_store_be32(out + 4,  x2);
    sm4_sw_store_be32(out + 8,  x1);
    sm4_sw_store_be32(out + 12, x0);
}

static void sm4_sw_inc_be32(uint8_t ctr[16])
{
    for (int i = 15; i >= 12; i--) {
        if (++ctr[i] != 0u) {
            break;
        }
    }
}

static void sm4_sw_inc_be128(uint8_t ctr[16])
{
    for (int i = 15; i >= 0; i--) {
        if (++ctr[i] != 0u) {
            break;
        }
    }
}

/* 4-bit Shoup GHASH table for fair software SM4-GCM reference (matches GCM_TABLE_4BIT) */
static const uint16_t SM4_GHASH_RED[16] = {
    0x0000u, 0x1C20u, 0x3840u, 0x2460u, 0x7080u, 0x6CA0u, 0x48C0u, 0x54E0u,
    0xE100u, 0xFD20u, 0xD940u, 0xC560u, 0x9180u, 0x8DA0u, 0xA9C0u, 0xB5E0u
};

typedef struct {
    uint64_t hi[16];
    uint64_t lo[16];
} sm4_ghash_tbl;

static uint64_t sm4_sw_load_be64(const uint8_t p[8])
{
    return ((uint64_t)sm4_sw_load_be32(p) << 32) | sm4_sw_load_be32(p + 4);
}

static void sm4_sw_store_be64(uint8_t p[8], uint64_t x)
{
    sm4_sw_store_be32(p + 0, (uint32_t)(x >> 32));
    sm4_sw_store_be32(p + 4, (uint32_t)x);
}

static void sm4_sw_ghash_init(sm4_ghash_tbl *t, const uint8_t h[16])
{
    t->hi[0] = 0;
    t->lo[0] = 0;
    t->hi[8] = sm4_sw_load_be64(h);
    t->lo[8] = sm4_sw_load_be64(h + 8);

    for (unsigned i = 4u; i >= 1u; i >>= 1) {
        uint64_t hi = t->hi[i << 1];
        uint64_t lo = t->lo[i << 1];
        uint64_t lsb = lo & 1u;
        lo = (lo >> 1) | (hi << 63);
        hi = (hi >> 1) ^ (lsb ? 0xE100000000000000ULL : 0ULL);
        t->hi[i] = hi;
        t->lo[i] = lo;
    }
    for (unsigned i = 2u; i < 16u; i <<= 1) {
        for (unsigned j = 1u; j < i; j++) {
            t->hi[i + j] = t->hi[i] ^ t->hi[j];
            t->lo[i + j] = t->lo[i] ^ t->lo[j];
        }
    }
}

static void sm4_sw_gf_mul(uint8_t y[16], const sm4_ghash_tbl *t)
{
    uint64_t zh = 0, zl = 0;
    for (int i = 15; i >= 0; i--) {
        uint8_t b = y[i];
        uint8_t lo_nib = b & 0x0Fu;
        uint8_t hi_nib = (uint8_t)(b >> 4);

        uint8_t rem = (uint8_t)(zl & 0x0Fu);
        zl = (zl >> 4) | (zh << 60);
        zh = (zh >> 4) ^ ((uint64_t)SM4_GHASH_RED[rem] << 48);
        zh ^= t->hi[lo_nib];
        zl ^= t->lo[lo_nib];

        rem = (uint8_t)(zl & 0x0Fu);
        zl = (zl >> 4) | (zh << 60);
        zh = (zh >> 4) ^ ((uint64_t)SM4_GHASH_RED[rem] << 48);
        zh ^= t->hi[hi_nib];
        zl ^= t->lo[hi_nib];
    }
    sm4_sw_store_be64(y + 0, zh);
    sm4_sw_store_be64(y + 8, zl);
}

static void sm4_sw_ghash_update(uint8_t y[16], const sm4_ghash_tbl *t,
                                const uint8_t *data, size_t len)
{
    while (len > 0u) {
        size_t take = len < 16u ? len : 16u;
        for (size_t i = 0; i < take; i++) {
            y[i] ^= data[i];
        }
        sm4_sw_gf_mul(y, t);
        data += take;
        len -= take;
    }
}

int wc_Sm4Init(wc_Sm4 *sm4, void *heap, int devId)
{
    if (sm4 == NULL) {
        return BAD_FUNC_ARG;
    }
    XMEMSET(sm4, 0, sizeof(*sm4));
    sm4->heap = heap;
#ifdef WOLF_CRYPTO_CB
    if (devId == INVALID_DEVID) {
        devId = wc_CryptoCb_DefaultDevID();
    }
    sm4->devId = devId;
#else
    (void)devId;
#endif
    return 0;
}

void wc_Sm4Free(wc_Sm4 *sm4)
{
    if (sm4 != NULL) {
        XMEMSET(sm4, 0, sizeof(*sm4));
    }
}

static void sm4_sw_ensure_rk(wc_Sm4 *sm4)
{
    if (sm4->rk_schedule != SM4_RK_SOFTWARE) {
        sm4_sw_keysched(sm4->rk, sm4->key);
        sm4->rk_schedule = SM4_RK_SOFTWARE;
    }
}

int wc_Sm4SetKey(wc_Sm4 *sm4, const byte *key, word32 len)
{
    if (sm4 == NULL || key == NULL || len != SM4_KEY_SIZE) {
        return BAD_FUNC_ARG;
    }
    XMEMCPY(sm4->key, key, SM4_KEY_SIZE);
    sm4->left = 0;
    sm4->rk_schedule = SM4_RK_EMPTY;
#ifdef WOLF_CRYPTO_CB
    if (sm4->devId != INVALID_DEVID) {
        /* The first operation prepares the schedule for its selected backend. */
        return 0;
    }
#endif
    sm4_sw_ensure_rk(sm4);
    return 0;
}

int wc_Sm4SetIV(wc_Sm4 *sm4, const byte *iv)
{
    if (sm4 == NULL) {
        return BAD_FUNC_ARG;
    }
    if (iv != NULL) {
        XMEMCPY(sm4->iv, iv, SM4_IV_SIZE);
    } else {
        XMEMSET(sm4->iv, 0, SM4_IV_SIZE);
    }
    sm4->left = 0;
    return 0;
}

#ifdef WOLFSSL_SM4_ECB
int wc_Sm4EcbEncrypt(wc_Sm4 *sm4, byte *out, const byte *in, word32 sz)
{
    if (sm4 == NULL || out == NULL || in == NULL || (sz % SM4_BLOCK_SIZE) != 0u) {
        return BAD_FUNC_ARG;
    }
#ifdef WOLF_CRYPTO_CB
    if (sm4->devId != INVALID_DEVID) {
        int ret = wc_CryptoCb_Sm4EcbEncrypt(sm4, out, in, sz);
        if (ret != WC_NO_ERR_TRACE(CRYPTOCB_UNAVAILABLE)) {
            return ret;
        }
    }
#endif
    sm4_sw_ensure_rk(sm4);
    for (word32 i = 0; i < sz; i += SM4_BLOCK_SIZE) {
        sm4_sw_crypt_block(sm4->rk, 0, in + i, out + i);
    }
    return 0;
}

int wc_Sm4EcbDecrypt(wc_Sm4 *sm4, byte *out, const byte *in, word32 sz)
{
    if (sm4 == NULL || out == NULL || in == NULL || (sz % SM4_BLOCK_SIZE) != 0u) {
        return BAD_FUNC_ARG;
    }
#ifdef WOLF_CRYPTO_CB
    if (sm4->devId != INVALID_DEVID) {
        int ret = wc_CryptoCb_Sm4EcbDecrypt(sm4, out, in, sz);
        if (ret != WC_NO_ERR_TRACE(CRYPTOCB_UNAVAILABLE)) {
            return ret;
        }
    }
#endif
    sm4_sw_ensure_rk(sm4);
    for (word32 i = 0; i < sz; i += SM4_BLOCK_SIZE) {
        sm4_sw_crypt_block(sm4->rk, 1, in + i, out + i);
    }
    return 0;
}
#endif

#ifdef WOLFSSL_SM4_CBC
int wc_Sm4CbcEncrypt(wc_Sm4 *sm4, byte *out, const byte *in, word32 sz)
{
    if (sm4 == NULL || out == NULL || in == NULL || (sz % SM4_BLOCK_SIZE) != 0u) {
        return BAD_FUNC_ARG;
    }
#ifdef WOLF_CRYPTO_CB
    if (sm4->devId != INVALID_DEVID) {
        int ret = wc_CryptoCb_Sm4CbcEncrypt(sm4, out, in, sz);
        if (ret != WC_NO_ERR_TRACE(CRYPTOCB_UNAVAILABLE)) {
            return ret;
        }
    }
#endif
    sm4_sw_ensure_rk(sm4);
    uint8_t blk[16];
    for (word32 i = 0; i < sz; i += SM4_BLOCK_SIZE) {
        for (int k = 0; k < 16; k++) {
            blk[k] = in[i + k] ^ sm4->iv[k];
        }
        sm4_sw_crypt_block(sm4->rk, 0, blk, out + i);
        XMEMCPY(sm4->iv, out + i, 16);
    }
    return 0;
}

int wc_Sm4CbcDecrypt(wc_Sm4 *sm4, byte *out, const byte *in, word32 sz)
{
    if (sm4 == NULL || out == NULL || in == NULL || (sz % SM4_BLOCK_SIZE) != 0u) {
        return BAD_FUNC_ARG;
    }
#ifdef WOLF_CRYPTO_CB
    if (sm4->devId != INVALID_DEVID) {
        int ret = wc_CryptoCb_Sm4CbcDecrypt(sm4, out, in, sz);
        if (ret != WC_NO_ERR_TRACE(CRYPTOCB_UNAVAILABLE)) {
            return ret;
        }
    }
#endif
    sm4_sw_ensure_rk(sm4);
    uint8_t saved[16];
    uint8_t dec[16];
    for (word32 i = 0; i < sz; i += SM4_BLOCK_SIZE) {
        XMEMCPY(saved, in + i, 16);
        sm4_sw_crypt_block(sm4->rk, 1, saved, dec);
        for (int k = 0; k < 16; k++) {
            out[i + k] = dec[k] ^ sm4->iv[k];
        }
        XMEMCPY(sm4->iv, saved, 16);
    }
    return 0;
}
#endif

#ifdef WOLFSSL_SM4_CTR
int wc_Sm4CtrEncrypt(wc_Sm4 *sm4, byte *out, const byte *in, word32 sz)
{
    if (sm4 == NULL || (sz > 0u && (out == NULL || in == NULL))) {
        return BAD_FUNC_ARG;
    }
#ifdef WOLF_CRYPTO_CB
    if (sm4->devId != INVALID_DEVID) {
        int ret = wc_CryptoCb_Sm4CtrEncrypt(sm4, out, in, sz);
        if (ret != WC_NO_ERR_TRACE(CRYPTOCB_UNAVAILABLE)) {
            return ret;
        }
    }
#endif
    sm4_sw_ensure_rk(sm4);
    while (sz > 0u) {
        if (sm4->left == 0u) {
            sm4_sw_crypt_block(sm4->rk, 0, sm4->iv, sm4->tmp);
            sm4_sw_inc_be128(sm4->iv);
            sm4->left = SM4_BLOCK_SIZE;
        }
        word32 used = SM4_BLOCK_SIZE - sm4->left;
        word32 take = sz < sm4->left ? sz : sm4->left;
        for (word32 i = 0; i < take; i++) {
            out[i] = in[i] ^ sm4->tmp[used + i];
        }
        in += take;
        out += take;
        sz -= take;
        sm4->left -= take;
    }
    return 0;
}
#endif

#ifdef WOLFSSL_SM4_GCM
int wc_Sm4GcmSetKey(wc_Sm4 *sm4, const byte *key, word32 len)
{
    return wc_Sm4SetKey(sm4, key, len);
}

static void sm4_sw_gcm_j0(const sm4_ghash_tbl *t, const byte *iv, word32 ivSz,
                          uint8_t j0[16])
{
    if (ivSz == 12u) {
        XMEMCPY(j0, iv, 12);
        j0[12] = 0; j0[13] = 0; j0[14] = 0; j0[15] = 1;
    } else {
        uint8_t len_blk[16] = { 0 };
        XMEMSET(j0, 0, 16);
        sm4_sw_ghash_update(j0, t, iv, ivSz);
        sm4_sw_store_be64(len_blk + 8, (uint64_t)ivSz << 3);
        sm4_sw_ghash_update(j0, t, len_blk, 16);
    }
}

int wc_Sm4GcmEncrypt(wc_Sm4 *sm4, byte *out, const byte *in, word32 sz,
                     const byte *iv, word32 ivSz,
                     byte *authTag, word32 authTagSz,
                     const byte *authIn, word32 authInSz)
{
    if (sm4 == NULL || iv == NULL || ivSz == 0u ||
        authTag == NULL || authTagSz == 0u || authTagSz > 16u ||
        (sz > 0u && (out == NULL || in == NULL)) ||
        (authInSz > 0u && authIn == NULL)) {
        return BAD_FUNC_ARG;
    }
#ifdef WOLF_CRYPTO_CB
    if (sm4->devId != INVALID_DEVID) {
        int ret = wc_CryptoCb_Sm4GcmEncrypt(sm4, out, in, sz, iv, ivSz,
                                            authTag, authTagSz, authIn, authInSz);
        if (ret != WC_NO_ERR_TRACE(CRYPTOCB_UNAVAILABLE)) {
            return ret;
        }
    }
#endif
    sm4_sw_ensure_rk(sm4);
    uint8_t zero[16] = { 0 };
    uint8_t h[16], j0[16], ctr[16], s[16] = { 0 }, ks[16], len_blk[16];
    sm4_ghash_tbl tbl;

    sm4_sw_crypt_block(sm4->rk, 0, zero, h);
    sm4_sw_ghash_init(&tbl, h);
    sm4_sw_gcm_j0(&tbl, iv, ivSz, j0);
    XMEMCPY(ctr, j0, 16);
    sm4_sw_inc_be32(ctr);

    for (word32 off = 0; off < sz; ) {
        word32 take = (sz - off) < 16u ? (sz - off) : 16u;
        sm4_sw_crypt_block(sm4->rk, 0, ctr, ks);
        sm4_sw_inc_be32(ctr);
        for (word32 i = 0; i < take; i++) {
            out[off + i] = in[off + i] ^ ks[i];
        }
        off += take;
    }

    if (authInSz > 0u) {
        sm4_sw_ghash_update(s, &tbl, authIn, authInSz);
    }
    if (sz > 0u) {
        sm4_sw_ghash_update(s, &tbl, out, sz);
    }
    sm4_sw_store_be64(len_blk + 0, (uint64_t)authInSz << 3);
    sm4_sw_store_be64(len_blk + 8, (uint64_t)sz << 3);
    sm4_sw_ghash_update(s, &tbl, len_blk, 16);

    sm4_sw_crypt_block(sm4->rk, 0, j0, ks);
    for (word32 i = 0; i < authTagSz; i++) {
        authTag[i] = s[i] ^ ks[i];
    }
    return 0;
}

int wc_Sm4GcmDecrypt(wc_Sm4 *sm4, byte *out, const byte *in, word32 sz,
                     const byte *iv, word32 ivSz,
                     const byte *authTag, word32 authTagSz,
                     const byte *authIn, word32 authInSz)
{
    if (sm4 == NULL || iv == NULL || ivSz == 0u ||
        authTag == NULL || authTagSz == 0u || authTagSz > 16u ||
        (sz > 0u && (out == NULL || in == NULL)) ||
        (authInSz > 0u && authIn == NULL)) {
        return BAD_FUNC_ARG;
    }
#ifdef WOLF_CRYPTO_CB
    if (sm4->devId != INVALID_DEVID) {
        int ret = wc_CryptoCb_Sm4GcmDecrypt(sm4, out, in, sz, iv, ivSz,
                                            authTag, authTagSz, authIn, authInSz);
        if (ret != WC_NO_ERR_TRACE(CRYPTOCB_UNAVAILABLE)) {
            return ret;
        }
    }
#endif
    sm4_sw_ensure_rk(sm4);
    uint8_t zero[16] = { 0 };
    uint8_t h[16], j0[16], ctr[16], s[16] = { 0 }, ks[16], len_blk[16], tag[16];
    sm4_ghash_tbl tbl;

    sm4_sw_crypt_block(sm4->rk, 0, zero, h);
    sm4_sw_ghash_init(&tbl, h);
    sm4_sw_gcm_j0(&tbl, iv, ivSz, j0);

    if (authInSz > 0u) {
        sm4_sw_ghash_update(s, &tbl, authIn, authInSz);
    }
    if (sz > 0u) {
        sm4_sw_ghash_update(s, &tbl, in, sz);
    }
    sm4_sw_store_be64(len_blk + 0, (uint64_t)authInSz << 3);
    sm4_sw_store_be64(len_blk + 8, (uint64_t)sz << 3);
    sm4_sw_ghash_update(s, &tbl, len_blk, 16);

    sm4_sw_crypt_block(sm4->rk, 0, j0, ks);
    uint8_t diff = 0;
    for (word32 i = 0; i < authTagSz; i++) {
        tag[i] = s[i] ^ ks[i];
        diff |= (uint8_t)(tag[i] ^ authTag[i]);
    }
    if (diff != 0u) {
        if (sz > 0u) {
            XMEMSET(out, 0, sz);
        }
        return AES_GCM_AUTH_E;
    }

    XMEMCPY(ctr, j0, 16);
    sm4_sw_inc_be32(ctr);
    for (word32 off = 0; off < sz; ) {
        word32 take = (sz - off) < 16u ? (sz - off) : 16u;
        sm4_sw_crypt_block(sm4->rk, 0, ctr, ks);
        sm4_sw_inc_be32(ctr);
        for (word32 i = 0; i < take; i++) {
            out[off + i] = in[off + i] ^ ks[i];
        }
        off += take;
    }
    return 0;
}
#endif

#endif /* WOLFSSL_SM4 */
