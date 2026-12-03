#include "rv32_zkn.h"

#include <string.h>

static void aes_enc_bytes(unsigned num_rounds, const uint32_t *skey,
                          const uint8_t in[16], uint8_t out[16])
{
    uint32_t s[4];
    s[0] = rv32_load32_le(in + 0);
    s[1] = rv32_load32_le(in + 4);
    s[2] = rv32_load32_le(in + 8);
    s[3] = rv32_load32_le(in + 12);
    rv32_aes_encrypt_block(num_rounds, skey, s);
    rv32_store32_le(out + 0,  s[0]);
    rv32_store32_le(out + 4,  s[1]);
    rv32_store32_le(out + 8,  s[2]);
    rv32_store32_le(out + 12, s[3]);
}

void rv32_gcm_j0(const uint8_t h[16], const uint8_t *iv, size_t iv_len,
                 uint8_t j0[16])
{
    if (iv_len == 12u) {
        memcpy(j0, iv, 12u);
        j0[12] = 0; j0[13] = 0; j0[14] = 0; j0[15] = 1;
    } else {
        uint8_t len_blk[16] = { 0 };
        memset(j0, 0, 16u);
        rv32_ghash_update(j0, h, iv, iv_len);
        rv32_store64_be(len_blk + 8, (uint64_t)iv_len << 3);
        rv32_ghash_update(j0, h, len_blk, 16u);
    }
}

static void gcm_ctr_crypt(unsigned num_rounds, const uint32_t *skey,
                          const uint8_t j0[16],
                          const uint8_t *in, uint8_t *out, size_t len)
{
    if (len == 0u) {
        return;
    }
    uint32_t cc = ((uint32_t)j0[12] << 24)
                | ((uint32_t)j0[13] << 16)
                | ((uint32_t)j0[14] << 8)
                |  (uint32_t)j0[15];
    rv32_aes_ctr32_crypt(num_rounds, skey, j0, cc + 1u, in, out, len);
}

int rv32_aes_gcm_encrypt(unsigned num_rounds, const uint32_t *skey,
                         const uint8_t *iv, size_t iv_len,
                         const uint8_t *aad, size_t aad_len,
                         const uint8_t *in, uint8_t *out, size_t len,
                         uint8_t *tag, size_t tag_len)
{
    if (num_rounds == 0u || iv == NULL || iv_len == 0u ||
        tag == NULL || tag_len == 0u || tag_len > 16u) {
        return -1;
    }

    uint8_t zero[16] = { 0 };
    uint8_t h[16], j0[16], s[16] = { 0 }, e_j0[16], len_blk[16];

    aes_enc_bytes(num_rounds, skey, zero, h);
    rv32_gcm_j0(h, iv, iv_len, j0);
    gcm_ctr_crypt(num_rounds, skey, j0, in, out, len);

    if (aad_len > 0u) {
        rv32_ghash_update(s, h, aad, aad_len);
    }
    if (len > 0u) {
        rv32_ghash_update(s, h, out, len);
    }
    rv32_store64_be(len_blk + 0, (uint64_t)aad_len << 3);
    rv32_store64_be(len_blk + 8, (uint64_t)len << 3);
    rv32_ghash_update(s, h, len_blk, 16u);

    aes_enc_bytes(num_rounds, skey, j0, e_j0);
    for (size_t i = 0; i < tag_len; i++) {
        tag[i] = s[i] ^ e_j0[i];
    }
    return 0;
}

int rv32_aes_gcm_decrypt(unsigned num_rounds, const uint32_t *skey,
                         const uint8_t *iv, size_t iv_len,
                         const uint8_t *aad, size_t aad_len,
                         const uint8_t *in, uint8_t *out, size_t len,
                         const uint8_t *tag, size_t tag_len)
{
    if (num_rounds == 0u || iv == NULL || iv_len == 0u ||
        tag == NULL || tag_len == 0u || tag_len > 16u) {
        return -1;
    }

    uint8_t zero[16] = { 0 };
    uint8_t h[16], j0[16], s[16] = { 0 }, e_j0[16], len_blk[16];

    aes_enc_bytes(num_rounds, skey, zero, h);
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

    aes_enc_bytes(num_rounds, skey, j0, e_j0);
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
    gcm_ctr_crypt(num_rounds, skey, j0, in, out, len);
    return 0;
}

