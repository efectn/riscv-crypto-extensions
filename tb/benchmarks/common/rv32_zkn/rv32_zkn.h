#ifndef RV32_ZKN_H
#define RV32_ZKN_H

#include <stddef.h>
#include <stdint.h>

/*
 * Library-independent RV32 Scalar Cryptography (Zkn: Zbkb, Zbkc, Zknd, Zkne, Zknh)
 * primitives shared across BearSSL, Mbed TLS, and other bare-metal benchmarks.
 */

static inline uint32_t rv32_load32_le(const uint8_t *p)
{
    return (uint32_t)p[0]
         | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16)
         | ((uint32_t)p[3] << 24);
}

static inline void rv32_store32_le(uint8_t *p, uint32_t x)
{
    p[0] = (uint8_t)x;
    p[1] = (uint8_t)(x >> 8);
    p[2] = (uint8_t)(x >> 16);
    p[3] = (uint8_t)(x >> 24);
}

static inline void rv32_store32_be(uint8_t *p, uint32_t x)
{
    p[0] = (uint8_t)(x >> 24);
    p[1] = (uint8_t)(x >> 16);
    p[2] = (uint8_t)(x >> 8);
    p[3] = (uint8_t)x;
}

static inline void rv32_store64_be(uint8_t *p, uint64_t x)
{
    rv32_store32_be(p + 0, (uint32_t)(x >> 32));
    rv32_store32_be(p + 4, (uint32_t)x);
}

/* --- AES (Zkne + Zknd) --- */
unsigned rv32_aes_keysched_enc(uint32_t *skey, const uint8_t *key, size_t len);
unsigned rv32_aes_keysched_dec(uint32_t *skey, const uint8_t *key, size_t len);
void rv32_aes_encrypt_block(unsigned num_rounds, const uint32_t *skey, uint32_t s[4]);
void rv32_aes_decrypt_block(unsigned num_rounds, const uint32_t *skey, uint32_t s[4]);
void rv32_aes_cbc_encrypt(unsigned num_rounds, const uint32_t *skey,
                          uint8_t iv[16], const uint8_t *in, uint8_t *out, size_t len);
void rv32_aes_cbc_decrypt(unsigned num_rounds, const uint32_t *skey,
                          uint8_t iv[16], const uint8_t *in, uint8_t *out, size_t len);
void rv32_aes_ctr_blocks(unsigned num_rounds, const uint32_t *skey,
                         uint8_t counter[16], const uint8_t *in, uint8_t *out,
                         size_t nblocks);
uint32_t rv32_aes_ctr32_crypt(unsigned num_rounds, const uint32_t *skey,
                              const uint8_t iv[12], uint32_t cc,
                              const uint8_t *in, uint8_t *out, size_t len);

static inline void rv32_xor_block16(uint8_t out[16], const uint8_t a[16], const uint8_t b[16])
{
    rv32_store32_le(out + 0,  rv32_load32_le(a + 0)  ^ rv32_load32_le(b + 0));
    rv32_store32_le(out + 4,  rv32_load32_le(a + 4)  ^ rv32_load32_le(b + 4));
    rv32_store32_le(out + 8,  rv32_load32_le(a + 8)  ^ rv32_load32_le(b + 8));
    rv32_store32_le(out + 12, rv32_load32_le(a + 12) ^ rv32_load32_le(b + 12));
}

/* --- GHASH (Zbkc + Zbkb) --- */
void rv32_ghash_update(uint8_t y[16], const uint8_t h[16],
                       const uint8_t *data, size_t len);
void rv32_gcm_j0(const uint8_t h[16], const uint8_t *iv, size_t iv_len,
                 uint8_t j0[16]);

/* --- AES-GCM & AES-CCM one-shot AEAD (Zkne + Zbkc + Zbkb) --- */
int rv32_aes_gcm_encrypt(unsigned num_rounds, const uint32_t *skey,
                         const uint8_t *iv, size_t iv_len,
                         const uint8_t *aad, size_t aad_len,
                         const uint8_t *in, uint8_t *out, size_t len,
                         uint8_t *tag, size_t tag_len);
int rv32_aes_gcm_decrypt(unsigned num_rounds, const uint32_t *skey,
                         const uint8_t *iv, size_t iv_len,
                         const uint8_t *aad, size_t aad_len,
                         const uint8_t *in, uint8_t *out, size_t len,
                         const uint8_t *tag, size_t tag_len);
int rv32_aes_ccm_encrypt(unsigned num_rounds, const uint32_t *skey,
                         const uint8_t *nonce, size_t nonce_len,
                         const uint8_t *aad, size_t aad_len,
                         const uint8_t *in, uint8_t *out, size_t len,
                         uint8_t *tag, size_t tag_len);
int rv32_aes_ccm_decrypt(unsigned num_rounds, const uint32_t *skey,
                         const uint8_t *nonce, size_t nonce_len,
                         const uint8_t *aad, size_t aad_len,
                         const uint8_t *in, uint8_t *out, size_t len,
                         const uint8_t *tag, size_t tag_len);
int rv32_aes_cmac(const uint8_t *key, size_t key_len,
                  const uint8_t *in, size_t in_len,
                  uint8_t *out, size_t out_len);

/* --- SHA-256 & SHA-512 (Zknh + Zbkb) --- */
void rv32_sha256_compress(uint32_t state[8], const uint8_t block[64]);
void rv32_sha256_init(uint32_t state[8], int is224);
void rv32_sha256_update(uint32_t state[8], uint8_t buf[64], size_t used,
                        const uint8_t *data, size_t len);
void rv32_sha256_finish(const uint32_t state[8], const uint8_t buf[64],
                        uint64_t total_bytes, uint8_t *out, unsigned out_words);

void rv32_sha512_compress(uint64_t state[8], const uint8_t block[128]);
void rv32_sha512_init(uint64_t state[8], int is384);
void rv32_sha512_update(uint64_t state[8], uint8_t buf[128], size_t used,
                        const uint8_t *data, size_t len);
void rv32_sha512_finish(const uint64_t state[8], const uint8_t buf[128],
                        uint64_t total_lo, uint64_t total_hi,
                        uint8_t *out, unsigned out_words);

/* --- ChaCha20 (Zbkb) --- */
uint32_t rv32_chacha20_crypt(const uint8_t key[32], const uint8_t iv[12],
                             uint32_t counter, const uint8_t *in,
                             uint8_t *out, size_t len);

#endif /* RV32_ZKN_H */
