#include <wolfssl/wolfcrypt/settings.h>

#ifdef WOLFSSL_SM3

#include <wolfssl/wolfcrypt/sm3.h>
#include <wolfssl/wolfcrypt/error-crypt.h>
#include <wolfssl/wolfcrypt/misc.h>
#ifdef WOLF_CRYPTO_CB
#include <wolfssl/wolfcrypt/cryptocb.h>
#endif

#include <string.h>

static inline uint32_t sm3_sw_rol32(uint32_t x, unsigned n)
{
    n &= 31u;
    return (n == 0u) ? x : ((x << n) | (x >> (32u - n)));
}

static inline uint32_t sm3_sw_p0(uint32_t x)
{
    return x ^ sm3_sw_rol32(x, 9) ^ sm3_sw_rol32(x, 17);
}

static inline uint32_t sm3_sw_p1(uint32_t x)
{
    return x ^ sm3_sw_rol32(x, 15) ^ sm3_sw_rol32(x, 23);
}

static inline uint32_t sm3_sw_load_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24)
         | ((uint32_t)p[1] << 16)
         | ((uint32_t)p[2] << 8)
         |  (uint32_t)p[3];
}

static inline void sm3_sw_store_be32(uint8_t *p, uint32_t x)
{
    p[0] = (uint8_t)(x >> 24);
    p[1] = (uint8_t)(x >> 16);
    p[2] = (uint8_t)(x >> 8);
    p[3] = (uint8_t)x;
}

static void sm3_sw_init_state(wc_Sm3 *sm3)
{
    sm3->digest[0] = 0x7380166Fu;
    sm3->digest[1] = 0x4914B2B9u;
    sm3->digest[2] = 0x172442D7u;
    sm3->digest[3] = 0xDA8A0600u;
    sm3->digest[4] = 0xA96F30BCu;
    sm3->digest[5] = 0x163138AAu;
    sm3->digest[6] = 0xE38DEE4Du;
    sm3->digest[7] = 0xB0FB0E4Eu;
    sm3->buffLen = 0;
    sm3->loLen = 0;
    sm3->hiLen = 0;
}

static void sm3_sw_compress(word32 state[8], const uint8_t block[64])
{
    uint32_t w[68];
    uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
    uint32_t e = state[4], f = state[5], g = state[6], h = state[7];

    for (unsigned i = 0; i < 16u; i++) {
        w[i] = sm3_sw_load_be32(block + i * 4u);
    }
    for (unsigned i = 16u; i < 68u; i++) {
        w[i] = sm3_sw_p1(w[i - 16u] ^ w[i - 9u] ^ sm3_sw_rol32(w[i - 3u], 15))
             ^ sm3_sw_rol32(w[i - 13u], 7) ^ w[i - 6u];
    }

    for (unsigned j = 0; j < 64u; j++) {
        uint32_t t = (j < 16u) ? 0x79CC4519u : 0x7A879D8Au;
        uint32_t a12 = sm3_sw_rol32(a, 12);
        uint32_t ss1 = sm3_sw_rol32(a12 + e + sm3_sw_rol32(t, j), 7);
        uint32_t ss2 = ss1 ^ a12;
        uint32_t ff, gg;
        if (j < 16u) {
            ff = a ^ b ^ c;
            gg = e ^ f ^ g;
        } else {
            ff = (a & b) | (a & c) | (b & c);
            gg = (e & f) | (~e & g);
        }
        uint32_t tt1 = ff + d + ss2 + (w[j] ^ w[j + 4u]);
        uint32_t tt2 = gg + h + ss1 + w[j];
        d = c;
        c = sm3_sw_rol32(b, 9);
        b = a;
        a = tt1;
        h = g;
        g = sm3_sw_rol32(f, 19);
        f = e;
        e = sm3_sw_p0(tt2);
    }

    state[0] ^= a; state[1] ^= b; state[2] ^= c; state[3] ^= d;
    state[4] ^= e; state[5] ^= f; state[6] ^= g; state[7] ^= h;
}

int wc_InitSm3(wc_Sm3 *sm3, void *heap, int devId)
{
    if (sm3 == NULL) {
        return BAD_FUNC_ARG;
    }
    XMEMSET(sm3, 0, sizeof(*sm3));
    sm3->heap = heap;
#ifdef WOLF_CRYPTO_CB
    if (devId == INVALID_DEVID) {
        devId = wc_CryptoCb_DefaultDevID();
    }
    sm3->devId = devId;
#else
    (void)devId;
#endif
    sm3_sw_init_state(sm3);
    return 0;
}

