#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define WOLFSSL_BAREMETAL_HEAP_SIZE 393216
#define USE_CERT_BUFFERS_256
#include "bench.h"
#include "wolfssl_baremetal.h"

#include <wolfssl/ssl.h>
#include <wolfssl/certs_test.h>

#define PIPE_CAP 16384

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

static uint8_t tx_buf[4096];
static uint8_t rx_buf[4096];

static const uint8_t PSK_KEY[16] = {
    0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
    0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff
};
static const char PSK_ID[] = "rv32-wolf-psk";
static const char *g_active_cipher = NULL;

static void pipe_reset(mem_pipe *p)
{
    p->head = p->tail = p->count = 0;
}

static int bio_send(WOLFSSL *ssl, char *buf, int sz, void *ctx)
{
    (void)ssl;
    mem_pipe *p = ((bio_pair *)ctx)->tx;
    if (p->count == PIPE_CAP) {
        return WOLFSSL_CBIO_ERR_WANT_WRITE;
    }
    size_t avail = PIPE_CAP - p->count;
    size_t n = (size_t)sz < avail ? (size_t)sz : avail;
    for (size_t i = 0; i < n; i++) {
        p->data[p->tail] = (uint8_t)buf[i];
        p->tail = (p->tail + 1u) % PIPE_CAP;
    }
    p->count += n;
    return (int)n;
}

static int bio_recv(WOLFSSL *ssl, char *buf, int sz, void *ctx)
{
    (void)ssl;
    mem_pipe *p = ((bio_pair *)ctx)->rx;
    if (p->count == 0) {
        return WOLFSSL_CBIO_ERR_WANT_READ;
    }
    size_t n = (size_t)sz < p->count ? (size_t)sz : p->count;
    for (size_t i = 0; i < n; i++) {
        buf[i] = (char)p->data[p->head];
        p->head = (p->head + 1u) % PIPE_CAP;
    }
    p->count -= n;
    return (int)n;
}

static unsigned int psk_client_cb(WOLFSSL *ssl, const char *hint,
                                  char *identity, unsigned int id_max_len,
                                  unsigned char *key, unsigned int key_max_len)
{
    (void)ssl; (void)hint;
    size_t id_len = strlen(PSK_ID);
    if (id_len + 1u > id_max_len || sizeof(PSK_KEY) > key_max_len) {
        return 0;
    }
    memcpy(identity, PSK_ID, id_len + 1u);
    memcpy(key, PSK_KEY, sizeof(PSK_KEY));
    return (unsigned int)sizeof(PSK_KEY);
}

static unsigned int psk_server_cb(WOLFSSL *ssl, const char *identity,
                                  unsigned char *key, unsigned int key_max_len)
{
    (void)ssl;
    if (strcmp(identity, PSK_ID) != 0 || sizeof(PSK_KEY) > key_max_len) {
        return 0;
    }
    memcpy(key, PSK_KEY, sizeof(PSK_KEY));
    return (unsigned int)sizeof(PSK_KEY);
}

static unsigned int psk_tls13_client_cb(WOLFSSL *ssl, const char *hint,
                                        char *identity, unsigned int id_max_len,
                                        unsigned char *key, unsigned int key_max_len,
                                        const char **ciphersuite)
{
    if (ciphersuite && g_active_cipher) {
        *ciphersuite = g_active_cipher;
    }
    return psk_client_cb(ssl, hint, identity, id_max_len, key, key_max_len);
}

static unsigned int psk_tls13_server_cb(WOLFSSL *ssl, const char *identity,
                                        unsigned char *key, unsigned int key_max_len,
                                        const char **ciphersuite)
{
    if (ciphersuite && g_active_cipher) {
        *ciphersuite = g_active_cipher;
    }
    return psk_server_cb(ssl, identity, key, key_max_len);
}

static int tls_handshake(WOLFSSL *cli, WOLFSSL *srv)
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

static int tls_transfer(WOLFSSL *cli, WOLFSSL *srv, size_t total_len)
{
    size_t sent = 0, recvd = 0;

    for (int iter = 0; iter < 128 && recvd < total_len; iter++) {
        if (sent < total_len) {
            int ret = wolfSSL_write(cli, tx_buf + sent, (int)(total_len - sent));
            if (ret > 0) {
                sent += (size_t)ret;
            } else {
                int err = wolfSSL_get_error(cli, ret);
                if (err != WOLFSSL_ERROR_WANT_WRITE && err != WOLFSSL_ERROR_WANT_READ) {
                    return 0;
                }
            }
        }
        if (recvd < total_len) {
            int ret = wolfSSL_read(srv, rx_buf + recvd, (int)(total_len - recvd));
            if (ret > 0) {
                recvd += (size_t)ret;
            } else {
                int err = wolfSSL_get_error(srv, ret);
                if (err != WOLFSSL_ERROR_WANT_READ && err != WOLFSSL_ERROR_WANT_WRITE) {
                    return 0;
                }
            }
        }
    }
    return recvd == total_len && memcmp(tx_buf, rx_buf, total_len) == 0;
}

