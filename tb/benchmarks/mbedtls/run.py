#!/usr/bin/env python3

import argparse
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(ROOT / "tb/benchmarks/common"))

import runner_common as rc  # noqa: E402

MBEDTLS = HERE / "mbedtls"
TF_PSA = MBEDTLS / "tf-psa-crypto"
CONFIG_DIR = HERE / "config"
CRYPTO_DIR = HERE / "crypto"
SHARED_CRYPTO_DIR = ROOT / "tb/benchmarks/common/rv32_zkn"
SHARED_COMMON_DIR = ROOT / "tb/benchmarks/common"
HARNESS_DIR = HERE / "harness"
COMMON_DIR = rc.ALGO_COMMON_DIR
BUILD = ROOT / "build/benchmarks/mbedtls"
GEN_DIR = BUILD / "gen"

REF_ARCH = "rv32im_zicsr"
CRYPTO_ARCH = "rv32im_zicsr_zbkb_zbkc_zbkx_zknd_zkne_zknh"
MEM_SIZE = 524288
TLS_MEM_SIZE = 786432
MAX_CYCLES = 100_000_000
TLS_MAX_CYCLES = 200_000_000

REPLACED_BUILTIN_SRCS = {
    "aes.c", "gcm.c", "sha256.c", "sha512.c", "chacha20.c",
}
SKIP_CORE_SRCS = {
    "psa_its_file.c", "psa_crypto_storage.c",
}
SKIP_LIB_SRCS = {
    "net_sockets.c", "timing.c", "debug.c", "mps_trace.c",
    "pkcs7.c", "x509.c", "x509_create.c", "x509_crl.c",
    "x509_crt.c", "x509_csr.c", "x509_oid.c",
    "x509write.c", "x509write_crt.c", "x509write_csr.c",
}

RV32ZKN_SRCS = sorted(SHARED_CRYPTO_DIR.glob("*.c")) + sorted(CRYPTO_DIR.glob("*.c"))

EXPECTED_TESTS = (
    "aes128-cbc-kat",
    "aes192-cbc-kat",
    "aes256-cbc-kat",
    "aes128-ctr-kat",
    "aes128-gcm-kat",
    "aes128-gcm-multipart",
    "sha256-512-kat",
    "hmac-sha2-kat",
    "chacha20-poly1305",
    "chacha20-counter-wrap",
)

EXPECTED_CRYPTO_INSNS = ("aes32esmi", "aes32dsmi", "sha256sum0", "sha512sum0r", "clmul")
EXPECTED_TLS_INSNS = ("aes32esmi", "sha256sum0", "clmul")


def ensure_prerequisites():
    rc.ensure_file(
        TF_PSA / "include/psa/crypto.h",
        "Mbed TLS / TF-PSA-Crypto submodule missing; run: git submodule update --init --recursive",
    )
    rc.ensure_sim()


def collect_sources(is_crypto, include_tls=False):
    sources = rc.collect_tf_psa_sources(
        TF_PSA, GEN_DIR, is_crypto,
        SKIP_CORE_SRCS, REPLACED_BUILTIN_SRCS, RV32ZKN_SRCS,
    )
    if include_tls:
        for p in sorted((MBEDTLS / "library").glob("*.c")):
            if p.name not in SKIP_LIB_SRCS:
                sources.append(p)
    return sources


