#include "rv32_zkn.h"

#include <riscv_bitmanip.h>
#include <riscv_crypto.h>
#include <string.h>

static const uint64_t SHA512_K[80] = {
    0x428A2F98D728AE22ULL, 0x7137449123EF65CDULL, 0xB5C0FBCFEC4D3B2FULL, 0xE9B5DBA58189DBBCULL,
    0x3956C25BF348B538ULL, 0x59F111F1B605D019ULL, 0x923F82A4AF194F9BULL, 0xAB1C5ED5DA6D8118ULL,
    0xD807AA98A3030242ULL, 0x12835B0145706FBEULL, 0x243185BE4EE4B28CULL, 0x550C7DC3D5FFB4E2ULL,
    0x72BE5D74F27B896FULL, 0x80DEB1FE3B1696B1ULL, 0x9BDC06A725C71235ULL, 0xC19BF174CF692694ULL,
    0xE49B69C19EF14AD2ULL, 0xEFBE4786384F25E3ULL, 0x0FC19DC68B8CD5B5ULL, 0x240CA1CC77AC9C65ULL,
    0x2DE92C6F592B0275ULL, 0x4A7484AA6EA6E483ULL, 0x5CB0A9DCBD41FBD4ULL, 0x76F988DA831153B5ULL,
    0x983E5152EE66DFABULL, 0xA831C66D2DB43210ULL, 0xB00327C898FB213FULL, 0xBF597FC7BEEF0EE4ULL,
    0xC6E00BF33DA88FC2ULL, 0xD5A79147930AA725ULL, 0x06CA6351E003826FULL, 0x142929670A0E6E70ULL,
    0x27B70A8546D22FFCULL, 0x2E1B21385C26C926ULL, 0x4D2C6DFC5AC42AEDULL, 0x53380D139D95B3DFULL,
    0x650A73548BAF63DEULL, 0x766A0ABB3C77B2A8ULL, 0x81C2C92E47EDAEE6ULL, 0x92722C851482353BULL,
    0xA2BFE8A14CF10364ULL, 0xA81A664BBC423001ULL, 0xC24B8B70D0F89791ULL, 0xC76C51A30654BE30ULL,
    0xD192E819D6EF5218ULL, 0xD69906245565A910ULL, 0xF40E35855771202AULL, 0x106AA07032BBD1B8ULL,
    0x19A4C116B8D2D0C8ULL, 0x1E376C085141AB53ULL, 0x2748774CDF8EEB99ULL, 0x34B0BCB5E19B48A8ULL,
    0x391C0CB3C5C95A63ULL, 0x4ED8AA4AE3418ACBULL, 0x5B9CCA4F7763E373ULL, 0x682E6FF3D6B2B8A3ULL,
    0x748F82EE5DEFB2FCULL, 0x78A5636F43172F60ULL, 0x84C87814A1F0AB72ULL, 0x8CC702081A6439ECULL,
    0x90BEFFFA23631E28ULL, 0xA4506CEBDE82BDE9ULL, 0xBEF9A3F7B2C67915ULL, 0xC67178F2E372532BULL,
    0xCA273ECEEA26619CULL, 0xD186B8C721C0C207ULL, 0xEADA7DD6CDE0EB1EULL, 0xF57D4F7FEE6ED178ULL,
    0x06F067AA72176FBAULL, 0x0A637DC5A2C898A6ULL, 0x113F9804BEF90DAEULL, 0x1B710B35131C471BULL,
    0x28DB77F523047D84ULL, 0x32CAAB7B40C72493ULL, 0x3C9EBE0A15C9BEBCULL, 0x431D67C49C100D4CULL,
    0x4CC5D4BECB3E42B6ULL, 0x597F299CFC657E2AULL, 0x5FCB6FAB3AD6FAECULL, 0x6C44198C4A475817ULL
};

static inline uint64_t load64_be_rev8(const uint8_t *p)
{
    uint32_t hi = __riscv_rev8_32(rv32_load32_le(p));
    uint32_t lo = __riscv_rev8_32(rv32_load32_le(p + 4));
    return ((uint64_t)hi << 32) | lo;
}

