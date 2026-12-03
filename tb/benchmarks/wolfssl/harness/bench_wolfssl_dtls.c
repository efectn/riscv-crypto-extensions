#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define WOLFSSL_BAREMETAL_HEAP_SIZE 393216
#include "bench.h"
#include "wolfssl_baremetal.h"

#include <wolfssl/ssl.h>

#define DGRAM_SLOTS 8
#define DGRAM_MAX   2048

typedef struct {
    uint8_t  data[DGRAM_SLOTS][DGRAM_MAX];
    size_t   len[DGRAM_SLOTS];
    unsigned head;
    unsigned tail;
    unsigned count;
} dgram_queue;

typedef struct {
    dgram_queue *tx;
    dgram_queue *rx;
} dtls_bio;

static dgram_queue q_c2s;
static dgram_queue q_s2c;
static dtls_bio cli_bio = { &q_c2s, &q_s2c };
static dtls_bio srv_bio = { &q_s2c, &q_c2s };

static uint8_t tx_buf[1024];
static uint8_t rx_buf[1024];

static const uint8_t PSK_KEY[16] = {
    0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
    0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff
};
static const char PSK_ID[] = "rv32-dtls13-psk";
static const char *g_active_cipher = NULL;

static void q_reset(dgram_queue *q)
{
    q->head = q->tail = q->count = 0;
}

static int dtls_send(WOLFSSL *ssl, char *buf, int sz, void *ctx)
{
    (void)ssl;
    dgram_queue *q = ((dtls_bio *)ctx)->tx;
    if (q->count == DGRAM_SLOTS || sz < 0 || (size_t)sz > DGRAM_MAX) {
        return WOLFSSL_CBIO_ERR_WANT_WRITE;
    }
    memcpy(q->data[q->tail], buf, (size_t)sz);
    q->len[q->tail] = (size_t)sz;
    q->tail = (q->tail + 1u) % DGRAM_SLOTS;
    q->count++;
    return sz;
}

static int dtls_recv(WOLFSSL *ssl, char *buf, int sz, void *ctx)
{
    (void)ssl;
    dgram_queue *q = ((dtls_bio *)ctx)->rx;
    if (q->count == 0) {
        return WOLFSSL_CBIO_ERR_WANT_READ;
    }
    size_t n = q->len[q->head];
    if (n > (size_t)sz) {
        n = (size_t)sz;
    }
    memcpy(buf, q->data[q->head], n);
    q->head = (q->head + 1u) % DGRAM_SLOTS;
    q->count--;
    return (int)n;
}

static unsigned int psk_dtls13_client_cb(WOLFSSL *ssl, const char *hint,
                                         char *identity, unsigned int id_max_len,
                                         unsigned char *key, unsigned int key_max_len,
                                         const char **ciphersuite)
{
    (void)ssl; (void)hint;
    if (ciphersuite && g_active_cipher) {
        *ciphersuite = g_active_cipher;
    }
    size_t id_len = strlen(PSK_ID);
    if (id_len + 1u > id_max_len || sizeof(PSK_KEY) > key_max_len) {
        return 0;
    }
    memcpy(identity, PSK_ID, id_len + 1u);
    memcpy(key, PSK_KEY, sizeof(PSK_KEY));
    return (unsigned int)sizeof(PSK_KEY);
}

static unsigned int psk_dtls13_server_cb(WOLFSSL *ssl, const char *identity,
                                         unsigned char *key, unsigned int key_max_len,
                                         const char **ciphersuite)
{
    (void)ssl;
    if (ciphersuite && g_active_cipher) {
        *ciphersuite = g_active_cipher;
    }
    if (strcmp(identity, PSK_ID) != 0 || sizeof(PSK_KEY) > key_max_len) {
        return 0;
    }
    memcpy(key, PSK_KEY, sizeof(PSK_KEY));
    return (unsigned int)sizeof(PSK_KEY);
}

static int dtls_handshake(WOLFSSL *cli, WOLFSSL *srv)
{
    int c_done = 0, s_done = 0;

    for (int iter = 0; iter < 64 && (!c_done || !s_done); iter++) {
        if (!c_done) {
            int ret = wolfSSL_connect(cli);
            if (ret == WOLFSSL_SUCCESS) {
                c_done = 1;
            } else {
                int err = wolfSSL_get_error(cli, ret);
                if (err != WOLFSSL_ERROR_WANT_READ && err != WOLFSSL_ERROR_WANT_WRITE) {
                    return 0;
                }
            }
        }
        if (!s_done) {
            int ret = wolfSSL_accept(srv);
            if (ret == WOLFSSL_SUCCESS) {
                s_done = 1;
            } else {
                int err = wolfSSL_get_error(srv, ret);
                if (err != WOLFSSL_ERROR_WANT_READ && err != WOLFSSL_ERROR_WANT_WRITE) {
                    return 0;
                }
            }
        }
    }
    return c_done && s_done;
}

