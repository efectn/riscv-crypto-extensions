#include "api_chacha20.h"

static inline uint32_t rotate(uint32_t x, unsigned int n)
{
    return (x << n) | (x >> (32 - n));
}

#include "../chacha20_impl.h"
