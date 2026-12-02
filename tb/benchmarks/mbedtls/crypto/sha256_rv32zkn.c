#include "tf_psa_crypto_common.h"

#if defined(MBEDTLS_SHA256_C) || defined(MBEDTLS_SHA224_C)

#include "mbedtls/private/sha256.h"
#include "mbedtls/platform_util.h"
#include "rv32_zkn.h"

#include <string.h>

void mbedtls_sha256_init(mbedtls_sha256_context *ctx)
{
    memset(ctx, 0, sizeof(*ctx));
}

void mbedtls_sha256_free(mbedtls_sha256_context *ctx)
{
    if (ctx != NULL) {
        mbedtls_platform_zeroize(ctx, sizeof(*ctx));
    }
}

void mbedtls_sha256_clone(mbedtls_sha256_context *dst,
                          const mbedtls_sha256_context *src)
{
    *dst = *src;
}

int mbedtls_sha256_starts(mbedtls_sha256_context *ctx, int is224)
{
    ctx->total[0] = 0;
    ctx->total[1] = 0;
    rv32_sha256_init(ctx->state, is224);
#if defined(MBEDTLS_SHA224_C)
    ctx->is224 = is224;
#endif
    return 0;
}

int mbedtls_internal_sha256_process(mbedtls_sha256_context *ctx,
                                    const unsigned char data[64])
{
    rv32_sha256_compress(ctx->state, data);
    return 0;
}

int mbedtls_sha256_update(mbedtls_sha256_context *ctx,
                          const unsigned char *input,
                          size_t ilen)
{
    if (ilen == 0) {
        return 0;
    }
    size_t used = ctx->total[0] & 63u;
    ctx->total[0] += (uint32_t)ilen;
    if (ctx->total[0] < (uint32_t)ilen) {
        ctx->total[1]++;
    }
    rv32_sha256_update(ctx->state, ctx->buffer, used, input, ilen);
    return 0;
}

int mbedtls_sha256_finish(mbedtls_sha256_context *ctx,
                          unsigned char *output)
{
    uint64_t total = ((uint64_t)ctx->total[1] << 32) | ctx->total[0];
    unsigned words = 8;
#if defined(MBEDTLS_SHA224_C)
    if (ctx->is224) {
        words = 7;
    }
#endif
    rv32_sha256_finish(ctx->state, ctx->buffer, total, output, words);
    return 0;
}

#endif /* MBEDTLS_SHA256_C || MBEDTLS_SHA224_C */
