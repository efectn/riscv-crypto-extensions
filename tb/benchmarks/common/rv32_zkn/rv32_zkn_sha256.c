#include "rv32_zkn.h"

#include <riscv_bitmanip.h>
#include <riscv_crypto.h>
#include <string.h>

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

void rv32_sha256_compress(uint32_t state[8], const uint8_t block[64])
{
    uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
    uint32_t e = state[4], f = state[5], g = state[6], h = state[7];

    uint32_t m0 = __riscv_rev8_32(rv32_load32_le(block + 0));
    uint32_t m1 = __riscv_rev8_32(rv32_load32_le(block + 4));
    uint32_t m2 = __riscv_rev8_32(rv32_load32_le(block + 8));
    uint32_t m3 = __riscv_rev8_32(rv32_load32_le(block + 12));
    uint32_t m4 = __riscv_rev8_32(rv32_load32_le(block + 16));
    uint32_t m5 = __riscv_rev8_32(rv32_load32_le(block + 20));
    uint32_t m6 = __riscv_rev8_32(rv32_load32_le(block + 24));
    uint32_t m7 = __riscv_rev8_32(rv32_load32_le(block + 28));
    uint32_t m8 = __riscv_rev8_32(rv32_load32_le(block + 32));
    uint32_t m9 = __riscv_rev8_32(rv32_load32_le(block + 36));
    uint32_t ma = __riscv_rev8_32(rv32_load32_le(block + 40));
    uint32_t mb = __riscv_rev8_32(rv32_load32_le(block + 44));
    uint32_t mc = __riscv_rev8_32(rv32_load32_le(block + 48));
    uint32_t md = __riscv_rev8_32(rv32_load32_le(block + 52));
    uint32_t me = __riscv_rev8_32(rv32_load32_le(block + 56));
    uint32_t mf = __riscv_rev8_32(rv32_load32_le(block + 60));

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

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
    state[5] += f;
    state[6] += g;
    state[7] += h;
}

static const uint32_t SHA256_IV[8] = {
    0x6A09E667u, 0xBB67AE85u, 0x3C6EF372u, 0xA54FF53Au,
    0x510E527Fu, 0x9B05688Cu, 0x1F83D9ABu, 0x5BE0CD19u
};

static const uint32_t SHA224_IV[8] = {
    0xC1059ED8u, 0x367CD507u, 0x3070DD17u, 0xF70E5939u,
    0xFFC00B31u, 0x68581511u, 0x64F98FA7u, 0xBEFA4FA4u
};

void rv32_sha256_init(uint32_t state[8], int is224)
{
    memcpy(state, is224 ? SHA224_IV : SHA256_IV, sizeof(SHA256_IV));
}

void rv32_sha256_update(uint32_t state[8], uint8_t buf[64], size_t used,
                        const uint8_t *data, size_t len)
{
    if (used && len >= 64u - used) {
        size_t fill = 64u - used;
        memcpy(buf + used, data, fill);
        rv32_sha256_compress(state, buf);
        data += fill;
        len -= fill;
        used = 0;
    }
    while (len >= 64u) {
        rv32_sha256_compress(state, data);
        data += 64u;
        len -= 64u;
    }
    if (len > 0) {
        memcpy(buf + used, data, len);
    }
}

void rv32_sha256_finish(const uint32_t state[8], const uint8_t buf[64],
                        uint64_t total_bytes, uint8_t *out, unsigned out_words)
{
    uint32_t val[8];
    uint8_t tmp[64];
    size_t used = (size_t)total_bytes & 63u;

    memcpy(val, state, sizeof(val));
    memcpy(tmp, buf, used);
    tmp[used++] = 0x80;
    if (used > 56u) {
        memset(tmp + used, 0, 64u - used);
        rv32_sha256_compress(val, tmp);
        memset(tmp, 0, 56u);
    } else {
        memset(tmp + used, 0, 56u - used);
    }
    rv32_store64_be(tmp + 56, total_bytes << 3);
    rv32_sha256_compress(val, tmp);

    for (unsigned i = 0; i < out_words; i++) {
        rv32_store32_be(out + (i << 2), val[i]);
    }
}
