#!/usr/bin/env python3

import argparse
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(ROOT / "tb/benchmarks/common"))

import runner_common as rc  # noqa: E402

BEARSSL = HERE / "bearssl"
CRYPTO_DIR = HERE / "crypto"
SHARED_CRYPTO_DIR = ROOT / "tb/benchmarks/common/rv32_zkn"
SHARED_COMMON_DIR = ROOT / "tb/benchmarks/common"
HARNESS_DIR = HERE / "harness"
COMMON_DIR = rc.ALGO_COMMON_DIR
BUILD = ROOT / "build/benchmarks/bearssl"

REF_ARCH = "rv32im_zicsr"
CRYPTO_ARCH = "rv32im_zicsr_zbkb_zbkc_zbkx_zknd_zkne_zknh"
MEM_SIZE = 262144
TLS_MEM_SIZE = 524288
MAX_CYCLES = 100_000_000
TLS_MAX_CYCLES = 500_000_000

BEARSSL_COMMON_SRCS = [
    "src/codec/dec16le.c",
    "src/codec/enc16le.c",
    "src/codec/dec32le.c",
    "src/codec/enc32le.c",
    "src/codec/dec32be.c",
    "src/codec/enc32be.c",
    "src/codec/dec64be.c",
    "src/codec/enc64be.c",
    "src/codec/enc64le.c",
    "src/aead/gcm.c",
    "src/hash/dig_size.c",
    "src/mac/hmac.c",
    "src/symcipher/poly1305_ctmul32.c",
]

BEARSSL_SW_SRCS = [
    "src/symcipher/aes_common.c",
    "src/symcipher/aes_ct.c",
    "src/symcipher/aes_ct_enc.c",
    "src/symcipher/aes_ct_dec.c",
    "src/symcipher/aes_ct_cbcenc.c",
    "src/symcipher/aes_ct_cbcdec.c",
    "src/symcipher/aes_ct_ctr.c",
    "src/symcipher/aes_big_enc.c",
    "src/symcipher/aes_big_dec.c",
    "src/symcipher/aes_big_cbcenc.c",
    "src/symcipher/aes_big_cbcdec.c",
    "src/symcipher/aes_big_ctr.c",
    "src/hash/ghash_ctmul32.c",
    "src/hash/sha2small.c",
    "src/hash/sha2big.c",
    "src/symcipher/chacha20_ct.c",
]

RV32ZKN_SRCS = sorted(SHARED_CRYPTO_DIR.glob("*.c")) + sorted(CRYPTO_DIR.glob("*.c"))

EXPECTED_TESTS = (
    "aes128-cbc-kat",
    "aes192-cbc-kat",
    "aes256-cbc-kat",
    "aes128-ctr-kat",
    "aes-cross-sw",
    "ghash-cross-sw",
    "aes128-gcm-kat",
    "sha256-kat-cross",
    "sha512-kat-cross",
    "hmac-sha2-kat",
    "chacha20-poly1305",
)

EXPECTED_CRYPTO_INSNS = ("aes32esmi", "aes32dsmi", "sha256sum0", "sha512sum0r", "clmul")
EXPECTED_TLS_INSNS = ("aes32esmi", "sha256sum0", "clmul")


def ensure_prerequisites():
    rc.ensure_file(
        BEARSSL / "inc/bearssl.h",
        "BearSSL submodule missing; run: git submodule update --init --recursive",
    )
    rc.ensure_sim()


