#include "bench.h"
#include "api_sha256.h"
#include "vectors.h"

#include <string.h>

int main(void)
{
    uint8_t message[1024];
    uint32_t digest[8];
    int failed = 0;
    bench_init();

    for (size_t i = 0; i < sizeof(vectors) / sizeof(vectors[0]); i++) {
        size_t n = vectors[i].bytes;
        if (vectors[i].message) {
            memcpy(message, vectors[i].message, n);
        } else {
            memset(message, 'a', n);
        }

        counters start = bench_start();
        sha256_hash(digest, message, n);
        counters c = bench_stop(start);
        failed |= report(vectors[i].name, n, c, digest, vectors[i].hex);
    }
    return failed;
}
