#include "rv32_zks.h"

#include <riscv_crypto.h>
#include <string.h>

static const uint32_t SM4_FK[4] = {
    0xC6BAB1A3u,
    0x5033AA56u,
    0x97917D67u,
    0xDC2270B2u
};

static const uint32_t SM4_CK[32] = {
    0x150E0700u, 0x312A231Cu, 0x4D463F38u, 0x69625B54u,
    0x857E7770u, 0xA19A938Cu, 0xBDB6AFA8u, 0xD9D2CBC4u,
    0xF5EEE7E0u, 0x110A03FCu, 0x2D261F18u, 0x49423B34u,
    0x655E5750u, 0x817A736Cu, 0x9D968F88u, 0xB9B2ABA4u,
    0xD5CEC7C0u, 0xF1EAE3DCu, 0x0D06FFF8u, 0x29221B14u,
    0x453E3730u, 0x615A534Cu, 0x7D766F68u, 0x99928B84u,
    0xB5AEA7A0u, 0xD1CAC3BCu, 0xEDE6DFD8u, 0x0902FBF4u,
    0x251E1710u, 0x413A332Cu, 0x5D564F48u, 0x79726B64u
};

static inline uint32_t sm4_ks4(uint32_t rs1, uint32_t rs2)
{
    rs1 = __riscv_sm4ks(rs1, rs2, 0);
    rs1 = __riscv_sm4ks(rs1, rs2, 1);
    rs1 = __riscv_sm4ks(rs1, rs2, 2);
    rs1 = __riscv_sm4ks(rs1, rs2, 3);
    return rs1;
}

static inline uint32_t sm4_ed4(uint32_t rs1, uint32_t rs2)
{
    rs1 = __riscv_sm4ed(rs1, rs2, 0);
    rs1 = __riscv_sm4ed(rs1, rs2, 1);
    rs1 = __riscv_sm4ed(rs1, rs2, 2);
    rs1 = __riscv_sm4ed(rs1, rs2, 3);
    return rs1;
}

void rv32_sm4_keysched_enc(uint32_t rk[32], const uint8_t key[16])
{
    uint32_t k0 = rv32_load32_le(key + 0)  ^ SM4_FK[0];
    uint32_t k1 = rv32_load32_le(key + 4)  ^ SM4_FK[1];
    uint32_t k2 = rv32_load32_le(key + 8)  ^ SM4_FK[2];
    uint32_t k3 = rv32_load32_le(key + 12) ^ SM4_FK[3];

    for (size_t i = 0; i < 32u; i += 4u) {
        k0 = sm4_ks4(k0, k1 ^ k2 ^ k3 ^ SM4_CK[i + 0]);
        k1 = sm4_ks4(k1, k2 ^ k3 ^ k0 ^ SM4_CK[i + 1]);
        k2 = sm4_ks4(k2, k3 ^ k0 ^ k1 ^ SM4_CK[i + 2]);
        k3 = sm4_ks4(k3, k0 ^ k1 ^ k2 ^ SM4_CK[i + 3]);
        rk[i + 0] = k0;
        rk[i + 1] = k1;
        rk[i + 2] = k2;
        rk[i + 3] = k3;
    }
}

void rv32_sm4_keysched_dec(uint32_t rk[32], const uint8_t key[16])
{
    rv32_sm4_keysched_enc(rk, key);
    for (size_t i = 0; i < 16u; i++) {
        uint32_t tmp = rk[i];
        rk[i] = rk[31u - i];
        rk[31u - i] = tmp;
    }
}

void rv32_sm4_crypt_block(const uint32_t rk[32], const uint8_t in[16], uint8_t out[16])
{
    uint32_t x0 = rv32_load32_le(in + 0);
    uint32_t x1 = rv32_load32_le(in + 4);
    uint32_t x2 = rv32_load32_le(in + 8);
    uint32_t x3 = rv32_load32_le(in + 12);

    for (size_t i = 0; i < 32u; i += 4u) {
        x0 = sm4_ed4(x0, x1 ^ x2 ^ x3 ^ rk[i + 0]);
        x1 = sm4_ed4(x1, x2 ^ x3 ^ x0 ^ rk[i + 1]);
        x2 = sm4_ed4(x2, x3 ^ x0 ^ x1 ^ rk[i + 2]);
        x3 = sm4_ed4(x3, x0 ^ x1 ^ x2 ^ rk[i + 3]);
    }

    rv32_store32_le(out + 0,  x3);
    rv32_store32_le(out + 4,  x2);
    rv32_store32_le(out + 8,  x1);
    rv32_store32_le(out + 12, x0);
}

void rv32_sm4_ecb_crypt(const uint32_t rk[32], const uint8_t *in, uint8_t *out, size_t len)
{
    while (len >= 16u) {
        rv32_sm4_crypt_block(rk, in, out);
        in += 16u;
        out += 16u;
        len -= 16u;
    }
}

void rv32_sm4_cbc_encrypt(const uint32_t rk[32], uint8_t iv[16],
                          const uint8_t *in, uint8_t *out, size_t len)
{
    uint8_t blk[16];
    while (len >= 16u) {
        rv32_xor_block16(blk, in, iv);
        rv32_sm4_crypt_block(rk, blk, out);
        memcpy(iv, out, 16u);
        in += 16u;
        out += 16u;
        len -= 16u;
    }
}

