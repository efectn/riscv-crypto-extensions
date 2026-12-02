#include "tf_psa_crypto_common.h"

#if defined(MBEDTLS_SHA512_C) || defined(MBEDTLS_SHA384_C)

#include "mbedtls/private/sha512.h"
#include "mbedtls/platform_util.h"
#include "rv32_zkn.h"

#include <string.h>

void mbedtls_sha512_init(mbedtls_sha512_context *ctx)
{
    memset(ctx, 0, sizeof(*ctx));
}

void mbedtls_sha512_free(mbedtls_sha512_context *ctx)
{
    if (ctx != NULL) {
        mbedtls_platform_zeroize(ctx, sizeof(*ctx));
    }
}

void mbedtls_sha512_clone(mbedtls_sha512_context *dst,
                          const mbedtls_sha512_context *src)
{
    *dst = *src;
}

int mbedtls_sha512_starts(mbedtls_sha512_context *ctx, int is384)
{
    ctx->total[0] = 0;
    ctx->total[1] = 0;
    rv32_sha512_init(ctx->state, is384);
#if defined(MBEDTLS_SHA384_C)
    ctx->is384 = is384;
#endif
    return 0;
}

int mbedtls_internal_sha512_process(mbedtls_sha512_context *ctx,
                                    const unsigned char data[128])
{
    rv32_sha512_compress(ctx->state, data);
    return 0;
}

int mbedtls_sha512_update(mbedtls_sha512_context *ctx,
                          const unsigned char *input,
                          size_t ilen)
{
    if (ilen == 0) {
        return 0;
    }
    size_t used = (size_t)(ctx->total[0] & 127u);
    ctx->total[0] += (uint64_t)ilen;
    if (ctx->total[0] < (uint64_t)ilen) {
        ctx->total[1]++;
    }
    rv32_sha512_update(ctx->state, ctx->buffer, used, input, ilen);
    return 0;
}

int mbedtls_sha512_finish(mbedtls_sha512_context *ctx,
                          unsigned char *output)
{
    unsigned words = 8;
#if defined(MBEDTLS_SHA384_C)
    if (ctx->is384) {
        words = 6;
    }
#endif
    rv32_sha512_finish(ctx->state, ctx->buffer, ctx->total[0], ctx->total[1],
                       output, words);
    return 0;
}

#endif /* MBEDTLS_SHA512_C || MBEDTLS_SHA384_C */
