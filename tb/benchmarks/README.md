AES, SHA-256, SHA-512, SM3 and SM4 sources are adapted from [riscv/riscv-crypto benchmarks](https://github.com/riscv/riscv-crypto/tree/main/benchmarks) ([CC BY 4.0](LICENSE)).

Vectors: [NIST SP 800-38A F.1](https://nvlpubs.nist.gov/nistpubs/Legacy/SP/nistspecialpublication800-38a.pdf), [RFC 6234](https://www.rfc-editor.org/rfc/rfc6234), and the [SM3](https://datatracker.ietf.org/doc/html/draft-sca-cfrg-sm3-02) / [SM4](https://datatracker.ietf.org/doc/html/draft-ribose-cfrg-sm4-10) Internet-Drafts.

ChaCha20 implementation and vectors follow [RFC 8439](https://www.rfc-editor.org/rfc/rfc8439); the RV32 variant uses GCC rotate intrinsics, and bulk expected outputs come from OpenSSL.
