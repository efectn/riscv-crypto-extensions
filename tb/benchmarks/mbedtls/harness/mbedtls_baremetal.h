#ifndef MBEDTLS_BAREMETAL_H
#define MBEDTLS_BAREMETAL_H

#include <stddef.h>
#include <stdint.h>

#include "mbedtls/memory_buffer_alloc.h"
#include "psa/crypto.h"

#ifndef MBEDTLS_BAREMETAL_HEAP_SIZE
#define MBEDTLS_BAREMETAL_HEAP_SIZE 65536
#endif

static unsigned char mbedtls_static_heap[MBEDTLS_BAREMETAL_HEAP_SIZE];
static uint32_t test_rng_state = 0x13579BDFu;

void _exit(int status)
{
    *(volatile uint32_t *)0x10000000u = (uint32_t)status;
    for (;;) {}
}

psa_status_t mbedtls_psa_external_get_random(
    mbedtls_psa_external_random_context_t *context,
    uint8_t *output, size_t output_size, size_t *output_length)
{
    (void)context;
    for (size_t i = 0; i < output_size; i++) {
        uint32_t x = test_rng_state;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        test_rng_state = x;
        output[i] = (uint8_t)(x & 0xFFu);
    }
    *output_length = output_size;
    return PSA_SUCCESS;
}

static inline int mbedtls_baremetal_init(void)
{
    mbedtls_memory_buffer_alloc_init(mbedtls_static_heap, sizeof(mbedtls_static_heap));
    return psa_crypto_init() == PSA_SUCCESS ? 0 : 1;
}

#endif /* MBEDTLS_BAREMETAL_H */
