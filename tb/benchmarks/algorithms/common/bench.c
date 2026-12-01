#include "bench.h"

#include <string.h>

static const char digits[] = "0123456789abcdef";

static void puts_uart(const char *s)
{
    while (*s) {
        *(volatile uint32_t *)0x10000004u = (uint8_t)*s++;
    }
}

static void hex_uart(uint64_t n)
{
    char text[17];

    for (int i = 15; i >= 0; i--, n >>= 4) {
        text[i] = digits[n & 15];
    }
    text[16] = '\0';
    puts_uart(text);
}

void bench_init(void)
{
    __asm__ volatile ("csrci mcountinhibit, 5" ::: "memory");

    /* Raw counts include counter reads; this empty measurement shows their cost. */
    counters start = bench_start();
    counters c = bench_stop(start);
    report("overhead", 0, c, NULL, "");
}

void decode_hex(uint8_t *data, const char *hex)
{
    while (*hex) {
        unsigned int hi = strchr(digits, *hex++) - digits;
        unsigned int lo = strchr(digits, *hex++) - digits;
        *data++ = (hi << 4) | lo; // hex to binary
    }
}

int report_status(const char *test, size_t bytes, counters c, int ok)
{
    int pass = ok && c.cycles > 0 && c.instructions > 0;

    puts_uart("BENCH ");
    puts_uart(test);
    puts_uart(" ");
    hex_uart(bytes);
    puts_uart(" ");
    hex_uart(c.cycles);
    puts_uart(" ");
    hex_uart(c.instructions);
    puts_uart(pass ? " PASS\n" : " FAIL\n");
    return !pass;
}

int report(const char *test, size_t bytes, counters c,
           const void *actual, const char *expected)
{
    const uint8_t *data = actual;
    size_t n = strlen(expected) / 2;
    char hex[2 * n + 1];

    // encode 8 bit number as 2 hex digits
    for (size_t i = 0; i < n; i++) {
        hex[2 * i] = digits[data[i] >> 4];
        hex[2 * i + 1] = digits[data[i] & 15];
    }
    hex[2 * n] = '\0';
    return report_status(test, bytes, c, strcmp(hex, expected) == 0);
}