void rv32_sm4_cbc_decrypt(const uint32_t rk[32], uint8_t iv[16],
                          const uint8_t *in, uint8_t *out, size_t len)
{
    uint8_t saved[16];
    uint8_t dec[16];
    while (len >= 16u) {
        memcpy(saved, in, 16u);
        rv32_sm4_crypt_block(rk, saved, dec);
        rv32_xor_block16(out, dec, iv);
        memcpy(iv, saved, 16u);
        in += 16u;
        out += 16u;
        len -= 16u;
    }
}

static void sm4_inc_be32(uint8_t ctr[16])
{
    for (int i = 15; i >= 12; i--) {
        if (++ctr[i] != 0u) {
            break;
        }
    }
}

static void sm4_gcm_ctr_crypt(const uint32_t rk[32], const uint8_t j0[16],
                              const uint8_t *in, uint8_t *out, size_t len)
{
    uint8_t ctr[16], ks[16];
    memcpy(ctr, j0, 16u);
    sm4_inc_be32(ctr);
    for (size_t off = 0; off < len; off += 16u) {
        rv32_sm4_crypt_block(rk, ctr, ks);
        sm4_inc_be32(ctr);
        size_t take = (len - off) < 16u ? (len - off) : 16u;
        for (size_t i = 0; i < take; i++) {
            out[off + i] = in[off + i] ^ ks[i];
        }
    }
}

int rv32_sm4_gcm_encrypt(const uint32_t rk[32],
                         const uint8_t *iv, size_t iv_len,
                         const uint8_t *aad, size_t aad_len,
                         const uint8_t *in, uint8_t *out, size_t len,
                         uint8_t *tag, size_t tag_len)
{
    if (iv == NULL || iv_len == 0u || tag == NULL || tag_len == 0u || tag_len > 16u) {
        return -1;
    }
    uint8_t zero[16] = { 0 };
    uint8_t h[16], j0[16], s[16] = { 0 }, e_j0[16], len_blk[16];

    rv32_sm4_crypt_block(rk, zero, h);
    rv32_gcm_j0(h, iv, iv_len, j0);
    sm4_gcm_ctr_crypt(rk, j0, in, out, len);

    if (aad_len > 0u) {
        rv32_ghash_update(s, h, aad, aad_len);
    }
    if (len > 0u) {
        rv32_ghash_update(s, h, out, len);
    }
    rv32_store64_be(len_blk + 0, (uint64_t)aad_len << 3);
    rv32_store64_be(len_blk + 8, (uint64_t)len << 3);
    rv32_ghash_update(s, h, len_blk, 16u);

    rv32_sm4_crypt_block(rk, j0, e_j0);
    for (size_t i = 0; i < tag_len; i++) {
        tag[i] = s[i] ^ e_j0[i];
    }
    return 0;
}

int rv32_sm4_gcm_decrypt(const uint32_t rk[32],
                         const uint8_t *iv, size_t iv_len,
                         const uint8_t *aad, size_t aad_len,
                         const uint8_t *in, uint8_t *out, size_t len,
                         const uint8_t *tag, size_t tag_len)
{
    if (iv == NULL || iv_len == 0u || tag == NULL || tag_len == 0u || tag_len > 16u) {
        return -1;
    }
    uint8_t zero[16] = { 0 };
    uint8_t h[16], j0[16], s[16] = { 0 }, e_j0[16], len_blk[16];

    rv32_sm4_crypt_block(rk, zero, h);
    rv32_gcm_j0(h, iv, iv_len, j0);

    if (aad_len > 0u) {
        rv32_ghash_update(s, h, aad, aad_len);
    }
    if (len > 0u) {
        rv32_ghash_update(s, h, in, len);
    }
    rv32_store64_be(len_blk + 0, (uint64_t)aad_len << 3);
    rv32_store64_be(len_blk + 8, (uint64_t)len << 3);
    rv32_ghash_update(s, h, len_blk, 16u);

    rv32_sm4_crypt_block(rk, j0, e_j0);
    uint8_t diff = 0;
    for (size_t i = 0; i < tag_len; i++) {
        diff |= (uint8_t)((s[i] ^ e_j0[i]) ^ tag[i]);
    }
    if (diff != 0u) {
        if (len > 0u) {
            memset(out, 0, len);
        }
        return -2;
    }
    sm4_gcm_ctr_crypt(rk, j0, in, out, len);
    return 0;
}

static void sm4_inc_be128(uint8_t ctr[16])
{
    for (int i = 15; i >= 0; i--) {
        if (++ctr[i] != 0u) {
            break;
        }
    }
}

void rv32_sm4_ctr_crypt(const uint32_t rk[32], uint8_t counter[16],
                        const uint8_t *in, uint8_t *out, size_t len)
{
    uint8_t ks[16];
    while (len >= 16u) {
        rv32_sm4_crypt_block(rk, counter, ks);
        sm4_inc_be128(counter);
        rv32_xor_block16(out, in, ks);
        in += 16u;
        out += 16u;
        len -= 16u;
    }
    if (len > 0u) {
        rv32_sm4_crypt_block(rk, counter, ks);
        sm4_inc_be128(counter);
        for (size_t i = 0; i < len; i++) {
            out[i] = in[i] ^ ks[i];
        }
    }
}
