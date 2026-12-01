#include "bearssl_rv32zkn.h"
#include "inner.h"

#include <riscv_bitmanip.h>
#include <riscv_crypto.h>
#include <string.h>

static const uint32_t SHA256_IV[8] = {
    0x6A09E667u, 0xBB67AE85u, 0x3C6EF372u, 0xA54FF53Au,
    0x510E527Fu, 0x9B05688Cu, 0x1F83D9ABu, 0x5BE0CD19u
};

static const uint32_t SHA256_K[64] = {
    0x428A2F98u, 0x71374491u, 0xB5C0FBCFu, 0xE9B5DBA5u,
    0x3956C25Bu, 0x59F111F1u, 0x923F82A4u, 0xAB1C5ED5u,
    0xD807AA98u, 0x12835B01u, 0x243185BEu, 0x550C7DC3u,
    0x72BE5D74u, 0x80DEB1FEu, 0x9BDC06A7u, 0xC19BF174u,
    0xE49B69C1u, 0xEFBE4786u, 0x0FC19DC6u, 0x240CA1CCu,
    0x2DE92C6Fu, 0x4A7484AAu, 0x5CB0A9DCu, 0x76F988DAu,
    0x983E5152u, 0xA831C66Du, 0xB00327C8u, 0xBF597FC7u,
    0xC6E00BF3u, 0xD5A79147u, 0x06CA6351u, 0x14292967u,
    0x27B70A85u, 0x2E1B2138u, 0x4D2C6DFCu, 0x53380D13u,
    0x650A7354u, 0x766A0ABBu, 0x81C2C92Eu, 0x92722C85u,
    0xA2BFE8A1u, 0xA81A664Bu, 0xC24B8B70u, 0xC76C51A3u,
    0xD192E819u, 0xD6990624u, 0xF40E3585u, 0x106AA070u,
    0x19A4C116u, 0x1E376C08u, 0x2748774Cu, 0x34B0BCB5u,
    0x391C0CB3u, 0x4ED8AA4Au, 0x5B9CCA4Fu, 0x682E6FF3u,
    0x748F82EEu, 0x78A5636Fu, 0x84C87814u, 0x8CC70208u,
    0x90BEFFFAu, 0xA4506CEBu, 0xBEF9A3F7u, 0xC67178F2u
};

#define CH(x, y, z)  (((x) & (y)) ^ (~(x) & (z)))
#define MAJ(x, y, z) (((x) & (y)) ^ ((x) & (z)) ^ ((y) & (z)))

#define ROUND(a, b, c, d, e, f, g, h, k, w) do { \
    (h) += __riscv_sha256sum1(e) + CH(e, f, g) + (k) + (w); \
    (d) += (h); \
    (h) += __riscv_sha256sum0(a) + MAJ(a, b, c); \
} while (0)

#define SCHED(m0, m1, m9, me) do { \
    (m0) += __riscv_sha256sig1(me) + (m9) + __riscv_sha256sig0(m1); \
} while (0)

