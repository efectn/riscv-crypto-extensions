#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define MBEDTLS_BAREMETAL_HEAP_SIZE 131072
#include "bench.h"
#include "mbedtls_baremetal.h"
#include "mbedtls/ssl.h"

#define PIPE_CAP 8192

typedef struct {
    uint8_t data[PIPE_CAP];
    size_t head;
    size_t tail;
    size_t count;
} mem_pipe;

typedef struct {
    mem_pipe *tx;
    mem_pipe *rx;
} bio_pair;

static mem_pipe pipe_c2s;
static mem_pipe pipe_s2c;
static bio_pair cli_bio = { &pipe_c2s, &pipe_s2c };
static bio_pair srv_bio = { &pipe_s2c, &pipe_c2s };

static mbedtls_ssl_context cli_ssl, srv_ssl;
static mbedtls_ssl_config cli_conf, srv_conf;
static uint8_t tx_buf[4096];
static uint8_t rx_buf[4096];

static const uint8_t PSK_KEY[16] = {
    0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
    0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff
};
static const uint8_t PSK_ID[] = "rv32-zkn-psk";

static void pipe_reset(mem_pipe *p)
{
    p->head = p->tail = p->count = 0;
}

static int bio_send(void *ctx, const unsigned char *buf, size_t len)
{
    mem_pipe *p = ((bio_pair *)ctx)->tx;
    if (p->count == PIPE_CAP) {
        return MBEDTLS_ERR_SSL_WANT_WRITE;
    }
    size_t avail = PIPE_CAP - p->count;
    size_t n = len < avail ? len : avail;
    for (size_t i = 0; i < n; i++) {
        p->data[p->tail] = buf[i];
        p->tail = (p->tail + 1u) % PIPE_CAP;
    }
    p->count += n;
    return (int)n;
}

static int bio_recv(void *ctx, unsigned char *buf, size_t len)
{
    mem_pipe *p = ((bio_pair *)ctx)->rx;
    if (p->count == 0) {
        return MBEDTLS_ERR_SSL_WANT_READ;
    }
    size_t n = len < p->count ? len : p->count;
    for (size_t i = 0; i < n; i++) {
        buf[i] = p->data[p->head];
        p->head = (p->head + 1u) % PIPE_CAP;
    }
    p->count -= n;
    return (int)n;
}

static int tls_setup(mbedtls_ssl_protocol_version ver, const int *ciphersuites)
{
    pipe_reset(&pipe_c2s);
    pipe_reset(&pipe_s2c);

    mbedtls_ssl_init(&cli_ssl);
    mbedtls_ssl_init(&srv_ssl);
    mbedtls_ssl_config_init(&cli_conf);
    mbedtls_ssl_config_init(&srv_conf);

    if (mbedtls_ssl_config_defaults(&cli_conf, MBEDTLS_SSL_IS_CLIENT,
                                    MBEDTLS_SSL_TRANSPORT_STREAM,
                                    MBEDTLS_SSL_PRESET_DEFAULT) != 0 ||
        mbedtls_ssl_config_defaults(&srv_conf, MBEDTLS_SSL_IS_SERVER,
                                    MBEDTLS_SSL_TRANSPORT_STREAM,
                                    MBEDTLS_SSL_PRESET_DEFAULT) != 0) {
        return 0;
    }

    mbedtls_ssl_conf_min_tls_version(&cli_conf, ver);
    mbedtls_ssl_conf_max_tls_version(&cli_conf, ver);
    mbedtls_ssl_conf_min_tls_version(&srv_conf, ver);
    mbedtls_ssl_conf_max_tls_version(&srv_conf, ver);

    if (ciphersuites != NULL) {
        mbedtls_ssl_conf_ciphersuites(&cli_conf, ciphersuites);
        mbedtls_ssl_conf_ciphersuites(&srv_conf, ciphersuites);
    }

    if (ver == MBEDTLS_SSL_VERSION_TLS1_3) {
        mbedtls_ssl_conf_tls13_key_exchange_modes(&cli_conf, MBEDTLS_SSL_TLS1_3_KEY_EXCHANGE_MODE_PSK);
        mbedtls_ssl_conf_tls13_key_exchange_modes(&srv_conf, MBEDTLS_SSL_TLS1_3_KEY_EXCHANGE_MODE_PSK);
    }

    if (mbedtls_ssl_conf_psk(&cli_conf, PSK_KEY, sizeof(PSK_KEY),
                             PSK_ID, sizeof(PSK_ID) - 1) != 0 ||
        mbedtls_ssl_conf_psk(&srv_conf, PSK_KEY, sizeof(PSK_KEY),
                             PSK_ID, sizeof(PSK_ID) - 1) != 0) {
        return 0;
    }

    if (mbedtls_ssl_setup(&cli_ssl, &cli_conf) != 0 ||
        mbedtls_ssl_setup(&srv_ssl, &srv_conf) != 0) {
        return 0;
    }

    mbedtls_ssl_set_bio(&cli_ssl, &cli_bio, bio_send, bio_recv, NULL);
    mbedtls_ssl_set_bio(&srv_ssl, &srv_bio, bio_send, bio_recv, NULL);
    return 1;
}