static inline uint64_t sum0_zknh(uint64_t x)
{
    uint32_t lo = (uint32_t)x;
    uint32_t hi = (uint32_t)(x >> 32);
    return ((uint64_t)__riscv_sha512sum0r(hi, lo) << 32)
         | (uint64_t)__riscv_sha512sum0r(lo, hi);
}

static inline uint64_t sum1_zknh(uint64_t x)
{
    uint32_t lo = (uint32_t)x;
    uint32_t hi = (uint32_t)(x >> 32);
    return ((uint64_t)__riscv_sha512sum1r(hi, lo) << 32)
         | (uint64_t)__riscv_sha512sum1r(lo, hi);
}

static inline uint64_t sig0_zknh(uint64_t x)
{
    uint32_t lo = (uint32_t)x;
    uint32_t hi = (uint32_t)(x >> 32);
    return ((uint64_t)__riscv_sha512sig0h(hi, lo) << 32)
         | (uint64_t)__riscv_sha512sig0l(lo, hi);
}

static inline uint64_t sig1_zknh(uint64_t x)
{
    uint32_t lo = (uint32_t)x;
    uint32_t hi = (uint32_t)(x >> 32);
    return ((uint64_t)__riscv_sha512sig1h(hi, lo) << 32)
         | (uint64_t)__riscv_sha512sig1l(lo, hi);
}

#define CH64(x, y, z)  (((x) & (y)) ^ (~(x) & (z)))
#define MAJ64(x, y, z) (((x) & (y)) ^ ((x) & (z)) ^ ((y) & (z)))

#define ROUND64(a, b, c, d, e, f, g, h, k, w) do { \
    (h) += sum1_zknh(e) + CH64(e, f, g) + (k) + (w); \
    (d) += (h); \
    (h) += sum0_zknh(a) + MAJ64(a, b, c); \
} while (0)

#define SCHED64(m0, m1, m9, me) do { \
    (m0) += sig1_zknh(me) + (m9) + sig0_zknh(m1); \
} while (0)

void rv32_sha512_compress(uint64_t state[8], const uint8_t block[128])
{
    uint64_t a = state[0], b = state[1], c = state[2], d = state[3];
    uint64_t e = state[4], f = state[5], g = state[6], h = state[7];

    uint64_t m0 = load64_be_rev8(block + 0);
    uint64_t m1 = load64_be_rev8(block + 8);
    uint64_t m2 = load64_be_rev8(block + 16);
    uint64_t m3 = load64_be_rev8(block + 24);
    uint64_t m4 = load64_be_rev8(block + 32);
    uint64_t m5 = load64_be_rev8(block + 40);
    uint64_t m6 = load64_be_rev8(block + 48);
    uint64_t m7 = load64_be_rev8(block + 56);
    uint64_t m8 = load64_be_rev8(block + 64);
    uint64_t m9 = load64_be_rev8(block + 72);
    uint64_t ma = load64_be_rev8(block + 80);
    uint64_t mb = load64_be_rev8(block + 88);
    uint64_t mc = load64_be_rev8(block + 96);
    uint64_t md = load64_be_rev8(block + 104);
    uint64_t me = load64_be_rev8(block + 112);
    uint64_t mf = load64_be_rev8(block + 120);

    const uint64_t *kp = SHA512_K;
    const uint64_t *ke = SHA512_K + 64;

    for (;;) {
        ROUND64(a, b, c, d, e, f, g, h, kp[ 0], m0);
        ROUND64(h, a, b, c, d, e, f, g, kp[ 1], m1);
        ROUND64(g, h, a, b, c, d, e, f, kp[ 2], m2);
        ROUND64(f, g, h, a, b, c, d, e, kp[ 3], m3);
        ROUND64(e, f, g, h, a, b, c, d, kp[ 4], m4);
        ROUND64(d, e, f, g, h, a, b, c, kp[ 5], m5);
        ROUND64(c, d, e, f, g, h, a, b, kp[ 6], m6);
        ROUND64(b, c, d, e, f, g, h, a, kp[ 7], m7);
        ROUND64(a, b, c, d, e, f, g, h, kp[ 8], m8);
        ROUND64(h, a, b, c, d, e, f, g, kp[ 9], m9);
        ROUND64(g, h, a, b, c, d, e, f, kp[10], ma);
        ROUND64(f, g, h, a, b, c, d, e, kp[11], mb);
        ROUND64(e, f, g, h, a, b, c, d, kp[12], mc);
        ROUND64(d, e, f, g, h, a, b, c, kp[13], md);
        ROUND64(c, d, e, f, g, h, a, b, kp[14], me);
        ROUND64(b, c, d, e, f, g, h, a, kp[15], mf);

        if (kp == ke) {
            break;
        }
        kp += 16;

        SCHED64(m0, m1, m9, me);
        SCHED64(m1, m2, ma, mf);
        SCHED64(m2, m3, mb, m0);
        SCHED64(m3, m4, mc, m1);
        SCHED64(m4, m5, md, m2);
        SCHED64(m5, m6, me, m3);
        SCHED64(m6, m7, mf, m4);
        SCHED64(m7, m8, m0, m5);
        SCHED64(m8, m9, m1, m6);
        SCHED64(m9, ma, m2, m7);
        SCHED64(ma, mb, m3, m8);
        SCHED64(mb, mc, m4, m9);
        SCHED64(mc, md, m5, ma);
        SCHED64(md, me, m6, mb);
        SCHED64(me, mf, m7, mc);
        SCHED64(mf, m0, m8, md);
    }

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
    state[5] += f;
    state[6] += g;
    state[7] += h;
}

