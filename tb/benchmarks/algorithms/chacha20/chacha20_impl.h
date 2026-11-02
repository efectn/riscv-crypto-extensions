/* RFC 8439 sections 2.3 and 2.4: 256-bit key, 96-bit nonce, 32-bit counter.
 * https://www.rfc-editor.org/rfc/rfc8439#section-2.3
 * Both variants share this code and supply their own rotate function.
 */
#include <string.h>

static uint32_t load32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void quarter_round(uint32_t *a, uint32_t *b, uint32_t *c, uint32_t *d)
{
    *a += *b;
    *d = rotate(*d ^ *a, 16);
    *c += *d;
    *b = rotate(*b ^ *c, 12);
    *a += *b;
    *d = rotate(*d ^ *a, 8);
    *c += *d;
    *b = rotate(*b ^ *c, 7);
}

void chacha20_xor(uint8_t *output, const uint8_t *input, size_t bytes,
                  const uint8_t key[32], const uint8_t nonce[12], uint32_t counter)
{
    uint32_t state[16] = {0x61707865, 0x3320646e, 0x79622d32, 0x6b206574};

    for (size_t i = 0; i < 8; i++) {
        state[4 + i] = load32(key + 4 * i);
    }
    state[12] = counter;
    for (size_t i = 0; i < 3; i++) {
        state[13 + i] = load32(nonce + 4 * i);
    }

    while (bytes) {
        uint32_t x[16];
        memcpy(x, state, sizeof(x));

        for (int round = 0; round < 10; round++) {
            quarter_round(&x[0], &x[4], &x[8], &x[12]);
            quarter_round(&x[1], &x[5], &x[9], &x[13]);
            quarter_round(&x[2], &x[6], &x[10], &x[14]);
            quarter_round(&x[3], &x[7], &x[11], &x[15]);
            quarter_round(&x[0], &x[5], &x[10], &x[15]);
            quarter_round(&x[1], &x[6], &x[11], &x[12]);
            quarter_round(&x[2], &x[7], &x[8], &x[13]);
            quarter_round(&x[3], &x[4], &x[9], &x[14]);
        }

        for (size_t i = 0; i < 16; i++) {
            x[i] += state[i];
        }
        size_t n = bytes < 64 ? bytes : 64;
        for (size_t i = 0; i < n; i++) {
            output[i] = input[i] ^ (uint8_t)(x[i / 4] >> (8 * (i % 4)));
        }
        state[12]++;
        input += n;
        output += n;
        bytes -= n;
    }
}