static void tls_teardown(void)
{
    mbedtls_ssl_free(&cli_ssl);
    mbedtls_ssl_free(&srv_ssl);
    mbedtls_ssl_config_free(&cli_conf);
    mbedtls_ssl_config_free(&srv_conf);
}

static int tls_handshake(void)
{
    int c_ret = MBEDTLS_ERR_SSL_WANT_READ;
    int s_ret = MBEDTLS_ERR_SSL_WANT_READ;

    for (int iter = 0; iter < 64 && (c_ret != 0 || s_ret != 0); iter++) {
        if (c_ret != 0) {
            c_ret = mbedtls_ssl_handshake(&cli_ssl);
            if (c_ret != 0 && c_ret != MBEDTLS_ERR_SSL_WANT_READ &&
                c_ret != MBEDTLS_ERR_SSL_WANT_WRITE) {
                return 0;
            }
        }
        if (s_ret != 0) {
            s_ret = mbedtls_ssl_handshake(&srv_ssl);
            if (s_ret != 0 && s_ret != MBEDTLS_ERR_SSL_WANT_READ &&
                s_ret != MBEDTLS_ERR_SSL_WANT_WRITE) {
                return 0;
            }
        }
    }
    return c_ret == 0 && s_ret == 0;
}

static int tls_transfer(size_t total_len)
{
    size_t sent = 0, recvd = 0;

    for (int iter = 0; iter < 128 && recvd < total_len; iter++) {
        if (sent < total_len) {
            int ret = mbedtls_ssl_write(&cli_ssl, tx_buf + sent, total_len - sent);
            if (ret > 0) {
                sent += (size_t)ret;
            } else if (ret != MBEDTLS_ERR_SSL_WANT_WRITE &&
                       ret != MBEDTLS_ERR_SSL_WANT_READ) {
                return 0;
            }
        }
        if (recvd < total_len) {
            int ret = mbedtls_ssl_read(&srv_ssl, rx_buf + recvd, total_len - recvd);
            if (ret > 0) {
                recvd += (size_t)ret;
            } else if (ret != MBEDTLS_ERR_SSL_WANT_READ &&
                       ret != MBEDTLS_ERR_SSL_WANT_WRITE) {
                return 0;
            }
        }
    }

    return recvd == total_len && memcmp(tx_buf, rx_buf, total_len) == 0;
}

static int bench_tls_version(const char *hs_name, const char *rec_name,
                             mbedtls_ssl_protocol_version ver,
                             const int *ciphersuites)
{
    static const size_t SIZES[] = { 1024, 4096 };
    int failed = 0;

    if (!tls_setup(ver, ciphersuites)) {
        tls_teardown();
        return 1;
    }

    counters s = bench_start();
    int ok = tls_handshake();
    counters c = bench_stop(s);
    failed |= report_status(hs_name, 0, c, ok);

    if (ok) {
        for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
            size_t len = SIZES[i];
            memset(rx_buf, 0, len);
            s = bench_start();
            ok = tls_transfer(len);
            c = bench_stop(s);
            failed |= report_status(rec_name, len, c, ok);
        }
    } else {
        failed = 1;
    }

    tls_teardown();
    return failed;
}

int main(void)
{
    int failed = 0;

    bench_init();
    if (mbedtls_baremetal_init() != 0) {
        return 1;
    }

    for (size_t i = 0; i < sizeof(tx_buf); i++) {
        tx_buf[i] = (uint8_t)((i * 41u + 17u) & 0xFFu);
    }

    static const int tls12_suites[] = {
        MBEDTLS_TLS_PSK_WITH_AES_128_GCM_SHA256, 0
    };
    static const int tls13_gcm_suites[] = {
        MBEDTLS_TLS1_3_AES_128_GCM_SHA256, 0
    };
    static const int tls13_chapol_suites[] = {
        MBEDTLS_TLS1_3_CHACHA20_POLY1305_SHA256, 0
    };

    failed |= bench_tls_version("tls12-gcm-hs", "tls12-gcm-rec",
                                MBEDTLS_SSL_VERSION_TLS1_2, tls12_suites);
    failed |= bench_tls_version("tls13-gcm-hs", "tls13-gcm-rec",
                                MBEDTLS_SSL_VERSION_TLS1_3, tls13_gcm_suites);
    failed |= bench_tls_version("tls13-chapol-hs", "tls13-chapol-rec",
                                MBEDTLS_SSL_VERSION_TLS1_3, tls13_chapol_suites);

    return failed;
}
