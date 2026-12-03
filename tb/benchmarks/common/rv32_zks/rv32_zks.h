#ifndef RV32_ZKS_H
#define RV32_ZKS_H

#include <stddef.h>
#include <stdint.h>

#include "../rv32_zkn/rv32_zkn.h"

/*
 * Library-independent RV32 ShangMi Scalar Cryptography (Zks: Zksh, Zksed, Zbkb)
 * primitives shared across wolfSSL/wolfCrypt and other bare-metal benchmarks.
 */

/* --- SM3 (Zksh + Zbkb) --- */
void rv32_sm3_init(uint32_t state[8]);
void rv32_sm3_compress(uint32_t state[8], const uint8_t block[64]);
void rv32_sm3_update(uint32_t state[8], uint8_t buf[64], size_t used,
                     const uint8_t *data, size_t len);
void rv32_sm3_finish(const uint32_t state[8], const uint8_t buf[64],
                     uint64_t total_bytes, uint8_t out[32]);

/* --- SM4 (Zksed) --- */
void rv32_sm4_keysched_enc(uint32_t rk[32], const uint8_t key[16]);
void rv32_sm4_keysched_dec(uint32_t rk[32], const uint8_t key[16]);
void rv32_sm4_crypt_block(const uint32_t rk[32], const uint8_t in[16], uint8_t out[16]);
void rv32_sm4_ecb_crypt(const uint32_t rk[32], const uint8_t *in, uint8_t *out, size_t len);
void rv32_sm4_cbc_encrypt(const uint32_t rk[32], uint8_t iv[16],
                          const uint8_t *in, uint8_t *out, size_t len);
void rv32_sm4_cbc_decrypt(const uint32_t rk[32], uint8_t iv[16],
                          const uint8_t *in, uint8_t *out, size_t len);
void rv32_sm4_ctr_crypt(const uint32_t rk[32], uint8_t counter[16],
                        const uint8_t *in, uint8_t *out, size_t len);
int rv32_sm4_gcm_encrypt(const uint32_t rk[32],
                         const uint8_t *iv, size_t iv_len,
                         const uint8_t *aad, size_t aad_len,
                         const uint8_t *in, uint8_t *out, size_t len,
                         uint8_t *tag, size_t tag_len);
int rv32_sm4_gcm_decrypt(const uint32_t rk[32],
                         const uint8_t *iv, size_t iv_len,
                         const uint8_t *aad, size_t aad_len,
                         const uint8_t *in, uint8_t *out, size_t len,
                         const uint8_t *tag, size_t tag_len);

#endif /* RV32_ZKS_H */