static const uint64_t SHA512_IV[8] = {
    0x6A09E667F3BCC908ULL, 0xBB67AE8584CAA73BULL,
    0x3C6EF372FE94F82BULL, 0xA54FF53A5F1D36F1ULL,
    0x510E527FADE682D1ULL, 0x9B05688C2B3E6C1FULL,
    0x1F83D9ABFB41BD6BULL, 0x5BE0CD19137E2179ULL
};

static const uint64_t SHA384_IV[8] = {
    0xCBBB9D5DC1059ED8ULL, 0x629A292A367CD507ULL,
    0x9159015A3070DD17ULL, 0x152FECD8F70E5939ULL,
    0x67332667FFC00B31ULL, 0x8EB44A8768581511ULL,
    0xDB0C2E0D64F98FA7ULL, 0x47B5481DBEFA4FA4ULL
};

void rv32_sha512_init(uint64_t state[8], int is384)
{
    memcpy(state, is384 ? SHA384_IV : SHA512_IV, sizeof(SHA512_IV));
}

void rv32_sha512_update(uint64_t state[8], uint8_t buf[128], size_t used,
                        const uint8_t *data, size_t len)
{
    if (used && len >= 128u - used) {
        size_t fill = 128u - used;
        memcpy(buf + used, data, fill);
        rv32_sha512_compress(state, buf);
        data += fill;
        len -= fill;
        used = 0;
    }
    while (len >= 128u) {
        rv32_sha512_compress(state, data);
        data += 128u;
        len -= 128u;
    }
    if (len > 0) {
        memcpy(buf + used, data, len);
    }
}

void rv32_sha512_finish(const uint64_t state[8], const uint8_t buf[128],
                        uint64_t total_lo, uint64_t total_hi,
                        uint8_t *out, unsigned out_words)
{
    uint64_t val[8];
    uint8_t tmp[128];
    size_t used = (size_t)total_lo & 127u;

    memcpy(val, state, sizeof(val));
    memcpy(tmp, buf, used);
    tmp[used++] = 0x80;
    if (used > 112u) {
        memset(tmp + used, 0, 128u - used);
        rv32_sha512_compress(val, tmp);
        memset(tmp, 0, 112u);
    } else {
        memset(tmp + used, 0, 112u - used);
    }
    rv32_store64_be(tmp + 112, (total_lo >> 61) | (total_hi << 3));
    rv32_store64_be(tmp + 120, total_lo << 3);
    rv32_sha512_compress(val, tmp);

    for (unsigned i = 0; i < out_words; i++) {
        rv32_store64_be(out + (i << 3), val[i]);
    }
}
