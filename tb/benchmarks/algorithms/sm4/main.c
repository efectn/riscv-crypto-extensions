#include "bench.h"
#include "api_sm4.h"
#include "vectors.h"

#include <string.h>

int main(void)
{
    uint8_t key[16];
    uint8_t input[16];
    uint8_t output[16];
    uint32_t rk[32];
    void (*schedule[2])(uint32_t *, uint8_t *) = {
        sm4_key_schedule_enc, sm4_key_schedule_dec
    };
    int failed = 0;

    bench_init();

    for (size_t i = 0; i < sizeof(vectors) / sizeof(vectors[0]); i++) {
        decode_hex(key, vectors[i].key);

        for (int decrypt = 0; decrypt < 2; decrypt++) {
            decode_hex(input, decrypt ? vectors[i].cipher : vectors[i].plain);
            const char *expected = decrypt ? vectors[i].plain : vectors[i].cipher;
            char name[32];

            counters start = bench_start();
            schedule[decrypt](rk, key);
            counters ks = bench_stop(start);

            start = bench_start();
            sm4_block_enc_dec(output, input, rk);
            counters block = bench_stop(start);

            strcpy(name, vectors[i].name);
            strcat(name, decrypt ? "-dk" : "-ek");
            failed |= report(name, 0, ks, output, expected);
            strcpy(name, vectors[i].name);
            strcat(name, decrypt ? "-dec" : "-enc");
            failed |= report(name, 16, block, output, expected);
        }
    }

    return failed;
}
