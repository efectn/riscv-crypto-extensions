#include "bench.h"
#include "api_aes.h"
#include "vectors.h"

#include <string.h>

static const struct {
    void (*schedule[2])(uint32_t *, uint8_t *);
    void (*block[2])(uint8_t *, uint8_t *, uint32_t *);
} tests[] = {
    {
        {aes_128_enc_key_schedule, aes_128_dec_key_schedule},
        {aes_128_ecb_encrypt, aes_128_ecb_decrypt}
    },
    {
        {aes_192_enc_key_schedule, aes_192_dec_key_schedule},
        {aes_192_ecb_encrypt, aes_192_ecb_decrypt}
    },
    {
        {aes_256_enc_key_schedule, aes_256_dec_key_schedule},
        {aes_256_ecb_encrypt, aes_256_ecb_decrypt}
    }
};

int main(void)
{
    uint8_t key[32];
    uint8_t input[16];
    uint8_t output[16];
    uint32_t rk[60];
    int failed = 0;

    bench_init();

    for (size_t i = 0; i < sizeof(vectors) / sizeof(vectors[0]); i++) {
        unsigned int variant = (vectors[i].bits - 128) / 64;
        decode_hex(key, vectors[i].key);

        for (int decrypt = 0; decrypt < 2; decrypt++) {
            decode_hex(input, decrypt ? vectors[i].cipher : vectors[i].plain);
            const char *expected = decrypt ? vectors[i].plain : vectors[i].cipher;
            char name[32];

            counters start = bench_start();
            tests[variant].schedule[decrypt](rk, key); // schedule key
            counters ks = bench_stop(start);

            start = bench_start();
            tests[variant].block[decrypt](output, input, rk); // block cipher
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
