#include "bearssl_rv32zkn.h"
#include "inner.h"

#include <riscv_bitmanip.h>
#include <string.h>

#define QROUND_ZBKB(a, b, c, d) do { \
    (a) += (b); (d) ^= (a); (d) = __riscv_rol_32((d), 16); \
    (c) += (d); (b) ^= (c); (b) = __riscv_rol_32((b), 12); \
    (a) += (b); (d) ^= (a); (d) = __riscv_rol_32((d),  8); \
    (c) += (d); (b) ^= (c); (b) = __riscv_rol_32((b),  7); \
} while (0)

uint32_t br_chacha20_rv32zbkb_run(const void *key, const void *iv,
                                  uint32_t cc, void *data, size_t len)
{
    static const uint32_t CW[4] = {
        0x61707865u, 0x3320646Eu, 0x79622D32u, 0x6B206574u
    };
    unsigned char *buf = (unsigned char *)data;
    const unsigned char *kb = (const unsigned char *)key;
    const unsigned char *ivb = (const unsigned char *)iv;
    uint32_t kw[8], ivw[3];

    for (unsigned u = 0; u < 8; u++) {
        kw[u] = br_dec32le(kb + (u << 2));
    }
    for (unsigned u = 0; u < 3; u++) {
        ivw[u] = br_dec32le(ivb + (u << 2));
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

        uint32_t out[16] = {
            x0 + CW[0], x1 + CW[1], x2 + CW[2], x3 + CW[3],
            x4 + kw[0], x5 + kw[1], x6 + kw[2], x7 + kw[3],
            x8 + kw[4], x9 + kw[5], x10 + kw[6], x11 + kw[7],
            x12 + cc, x13 + ivw[0], x14 + ivw[1], x15 + ivw[2]
        };

        if (len >= 64) {
            for (unsigned u = 0; u < 16; u++) {
                br_enc32le(buf + (u << 2), br_dec32le(buf + (u << 2)) ^ out[u]);
            }
            buf += 64;
            len -= 64;
        } else {
            unsigned char tmp[64];
            for (unsigned u = 0; u < 16; u++) {
                br_enc32le(tmp + (u << 2), out[u]);
            }
            for (size_t u = 0; u < len; u++) {
                buf[u] ^= tmp[u];
            }
            len = 0;
        }
        cc++;
    }

    return cc;
}