static void ccm_cbc_mac(unsigned num_rounds, const uint32_t *skey,
                        const uint8_t *nonce, size_t nonce_len,
                        const uint8_t *aad, size_t aad_len,
                        const uint8_t *pt, size_t pt_len,
                        size_t tag_len, uint8_t mac[16])
{
    size_t L = 15u - nonce_len;
    uint8_t blk[16];

    memset(blk, 0, 16u);
    blk[0] = (uint8_t)(((aad_len > 0u) ? 0x40u : 0x00u)
                       | (((tag_len - 2u) / 2u) << 3)
                       | (L - 1u));
    memcpy(blk + 1, nonce, nonce_len);
    size_t rem = pt_len;
    for (size_t i = 0; i < L; i++) {
        blk[15u - i] = (uint8_t)(rem & 0xFFu);
        rem >>= 8;
    }
    aes_enc_bytes(num_rounds, skey, blk, mac);

    if (aad_len > 0u) {
        uint8_t ablk[16];
        size_t pos = 0;
        if (aad_len < 0xFF00u) {
            ablk[0] = (uint8_t)(aad_len >> 8);
            ablk[1] = (uint8_t)aad_len;
            pos = 2;
        } else {
            ablk[0] = 0xFFu;
            ablk[1] = 0xFEu;
            rv32_store32_be(ablk + 2, (uint32_t)aad_len);
            pos = 6;
        }
        size_t off = 0;
        while (off < aad_len) {
            size_t take = 16u - pos;
            if (take > aad_len - off) {
                take = aad_len - off;
            }
            memcpy(ablk + pos, aad + off, take);
            pos += take;
            off += take;
            if (pos < 16u) {
                memset(ablk + pos, 0, 16u - pos);
            }
            rv32_xor_block16(ablk, ablk, mac);
            aes_enc_bytes(num_rounds, skey, ablk, mac);
            pos = 0;
        }
    }

    for (size_t off = 0; off < pt_len; off += 16u) {
        size_t take = (pt_len - off) < 16u ? (pt_len - off) : 16u;
        memset(blk, 0, 16u);
        memcpy(blk, pt + off, take);
        rv32_xor_block16(blk, blk, mac);
        aes_enc_bytes(num_rounds, skey, blk, mac);
    }
}

static void ccm_ctr_crypt(unsigned num_rounds, const uint32_t *skey,
                          const uint8_t *nonce, size_t nonce_len,
                          const uint8_t *in, uint8_t *out, size_t len,
                          uint8_t s0[16])
{
    size_t L = 15u - nonce_len;
    uint8_t ctr[16] = { 0 };
    uint8_t ks[16];

    ctr[0] = (uint8_t)(L - 1u);
    memcpy(ctr + 1, nonce, nonce_len);
    aes_enc_bytes(num_rounds, skey, ctr, s0);

    for (size_t off = 0; off < len; off += 16u) {
        for (int i = 15; i >= (int)(16u - L); i--) {
            if (++ctr[i] != 0u) {
                break;
            }
        }
        aes_enc_bytes(num_rounds, skey, ctr, ks);
        size_t take = (len - off) < 16u ? (len - off) : 16u;
        for (size_t i = 0; i < take; i++) {
            out[off + i] = in[off + i] ^ ks[i];
        }
    }
}

