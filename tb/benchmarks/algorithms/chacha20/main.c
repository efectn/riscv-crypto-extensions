#include "bench.h"
#include "api_chacha20.h"
#include "vectors.h"

#include <string.h>

int main(void)
{
    uint8_t key[32];
    uint8_t nonce[12];
    static uint8_t input[1024];
    static uint8_t output[1024];
    static char expected[2049];
    const size_t lengths[] = {0, 1, 16, 63, 64, 65, 256, 1024};
    int failed = 0;

    bench_init();

    for (size_t i = 0; i < sizeof(vectors) / sizeof(vectors[0]); i++) {
        decode_hex(key, vectors[i].key);
        decode_hex(nonce, vectors[i].nonce);

        for (int decrypt = 0; decrypt < 2; decrypt++) {
            decode_hex(input, decrypt ? vectors[i].cipher : vectors[i].plain);
            const char *result = decrypt ? vectors[i].plain : vectors[i].cipher;
            char name[32];

            counters start = bench_start();
            chacha20_xor(output, input, vectors[i].bytes, key, nonce, vectors[i].counter);
            counters c = bench_stop(start);

            strcpy(name, vectors[i].name);
            strcat(name, decrypt ? "-dec" : "-enc");
            failed |= report(name, vectors[i].bytes, c, output, result);
        }
    }

    memset(key, 0, sizeof(key));
    memset(nonce, 0, sizeof(nonce));
    for (int decrypt = 0; decrypt < 2; decrypt++) {
        for (size_t i = 0; i < sizeof(lengths) / sizeof(lengths[0]); i++) {
            size_t n = lengths[i];
            memcpy(expected, bulk_stream, 2 * n);
            expected[2 * n] = '\0';
            if (decrypt) {
                decode_hex(input, expected);
                memset(expected, '0', 2 * n);
            } else {
                memset(input, 0, n);
            }

            counters start = bench_start();
            chacha20_xor(output, input, n, key, nonce, 0);
            counters c = bench_stop(start);

            failed |= report(decrypt ? "bulk-dec" : "bulk-enc", n, c, output, expected);
        }
    }
    return failed;
}
