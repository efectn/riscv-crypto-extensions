#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "bearssl.h"
#include "bench.h"
#include "tls_rsa1024.h"

#if BEARSSL_BENCH_CRYPTO
#include "inner.h"
#include "bearssl_rv32zkn.h"

static void tls12_sha256_rv32zknh_prf(void *dst, size_t len,
                                      const void *secret, size_t secret_len,
                                      const char *label, size_t seed_num,
                                      const br_tls_prf_seed_chunk *seed)
{
    memset(dst, 0, len);
    br_tls_phash(dst, len, &br_sha256_rv32zknh_vtable,
                 secret, secret_len, label, seed_num, seed);
}
#endif

/* Keep SSL contexts and I/O buffers in .bss */
static br_ssl_client_context cc;
static br_ssl_server_context sc;
static br_x509_knownkey_context xk;
static br_x509_decoder_context xdec;
static unsigned char c_iobuf[BR_SSL_BUFSIZE_MONO];
static unsigned char s_iobuf[BR_SSL_BUFSIZE_MONO];
static uint8_t tx_buf[4096];
static uint8_t rx_buf[4096];

static const uint8_t CLIENT_SEED[32] = {
    0x10, 0x21, 0x32, 0x43, 0x54, 0x65, 0x76, 0x87,
    0x98, 0xa9, 0xba, 0xcb, 0xdc, 0xed, 0xfe, 0x0f,
    0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88,
    0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff, 0x00
};
static const uint8_t SERVER_SEED[32] = {
    0xa5, 0x5a, 0xc3, 0x3c, 0x96, 0x69, 0xf0, 0x0f,
    0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd, 0xef,
    0xfe, 0xdc, 0xba, 0x98, 0x76, 0x54, 0x32, 0x10,
    0xde, 0xad, 0xbe, 0xef, 0xca, 0xfe, 0xba, 0xbe
};

static int transfer_records(br_ssl_engine_context *src, br_ssl_engine_context *dst)
{
    unsigned ss = br_ssl_engine_current_state(src);
    unsigned ds = br_ssl_engine_current_state(dst);
    if ((ss & BR_SSL_SENDREC) && (ds & BR_SSL_RECVREC)) {
        size_t slen, dlen;
        unsigned char *sbuf = br_ssl_engine_sendrec_buf(src, &slen);
        unsigned char *dbuf = br_ssl_engine_recvrec_buf(dst, &dlen);
        size_t n = slen < dlen ? slen : dlen;
        memcpy(dbuf, sbuf, n);
        br_ssl_engine_sendrec_ack(src, n);
        br_ssl_engine_recvrec_ack(dst, n);
        return 1;
    }
    return 0;
}

static void configure_engine(br_ssl_engine_context *eng,
                             const uint16_t *suites, size_t suites_num,
                             unsigned char *iobuf, size_t iobuf_len,
                             const uint8_t seed[32])
{
    br_ssl_engine_set_versions(eng, BR_TLS12, BR_TLS12);
    br_ssl_engine_set_suites(eng, suites, suites_num);

#if BEARSSL_BENCH_CRYPTO
    br_ssl_engine_set_hash(eng, br_sha256_ID, &br_sha256_rv32zknh_vtable);
    br_ssl_engine_set_prf_sha256(eng, &tls12_sha256_rv32zknh_prf);
    br_ssl_engine_set_aes_ctr(eng, &br_aes_rv32zkn_ctr_vtable);
    br_ssl_engine_set_aes_cbc(eng, &br_aes_rv32zkn_cbcenc_vtable,
                              &br_aes_rv32zkn_cbcdec_vtable);
    br_ssl_engine_set_ghash(eng, &br_ghash_rv32zbkc);
#else
    br_ssl_engine_set_hash(eng, br_sha256_ID, &br_sha256_vtable);
    br_ssl_engine_set_prf_sha256(eng, &br_tls12_sha256_prf);
    br_ssl_engine_set_aes_ctr(eng, &br_aes_ct_ctr_vtable);
    br_ssl_engine_set_aes_cbc(eng, &br_aes_ct_cbcenc_vtable,
                              &br_aes_ct_cbcdec_vtable);
    br_ssl_engine_set_ghash(eng, &br_ghash_ctmul32);
#endif

    br_ssl_engine_set_gcm(eng, &br_sslrec_in_gcm_vtable, &br_sslrec_out_gcm_vtable);
    br_ssl_engine_set_cbc(eng, &br_sslrec_in_cbc_vtable, &br_sslrec_out_cbc_vtable);
    br_ssl_engine_set_buffer(eng, iobuf, iobuf_len, 0);
    br_ssl_engine_inject_entropy(eng, seed, 32);
}

