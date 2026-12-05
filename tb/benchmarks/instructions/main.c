#include "bench.h"

enum {
    ITERATIONS = 256,
    LOOP_CONTROL_INSNS = 2,
    /* Opening minstret read and the spacer nop retire inside the window. */
    ENTRY_INSNS = 2,
    RESULT_REGS = 8,
};

static const uint32_t INPUT_A = 0x89abcdefU;
static const uint32_t INPUT_B = 0x02030201U;

struct measurement {
    uint32_t cycles;
    uint32_t instructions;
    uint32_t results[RESULT_REGS];
};

typedef void (*kernel_fn)(uint32_t, uint32_t, uint32_t, struct measurement *);

/* baseline.S */
extern void xor_chained(uint32_t, uint32_t, uint32_t, struct measurement *);
extern void xor_independent(uint32_t, uint32_t, uint32_t, struct measurement *);

/* back_to_back.S */
extern void sha256sig0_chained(uint32_t, uint32_t, uint32_t, struct measurement *);
extern void sha256sig0_independent(uint32_t, uint32_t, uint32_t, struct measurement *);
extern void rol_chained(uint32_t, uint32_t, uint32_t, struct measurement *);
extern void rol_independent(uint32_t, uint32_t, uint32_t, struct measurement *);
extern void aes32esmi_chained(uint32_t, uint32_t, uint32_t, struct measurement *);
extern void aes32esmi_independent(uint32_t, uint32_t, uint32_t, struct measurement *);
extern void clmul_chained(uint32_t, uint32_t, uint32_t, struct measurement *);
extern void clmul_independent(uint32_t, uint32_t, uint32_t, struct measurement *);

/* multi_unit.S */
extern void aes_clmul_grouped(uint32_t, uint32_t, uint32_t, struct measurement *);
extern void aes_clmul_interleaved(uint32_t, uint32_t, uint32_t, struct measurement *);
extern void aes_sha_grouped(uint32_t, uint32_t, uint32_t, struct measurement *);
extern void aes_sha_interleaved(uint32_t, uint32_t, uint32_t, struct measurement *);

/* alu_overlap.S */
extern void sha_add_dependent(uint32_t, uint32_t, uint32_t, struct measurement *);
extern void sha_add_independent(uint32_t, uint32_t, uint32_t, struct measurement *);
extern void sha_add_grouped(uint32_t, uint32_t, uint32_t, struct measurement *);
extern void aes_add_dependent(uint32_t, uint32_t, uint32_t, struct measurement *);
extern void aes_add_independent(uint32_t, uint32_t, uint32_t, struct measurement *);
extern void aes_add_grouped(uint32_t, uint32_t, uint32_t, struct measurement *);
extern void aes_add_feedback(uint32_t, uint32_t, uint32_t, struct measurement *);
extern void aes_gap2_add(uint32_t, uint32_t, uint32_t, struct measurement *);
extern void aes_gap3_add(uint32_t, uint32_t, uint32_t, struct measurement *);
extern void aes_gap4_add(uint32_t, uint32_t, uint32_t, struct measurement *);

/* lsu_overlap.S */
extern void lw_aes_dependent(uint32_t, uint32_t, uint32_t, struct measurement *);
extern void aes_sw_dependent(uint32_t, uint32_t, uint32_t, struct measurement *);
extern void aes_lw_independent(uint32_t, uint32_t, uint32_t, struct measurement *);

struct bench_case {
    const char *name;
    kernel_fn run;
    uint32_t work_insns_per_iter;
    uint32_t crypto_ops_per_iter;
    size_t result_count;
    uint32_t expected[RESULT_REGS];
};