int wc_Sm3Update(wc_Sm3 *sm3, const byte *data, word32 len)
{
    if (sm3 == NULL || (data == NULL && len > 0u)) {
        return BAD_FUNC_ARG;
    }
    if (len == 0u) {
        return 0;
    }

#ifdef WOLF_CRYPTO_CB
    if (sm3->devId != INVALID_DEVID) {
        int ret = wc_CryptoCb_Sm3Hash(sm3, data, len, NULL);
        if (ret != WC_NO_ERR_TRACE(CRYPTOCB_UNAVAILABLE)) {
            return ret;
        }
    }
#endif

    uint8_t *buf = (uint8_t *)sm3->buffer;
    uint32_t old_lo = sm3->loLen;
    sm3->loLen += len;
    if (sm3->loLen < old_lo) {
        sm3->hiLen++;
    }

    if (sm3->buffLen > 0u) {
        word32 take = WC_SM3_BLOCK_SIZE - sm3->buffLen;
        if (take > len) {
            take = len;
        }
        XMEMCPY(buf + sm3->buffLen, data, take);
        sm3->buffLen += take;
        data += take;
        len -= take;
        if (sm3->buffLen == WC_SM3_BLOCK_SIZE) {
            sm3_sw_compress(sm3->digest, buf);
            sm3->buffLen = 0;
        }
    }

    while (len >= WC_SM3_BLOCK_SIZE) {
        sm3_sw_compress(sm3->digest, data);
        data += WC_SM3_BLOCK_SIZE;
        len -= WC_SM3_BLOCK_SIZE;
    }

    if (len > 0u) {
        XMEMCPY(buf, data, len);
        sm3->buffLen = len;
    }
    return 0;
}

int wc_Sm3Final(wc_Sm3 *sm3, byte *hash)
{
    if (sm3 == NULL || hash == NULL) {
        return BAD_FUNC_ARG;
    }

#ifdef WOLF_CRYPTO_CB
    if (sm3->devId != INVALID_DEVID) {
        int ret = wc_CryptoCb_Sm3Hash(sm3, NULL, 0, hash);
        if (ret != WC_NO_ERR_TRACE(CRYPTOCB_UNAVAILABLE)) {
            return ret;
        }
    }
#endif

    uint8_t *buf = (uint8_t *)sm3->buffer;
    uint64_t total_bytes = ((uint64_t)sm3->hiLen << 32) | sm3->loLen;
    uint64_t total_bits = total_bytes << 3;
    word32 used = sm3->buffLen;

    buf[used++] = 0x80u;
    if (used > WC_SM3_PAD_SIZE) {
        XMEMSET(buf + used, 0, WC_SM3_BLOCK_SIZE - used);
        sm3_sw_compress(sm3->digest, buf);
        used = 0;
    }
    XMEMSET(buf + used, 0, WC_SM3_PAD_SIZE - used);
    sm3_sw_store_be32(buf + 56, (uint32_t)(total_bits >> 32));
    sm3_sw_store_be32(buf + 60, (uint32_t)total_bits);
    sm3_sw_compress(sm3->digest, buf);

    for (unsigned i = 0; i < 8u; i++) {
        sm3_sw_store_be32(hash + i * 4u, sm3->digest[i]);
    }

    sm3_sw_init_state(sm3);
    return 0;
}

int wc_Sm3FinalRaw(wc_Sm3 *sm3, byte *hash)
{
    if (sm3 == NULL || hash == NULL) {
        return BAD_FUNC_ARG;
    }
    for (unsigned i = 0; i < 8u; i++) {
        sm3_sw_store_be32(hash + i * 4u, sm3->digest[i]);
    }
    return 0;
}

int wc_Sm3GetHash(wc_Sm3 *sm3, byte *hash)
{
    wc_Sm3 copy;
    if (sm3 == NULL || hash == NULL) {
        return BAD_FUNC_ARG;
    }
    XMEMCPY(&copy, sm3, sizeof(copy));
    return wc_Sm3Final(&copy, hash);
}

int wc_Sm3Copy(wc_Sm3 *src, wc_Sm3 *dst)
{
    if (src == NULL || dst == NULL) {
        return BAD_FUNC_ARG;
    }
    XMEMCPY(dst, src, sizeof(*dst));
    return 0;
}

void wc_Sm3Free(wc_Sm3 *sm3)
{
    if (sm3 != NULL) {
        XMEMSET(sm3, 0, sizeof(*sm3));
    }
}

int wc_Sm3SetFlags(wc_Sm3 *sm3, word32 flags)
{
    if (sm3 == NULL) {
        return BAD_FUNC_ARG;
    }
    sm3->flags = flags;
    return 0;
}

int wc_Sm3GetFlags(wc_Sm3 *sm3, word32 *flags)
{
    if (sm3 == NULL || flags == NULL) {
        return BAD_FUNC_ARG;
    }
    *flags = sm3->flags;
    return 0;
}

#endif /* WOLFSSL_SM3 */
