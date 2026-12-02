#include "bearssl_rv32zkn.h"
#include "inner.h"
#include "rv32_zkn.h"

void br_sha512_rv32zknh_init(br_sha512_context *cc)
{
    cc->vtable = &br_sha512_rv32zknh_vtable;
    rv32_sha512_init(cc->val, 0);
    cc->count = 0;
}

void br_sha512_rv32zknh_update(br_sha512_context *cc, const void *data, size_t len)
{
    size_t used = (size_t)cc->count & 127u;
    cc->count += (uint64_t)len;
    rv32_sha512_update(cc->val, cc->buf, used, (const uint8_t *)data, len);
}

void br_sha512_rv32zknh_out(const br_sha512_context *cc, void *dst)
{
    rv32_sha512_finish(cc->val, cc->buf, cc->count, 0, (uint8_t *)dst, 8);
}

uint64_t br_sha512_rv32zknh_state(const br_sha512_context *cc, void *dst)
{
    br_range_enc64be(dst, cc->val, 8);
    return cc->count;
}

void br_sha512_rv32zknh_set_state(br_sha512_context *cc, const void *stb, uint64_t count)
{
    br_range_dec64be(cc->val, 8, stb);
    cc->count = count;
}

const br_hash_class br_sha512_rv32zknh_vtable = {
    sizeof(br_sha512_context),
    BR_HASHDESC_ID(br_sha512_ID)
        | BR_HASHDESC_OUT(64)
        | BR_HASHDESC_STATE(64)
        | BR_HASHDESC_LBLEN(7)
        | BR_HASHDESC_MD_PADDING
        | BR_HASHDESC_MD_PADDING_BE
        | BR_HASHDESC_MD_PADDING_128,
    (void (*)(const br_hash_class **))&br_sha512_rv32zknh_init,
    (void (*)(const br_hash_class **, const void *, size_t))&br_sha512_rv32zknh_update,
    (void (*)(const br_hash_class *const *, void *))&br_sha512_rv32zknh_out,
    (uint64_t (*)(const br_hash_class *const *, void *))&br_sha512_rv32zknh_state,
    (void (*)(const br_hash_class **, const void *, uint64_t))&br_sha512_rv32zknh_set_state
};
