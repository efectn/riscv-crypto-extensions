#ifndef MCUBOOT_ASSERT_H
#define MCUBOOT_ASSERT_H

#include <stdint.h>

static inline void mcuboot_baremetal_assert_fail(void)
{
    const char *msg = "MCUBOOT ASSERT FAIL\n";
    while (*msg) {
        *(volatile uint32_t *)0x10000004U = (uint32_t)(uint8_t)(*msg++);
    }
    *(volatile uint32_t *)0x10000000U = 99U;
    for (;;) {
    }
}

#define ASSERT(x) do { if (!(x)) { mcuboot_baremetal_assert_fail(); } } while (0)

#endif /* MCUBOOT_ASSERT_H */