def compile_elf(name, arch, sources, mem_size=MEM_SIZE):
    dest = BUILD / name
    dest.mkdir(parents=True, exist_ok=True)
    elf, vmem = dest / "main.elf", dest / "main.vmem"
    cross = rc.cross_prefix()
    cmd = [
        cross + "gcc", f"-march={arch}", "-mabi=ilp32", "-mstrict-align", "-O2",
        "-ffreestanding", "-fno-pic", "-fno-pie", "-msmall-data-limit=0",
        "-ffunction-sections", "-fdata-sections",
        '-DMBEDTLS_CONFIG_FILE="bench_mbedtls_config.h"',
        '-DTF_PSA_CRYPTO_CONFIG_FILE="crypto_config.h"',
        f"-I{CONFIG_DIR}",
        f"-I{GEN_DIR}",
        f"-I{MBEDTLS / 'include'}",
        f"-I{MBEDTLS / 'library'}",
        f"-I{TF_PSA / 'include'}",
        f"-I{TF_PSA / 'core'}",
        f"-I{TF_PSA / 'drivers/builtin/include'}",
        f"-I{TF_PSA / 'drivers/builtin/src'}",
        f"-I{TF_PSA / 'drivers/pqcp/include'}",
        f"-I{TF_PSA / 'dispatch'}",
        f"-I{TF_PSA / 'extras'}",
        f"-I{TF_PSA / 'platform'}",
        f"-I{TF_PSA / 'utilities'}",
        f"-I{SHARED_CRYPTO_DIR}",
        f"-I{SHARED_COMMON_DIR}",
        f"-I{HARNESS_DIR}",
        f"-I{COMMON_DIR}",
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
    sources = collect_sources(is_crypto=True, include_tls=False) + [
        HARNESS_DIR / "test_mbedtls.c",
    ]
    elf, vmem = compile_elf("test", CRYPTO_ARCH, sources)
    rc.verify_elf_instructions(elf, is_crypto=True, expected_insns=EXPECTED_CRYPTO_INSNS)

    def on_line(line):
        parts = line.split()
        if len(parts) == 3:
            print(f"  {parts[1]:<22} {parts[2]}", flush=True)

    result, _ = rc.run_sim(vmem, MEM_SIZE, MAX_CYCLES, label="mbedtls/test", prefix="TEST ", on_line=on_line)
    rc.parse_test_lines(result.stdout, "mbedtls/test", expected_names=EXPECTED_TESTS)
    return 0


def run_variant(kind, variant):
    is_crypto = variant == "crypto"
    is_tls = kind == "tls"
    arch = CRYPTO_ARCH if is_crypto else REF_ARCH
    harness = HARNESS_DIR / ("bench_mbedtls_tls.c" if is_tls else "bench_mbedtls.c")
    mem_size = TLS_MEM_SIZE if is_tls else MEM_SIZE
    max_cycles = TLS_MAX_CYCLES if is_tls else MAX_CYCLES

    sources = collect_sources(is_crypto=is_crypto, include_tls=is_tls) + [
        COMMON_DIR / "bench.c",
        harness,
    ]
    elf, vmem = compile_elf(f"{kind}_{variant}", arch, sources, mem_size=mem_size)
    rc.verify_elf_instructions(
        elf, is_crypto=is_crypto,
        expected_insns=(EXPECTED_TLS_INSNS if is_tls else EXPECTED_CRYPTO_INSNS) if is_crypto else (),
    )

    result, elapsed = rc.run_sim(
        vmem, mem_size, max_cycles,
        label=f"mbedtls/{kind}-{variant}", prefix="BENCH ",
    )
    rows = rc.parse_bench_lines(
        result.stdout, f"mbedtls/{kind}-{variant}", expected_keys=rc.benchmark_keys(f"mbedtls-{kind}"),
    )
    return elf, rows, elapsed


def run_comparison(kind):
    title = "Mbed TLS 4.x TLS 1.2/1.3 Loopback (RV32 Zkn)" if kind == "tls" else "Mbed TLS 4.x Primitives (RV32 Zkn)"
    ref_elf, ref_rows, t_ref = run_variant(kind, "reference")
    cry_elf, cry_rows, t_cry = run_variant(kind, "crypto")
    rc.print_comparison_table(f"{title} (ref {t_ref:.1f}s, crypto {t_cry:.1f}s)", ref_rows, cry_rows, name_width=18, bpc_digits=5)
    print("\nBinary sizes (bytes):", flush=True)
    print(rc.run_cmd([rc.cross_prefix() + "size", ref_elf, cry_elf]).stdout.strip(), flush=True)
    is_tls = kind == "tls"
    harness = HARNESS_DIR / ("bench_mbedtls_tls.c" if is_tls else "bench_mbedtls.c")
    rc.export_benchmark(
        f"mbedtls-{kind}", ref_rows, cry_rows, elfs=(ref_elf, cry_elf), input_files=(harness,),
        configuration=[REF_ARCH, CRYPTO_ARCH, TLS_MEM_SIZE if is_tls else MEM_SIZE,
                       TLS_MAX_CYCLES if is_tls else MAX_CYCLES],
    )
    return 0


def main():
    parser = argparse.ArgumentParser(description="Mbed TLS 4.x bare-metal test and benchmark runner")
    parser.add_argument("mode", choices=("test", "bench", "tls"), help="Run tests, benchmarks, or TLS 1.2/1.3 benchmark")
    args = parser.parse_args()

    ensure_prerequisites()
    rc.ensure_tf_psa_generated(GEN_DIR, MBEDTLS, TF_PSA)
    if args.mode == "test":
        return cmd_test()
    return run_comparison(args.mode)


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except KeyboardInterrupt:
        print("\nInterrupted.", file=sys.stderr)
        raise SystemExit(130)