static int run_handshake(const br_rsa_public_key *server_pk, uint16_t suite)
{
    const uint16_t suites[1] = { suite };

    br_ssl_client_zero(&cc);
    configure_engine(&cc.eng, suites, 1, c_iobuf, sizeof(c_iobuf), CLIENT_SEED);
    br_x509_knownkey_init_rsa(&xk, server_pk, BR_KEYTYPE_KEYX | BR_KEYTYPE_SIGN);
    br_ssl_engine_set_x509(&cc.eng, &xk.vtable);
    br_ssl_client_set_rsapub(&cc, &br_rsa_i31_public);

    br_ssl_server_zero(&sc);
    configure_engine(&sc.eng, suites, 1, s_iobuf, sizeof(s_iobuf), SERVER_SEED);
    br_ssl_server_set_single_rsa(&sc, RSA1024_CHAIN, RSA1024_CHAIN_LEN, &RSA1024_KEY,
                                 BR_KEYTYPE_KEYX | BR_KEYTYPE_SIGN,
                                 &br_rsa_i31_private, &br_rsa_i31_pkcs1_sign);

    if (!br_ssl_client_reset(&cc, NULL, 0) || !br_ssl_server_reset(&sc)) {
        return 0;
    }

    for (;;) {
        unsigned cs = br_ssl_engine_current_state(&cc.eng);
        unsigned ss = br_ssl_engine_current_state(&sc.eng);
        if ((cs & BR_SSL_CLOSED) || (ss & BR_SSL_CLOSED)) {
            return 0;
        }
        if ((cs & BR_SSL_SENDAPP) && (ss & BR_SSL_SENDAPP)) {
            return 1;
        }
        int moved = 0;
        moved |= transfer_records(&cc.eng, &sc.eng);
        moved |= transfer_records(&sc.eng, &cc.eng);
        if (!moved) {
            return 0;
        }
    }
}

static int run_record_transfer(size_t total_len)
{
    size_t sent = 0, recvd = 0;

    while (recvd < total_len) {
        unsigned cs = br_ssl_engine_current_state(&cc.eng);
        unsigned ss = br_ssl_engine_current_state(&sc.eng);
        if ((cs & BR_SSL_CLOSED) || (ss & BR_SSL_CLOSED)) {
            return 0;
        }

        int progress = 0;

        if (sent < total_len && (cs & BR_SSL_SENDAPP)) {
            size_t avail;
            unsigned char *buf = br_ssl_engine_sendapp_buf(&cc.eng, &avail);
            size_t n = total_len - sent;
            if (n > avail) {
                n = avail;
            }
            memcpy(buf, tx_buf + sent, n);
            br_ssl_engine_sendapp_ack(&cc.eng, n);
            sent += n;
            if (sent == total_len) {
                br_ssl_engine_flush(&cc.eng, 0);
            }
            progress = 1;
        }

        if (transfer_records(&cc.eng, &sc.eng)) {
            progress = 1;
        }
        if (transfer_records(&sc.eng, &cc.eng)) {
            progress = 1;
        }

        if (br_ssl_engine_current_state(&sc.eng) & BR_SSL_RECVAPP) {
            size_t avail;
            unsigned char *buf = br_ssl_engine_recvapp_buf(&sc.eng, &avail);
            size_t n = total_len - recvd;
            if (n > avail) {
                n = avail;
            }
            memcpy(rx_buf + recvd, buf, n);
            br_ssl_engine_recvapp_ack(&sc.eng, n);
            recvd += n;
            progress = 1;
        }

        if (!progress) {
            return 0;
        }
    }

    return memcmp(tx_buf, rx_buf, total_len) == 0;
}

static int bench_tls_suite(const char *hs_name, const char *tx_name,
                           const br_rsa_public_key *server_pk, uint16_t suite)
{
    static const size_t SIZES[] = { 1024, 4096 };
    int failed = 0;

    counters s = bench_start();
    int ok = run_handshake(server_pk, suite);
    counters c = bench_stop(s);
    failed |= report_status(hs_name, 0, c, ok);
    if (!ok) {
        return 1;
    }

    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        size_t len = SIZES[i];
        memset(rx_buf, 0, len);
        s = bench_start();
        ok = run_record_transfer(len);
        c = bench_stop(s);
        failed |= report_status(tx_name, len, c, ok);
    }

    return failed;
}

int main(void)
{
    int failed = 0;

    bench_init();

    /* Decode server RSA-1024 public key from test certificate once */
    br_x509_decoder_init(&xdec, NULL, NULL);
    br_x509_decoder_push(&xdec, RSA1024_CHAIN[0].data, RSA1024_CHAIN[0].data_len);
    const br_x509_pkey *pk = br_x509_decoder_get_pkey(&xdec);
    if (pk == NULL || pk->key_type != BR_KEYTYPE_RSA) {
        return 1;
    }

    for (size_t i = 0; i < sizeof(tx_buf); i++) {
        tx_buf[i] = (uint8_t)((i * 41u + 17u) & 0xFFu);
    }

    failed |= bench_tls_suite("tls-gcm-hs", "tls-gcm-rec",
                              &pk->key.rsa, BR_TLS_RSA_WITH_AES_128_GCM_SHA256);

    return failed;
}