int rv32_aes_ccm_encrypt(unsigned num_rounds, const uint32_t *skey,
                         const uint8_t *nonce, size_t nonce_len,
                         const uint8_t *aad, size_t aad_len,
                         const uint8_t *in, uint8_t *out, size_t len,
                         uint8_t *tag, size_t tag_len)
{
    if (num_rounds == 0u || nonce == NULL || nonce_len < 7u || nonce_len > 13u ||
        tag == NULL || tag_len < 4u || tag_len > 16u || (tag_len & 1u) != 0u) {
        return -1;
    }
    uint8_t mac[16], s0[16];
    ccm_cbc_mac(num_rounds, skey, nonce, nonce_len, aad, aad_len, in, len, tag_len, mac);
    ccm_ctr_crypt(num_rounds, skey, nonce, nonce_len, in, out, len, s0);
    for (size_t i = 0; i < tag_len; i++) {
        tag[i] = mac[i] ^ s0[i];
    }
    return 0;
}

int rv32_aes_ccm_decrypt(unsigned num_rounds, const uint32_t *skey,
                         const uint8_t *nonce, size_t nonce_len,
                         const uint8_t *aad, size_t aad_len,
                         const uint8_t *in, uint8_t *out, size_t len,
                         const uint8_t *tag, size_t tag_len)
{
    if (num_rounds == 0u || nonce == NULL || nonce_len < 7u || nonce_len > 13u ||
        tag == NULL || tag_len < 4u || tag_len > 16u || (tag_len & 1u) != 0u) {
        return -1;
    }
    uint8_t mac[16], s0[16];
    ccm_ctr_crypt(num_rounds, skey, nonce, nonce_len, in, out, len, s0);
    ccm_cbc_mac(num_rounds, skey, nonce, nonce_len, aad, aad_len, out, len, tag_len, mac);
    uint8_t diff = 0;
    for (size_t i = 0; i < tag_len; i++) {
        diff |= (uint8_t)((mac[i] ^ s0[i]) ^ tag[i]);
    }
    if (diff != 0u) {
        if (len > 0u) {
            memset(out, 0, len);
        }
        return -2;
    }
    return 0;
}

static void cmac_shift_left(const uint8_t in[16], uint8_t out[16])
{
    uint8_t carry = 0;
    for (int i = 15; i >= 0; i--) {
        uint8_t next = (uint8_t)(in[i] >> 7);
        out[i] = (uint8_t)((in[i] << 1) | carry);
        carry = next;
    }
    if (carry) {
        out[15] ^= 0x87u;
    }
}

int rv32_aes_cmac(const uint8_t *key, size_t key_len,
                  const uint8_t *in, size_t in_len,
                  uint8_t *out, size_t out_len)
{
    if (key == NULL || (key_len != 16u && key_len != 24u && key_len != 32u) ||
        out == NULL || out_len == 0u || out_len > 16u ||
        (in_len > 0u && in == NULL)) {
        return -1;
    }

    uint32_t skey[60];
    unsigned nr = rv32_aes_keysched_enc(skey, key, key_len);

    uint8_t zero[16] = { 0 };
    uint8_t l[16], k1[16], k2[16];
    aes_enc_bytes(nr, skey, zero, l);
    cmac_shift_left(l, k1);
    cmac_shift_left(k1, k2);

    size_t n = (in_len + 15u) / 16u;
    int complete;
    if (n == 0u) {
        n = 1u;
        complete = 0;
    } else {
        complete = ((in_len & 15u) == 0u);
    }

    uint8_t x[16] = { 0 };
    uint8_t y[16];
    for (size_t i = 0; i + 1u < n; i++) {
        rv32_xor_block16(y, x, in + i * 16u);
        aes_enc_bytes(nr, skey, y, x);
    }

    uint8_t last[16];
    size_t rem = in_len - (n - 1u) * 16u;
    if (complete) {
        rv32_xor_block16(last, in + (n - 1u) * 16u, k1);
    } else {
        memset(last, 0, 16u);
        if (rem > 0u) {
            memcpy(last, in + (n - 1u) * 16u, rem);
        }
        last[rem] = 0x80u;
        rv32_xor_block16(last, last, k2);
    }

    rv32_xor_block16(y, x, last);
    aes_enc_bytes(nr, skey, y, x);
    memcpy(out, x, out_len);
    return 0;
}
