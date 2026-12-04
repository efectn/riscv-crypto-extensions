#ifndef MCUBOOT_LOGGING_H
#define MCUBOOT_LOGGING_H

#include "bootutil/ignore.h"

#define MCUBOOT_LOG_LEVEL_OFF      0
#define MCUBOOT_LOG_LEVEL_ERROR    1
#define MCUBOOT_LOG_LEVEL_WARNING  2
#define MCUBOOT_LOG_LEVEL_INFO     3
#define MCUBOOT_LOG_LEVEL_DEBUG    4
#define MCUBOOT_LOG_LEVEL_SIM      5

#ifndef MCUBOOT_LOG_LEVEL
#define MCUBOOT_LOG_LEVEL MCUBOOT_LOG_LEVEL_OFF
#endif

#define MCUBOOT_LOG_MODULE_DECLARE(domain)
#define MCUBOOT_LOG_MODULE_REGISTER(domain)

#if defined(MCUBOOT_DEBUG_UART)
#include <stdint.h>
static inline void mcuboot_dbg_puts(const char *s)
{
    while (*s) {
        *(volatile uint32_t *)0x10000004U = (uint32_t)(uint8_t)(*s++);
    }
    *(volatile uint32_t *)0x10000004U = (uint32_t)'\n';
}
#define MCUBOOT_HAVE_LOGGING 1
#define MCUBOOT_LOG_ERR(fmt, ...) mcuboot_dbg_puts("E: " fmt)
#define MCUBOOT_LOG_WRN(fmt, ...) mcuboot_dbg_puts("W: " fmt)
#define MCUBOOT_LOG_INF(fmt, ...) mcuboot_dbg_puts("I: " fmt)
#define MCUBOOT_LOG_DBG(fmt, ...) mcuboot_dbg_puts("D: " fmt)
#define MCUBOOT_LOG_SIM(fmt, ...) IGNORE(__VA_ARGS__)
#else
#define MCUBOOT_LOG_ERR(...) IGNORE(__VA_ARGS__)
#define MCUBOOT_LOG_WRN(...) IGNORE(__VA_ARGS__)
#define MCUBOOT_LOG_INF(...) IGNORE(__VA_ARGS__)
#define MCUBOOT_LOG_DBG(...) IGNORE(__VA_ARGS__)
#define MCUBOOT_LOG_SIM(...) IGNORE(__VA_ARGS__)
#endif

#endif /* MCUBOOT_LOGGING_H */