static const struct bench_case cases[] = {
    /* Core ALU baseline */
    {"xor_chained",            xor_chained,            16,  0, 1,
     {0x89abcdefU}},
    {"xor_independent",        xor_independent,        16,  0, 8,
     {0x8ba8cfeeU, 0x8ba8cfeeU, 0x8ba8cfeeU, 0x8ba8cfeeU,
      0x8ba8cfeeU, 0x8ba8cfeeU, 0x8ba8cfeeU, 0x8ba8cfeeU}},

    /* Back-to-back: 1-cycle units (sha256sig0, rol) */
    {"sha256sig0_chained",     sha256sig0_chained,     16, 16, 1,
     {0x32ec8edbU}},
    {"sha256sig0_independent", sha256sig0_independent, 16, 16, 8,
     {0x3d5dcc4cU, 0x3d5dcc4cU, 0x3d5dcc4cU, 0x3d5dcc4cU,
      0x3d5dcc4cU, 0x3d5dcc4cU, 0x3d5dcc4cU, 0x3d5dcc4cU}},
    {"rol_chained",            rol_chained,            16, 16, 1,
     {0x89abcdefU}},
    {"rol_independent",        rol_independent,        16, 16, 8,
     {0x13579bdfU, 0x13579bdfU, 0x13579bdfU, 0x13579bdfU,
      0x13579bdfU, 0x13579bdfU, 0x13579bdfU, 0x13579bdfU}},

    /* Back-to-back: 2-cycle units (aes32esmi, clmul) */
    {"aes32esmi_chained",      aes32esmi_chained,      16, 16, 1,
     {0x89abcdefU}},
    {"aes32esmi_independent",  aes32esmi_independent,  16, 16, 8,
     {0x0dd7b117U, 0xfedc2376U, 0xf25d4094U, 0x6732ba98U,
      0x0dd7b117U, 0xfedc2376U, 0xf25d4094U, 0x6732ba98U}},
    {"clmul_chained",          clmul_chained,          16, 16, 1,
     {0x89abcdefU}},
    {"clmul_independent",      clmul_independent,      16, 16, 8,
     {0x560113efU, 0x560113efU, 0x560113efU, 0x560113efU,
      0x560113efU, 0x560113efU, 0x560113efU, 0x560113efU}},

    /* Multi-unit: grouped vs interleaved */
    {"aes_clmul_grouped",      aes_clmul_grouped,      16, 16, 8,
     {0x0dd7b117U, 0x0dd7b117U, 0x0dd7b117U, 0x0dd7b117U,
      0x560113efU, 0x560113efU, 0x560113efU, 0x560113efU}},
    {"aes_clmul_interleaved",  aes_clmul_interleaved,  16, 16, 8,
     {0x0dd7b117U, 0x0dd7b117U, 0x0dd7b117U, 0x0dd7b117U,
      0x560113efU, 0x560113efU, 0x560113efU, 0x560113efU}},
    {"aes_sha_grouped",        aes_sha_grouped,        16, 16, 8,
     {0x0dd7b117U, 0x0dd7b117U, 0x0dd7b117U, 0x0dd7b117U,
      0x3d5dcc4cU, 0x3d5dcc4cU, 0x3d5dcc4cU, 0x3d5dcc4cU}},
    {"aes_sha_interleaved",    aes_sha_interleaved,    16, 16, 8,
     {0x0dd7b117U, 0x0dd7b117U, 0x0dd7b117U, 0x0dd7b117U,
      0x3d5dcc4cU, 0x3d5dcc4cU, 0x3d5dcc4cU, 0x3d5dcc4cU}},

    /* Crypto + core ALU overlap */
    {"sha_add_dependent",      sha_add_dependent,      16,  8, 8,
     {0x3d5dcc4cU, 0x3d5dcc4cU, 0x3d5dcc4cU, 0x3d5dcc4cU,
      0x3f60ce4dU, 0x3f60ce4dU, 0x3f60ce4dU, 0x3f60ce4dU}},
    {"sha_add_independent",    sha_add_independent,    16,  8, 8,
     {0x3d5dcc4cU, 0x3d5dcc4cU, 0x3d5dcc4cU, 0x3d5dcc4cU,
      0x8baecff0U, 0x8baecff0U, 0x8baecff0U, 0x8baecff0U}},
    {"sha_add_grouped",        sha_add_grouped,        16,  8, 8,
     {0x3d5dcc4cU, 0x3d5dcc4cU, 0x3d5dcc4cU, 0x3d5dcc4cU,
      0x8baecff0U, 0x8baecff0U, 0x8baecff0U, 0x8baecff0U}},
    {"aes_add_dependent",      aes_add_dependent,      16,  8, 8,
     {0x0dd7b117U, 0x0dd7b117U, 0x0dd7b117U, 0x0dd7b117U,
      0x0fdab318U, 0x0fdab318U, 0x0fdab318U, 0x0fdab318U}},
    {"aes_add_independent",    aes_add_independent,    16,  8, 8,
     {0x0dd7b117U, 0x0dd7b117U, 0x0dd7b117U, 0x0dd7b117U,
      0x8baecff0U, 0x8baecff0U, 0x8baecff0U, 0x8baecff0U}},
    {"aes_add_grouped",        aes_add_grouped,        16,  8, 8,
     {0x0dd7b117U, 0x0dd7b117U, 0x0dd7b117U, 0x0dd7b117U,
      0x8baecff0U, 0x8baecff0U, 0x8baecff0U, 0x8baecff0U}},
    {"aes_add_feedback",       aes_add_feedback,       16,  8, 1,
     {0xa1abc5efU}},

    /* Latency-hiding spacing sweep (2, 3, 4 independent adds per aes32esmi) */
    {"aes_gap2_add",           aes_gap2_add,           12,  4, 8,
     {0x0dd7b117U, 0x0dd7b117U, 0x0dd7b117U, 0x0dd7b117U,
      0x8baecff0U, 0x8baecff0U, 0x8baecff0U, 0x8baecff0U}},
    {"aes_gap3_add",           aes_gap3_add,           16,  4, 8,
     {0x0dd7b117U, 0x0dd7b117U, 0x0dd7b117U, 0x0dd7b117U,
      0x8baecff0U, 0x8baecff0U, 0x8baecff0U, 0x8baecff0U}},
    {"aes_gap4_add",           aes_gap4_add,           20,  4, 8,
     {0x0dd7b117U, 0x0dd7b117U, 0x0dd7b117U, 0x0dd7b117U,
      0x8baecff0U, 0x8baecff0U, 0x8baecff0U, 0x8baecff0U}},

    /* LSU (lw/sw) overlap */
    {"lw_aes_dependent",       lw_aes_dependent,       16,  8, 4,
     {0x0dd7b117U, 0x0dd7b117U, 0x0dd7b117U, 0x0dd7b117U}},
    {"aes_sw_dependent",       aes_sw_dependent,       16,  8, 4,
     {0x0dd7b117U, 0x0dd7b117U, 0x0dd7b117U, 0x0dd7b117U}},
    {"aes_lw_independent",     aes_lw_independent,     16,  8, 7,
     {0x0dd7b117U, 0x0dd7b117U, 0x0dd7b117U, 0x0dd7b117U,
      0x89abcdefU, 0x89abcdefU, 0x89abcdefU}},
};

