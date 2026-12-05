AES, SHA-256, SHA-512, SM3 and SM4 sources are adapted from [riscv/riscv-crypto benchmarks](https://github.com/riscv/riscv-crypto/tree/main/benchmarks) ([CC BY 4.0](LICENSE)).

Vectors: [NIST SP 800-38A F.1](https://nvlpubs.nist.gov/nistpubs/Legacy/SP/nistspecialpublication800-38a.pdf), [RFC 6234](https://www.rfc-editor.org/rfc/rfc6234), and the [SM3](https://datatracker.ietf.org/doc/html/draft-sca-cfrg-sm3-02) / [SM4](https://datatracker.ietf.org/doc/html/draft-ribose-cfrg-sm4-10) Internet-Drafts.

ChaCha20 implementation and vectors follow [RFC 8439](https://www.rfc-editor.org/rfc/rfc8439); the RV32 variant uses GCC rotate intrinsics, and bulk expected outputs come from OpenSSL.

## Benchmark dashboard

The manual **CI Benchmarks & Pages** workflow runs the selected suites and uploads their validated JSON and raw logs. A dashboard entry represents one workflow run. Trends use matching workloads and measurement metadata on the latest run's branch. Reviews of the benchmark contract can run `python3 .github/scripts/test_benchmarks.py` and `node --test .github/scripts/test_dashboard.js`.

To build a local dashboard from a single suite, run these commands from the repository root.

```sh
mkdir -p build/benchmark-results
set -o pipefail
BENCHMARK_RESULTS=build/benchmark-results/mbedtls-tls.json make benchmark-mbedtls-tls \
    2>&1 | tee build/benchmark-results/mbedtls-tls.log
python3 .github/scripts/build_pages.py \
    --results-dir build/benchmark-results \
    --template-dir docs/dashboard \
    --out-dir build/benchmark-site \
    --commit "$(git rev-parse HEAD)" \
    --branch "$(git branch --show-current)" \
    --timestamp "$(date -u +%Y-%m-%dT%H:%M:%SZ)"
```

Serve `build/benchmark-site` over HTTP to view the dashboard. Add `--prev-history` with a previously generated `data/history.json` to retain older runs.
