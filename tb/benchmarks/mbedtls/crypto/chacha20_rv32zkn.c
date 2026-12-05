#include "tf_psa_crypto_common.h"

#if defined(MBEDTLS_CHACHA20_C)

#include "psa/crypto.h"
#include "mbedtls/private/chacha20.h"
#include "mbedtls/platform_util.h"
#include "rv32_zkn.h"

#include <string.h>

#define CHACHA20_BLOCK_SIZE        64u
#define CHACHA20_COUNTER_EXHAUSTED (CHACHA20_BLOCK_SIZE + 1u)

void mbedtls_chacha20_init(mbedtls_chacha20_context *ctx)
{
    memset(ctx, 0, sizeof(*ctx));
    ctx->keystream_bytes_used = CHACHA20_BLOCK_SIZE;
}

void mbedtls_chacha20_free(mbedtls_chacha20_context *ctx)
{
    if (ctx == NULL) {
        return;
    }
    mbedtls_platform_zeroize(ctx, sizeof(*ctx));
}

int mbedtls_chacha20_setkey(mbedtls_chacha20_context *ctx,
                            const unsigned char key[32])
{
    ctx->state[0] = 0x61707865u;
    ctx->state[1] = 0x3320646Eu;
    ctx->state[2] = 0x79622D32u;
    ctx->state[3] = 0x6B206574u;
    for (unsigned i = 0; i < 8; i++) {
        ctx->state[4 + i] = rv32_load32_le(key + (i << 2));
    }
    ctx->keystream_bytes_used = CHACHA20_BLOCK_SIZE;
    return 0;
}

int mbedtls_chacha20_starts(mbedtls_chacha20_context *ctx,
                            const unsigned char nonce[12],
                            uint32_t counter)
{
    ctx->state[12] = counter;
    ctx->state[13] = rv32_load32_le(nonce + 0);
    ctx->state[14] = rv32_load32_le(nonce + 4);
    ctx->state[15] = rv32_load32_le(nonce + 8);
    ctx->keystream_bytes_used = CHACHA20_BLOCK_SIZE;
    return 0;
}

int mbedtls_chacha20_check_counter_wrap(const mbedtls_chacha20_context *ctx,
                                        size_t size)
{
    if (ctx->keystream_bytes_used >= CHACHA20_COUNTER_EXHAUSTED) {
        return size == 0u ? 0 : MBEDTLS_ERR_CHACHA20_BAD_INPUT_DATA;
    }
    if (ctx->keystream_bytes_used < CHACHA20_BLOCK_SIZE) {
        size_t avail = CHACHA20_BLOCK_SIZE - ctx->keystream_bytes_used;
        if (size <= avail) {
            return 0;
        }
        if (ctx->state[12] == 0u) {
            return MBEDTLS_ERR_CHACHA20_BAD_INPUT_DATA;
        }
        size -= avail;
    }
    uint64_t blocks = ((uint64_t)size + 63u) / 64u;
    if (blocks > (uint64_t)UINT32_MAX - (uint64_t)ctx->state[12] + 1u) {
        return MBEDTLS_ERR_CHACHA20_BAD_INPUT_DATA;
    }
    return 0;
}

int mbedtls_chacha20_update(mbedtls_chacha20_context *ctx,
                            size_t size,
                            const unsigned char *input,
                            unsigned char *output)
{
    int ret = mbedtls_chacha20_check_counter_wrap(ctx, size);
    if (ret != 0) {
        return ret;
    }
    if (size == 0u) {
        return 0;
    }

    uint8_t key[32], iv[12];
    for (unsigned i = 0; i < 8; i++) {
        rv32_store32_le(key + (i << 2), ctx->state[4 + i]);
    }
    for (unsigned i = 0; i < 3; i++) {
        rv32_store32_le(iv + (i << 2), ctx->state[13 + i]);
    }

    size_t offset = 0;
    while (offset < size && ctx->keystream_bytes_used < CHACHA20_BLOCK_SIZE) {
        output[offset] = input[offset] ^ ctx->keystream8[ctx->keystream_bytes_used++];
        offset++;
        if (ctx->keystream_bytes_used == CHACHA20_BLOCK_SIZE &&
            ctx->state[12] == 0u) {
            ctx->keystream_bytes_used = CHACHA20_COUNTER_EXHAUSTED;
        }
    }

    size_t rem = size - offset;
    if (rem >= CHACHA20_BLOCK_SIZE) {
        size_t full = rem & ~(size_t)63u;
        ctx->state[12] = rv32_chacha20_crypt(key, iv, ctx->state[12],
                                             input + offset, output + offset, full);
        offset += full;
        rem -= full;
        if (ctx->state[12] == 0u) {
            ctx->keystream_bytes_used = CHACHA20_COUNTER_EXHAUSTED;
        }
    }

    if (rem > 0u) {
        memset(ctx->keystream8, 0, CHACHA20_BLOCK_SIZE);
        ctx->state[12] = rv32_chacha20_crypt(key, iv, ctx->state[12],
                                             ctx->keystream8, ctx->keystream8,
                                             CHACHA20_BLOCK_SIZE);
        for (size_t i = 0; i < rem; i++) {
            output[offset + i] = input[offset + i] ^ ctx->keystream8[i];
        }
        ctx->keystream_bytes_used = rem;
    }

    return 0;
}

int mbedtls_chacha20_crypt(const unsigned char key[32],
                           const unsigned char nonce[12],
                           uint32_t counter,
                           size_t size,
                           const unsigned char *input,
                           unsigned char *output)
{
    if (size > 0u) {
        uint64_t blocks = ((uint64_t)size + 63u) / 64u;
        if (blocks > (uint64_t)UINT32_MAX - (uint64_t)counter + 1u) {
            return MBEDTLS_ERR_CHACHA20_BAD_INPUT_DATA;
        }
    }
    rv32_chacha20_crypt(key, nonce, counter, input, output, size);
    return 0;
}

#endif /* MBEDTLS_CHACHA20_C */
