#include "bearssl_rv32zkn.h"
#include "inner.h"

#include <riscv_bitmanip.h>
#include <string.h>

/*
 * 64x64 -> 128-bit carry-less multiplication using Karatsuba (3 clmul/clmulh pairs).
 */
static inline void clmul64(uint32_t a0, uint32_t a1,
                           uint32_t b0, uint32_t b1,
                           uint32_t r[4])
{
    uint32_t lo0 = __riscv_clmul_32(a0, b0);
    uint32_t lo1 = __riscv_clmulh_32(a0, b0);

    uint32_t hi0 = __riscv_clmul_32(a1, b1);
    uint32_t hi1 = __riscv_clmulh_32(a1, b1);

    uint32_t ax = a0 ^ a1;
    uint32_t bx = b0 ^ b1;
    uint32_t m0 = __riscv_clmul_32(ax, bx) ^ lo0 ^ hi0;
    uint32_t m1 = __riscv_clmulh_32(ax, bx) ^ lo1 ^ hi1;

    r[0] = lo0;
    r[1] = lo1 ^ m0;
    r[2] = hi0 ^ m1;
    r[3] = hi1;
}

/*
 * GF(2^128) multiplication modulo x^128 + x^7 + x^2 + x + 1
 * in standard polynomial order (bit k of a[0..3] is coefficient of x^k).
 * Uses 2-level Karatsuba: 9 clmul + 9 clmulh instructions.
 */
static inline void gfmul128(uint32_t y[4], const uint32_t h[4])
{
    uint32_t lo[4], hi[4], mid[4];

    clmul64(y[0], y[1], h[0], h[1], lo);
    clmul64(y[2], y[3], h[2], h[3], hi);
    clmul64(y[0] ^ y[2], y[1] ^ y[3], h[0] ^ h[2], h[1] ^ h[3], mid);

    /* Assemble 256-bit product P[0..7] = L[0..3] + x^128 * H[0..3] */
    uint32_t p0 = lo[0];
    uint32_t p1 = lo[1];
    uint32_t p2 = lo[2] ^ mid[0] ^ lo[0] ^ hi[0];
    uint32_t p3 = lo[3] ^ mid[1] ^ lo[1] ^ hi[1];
    uint32_t p4 = hi[0] ^ mid[2] ^ lo[2] ^ hi[2];
    uint32_t p5 = hi[1] ^ mid[3] ^ lo[3] ^ hi[3];
    uint32_t p6 = hi[2];
    uint32_t p7 = hi[3];

    /* Reduce H = (p4, p5, p6, p7) modulo x^128 + x^7 + x^2 + x + 1 */
    uint32_t w0 = p4 ^ (p4 << 1) ^ (p4 << 2) ^ (p4 << 7);
    uint32_t w1 = p5 ^ (p5 << 1) ^ (p5 << 2) ^ (p5 << 7)
                     ^ (p4 >> 31) ^ (p4 >> 30) ^ (p4 >> 25);
    uint32_t w2 = p6 ^ (p6 << 1) ^ (p6 << 2) ^ (p6 << 7)
                     ^ (p5 >> 31) ^ (p5 >> 30) ^ (p5 >> 25);
    uint32_t w3 = p7 ^ (p7 << 1) ^ (p7 << 2) ^ (p7 << 7)
                     ^ (p6 >> 31) ^ (p6 >> 30) ^ (p6 >> 25);
    uint32_t ov = (p7 >> 31) ^ (p7 >> 30) ^ (p7 >> 25);

    w0 ^= ov ^ (ov << 1) ^ (ov << 2) ^ (ov << 7);

    y[0] = p0 ^ w0;
    y[1] = p1 ^ w1;
    y[2] = p2 ^ w2;
    y[3] = p3 ^ w3;
}

static inline void ghash_xor_block(uint32_t yw[4], const unsigned char *p)
{
    yw[0] ^= __riscv_brev8_32(br_dec32le(p + 0));
    yw[1] ^= __riscv_brev8_32(br_dec32le(p + 4));
    yw[2] ^= __riscv_brev8_32(br_dec32le(p + 8));
    yw[3] ^= __riscv_brev8_32(br_dec32le(p + 12));
}

/*
 * Convert 16-byte GCM block to/from standard polynomial order using Zbkb brev8:
 * br_dec32le puts byte 0 in bits 7..0; brev8 reverses bits within each byte so
 * MSB of byte 0 becomes bit 0 (x^0) and LSB of byte 15 becomes bit 127 (x^127).
 */
void br_ghash_rv32zbkc(void *y, const void *h, const void *data, size_t len)
{
    const unsigned char *hb = (const unsigned char *)h;
    unsigned char *yb = (unsigned char *)y;
    const unsigned char *buf = (const unsigned char *)data;
    uint32_t hw[4], yw[4];

    hw[0] = __riscv_brev8_32(br_dec32le(hb + 0));
    hw[1] = __riscv_brev8_32(br_dec32le(hb + 4));
    hw[2] = __riscv_brev8_32(br_dec32le(hb + 8));
    hw[3] = __riscv_brev8_32(br_dec32le(hb + 12));

    yw[0] = __riscv_brev8_32(br_dec32le(yb + 0));
    yw[1] = __riscv_brev8_32(br_dec32le(yb + 4));
    yw[2] = __riscv_brev8_32(br_dec32le(yb + 8));
    yw[3] = __riscv_brev8_32(br_dec32le(yb + 12));

    while (len >= 16) {
        ghash_xor_block(yw, buf);
        gfmul128(yw, hw);
        buf += 16;
        len -= 16;
    }

    if (len > 0) {
        unsigned char tmp[16];
        memset(tmp, 0, sizeof(tmp));
        memcpy(tmp, buf, len);
        ghash_xor_block(yw, tmp);
        gfmul128(yw, hw);
    }

    br_enc32le(yb + 0, __riscv_brev8_32(yw[0]));
    br_enc32le(yb + 4, __riscv_brev8_32(yw[1]));
    br_enc32le(yb + 8, __riscv_brev8_32(yw[2]));
    br_enc32le(yb + 12, __riscv_brev8_32(yw[3]));
}
