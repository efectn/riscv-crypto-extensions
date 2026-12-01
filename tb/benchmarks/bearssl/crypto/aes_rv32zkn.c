#include "bearssl_rv32zkn.h"
#include "inner.h"

#include <riscv_bitmanip.h>
#include <riscv_crypto.h>

static const uint8_t RCON[10] = {
    0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0x1B, 0x36
};

static inline uint32_t subword(uint32_t w)
{
    uint32_t t = 0;
    t = __riscv_aes32esi(t, w, 0);
    t = __riscv_aes32esi(t, w, 1);
    t = __riscv_aes32esi(t, w, 2);
    t = __riscv_aes32esi(t, w, 3);
    return t;
}

static inline uint32_t invmixcol(uint32_t w)
{
    uint32_t s = subword(w);
    uint32_t d = 0;
    d = __riscv_aes32dsmi(d, s, 0);
    d = __riscv_aes32dsmi(d, s, 1);
    d = __riscv_aes32dsmi(d, s, 2);
    d = __riscv_aes32dsmi(d, s, 3);
    return d;
}

unsigned br_aes_rv32zkn_keysched_enc(uint32_t *skey, const void *key, size_t len)
{
    const unsigned char *k = (const unsigned char *)key;

    if (len == 16) {
        for (unsigned i = 0; i < 4; i++) {
            skey[i] = br_dec32le(k + (i << 2));
        }
        for (unsigned r = 0, i = 4; r < 10; r++, i += 4) {
            uint32_t w = skey[i - 4] ^ subword(__riscv_ror_32(skey[i - 1], 8)) ^ (uint32_t)RCON[r];
            skey[i + 0] = w;
            skey[i + 1] = w ^= skey[i - 3];
            skey[i + 2] = w ^= skey[i - 2];
            skey[i + 3] = w ^ skey[i - 1];
        }
        return 10;
    }

    if (len == 24) {
        for (unsigned i = 0; i < 6; i++) {
            skey[i] = br_dec32le(k + (i << 2));
        }
        for (unsigned r = 0, i = 6; r < 8; r++, i += 6) {
            uint32_t w = skey[i - 6] ^ subword(__riscv_ror_32(skey[i - 1], 8)) ^ (uint32_t)RCON[r];
            skey[i + 0] = w;
            skey[i + 1] = w ^= skey[i - 5];
            skey[i + 2] = w ^= skey[i - 4];
            skey[i + 3] = w ^= skey[i - 3];
            if (i + 4 < 52) {
                skey[i + 4] = w ^= skey[i - 2];
                skey[i + 5] = w ^ skey[i - 1];
            }
        }
        return 12;
    }

    if (len == 32) {
        for (unsigned i = 0; i < 8; i++) {
            skey[i] = br_dec32le(k + (i << 2));
        }
        for (unsigned r = 0, i = 8; r < 7; r++, i += 8) {
            uint32_t w = skey[i - 8] ^ subword(__riscv_ror_32(skey[i - 1], 8)) ^ (uint32_t)RCON[r];
            skey[i + 0] = w;
            skey[i + 1] = w ^= skey[i - 7];
            skey[i + 2] = w ^= skey[i - 6];
            skey[i + 3] = w ^= skey[i - 5];
            if (i + 4 < 60) {
                skey[i + 4] = w = skey[i - 4] ^ subword(w);
                skey[i + 5] = w ^= skey[i - 3];
                skey[i + 6] = w ^= skey[i - 2];
                skey[i + 7] = w ^ skey[i - 1];
            }
        }
        return 14;
    }

    return 0;
}

unsigned br_aes_rv32zkn_keysched_dec(uint32_t *skey, const void *key, size_t len)
{
    unsigned nr = br_aes_rv32zkn_keysched_enc(skey, key, len);
    if (nr == 0) {
        return 0;
    }

    /* Equivalent Inverse Cipher in-place: swap outer rounds, InvMixColumns on middle rounds */
    for (unsigned j = 0; j < 4; j++) {
        uint32_t tmp = skey[j];
        skey[j] = skey[nr * 4 + j];
        skey[nr * 4 + j] = tmp;
    }
    for (unsigned r = 1; r < nr - r; r++) {
        unsigned lo = r * 4;
        unsigned hi = (nr - r) * 4;
        for (unsigned j = 0; j < 4; j++) {
            uint32_t a = invmixcol(skey[lo + j]);
            uint32_t b = invmixcol(skey[hi + j]);
            skey[lo + j] = b;
            skey[hi + j] = a;
        }
    }
    unsigned mid = (nr / 2) * 4;
    for (unsigned j = 0; j < 4; j++) {
        skey[mid + j] = invmixcol(skey[mid + j]);
    }

    return nr;
}