static void print_mismatch(const char *name, size_t reg, uint32_t got, uint32_t exp)
{
    static const char hex[] = "0123456789abcdef";
    const char *p = name;
    while (*p) *(volatile uint32_t *)0x10000004u = (uint8_t)*p++;
    *(volatile uint32_t *)0x10000004u = '[';
    *(volatile uint32_t *)0x10000004u = (uint8_t)('0' + reg);
    *(volatile uint32_t *)0x10000004u = ']';
    *(volatile uint32_t *)0x10000004u = '=';
    for (int i = 28; i >= 0; i -= 4)
        *(volatile uint32_t *)0x10000004u = (uint8_t)hex[(got >> i) & 0xf];
    *(volatile uint32_t *)0x10000004u = ' ';
    *(volatile uint32_t *)0x10000004u = '!';
    *(volatile uint32_t *)0x10000004u = '=';
    *(volatile uint32_t *)0x10000004u = ' ';
    for (int i = 28; i >= 0; i -= 4)
        *(volatile uint32_t *)0x10000004u = (uint8_t)hex[(exp >> i) & 0xf];
    *(volatile uint32_t *)0x10000004u = '\n';
}

int main(void)
{
    int failures = 0;
    bench_init();

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        const struct bench_case *test = &cases[i];
        struct measurement measured;
        test->run(ITERATIONS, INPUT_A, INPUT_B, &measured);

        uint32_t expected_insns =
            ITERATIONS * (test->work_insns_per_iter + LOOP_CONTROL_INSNS) + ENTRY_INSNS;
        int ok = (measured.instructions == expected_insns);
        for (size_t reg = 0; reg < test->result_count; ++reg) {
            if (measured.results[reg] != test->expected[reg]) {
                print_mismatch(test->name, reg, measured.results[reg], test->expected[reg]);
                ok = 0;
            }
        }

        counters c = {measured.cycles, measured.instructions};
        size_t total_crypto_ops = (size_t)ITERATIONS * test->crypto_ops_per_iter;
        failures |= report_status(test->name, total_crypto_ops, c, ok);
    }

    return failures;
}
