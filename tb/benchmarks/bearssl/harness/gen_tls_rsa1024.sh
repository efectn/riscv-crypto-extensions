#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUT="${1:-$SCRIPT_DIR/tls_rsa1024.h}"

tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT

openssl genrsa -out "$tmp/key.pem" 1024 2>/dev/null
openssl req -new -x509 -key "$tmp/key.pem" -out "$tmp/cert.der" \
    -outform DER -days 3650 -subj "/CN=bearssl-bench" 2>/dev/null
openssl rsa -in "$tmp/key.pem" -text -noout > "$tmp/key.txt" 2>/dev/null

emit_rsa_field() {
    local label="$1" name="$2"
    echo "static const unsigned char ${name}[] = {"
    awk -v lbl="$label" '
        $0 ~ ("^" lbl) { grab = 1; next }
        grab && /^    / {
            gsub(/[[:space:]]+/, "")
            n = split($0, a, ":")
            for (i = 1; i <= n; i++) if (a[i] != "") bytes[++cnt] = a[i]
            next
        }
        grab { exit }
        END {
            start = 1
            while (start <= cnt && bytes[start] == "00") start++
            col = 0
            for (i = start; i <= cnt; i++) {
                printf "%s0x%s%s", (col == 0 ? "    " : ", "), bytes[i], (i == cnt ? "\n" : (col == 11 ? ",\n" : ""))
                col = (col + 1) % 12
            }
        }
    ' "$tmp/key.txt"
    echo "};"
    echo
}

emit_der() {
    local file="$1" name="$2"
    echo "static const unsigned char ${name}[] = {"
    od -An -tx1 -v "$file" | awk '
        { for (i = 1; i <= NF; i++) bytes[++cnt] = $i }
        END {
            col = 0
            for (i = 1; i <= cnt; i++) {
                printf "%s0x%s%s", (col == 0 ? "    " : ", "), bytes[i], (i == cnt ? "\n" : (col == 11 ? ",\n" : ""))
                col = (col + 1) % 12
            }
        }
    '
    echo "};"
    echo
}

{
    cat <<'EOF'
#ifndef BEARSSL_TLS_RSA1024_H
#define BEARSSL_TLS_RSA1024_H

#include "bearssl.h"

EOF
    emit_rsa_field "prime1:"      "RSA1024_P"
    emit_rsa_field "prime2:"      "RSA1024_Q"
    emit_rsa_field "exponent1:"   "RSA1024_DP"
    emit_rsa_field "exponent2:"   "RSA1024_DQ"
    emit_rsa_field "coefficient:" "RSA1024_IQ"
    emit_der "$tmp/cert.der"      "RSA1024_CERT0"
    cat <<'EOF'
static const br_rsa_private_key RSA1024_KEY = {
    1024,
    (unsigned char *)RSA1024_P, sizeof(RSA1024_P),
    (unsigned char *)RSA1024_Q, sizeof(RSA1024_Q),
    (unsigned char *)RSA1024_DP, sizeof(RSA1024_DP),
    (unsigned char *)RSA1024_DQ, sizeof(RSA1024_DQ),
    (unsigned char *)RSA1024_IQ, sizeof(RSA1024_IQ)
};

static const br_x509_certificate RSA1024_CHAIN[] = {
    { (unsigned char *)RSA1024_CERT0, sizeof(RSA1024_CERT0) }
};

#define RSA1024_CHAIN_LEN 1

#endif /* BEARSSL_TLS_RSA1024_H */
EOF
} > "$OUT"

echo "Generated $OUT"