#define AES_ENC_ROUND(op, rk, s0, s1, s2, s3) do { \
    uint32_t t0 = (rk)[0], t1 = (rk)[1], t2 = (rk)[2], t3 = (rk)[3]; \
    t0 = op(t0, (s0), 0); t1 = op(t1, (s1), 0); t2 = op(t2, (s2), 0); t3 = op(t3, (s3), 0); \
    t0 = op(t0, (s1), 1); t1 = op(t1, (s2), 1); t2 = op(t2, (s3), 1); t3 = op(t3, (s0), 1); \
    t0 = op(t0, (s2), 2); t1 = op(t1, (s3), 2); t2 = op(t2, (s0), 2); t3 = op(t3, (s1), 2); \
    t0 = op(t0, (s3), 3); t1 = op(t1, (s0), 3); t2 = op(t2, (s1), 3); t3 = op(t3, (s2), 3); \
    (s0) = t0; (s1) = t1; (s2) = t2; (s3) = t3; \
} while (0)

#define AES_DEC_ROUND(op, rk, s0, s1, s2, s3) do { \
    uint32_t t0 = (rk)[0], t1 = (rk)[1], t2 = (rk)[2], t3 = (rk)[3]; \
    t0 = op(t0, (s0), 0); t1 = op(t1, (s1), 0); t2 = op(t2, (s2), 0); t3 = op(t3, (s3), 0); \
    t0 = op(t0, (s3), 1); t1 = op(t1, (s0), 1); t2 = op(t2, (s1), 1); t3 = op(t3, (s2), 1); \
    t0 = op(t0, (s2), 2); t1 = op(t1, (s3), 2); t2 = op(t2, (s0), 2); t3 = op(t3, (s1), 2); \
    t0 = op(t0, (s1), 3); t1 = op(t1, (s2), 3); t2 = op(t2, (s3), 3); t3 = op(t3, (s0), 3); \
    (s0) = t0; (s1) = t1; (s2) = t2; (s3) = t3; \
} while (0)

void br_aes_rv32zkn_encrypt_block(unsigned num_rounds, const uint32_t *skey,
                                  uint32_t s[4])
{
    uint32_t s0 = s[0] ^ skey[0];
    uint32_t s1 = s[1] ^ skey[1];
    uint32_t s2 = s[2] ^ skey[2];
    uint32_t s3 = s[3] ^ skey[3];
    const uint32_t *rk = skey + 4;

    for (unsigned r = 1; r < num_rounds; r++, rk += 4) {
        AES_ENC_ROUND(__riscv_aes32esmi, rk, s0, s1, s2, s3);
    }
    AES_ENC_ROUND(__riscv_aes32esi, rk, s0, s1, s2, s3);

    s[0] = s0;
    s[1] = s1;
    s[2] = s2;
    s[3] = s3;
}

void br_aes_rv32zkn_decrypt_block(unsigned num_rounds, const uint32_t *skey,
                                  uint32_t s[4])
{
    uint32_t s0 = s[0] ^ skey[0];
    uint32_t s1 = s[1] ^ skey[1];
    uint32_t s2 = s[2] ^ skey[2];
    uint32_t s3 = s[3] ^ skey[3];
    const uint32_t *rk = skey + 4;

    for (unsigned r = 1; r < num_rounds; r++, rk += 4) {
        AES_DEC_ROUND(__riscv_aes32dsmi, rk, s0, s1, s2, s3);
    }
    AES_DEC_ROUND(__riscv_aes32dsi, rk, s0, s1, s2, s3);

    s[0] = s0;
    s[1] = s1;
    s[2] = s2;
    s[3] = s3;
}
