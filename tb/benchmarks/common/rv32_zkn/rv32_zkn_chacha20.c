#include "rv32_zkn.h"

#include <riscv_bitmanip.h>

#define QROUND_ZBKB(a, b, c, d) do { \
    (a) += (b); (d) ^= (a); (d) = __riscv_rol_32((d), 16); \
    (c) += (d); (b) ^= (c); (b) = __riscv_rol_32((b), 12); \
    (a) += (b); (d) ^= (a); (d) = __riscv_rol_32((d),  8); \
    (c) += (d); (b) ^= (c); (b) = __riscv_rol_32((b),  7); \
} while (0)

uint32_t rv32_chacha20_crypt(const uint8_t key[32], const uint8_t iv[12],
                             uint32_t cc, const uint8_t *in,
                             uint8_t *out, size_t len)
{
    static const uint32_t CW[4] = {
        0x61707865u, 0x3320646Eu, 0x79622D32u, 0x6B206574u
    };
    uint32_t kw[8], ivw[3];

    for (unsigned u = 0; u < 8; u++) {
        kw[u] = rv32_load32_le(key + (u << 2));
    }
    for (unsigned u = 0; u < 3; u++) {
        ivw[u] = rv32_load32_le(iv + (u << 2));
    }

    while (len > 0) {
        uint32_t x0 = CW[0], x1 = CW[1], x2 = CW[2], x3 = CW[3];
        uint32_t x4 = kw[0], x5 = kw[1], x6 = kw[2], x7 = kw[3];
        uint32_t x8 = kw[4], x9 = kw[5], x10 = kw[6], x11 = kw[7];
        uint32_t x12 = cc, x13 = ivw[0], x14 = ivw[1], x15 = ivw[2];

        for (int i = 0; i < 10; i++) {
            QROUND_ZBKB(x0, x4, x8, x12);
            QROUND_ZBKB(x1, x5, x9, x13);
            QROUND_ZBKB(x2, x6, x10, x14);
            QROUND_ZBKB(x3, x7, x11, x15);
            QROUND_ZBKB(x0, x5, x10, x15);
            QROUND_ZBKB(x1, x6, x11, x12);
            QROUND_ZBKB(x2, x7, x8, x13);
            QROUND_ZBKB(x3, x4, x9, x14);
        }

        uint32_t ks[16] = {
            x0 + CW[0], x1 + CW[1], x2 + CW[2], x3 + CW[3],
            x4 + kw[0], x5 + kw[1], x6 + kw[2], x7 + kw[3],
            x8 + kw[4], x9 + kw[5], x10 + kw[6], x11 + kw[7],
            x12 + cc, x13 + ivw[0], x14 + ivw[1], x15 + ivw[2]
        };

        if (len >= 64) {
            for (unsigned u = 0; u < 16; u++) {
                rv32_store32_le(out + (u << 2), rv32_load32_le(in + (u << 2)) ^ ks[u]);
            }
            in += 64;
            out += 64;
            len -= 64;
        } else {
            uint8_t tmp[64];
            for (unsigned u = 0; u < 16; u++) {
                rv32_store32_le(tmp + (u << 2), ks[u]);
            }
            for (size_t u = 0; u < len; u++) {
                out[u] = in[u] ^ tmp[u];
            }
            len = 0;
        }
        cc++;
    }

    return cc;
}
