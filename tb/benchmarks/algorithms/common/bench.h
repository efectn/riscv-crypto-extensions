#ifndef BENCH_H
#define BENCH_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint64_t cycles;
    uint64_t instructions;
} counters;

#define READ_COUNTER(csr) ({ \
    uint32_t hi, lo, again; \
    __asm__ volatile ("1: csrr %0, " #csr "h\n" \
                      "csrr %1, " #csr "\n" \
                      "csrr %2, " #csr "h\n" \
                      "bne %0, %2, 1b" \
                      : "=&r"(hi), "=&r"(lo), "=&r"(again) :: "memory"); \
    ((uint64_t)hi << 32) | lo; \
})

static inline counters bench_start(void)
{
    counters c;
    c.cycles = READ_COUNTER(mcycle);
    c.instructions = READ_COUNTER(minstret);
    return c;
}

static inline counters bench_stop(counters start)
{
    counters c;
    c.instructions = READ_COUNTER(minstret);
    c.cycles = READ_COUNTER(mcycle);
    c.cycles -= start.cycles;
    c.instructions -= start.instructions;
    return c;
}

void bench_init(void);
void decode_hex(uint8_t *data, const char *hex);
int report_status(const char *test, size_t bytes, counters c, int ok);
int report(const char *test, size_t bytes, counters c,
           const void *actual, const char *expected);

#endif