def compile_elf(name, arch, sources, defines=(), extra_includes=(), mem_size=MEM_SIZE):
    dest = BUILD / name
    dest.mkdir(parents=True, exist_ok=True)
    elf, vmem = dest / "main.elf", dest / "main.vmem"
    cross = rc.cross_prefix()
    cmd = [
        cross + "gcc", f"-march={arch}", "-mabi=ilp32", "-mstrict-align", "-O2",
        "-ffreestanding", "-fno-pic", "-fno-pie", "-msmall-data-limit=0",
        "-ffunction-sections", "-fdata-sections",
        "-DBR_LE_UNALIGNED=0", "-DBR_BE_UNALIGNED=0", "-DBR_64=0", "-DBR_LOMUL=0",
        *defines,
        f"-I{BEARSSL / 'inc'}", f"-I{BEARSSL / 'src'}",
        f"-I{CRYPTO_DIR}", f"-I{SHARED_CRYPTO_DIR}", f"-I{SHARED_COMMON_DIR}",
        f"-I{HARNESS_DIR}", f"-I{COMMON_DIR}",
        *(f"-I{inc}" for inc in extra_includes),
        "-nostdlib", "-nostartfiles", "-static", "-Wl,--gc-sections",
        f"-Wl,--defsym=__memory_size={mem_size}",
        "-T", rc.LINKER_LD,
        rc.CRT0_SRC,
        *sources, "-lc", "-lgcc", "-o", elf,
    ]
    rc.run_cmd(cmd)
    rc.run_cmd([cross + "objcopy", "-O", "verilog", "--verilog-data-width=4", elf, vmem])
    return elf, vmem


def cmd_test():
    sources = (
        [BEARSSL / s for s in BEARSSL_COMMON_SRCS + BEARSSL_SW_SRCS]
        + RV32ZKN_SRCS
        + [HARNESS_DIR / "test_bearssl.c"]
    )
    elf, vmem = compile_elf("test", CRYPTO_ARCH, sources)
    rc.verify_elf_instructions(elf, is_crypto=True, expected_insns=EXPECTED_CRYPTO_INSNS)

    def on_line(line):
        parts = line.split()
        if len(parts) == 3:
            print(f"  {parts[1]:<22} {parts[2]}", flush=True)

    result, _ = rc.run_sim(vmem, MEM_SIZE, MAX_CYCLES, label="bearssl/test", prefix="TEST ", on_line=on_line)
    rc.parse_test_lines(result.stdout, "bearssl/test", expected_names=EXPECTED_TESTS)
    return 0


def run_bench_variant(variant):
    is_crypto = variant == "crypto"
    arch = CRYPTO_ARCH if is_crypto else REF_ARCH
    sources = [BEARSSL / s for s in BEARSSL_COMMON_SRCS]
    if is_crypto:
        sources += RV32ZKN_SRCS
    else:
        sources += [BEARSSL / s for s in BEARSSL_SW_SRCS]
    sources += [COMMON_DIR / "bench.c", HARNESS_DIR / "bench_bearssl.c"]

    elf, vmem = compile_elf(
        f"bench_{variant}", arch, sources,
        defines=(f"-DBEARSSL_BENCH_CRYPTO={int(is_crypto)}",),
    )
    rc.verify_elf_instructions(
        elf, is_crypto=is_crypto,
        expected_insns=EXPECTED_CRYPTO_INSNS if is_crypto else (),
    )

    result, elapsed = rc.run_sim(
        vmem, MEM_SIZE, MAX_CYCLES,
        label=f"bearssl/{variant}", prefix="BENCH ",
    )
    rows = rc.parse_bench_lines(result.stdout, f"bearssl/{variant}", expected_keys=rc.benchmark_keys("bearssl-bench"))
    return elf, rows, elapsed