static int dtls_transfer(WOLFSSL *cli, WOLFSSL *srv, size_t len)
{
    int w = wolfSSL_write(cli, tx_buf, (int)len);
    if (w != (int)len) {
        return 0;
    }
    for (int iter = 0; iter < 16; iter++) {
        int r = wolfSSL_read(srv, rx_buf, (int)len);
        if (r == (int)len) {
            return memcmp(tx_buf, rx_buf, len) == 0;
        }
        int err = wolfSSL_get_error(srv, r);
        if (err != WOLFSSL_ERROR_WANT_READ && err != WOLFSSL_ERROR_WANT_WRITE) {
            return 0;
        }
    }
    return 0;
}

static int bench_dtls13_suite(const char *hs_name, const char *rec_name,
                              const char *cipher)
{
    static const size_t SIZES[] = { 256, 1024 };
    int failed = 0;

    q_reset(&q_c2s);
    q_reset(&q_s2c);
    g_active_cipher = cipher;

    WOLFSSL_CTX *cli_ctx = wolfSSL_CTX_new(wolfDTLSv1_3_client_method());
    WOLFSSL_CTX *srv_ctx = wolfSSL_CTX_new(wolfDTLSv1_3_server_method());
    if (!cli_ctx || !srv_ctx) {
        return 1;
    }

#ifdef WOLFSSL_RV32_CRYPTO
    wolfSSL_CTX_SetDevId(cli_ctx, RV32_CRYPTO_DEVID);
    wolfSSL_CTX_SetDevId(srv_ctx, RV32_CRYPTO_DEVID);
#endif

    wolfSSL_CTX_SetIOSend(cli_ctx, dtls_send);
    wolfSSL_CTX_SetIORecv(cli_ctx, dtls_recv);
    wolfSSL_CTX_SetIOSend(srv_ctx, dtls_send);
    wolfSSL_CTX_SetIORecv(srv_ctx, dtls_recv);

    if (wolfSSL_CTX_set_cipher_list(cli_ctx, cipher) != WOLFSSL_SUCCESS ||
        wolfSSL_CTX_set_cipher_list(srv_ctx, cipher) != WOLFSSL_SUCCESS) {
        failed = 1;
        goto cleanup_ctx;
    }

    wolfSSL_CTX_set_psk_client_tls13_callback(cli_ctx, psk_dtls13_client_cb);
    wolfSSL_CTX_set_psk_server_tls13_callback(srv_ctx, psk_dtls13_server_cb);
    wolfSSL_CTX_set_verify(cli_ctx, WOLFSSL_VERIFY_NONE, NULL);

    WOLFSSL *cli = wolfSSL_new(cli_ctx);
    WOLFSSL *srv = wolfSSL_new(srv_ctx);
    if (!cli || !srv) {
        if (cli) wolfSSL_free(cli);
        if (srv) wolfSSL_free(srv);
        failed = 1;
        goto cleanup_ctx;
    }

    wolfSSL_dtls_set_using_nonblock(cli, 1);
    wolfSSL_dtls_set_using_nonblock(srv, 1);
    wolfSSL_no_dhe_psk(cli);
    wolfSSL_no_dhe_psk(srv);
    wolfSSL_NoKeyShares(cli);
    wolfSSL_no_ticket_TLSv13(cli);
    wolfSSL_no_ticket_TLSv13(srv);

    wolfSSL_SetIOWriteCtx(cli, &cli_bio);
    wolfSSL_SetIOReadCtx(cli, &cli_bio);
    wolfSSL_SetIOWriteCtx(srv, &srv_bio);
    wolfSSL_SetIOReadCtx(srv, &srv_bio);

    counters s = bench_start();
    int ok = dtls_handshake(cli, srv);
    counters c = bench_stop(s);
    failed |= report_status(hs_name, 0, c, ok);

    if (ok) {
        for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
            size_t len = SIZES[i];
            memset(rx_buf, 0, len);
            s = bench_start();
            ok = dtls_transfer(cli, srv, len);
            c = bench_stop(s);
            failed |= report_status(rec_name, len, c, ok);
        }
    } else {
        failed = 1;
    }

    wolfSSL_free(cli);
    wolfSSL_free(srv);

cleanup_ctx:
    wolfSSL_CTX_free(cli_ctx);
    wolfSSL_CTX_free(srv_ctx);
    return failed;
}

int main(void)
{
    int failed = 0;

    bench_init();
#ifdef WOLFSSL_RV32_CRYPTO
    if (wolfssl_baremetal_init(1) != 0) return 1;
#else
    if (wolfssl_baremetal_init(0) != 0) return 1;
#endif
    if (wolfSSL_Init() != WOLFSSL_SUCCESS) {
        return 1;
    }

    for (size_t i = 0; i < sizeof(tx_buf); i++) {
        tx_buf[i] = (uint8_t)((i * 53u + 9u) & 0xFFu);
    }

    failed |= bench_dtls13_suite("dtls13-gcm-hs", "dtls13-gcm-rec",
                                 "TLS13-AES128-GCM-SHA256");
    failed |= bench_dtls13_suite("dtls13-chapol-hs", "dtls13-chapol-rec",
                                 "TLS13-CHACHA20-POLY1305-SHA256");

    wolfSSL_Cleanup();
    return failed;
}
