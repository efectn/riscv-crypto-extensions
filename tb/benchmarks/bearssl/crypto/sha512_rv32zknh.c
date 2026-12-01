#include "bearssl_rv32zkn.h"
#include "inner.h"

#include <riscv_bitmanip.h>
#include <riscv_crypto.h>
#include <string.h>

static const uint64_t SHA512_IV[8] = {
    0x6A09E667F3BCC908ULL, 0xBB67AE8584CAA73BULL,
    0x3C6EF372FE94F82BULL, 0xA54FF53A5F1D36F1ULL,
    0x510E527FADE682D1ULL, 0x9B05688C2B3E6C1FULL,
    0x1F83D9ABFB41BD6BULL, 0x5BE0CD19137E2179ULL
};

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

static inline uint64_t load64_be_rev8(const unsigned char *p)
{
    uint32_t hi = __riscv_rev8_32(br_dec32le(p));
    uint32_t lo = __riscv_rev8_32(br_dec32le(p + 4));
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

static void sha512_round_zknh(const unsigned char *buf, uint64_t *val)
{
    uint64_t a = val[0], b = val[1], c = val[2], d = val[3];
    uint64_t e = val[4], f = val[5], g = val[6], h = val[7];

    uint64_t m0 = load64_be_rev8(buf + 0);
    uint64_t m1 = load64_be_rev8(buf + 8);
    uint64_t m2 = load64_be_rev8(buf + 16);
    uint64_t m3 = load64_be_rev8(buf + 24);
    uint64_t m4 = load64_be_rev8(buf + 32);
    uint64_t m5 = load64_be_rev8(buf + 40);
    uint64_t m6 = load64_be_rev8(buf + 48);
    uint64_t m7 = load64_be_rev8(buf + 56);
    uint64_t m8 = load64_be_rev8(buf + 64);
    uint64_t m9 = load64_be_rev8(buf + 72);
    uint64_t ma = load64_be_rev8(buf + 80);
    uint64_t mb = load64_be_rev8(buf + 88);
    uint64_t mc = load64_be_rev8(buf + 96);
    uint64_t md = load64_be_rev8(buf + 104);
    uint64_t me = load64_be_rev8(buf + 112);
    uint64_t mf = load64_be_rev8(buf + 120);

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

    val[0] += a;
    val[1] += b;
    val[2] += c;
    val[3] += d;
    val[4] += e;
    val[5] += f;
    val[6] += g;
    val[7] += h;
}

void br_sha512_rv32zknh_init(br_sha512_context *cc)
{
    cc->vtable = &br_sha512_rv32zknh_vtable;
    memcpy(cc->val, SHA512_IV, sizeof(cc->val));
    cc->count = 0;
}

void br_sha512_rv32zknh_update(br_sha512_context *cc, const void *data, size_t len)
{
    const unsigned char *buf = (const unsigned char *)data;
    size_t ptr = (size_t)cc->count & 127;

    cc->count += (uint64_t)len;
    while (len > 0) {
        if (ptr == 0 && len >= 128) {
            sha512_round_zknh(buf, cc->val);
            buf += 128;
            len -= 128;
            continue;
        }
        size_t clen = 128 - ptr;
        if (clen > len) {
            clen = len;
        }
        memcpy(cc->buf + ptr, buf, clen);
        ptr += clen;
        buf += clen;
        len -= clen;
        if (ptr == 128) {
            sha512_round_zknh(cc->buf, cc->val);
            ptr = 0;
        }
    }
}

void br_sha512_rv32zknh_out(const br_sha512_context *cc, void *dst)
{
    unsigned char buf[128];
    uint64_t val[8];
    size_t ptr = (size_t)cc->count & 127;

    memcpy(buf, cc->buf, ptr);
    memcpy(val, cc->val, sizeof(val));
    buf[ptr++] = 0x80;
    if (ptr > 112) {
        memset(buf + ptr, 0, 128 - ptr);
        sha512_round_zknh(buf, val);
        memset(buf, 0, 112);
    } else {
        memset(buf + ptr, 0, 112 - ptr);
    }
    br_enc64be(buf + 112, cc->count >> 61);
    br_enc64be(buf + 120, cc->count << 3);
    sha512_round_zknh(buf, val);
    br_range_enc64be(dst, val, 8);
}

uint64_t br_sha512_rv32zknh_state(const br_sha512_context *cc, void *dst)
{
    br_range_enc64be(dst, cc->val, 8);
    return cc->count;
}

void br_sha512_rv32zknh_set_state(br_sha512_context *cc, const void *stb, uint64_t count)
{
    br_range_dec64be(cc->val, 8, stb);
    cc->count = count;
}

const br_hash_class br_sha512_rv32zknh_vtable = {
    sizeof(br_sha512_context),
    BR_HASHDESC_ID(br_sha512_ID)
        | BR_HASHDESC_OUT(64)
        | BR_HASHDESC_STATE(64)
        | BR_HASHDESC_LBLEN(7)
        | BR_HASHDESC_MD_PADDING
        | BR_HASHDESC_MD_PADDING_BE
        | BR_HASHDESC_MD_PADDING_128,
    (void (*)(const br_hash_class **))&br_sha512_rv32zknh_init,
    (void (*)(const br_hash_class **, const void *, size_t))&br_sha512_rv32zknh_update,
    (void (*)(const br_hash_class *const *, void *))&br_sha512_rv32zknh_out,
    (uint64_t (*)(const br_hash_class *const *, void *))&br_sha512_rv32zknh_state,
    (void (*)(const br_hash_class **, const void *, uint64_t))&br_sha512_rv32zknh_set_state
};
