#include "rv32_zkn.h"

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

unsigned rv32_aes_keysched_enc(uint32_t *skey, const uint8_t *key, size_t len)
{
    if (len == 16) {
        for (unsigned i = 0; i < 4; i++) {
            skey[i] = rv32_load32_le(key + (i << 2));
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
            skey[i] = rv32_load32_le(key + (i << 2));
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
            skey[i] = rv32_load32_le(key + (i << 2));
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

unsigned rv32_aes_keysched_dec(uint32_t *skey, const uint8_t *key, size_t len)
{
    unsigned nr = rv32_aes_keysched_enc(skey, key, len);
    if (nr == 0) {
        return 0;
    }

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

void rv32_aes_encrypt_block(unsigned num_rounds, const uint32_t *skey, uint32_t s[4])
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

void rv32_aes_decrypt_block(unsigned num_rounds, const uint32_t *skey, uint32_t s[4])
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

void rv32_aes_cbc_encrypt(unsigned num_rounds, const uint32_t *skey,
                          uint8_t iv[16], const uint8_t *in, uint8_t *out, size_t len)
{
    uint32_t s[4] = {
        rv32_load32_le(iv + 0),
        rv32_load32_le(iv + 4),
        rv32_load32_le(iv + 8),
        rv32_load32_le(iv + 12)
    };

    while (len >= 16) {
        s[0] ^= rv32_load32_le(in + 0);
        s[1] ^= rv32_load32_le(in + 4);
        s[2] ^= rv32_load32_le(in + 8);
        s[3] ^= rv32_load32_le(in + 12);

        rv32_aes_encrypt_block(num_rounds, skey, s);

        rv32_store32_le(out + 0, s[0]);
        rv32_store32_le(out + 4, s[1]);
        rv32_store32_le(out + 8, s[2]);
        rv32_store32_le(out + 12, s[3]);

        in += 16;
        out += 16;
        len -= 16;
    }

    rv32_store32_le(iv + 0, s[0]);
    rv32_store32_le(iv + 4, s[1]);
    rv32_store32_le(iv + 8, s[2]);
    rv32_store32_le(iv + 12, s[3]);
}

void rv32_aes_cbc_decrypt(unsigned num_rounds, const uint32_t *skey,
                          uint8_t iv[16], const uint8_t *in, uint8_t *out, size_t len)
{
    uint32_t ivw[4] = {
        rv32_load32_le(iv + 0),
        rv32_load32_le(iv + 4),
        rv32_load32_le(iv + 8),
        rv32_load32_le(iv + 12)
    };

    while (len >= 16) {
        uint32_t c0 = rv32_load32_le(in + 0);
        uint32_t c1 = rv32_load32_le(in + 4);
        uint32_t c2 = rv32_load32_le(in + 8);
        uint32_t c3 = rv32_load32_le(in + 12);
        uint32_t s[4] = { c0, c1, c2, c3 };

        rv32_aes_decrypt_block(num_rounds, skey, s);

        rv32_store32_le(out + 0, s[0] ^ ivw[0]);
        rv32_store32_le(out + 4, s[1] ^ ivw[1]);
        rv32_store32_le(out + 8, s[2] ^ ivw[2]);
        rv32_store32_le(out + 12, s[3] ^ ivw[3]);

        ivw[0] = c0;
        ivw[1] = c1;
        ivw[2] = c2;
        ivw[3] = c3;

        in += 16;
        out += 16;
        len -= 16;
    }

    rv32_store32_le(iv + 0, ivw[0]);
    rv32_store32_le(iv + 4, ivw[1]);
    rv32_store32_le(iv + 8, ivw[2]);
    rv32_store32_le(iv + 12, ivw[3]);
}

void rv32_aes_ctr_blocks(unsigned num_rounds, const uint32_t *skey,
                         uint8_t counter[16], const uint8_t *in, uint8_t *out,
                         size_t nblocks)
{
    while (nblocks--) {
        uint32_t s[4] = {
            rv32_load32_le(counter + 0),
            rv32_load32_le(counter + 4),
            rv32_load32_le(counter + 8),
            rv32_load32_le(counter + 12)
        };
        for (int i = 15; i >= 0; i--) {
            if (++counter[i] != 0) {
                break;
            }
        }
        rv32_aes_encrypt_block(num_rounds, skey, s);
        rv32_store32_le(out + 0,  rv32_load32_le(in + 0)  ^ s[0]);
        rv32_store32_le(out + 4,  rv32_load32_le(in + 4)  ^ s[1]);
        rv32_store32_le(out + 8,  rv32_load32_le(in + 8)  ^ s[2]);
        rv32_store32_le(out + 12, rv32_load32_le(in + 12) ^ s[3]);
        in += 16;
        out += 16;
    }
}

uint32_t rv32_aes_ctr32_crypt(unsigned num_rounds, const uint32_t *skey,
                              const uint8_t iv[12], uint32_t cc,
                              const uint8_t *in, uint8_t *out, size_t len)
{
    uint32_t iv0 = rv32_load32_le(iv + 0);
    uint32_t iv1 = rv32_load32_le(iv + 4);
    uint32_t iv2 = rv32_load32_le(iv + 8);

    while (len >= 16) {
        uint32_t s[4] = { iv0, iv1, iv2, __riscv_rev8_32(cc++) };
        rv32_aes_encrypt_block(num_rounds, skey, s);
        rv32_store32_le(out + 0,  rv32_load32_le(in + 0)  ^ s[0]);
        rv32_store32_le(out + 4,  rv32_load32_le(in + 4)  ^ s[1]);
        rv32_store32_le(out + 8,  rv32_load32_le(in + 8)  ^ s[2]);
        rv32_store32_le(out + 12, rv32_load32_le(in + 12) ^ s[3]);
        in += 16;
        out += 16;
        len -= 16;
    }

    if (len > 0) {
        uint32_t s[4] = { iv0, iv1, iv2, __riscv_rev8_32(cc++) };
        uint8_t tmp[16];
        rv32_aes_encrypt_block(num_rounds, skey, s);
        rv32_store32_le(tmp + 0,  s[0]);
        rv32_store32_le(tmp + 4,  s[1]);
        rv32_store32_le(tmp + 8,  s[2]);
        rv32_store32_le(tmp + 12, s[3]);
        for (size_t i = 0; i < len; i++) {
            out[i] = in[i] ^ tmp[i];
        }
    }

    return cc;
}
