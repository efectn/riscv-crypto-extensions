#include "rv32_zks.h"

#include <riscv_bitmanip.h>
#include <riscv_crypto.h>
#include <string.h>

#define SM3_ROL32(v, n) __riscv_rol_32((v), (n))
#define SM3_P0(x)       __riscv_sm3p0((x))
#define SM3_P1(x)       __riscv_sm3p1((x))

#define SM3_EXPAND(w0, w3, w7, w10, w13) \
    (SM3_P1((w0) ^ (w7) ^ SM3_ROL32((w13), 15)) ^ SM3_ROL32((w3), 7) ^ (w10))

#define SM3_STEP(i, w1, w2) do {                                                \
    uint32_t t_   = ((i) < 16) ? 0x79CC4519u : 0x7A879D8Au;                     \
    uint32_t rot_ = SM3_ROL32(x[0], 12);                                        \
    uint32_t ss1_ = SM3_ROL32(rot_ + x[4] + SM3_ROL32(t_, (i)), 7);             \
    uint32_t tt1_, tt2_;                                                        \
    if ((i) < 16) {                                                             \
        tt1_ = (x[0] ^ x[1] ^ x[2]) + x[3] + (ss1_ ^ rot_) + ((w1) ^ (w2));     \
        tt2_ = (x[4] ^ x[5] ^ x[6]) + x[7] + ss1_ + (w1);                       \
    } else {                                                                    \
        tt1_ = ((x[0] & x[1]) | (x[0] & x[2]) | (x[1] & x[2]))                  \
               + x[3] + (ss1_ ^ rot_) + ((w1) ^ (w2));                          \
        tt2_ = ((x[4] & x[5]) | (~x[4] & x[6])) + x[7] + ss1_ + (w1);           \
    }                                                                           \
    x[3] = x[2];                                                                \
    x[2] = SM3_ROL32(x[1], 9);                                                  \
    x[1] = x[0];                                                                \
    x[0] = tt1_;                                                                \
    x[7] = x[6];                                                                \
    x[6] = SM3_ROL32(x[5], 19);                                                 \
    x[5] = x[4];                                                                \
    x[4] = SM3_P0(tt2_);                                                        \
} while (0)

void rv32_sm3_init(uint32_t state[8])
{
    state[0] = 0x7380166Fu;
    state[1] = 0x4914B2B9u;
    state[2] = 0x172442D7u;
    state[3] = 0xDA8A0600u;
    state[4] = 0xA96F30BCu;
    state[5] = 0x163138AAu;
    state[6] = 0xE38DEE4Du;
    state[7] = 0xB0FB0E4Eu;
}

void rv32_sm3_compress(uint32_t state[8], const uint8_t block[64])
{
    uint32_t x[8];
    uint32_t w[16];

    for (int i = 0; i < 8; i++) {
        x[i] = state[i];
    }
    for (int i = 0; i < 16; i++) {
        w[i] = __riscv_rev8_32(rv32_load32_le(block + (size_t)i * 4u));
    }

    for (int i = 0; i < 12; i++) {
        SM3_STEP(i, w[i], w[i + 4]);
    }
    for (int i = 0; i < 4; i++) {
        w[i] = SM3_EXPAND(w[i], w[3 + i], w[7 + i], w[10 + i], w[(13 + i) % 16]);
        SM3_STEP(i + 12, w[i + 12], w[i]);
    }

    for (int j = 16; j < 64; j += 16) {
        for (int i = 0; i < 12; i++) {
            w[4 + i] = SM3_EXPAND(w[4 + i], w[(7 + i) % 16], w[(11 + i) % 16],
                                  w[(14 + i) % 16], w[(1 + i) % 16]);
        }
        for (int i = 0; i < 12; i++) {
            SM3_STEP(i + j, w[i], w[i + 4]);
        }
        for (int i = 0; i < 4; i++) {
            w[i] = SM3_EXPAND(w[i], w[3 + i], w[7 + i], w[10 + i],
                              w[(13 + i) % 16]);
            SM3_STEP(i + j + 12, w[i + 12], w[i]);
        }
    }

    for (int i = 0; i < 8; i++) {
        state[i] ^= x[i];
    }
}

void rv32_sm3_update(uint32_t state[8], uint8_t buf[64], size_t used,
                     const uint8_t *data, size_t len)
{
    if (len == 0) {
        return;
    }

    if (used > 0) {
        size_t take = 64u - used;
        if (take > len) {
            take = len;
        }
        memcpy(buf + used, data, take);
        used += take;
        data += take;
        len -= take;
        if (used == 64u) {
            rv32_sm3_compress(state, buf);
            used = 0;
        }
    }

    while (len >= 64u) {
        rv32_sm3_compress(state, data);
        data += 64u;
        len -= 64u;
    }

    if (len > 0) {
        memcpy(buf, data, len);
    }
}

void rv32_sm3_finish(const uint32_t state[8], const uint8_t buf[64],
                     uint64_t total_bytes, uint8_t out[32])
{
    uint32_t tmp_state[8];
    uint8_t tmp_buf[64];
    size_t used = (size_t)(total_bytes & 63u);

    memcpy(tmp_state, state, sizeof(tmp_state));
    if (used > 0) {
        memcpy(tmp_buf, buf, used);
    }
    tmp_buf[used++] = 0x80u;
    if (used > 56u) {
        memset(tmp_buf + used, 0, 64u - used);
        rv32_sm3_compress(tmp_state, tmp_buf);
        used = 0;
    }
    memset(tmp_buf + used, 0, 56u - used);
    rv32_store64_be(tmp_buf + 56u, total_bytes << 3);
    rv32_sm3_compress(tmp_state, tmp_buf);

    for (size_t i = 0; i < 8u; i++) {
        rv32_store32_be(out + i * 4u, tmp_state[i]);
    }
}