static void sha256_round_zknh(const unsigned char *buf, uint32_t *val)
{
    uint32_t a = val[0], b = val[1], c = val[2], d = val[3];
    uint32_t e = val[4], f = val[5], g = val[6], h = val[7];

    uint32_t m0 = __riscv_rev8_32(br_dec32le(buf + 0));
    uint32_t m1 = __riscv_rev8_32(br_dec32le(buf + 4));
    uint32_t m2 = __riscv_rev8_32(br_dec32le(buf + 8));
    uint32_t m3 = __riscv_rev8_32(br_dec32le(buf + 12));
    uint32_t m4 = __riscv_rev8_32(br_dec32le(buf + 16));
    uint32_t m5 = __riscv_rev8_32(br_dec32le(buf + 20));
    uint32_t m6 = __riscv_rev8_32(br_dec32le(buf + 24));
    uint32_t m7 = __riscv_rev8_32(br_dec32le(buf + 28));
    uint32_t m8 = __riscv_rev8_32(br_dec32le(buf + 32));
    uint32_t m9 = __riscv_rev8_32(br_dec32le(buf + 36));
    uint32_t ma = __riscv_rev8_32(br_dec32le(buf + 40));
    uint32_t mb = __riscv_rev8_32(br_dec32le(buf + 44));
    uint32_t mc = __riscv_rev8_32(br_dec32le(buf + 48));
    uint32_t md = __riscv_rev8_32(br_dec32le(buf + 52));
    uint32_t me = __riscv_rev8_32(br_dec32le(buf + 56));
    uint32_t mf = __riscv_rev8_32(br_dec32le(buf + 60));

    const uint32_t *kp = SHA256_K;
    const uint32_t *ke = SHA256_K + 48;

    for (;;) {
        ROUND(a, b, c, d, e, f, g, h, kp[ 0], m0);
        ROUND(h, a, b, c, d, e, f, g, kp[ 1], m1);
        ROUND(g, h, a, b, c, d, e, f, kp[ 2], m2);
        ROUND(f, g, h, a, b, c, d, e, kp[ 3], m3);
        ROUND(e, f, g, h, a, b, c, d, kp[ 4], m4);
        ROUND(d, e, f, g, h, a, b, c, kp[ 5], m5);
        ROUND(c, d, e, f, g, h, a, b, kp[ 6], m6);
        ROUND(b, c, d, e, f, g, h, a, kp[ 7], m7);
        ROUND(a, b, c, d, e, f, g, h, kp[ 8], m8);
        ROUND(h, a, b, c, d, e, f, g, kp[ 9], m9);
        ROUND(g, h, a, b, c, d, e, f, kp[10], ma);
        ROUND(f, g, h, a, b, c, d, e, kp[11], mb);
        ROUND(e, f, g, h, a, b, c, d, kp[12], mc);
        ROUND(d, e, f, g, h, a, b, c, kp[13], md);
        ROUND(c, d, e, f, g, h, a, b, kp[14], me);
        ROUND(b, c, d, e, f, g, h, a, kp[15], mf);

        if (kp == ke) {
            break;
        }
        kp += 16;

        SCHED(m0, m1, m9, me);
        SCHED(m1, m2, ma, mf);
        SCHED(m2, m3, mb, m0);
        SCHED(m3, m4, mc, m1);
        SCHED(m4, m5, md, m2);
        SCHED(m5, m6, me, m3);
        SCHED(m6, m7, mf, m4);
        SCHED(m7, m8, m0, m5);
        SCHED(m8, m9, m1, m6);
        SCHED(m9, ma, m2, m7);
        SCHED(ma, mb, m3, m8);
        SCHED(mb, mc, m4, m9);
        SCHED(mc, md, m5, ma);
        SCHED(md, me, m6, mb);
        SCHED(me, mf, m7, mc);
        SCHED(mf, m0, m8, md);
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

void br_sha256_rv32zknh_init(br_sha256_context *cc)
{
    cc->vtable = &br_sha256_rv32zknh_vtable;
    memcpy(cc->val, SHA256_IV, sizeof(cc->val));
    cc->count = 0;
}

void br_sha256_rv32zknh_update(br_sha256_context *cc, const void *data, size_t len)
{
    const unsigned char *buf = (const unsigned char *)data;
    size_t ptr = (size_t)cc->count & 63;

    cc->count += (uint64_t)len;
    while (len > 0) {
        if (ptr == 0 && len >= 64) {
            sha256_round_zknh(buf, cc->val);
            buf += 64;
            len -= 64;
            continue;
        }
        size_t clen = 64 - ptr;
        if (clen > len) {
            clen = len;
        }
        memcpy(cc->buf + ptr, buf, clen);
        ptr += clen;
        buf += clen;
        len -= clen;
        if (ptr == 64) {
            sha256_round_zknh(cc->buf, cc->val);
            ptr = 0;
        }
    }
}

void br_sha256_rv32zknh_out(const br_sha256_context *cc, void *dst)
{
    unsigned char buf[64];
    uint32_t val[8];
    size_t ptr = (size_t)cc->count & 63;

    memcpy(buf, cc->buf, ptr);
    memcpy(val, cc->val, sizeof(val));
    buf[ptr++] = 0x80;
    if (ptr > 56) {
        memset(buf + ptr, 0, 64 - ptr);
        sha256_round_zknh(buf, val);
        memset(buf, 0, 56);
    } else {
        memset(buf + ptr, 0, 56 - ptr);
    }
    br_enc64be(buf + 56, cc->count << 3);
    sha256_round_zknh(buf, val);
    br_range_enc32be(dst, val, 8);
}

uint64_t br_sha256_rv32zknh_state(const br_sha256_context *cc, void *dst)
{
    br_range_enc32be(dst, cc->val, 8);
    return cc->count;
}

void br_sha256_rv32zknh_set_state(br_sha256_context *cc, const void *stb, uint64_t count)
{
    br_range_dec32be(cc->val, 8, stb);
    cc->count = count;
}

const br_hash_class br_sha256_rv32zknh_vtable = {
    sizeof(br_sha256_context),
    BR_HASHDESC_ID(br_sha256_ID)
        | BR_HASHDESC_OUT(32)
        | BR_HASHDESC_STATE(32)
        | BR_HASHDESC_LBLEN(6)
        | BR_HASHDESC_MD_PADDING
        | BR_HASHDESC_MD_PADDING_BE,
    (void (*)(const br_hash_class **))&br_sha256_rv32zknh_init,
    (void (*)(const br_hash_class **, const void *, size_t))&br_sha256_rv32zknh_update,
    (void (*)(const br_hash_class *const *, void *))&br_sha256_rv32zknh_out,
    (uint64_t (*)(const br_hash_class *const *, void *))&br_sha256_rv32zknh_state,
    (void (*)(const br_hash_class **, const void *, uint64_t))&br_sha256_rv32zknh_set_state
};
