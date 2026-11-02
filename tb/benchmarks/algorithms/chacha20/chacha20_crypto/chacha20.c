#include "api_chacha20.h"

#include <riscv_bitmanip.h>

static inline uint32_t rotate(uint32_t x, unsigned int n)
{
    return __riscv_rol_32(x, n);
}

#include "../chacha20_impl.h"
