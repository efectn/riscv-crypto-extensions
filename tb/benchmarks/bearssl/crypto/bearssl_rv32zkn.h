#ifndef BEARSSL_RV32ZKN_H
#define BEARSSL_RV32ZKN_H

#include <stddef.h>
#include <stdint.h>
#include "bearssl.h"

/*
 * Out-of-tree RV32 Scalar Cryptography (Zkn: Zbkb, Zbkc, Zknd, Zkne, Zknh)
 * engines implementing standard BearSSL vtable and procedural interfaces.
 */

/* --- AES (Zkne + Zknd) --- */

typedef struct {
    const br_block_cbcenc_class *vtable;
    uint32_t skey[60];
    unsigned num_rounds;
} br_aes_rv32zkn_cbcenc_keys;

typedef struct {
    const br_block_cbcdec_class *vtable;
    uint32_t skey[60];
    unsigned num_rounds;
} br_aes_rv32zkn_cbcdec_keys;

typedef struct {
    const br_block_ctr_class *vtable;
    uint32_t skey[60];
    unsigned num_rounds;
} br_aes_rv32zkn_ctr_keys;

extern const br_block_cbcenc_class br_aes_rv32zkn_cbcenc_vtable;
extern const br_block_cbcdec_class br_aes_rv32zkn_cbcdec_vtable;
extern const br_block_ctr_class br_aes_rv32zkn_ctr_vtable;

unsigned br_aes_rv32zkn_keysched_enc(uint32_t *skey, const void *key, size_t len);
unsigned br_aes_rv32zkn_keysched_dec(uint32_t *skey, const void *key, size_t len);
void br_aes_rv32zkn_encrypt_block(unsigned num_rounds, const uint32_t *skey,
                                  uint32_t s[4]);
void br_aes_rv32zkn_decrypt_block(unsigned num_rounds, const uint32_t *skey,
                                  uint32_t s[4]);

void br_aes_rv32zkn_cbcenc_init(br_aes_rv32zkn_cbcenc_keys *ctx,
                                const void *key, size_t len);
void br_aes_rv32zkn_cbcenc_run(const br_aes_rv32zkn_cbcenc_keys *ctx,
                               void *iv, void *data, size_t len);

void br_aes_rv32zkn_cbcdec_init(br_aes_rv32zkn_cbcdec_keys *ctx,
                                const void *key, size_t len);
void br_aes_rv32zkn_cbcdec_run(const br_aes_rv32zkn_cbcdec_keys *ctx,
                               void *iv, void *data, size_t len);

void br_aes_rv32zkn_ctr_init(br_aes_rv32zkn_ctr_keys *ctx,
                             const void *key, size_t len);
uint32_t br_aes_rv32zkn_ctr_run(const br_aes_rv32zkn_ctr_keys *ctx,
                                const void *iv, uint32_t cc,
                                void *data, size_t len);

/* --- GHASH (Zbkc + Zbkb) --- */

void br_ghash_rv32zbkc(void *y, const void *h, const void *data, size_t len);

/* --- SHA-256 & SHA-512 (Zknh + Zbkb) --- */

extern const br_hash_class br_sha256_rv32zknh_vtable;
extern const br_hash_class br_sha512_rv32zknh_vtable;

void br_sha256_rv32zknh_init(br_sha256_context *cc);
void br_sha256_rv32zknh_update(br_sha256_context *cc, const void *data, size_t len);
void br_sha256_rv32zknh_out(const br_sha256_context *cc, void *dst);
uint64_t br_sha256_rv32zknh_state(const br_sha256_context *cc, void *dst);
void br_sha256_rv32zknh_set_state(br_sha256_context *cc, const void *stb, uint64_t count);

void br_sha512_rv32zknh_init(br_sha512_context *cc);
void br_sha512_rv32zknh_update(br_sha512_context *cc, const void *data, size_t len);
void br_sha512_rv32zknh_out(const br_sha512_context *cc, void *dst);
uint64_t br_sha512_rv32zknh_state(const br_sha512_context *cc, void *dst);
void br_sha512_rv32zknh_set_state(br_sha512_context *cc, const void *stb, uint64_t count);

/* --- ChaCha20 (Zbkb) --- */

uint32_t br_chacha20_rv32zbkb_run(const void *key, const void *iv,
                                  uint32_t cc, void *data, size_t len);

#endif /* BEARSSL_RV32ZKN_H */