static int bench_tls_suite(const char *hs_name, const char *rec_name,
                           int is_tls13, int use_psk, const char *cipher)
{
    static const size_t SIZES[] = { 256, 1024 };
    int failed = 0;

    pipe_reset(&pipe_c2s);
    pipe_reset(&pipe_s2c);
    g_active_cipher = cipher;

    WOLFSSL_CTX *cli_ctx = wolfSSL_CTX_new(is_tls13 ? wolfTLSv1_3_client_method()
                                                    : wolfTLSv1_2_client_method());
    WOLFSSL_CTX *srv_ctx = wolfSSL_CTX_new(is_tls13 ? wolfTLSv1_3_server_method()
                                                    : wolfTLSv1_2_server_method());
    if (!cli_ctx || !srv_ctx) {
        return 1;
    }

#ifdef WOLFSSL_RV32_CRYPTO
    wolfSSL_CTX_SetDevId(cli_ctx, RV32_CRYPTO_DEVID);
    wolfSSL_CTX_SetDevId(srv_ctx, RV32_CRYPTO_DEVID);
#endif

    wolfSSL_CTX_SetIOSend(cli_ctx, bio_send);
    wolfSSL_CTX_SetIORecv(cli_ctx, bio_recv);
    wolfSSL_CTX_SetIOSend(srv_ctx, bio_send);
    wolfSSL_CTX_SetIORecv(srv_ctx, bio_recv);

    if (wolfSSL_CTX_set_cipher_list(cli_ctx, cipher) != WOLFSSL_SUCCESS ||
        wolfSSL_CTX_set_cipher_list(srv_ctx, cipher) != WOLFSSL_SUCCESS) {
        failed = 1;
        goto cleanup_ctx;
    }

    if (use_psk) {
        if (is_tls13) {
            wolfSSL_CTX_set_psk_client_tls13_callback(cli_ctx, psk_tls13_client_cb);
            wolfSSL_CTX_set_psk_server_tls13_callback(srv_ctx, psk_tls13_server_cb);
        } else {
            wolfSSL_CTX_set_psk_client_callback(cli_ctx, psk_client_cb);
            wolfSSL_CTX_set_psk_server_callback(srv_ctx, psk_server_cb);
        }
        wolfSSL_CTX_set_verify(cli_ctx, WOLFSSL_VERIFY_NONE, NULL);
    } else {
        if (wolfSSL_CTX_load_verify_buffer(cli_ctx, ca_ecc_cert_der_256,
                                           (long)sizeof_ca_ecc_cert_der_256,
                                           WOLFSSL_FILETYPE_ASN1) != WOLFSSL_SUCCESS ||
            wolfSSL_CTX_use_certificate_buffer(srv_ctx, serv_ecc_der_256,
                                               (long)sizeof_serv_ecc_der_256,
                                               WOLFSSL_FILETYPE_ASN1) != WOLFSSL_SUCCESS ||
            wolfSSL_CTX_use_PrivateKey_buffer(srv_ctx, ecc_key_der_256,
                                              (long)sizeof_ecc_key_der_256,
                                              WOLFSSL_FILETYPE_ASN1) != WOLFSSL_SUCCESS) {
            failed = 1;
            goto cleanup_ctx;
        }
        wolfSSL_CTX_set_verify(cli_ctx, WOLFSSL_VERIFY_PEER, NULL);
    }

    WOLFSSL *cli = wolfSSL_new(cli_ctx);
    WOLFSSL *srv = wolfSSL_new(srv_ctx);
    if (!cli || !srv) {
        if (cli) wolfSSL_free(cli);
        if (srv) wolfSSL_free(srv);
        failed = 1;
        goto cleanup_ctx;
    }

    if (is_tls13 && use_psk) {
        wolfSSL_no_dhe_psk(cli);
        wolfSSL_no_dhe_psk(srv);
        wolfSSL_NoKeyShares(cli);
        wolfSSL_no_ticket_TLSv13(cli);
        wolfSSL_no_ticket_TLSv13(srv);
    }

    wolfSSL_SetIOWriteCtx(cli, &cli_bio);
    wolfSSL_SetIOReadCtx(cli, &cli_bio);
    wolfSSL_SetIOWriteCtx(srv, &srv_bio);
    wolfSSL_SetIOReadCtx(srv, &srv_bio);

    counters s = bench_start();
    int ok = tls_handshake(cli, srv);
    counters c = bench_stop(s);
    failed |= report_status(hs_name, 0, c, ok);

    if (ok) {
        for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
            size_t len = SIZES[i];
            memset(rx_buf, 0, len);
            s = bench_start();
            ok = tls_transfer(cli, srv, len);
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
        tx_buf[i] = (uint8_t)((i * 41u + 17u) & 0xFFu);
    }

    /* TLS 1.2 PSK */
    failed |= bench_tls_suite("tls12-gcm-hs", "tls12-gcm-rec",
                              0, 1, "PSK-AES128-GCM-SHA256");

    /* TLS 1.3 PSK: AES-GCM, ChaCha20-Poly1305, SM4-GCM-SM3 */
    failed |= bench_tls_suite("tls13-gcm-hs", "tls13-gcm-rec",
                              1, 1, "TLS13-AES128-GCM-SHA256");
    failed |= bench_tls_suite("tls13-chapol-hs", "tls13-chapol-rec",
                              1, 1, "TLS13-CHACHA20-POLY1305-SHA256");
    failed |= bench_tls_suite("tls13-sm4gcm-hs", "tls13-sm4gcm-rec",
                              1, 1, "TLS13-SM4-GCM-SM3");

#ifdef WOLFSSL_TLS_INCLUDE_ECDSA
    /* TLS 1.3 Certified ECDHE-P256 + ECDSA-P256 */
    failed |= bench_tls_suite("tls13-ecdsa-hs", "tls13-ecdsa-rec",
                              1, 0, "TLS13-AES128-GCM-SHA256");
#endif

    wolfSSL_Cleanup();
    return failed;
}