def run_tls_variant(variant):
    is_crypto = variant == "crypto"
    arch = CRYPTO_ARCH if is_crypto else REF_ARCH
    tls_srcs = (
        sorted((BEARSSL / "src/codec").glob("*.c"))
        + sorted((BEARSSL / "src/int").glob("i31_*.c"))
        + sorted((BEARSSL / "src/rsa").glob("rsa_i31_*.c"))
        + [
            BEARSSL / "src/int/i32_div32.c",
            BEARSSL / "src/rsa/rsa_pkcs1_sig_pad.c",
            BEARSSL / "src/rsa/rsa_pkcs1_sig_unpad.c",
            BEARSSL / "src/rsa/rsa_ssl_decrypt.c",
            BEARSSL / "src/rand/hmac_drbg.c",
            BEARSSL / "src/rand/sysrng.c",
            BEARSSL / "src/hash/dig_size.c",
            BEARSSL / "src/hash/dig_oid.c",
            BEARSSL / "src/hash/multihash.c",
            BEARSSL / "src/mac/hmac.c",
            BEARSSL / "src/mac/hmac_ct.c",
            BEARSSL / "src/aead/gcm.c",
            BEARSSL / "src/x509/x509_knownkey.c",
            BEARSSL / "src/x509/x509_decoder.c",
            BEARSSL / "src/ssl/prf.c",
            BEARSSL / "src/ssl/prf_sha256.c",
            BEARSSL / "src/ssl/ssl_hashes.c",
            BEARSSL / "src/ssl/ssl_engine.c",
            BEARSSL / "src/ssl/ssl_client.c",
            BEARSSL / "src/ssl/ssl_server.c",
            BEARSSL / "src/ssl/ssl_hs_client.c",
            BEARSSL / "src/ssl/ssl_hs_server.c",
            BEARSSL / "src/ssl/ssl_rec_gcm.c",
            BEARSSL / "src/ssl/ssl_rec_cbc.c",
            BEARSSL / "src/ssl/ssl_scert_single_rsa.c",
        ]
    )
    if is_crypto:
        tls_srcs += RV32ZKN_SRCS
    else:
        tls_srcs += [BEARSSL / s for s in BEARSSL_SW_SRCS]
    tls_srcs += [COMMON_DIR / "bench.c", HARNESS_DIR / "bench_tls.c"]

    elf, vmem = compile_elf(
        f"tls_{variant}", arch, tls_srcs,
        defines=(f"-DBEARSSL_BENCH_CRYPTO={int(is_crypto)}",),
        extra_includes=(BEARSSL / "samples",),
        mem_size=TLS_MEM_SIZE,
    )
    rc.verify_elf_instructions(
        elf, is_crypto=is_crypto,
        expected_insns=EXPECTED_TLS_INSNS if is_crypto else (),
    )

    result, elapsed = rc.run_sim(
        vmem, TLS_MEM_SIZE, TLS_MAX_CYCLES,
        label=f"bearssl/tls-{variant}", prefix="BENCH ",
    )
    rows = rc.parse_bench_lines(result.stdout, f"bearssl/tls-{variant}", expected_keys=rc.benchmark_keys("bearssl-tls"))
    return elf, rows, elapsed


def run_comparison(title, mode):
    run_variant_fn = run_tls_variant if mode == "tls" else run_bench_variant
    ref_elf, ref_rows, t_ref = run_variant_fn("reference")
    cry_elf, cry_rows, t_cry = run_variant_fn("crypto")
    rc.print_comparison_table(f"{title} (ref {t_ref:.1f}s, crypto {t_cry:.1f}s)", ref_rows, cry_rows, name_width=18, bpc_digits=5)
    print("\nBinary sizes (bytes):", flush=True)
    print(rc.run_cmd([rc.cross_prefix() + "size", ref_elf, cry_elf]).stdout.strip(), flush=True)
    is_tls = mode == "tls"
    harness = HARNESS_DIR / ("bench_tls.c" if is_tls else "bench_bearssl.c")
    rc.export_benchmark(
        f"bearssl-{mode}", ref_rows, cry_rows, elfs=(ref_elf, cry_elf),
        input_files=(harness, HARNESS_DIR / "tls_rsa1024.h") if is_tls else (harness,),
        configuration=[REF_ARCH, CRYPTO_ARCH, TLS_MEM_SIZE if is_tls else MEM_SIZE,
                       TLS_MAX_CYCLES if is_tls else MAX_CYCLES],
    )
    return 0


def main():
    parser = argparse.ArgumentParser(description="BearSSL bare-metal test and benchmark runner")
    parser.add_argument("mode", choices=("test", "bench", "tls"), help="Run tests, micro-benchmarks, or TLS 1.2 benchmark")
    args = parser.parse_args()

    ensure_prerequisites()
    if args.mode == "test":
        return cmd_test()
    if args.mode == "tls":
        return run_comparison("BearSSL TLS 1.2 Loopback (RV32 Zkn)", "tls")
    return run_comparison("BearSSL Primitives (RV32 Zkn)", "bench")


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except KeyboardInterrupt:
        print("\nInterrupted.", file=sys.stderr)
        raise SystemExit(130)
