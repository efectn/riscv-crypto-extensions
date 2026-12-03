#ifndef WOLFSSL_BAREMETAL_H
#define WOLFSSL_BAREMETAL_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/wolfcrypt/wc_port.h>
#include <wolfssl/wolfcrypt/types.h>
#ifdef WOLF_CRYPTO_CB
#include "wolfcrypt_rv32_cb.h"
#endif

#ifndef WOLFSSL_BAREMETAL_HEAP_SIZE
#define WOLFSSL_BAREMETAL_HEAP_SIZE 131072
#endif

static uint8_t wolf_static_heap[WOLFSSL_BAREMETAL_HEAP_SIZE] __attribute__((aligned(16)));
static size_t  wolf_heap_pos = 0;
static uint32_t wolf_rng_state = 0x13579BDFu;
static uint32_t wolf_tick_counter = 1;

void _exit(int status)
{
    *(volatile uint32_t *)0x10000000u = (uint32_t)status;
    for (;;) {}
}

void *_sbrk(ptrdiff_t incr)
{
    size_t old_pos = wolf_heap_pos;
    if (incr < 0) {
        size_t dec = (size_t)(-incr);
        if (dec > wolf_heap_pos) {
            return (void *)-1;
        }
        wolf_heap_pos -= dec;
        return &wolf_static_heap[old_pos];
    }
    size_t aligned_incr = ((size_t)incr + 7u) & ~7u;
    if (wolf_heap_pos + aligned_incr > sizeof(wolf_static_heap)) {
        return (void *)-1;
    }
    wolf_heap_pos += aligned_incr;
    return &wolf_static_heap[old_pos];
}

int rv32_wolf_rand_seed(uint8_t *output, uint32_t sz)
{
    for (uint32_t i = 0; i < sz; i++) {
        uint32_t x = wolf_rng_state;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        wolf_rng_state = x;
        output[i] = (uint8_t)(x & 0xFFu);
    }
    return 0;
}

word32 LowResTimer(void)
{
    return wolf_tick_counter++;
}

static inline int wolfssl_baremetal_init(int register_hw_cb)
{
    if (wolfCrypt_Init() != 0) {
        return 1;
    }
#ifdef WOLF_CRYPTO_CB
    if (register_hw_cb) {
        if (rv32_wolfcrypt_cb_register() != 0) {
            return 1;
        }
    }
#else
    (void)register_hw_cb;
#endif
    return 0;
}

#endif /* WOLFSSL_BAREMETAL_H */
