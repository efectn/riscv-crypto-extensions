#!/usr/bin/env python3

import argparse
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(ROOT / "tb/benchmarks/common"))

import runner_common as rc  # noqa: E402

WOLFSSL = HERE / "wolfssl"
CONFIG_DIR = HERE / "config"
OVERRIDE_INC_DIR = HERE / "include"
CRYPTO_DIR = HERE / "crypto"
SHARED_ZKN_DIR = ROOT / "tb/benchmarks/common/rv32_zkn"
SHARED_ZKS_DIR = ROOT / "tb/benchmarks/common/rv32_zks"
SHARED_COMMON_DIR = ROOT / "tb/benchmarks/common"
HARNESS_DIR = HERE / "harness"
COMMON_DIR = rc.ALGO_COMMON_DIR
BUILD = ROOT / "build/benchmarks/wolfssl"

REF_ARCH = "rv32im_zicsr"
CRYPTO_ARCH = "rv32im_zicsr_zbkb_zbkc_zbkx_zknd_zkne_zknh_zksed_zksh"

MEM_SIZE = 524288
TLS_MEM_SIZE = 1572864
MAX_CYCLES = 100_000_000
TLS_MAX_CYCLES = 500_000_000

WOLFCRYPT_SRCS = [
    "aes.c", "sha256.c", "sha512.c", "sha.c", "hash.c", "hmac.c", "cmac.c",
    "kdf.c", "pwdbased.c", "chacha.c", "poly1305.c", "chacha20_poly1305.c",
    "random.c", "memory.c", "wc_port.c", "error.c", "logging.c", "coding.c",
    "asn.c", "wc_encrypt.c", "wolfmath.c", "ecc.c", "curve25519.c",
    "ed25519.c", "fe_operations.c", "ge_operations.c", "sp_int.c", "sp_c32.c",
    "cryptocb.c",
]

WOLFSSL_TLS_SRCS = [
    "internal.c", "keys.c", "tls.c", "tls13.c", "dtls.c", "dtls13.c",
    "ssl.c", "wolfio.c",
]

EXPECTED_TESTS = (
    "aes128-cbc-kat",
    "aes192-cbc-kat",
    "aes256-cbc-kat",
    "aes-ctr-sw-vs-hw",
    "aes128-gcm-kat",
    "aes128-ccm-sw-vs-hw",
    "aes128-ecb-sw-vs-hw",
    "sha256-kat-cross",
    "sha512-kat-cross",
    "chacha20-poly1305-kat",
    "sm3-kat-cross",
    "sm4-kat-cbc-ctr-gcm",
    "sm4-sw-fallback",
    "hmac-sm3-pbkdf2-hkdf-cmac",
)

EXPECTED_FULL_INSNS = ("aes32esmi", "sha256sum0", "clmul", "sm3p0", "sm4ed")
EXPECTED_DTLS_INSNS = ("aes32esmi", "sha256sum0", "clmul")


def ensure_prerequisites():
    rc.ensure_file(
        WOLFSSL / "wolfssl/ssl.h",
        "wolfSSL submodule missing; run: git submodule update --init --recursive",
    )
    rc.ensure_sim()


def collect_sources(is_crypto, include_tls=False):
    sources = [WOLFSSL / "wolfcrypt/src" / name for name in WOLFCRYPT_SRCS]
    sources.append(CRYPTO_DIR / "sm3_wolfcrypt.c")
    sources.append(CRYPTO_DIR / "sm4_wolfcrypt.c")

    if is_crypto:
        sources.extend(sorted(SHARED_ZKN_DIR.glob("*.c")))
        sources.extend(sorted(SHARED_ZKS_DIR.glob("*.c")))
        sources.append(CRYPTO_DIR / "wolfcrypt_rv32_cb.c")

    if include_tls:
        sources.extend(WOLFSSL / "src" / name for name in WOLFSSL_TLS_SRCS)

    return sources


def build_variant(tag, harness_c, arch, mem_size, is_crypto,
                  include_tls=False, extra_defines=()):
    out = BUILD / tag
    obj_dir = out / "obj"
    elf = out / "main.elf"
    vmem = out / "main.vmem"

    cross = rc.cross_prefix()
    cc = f"{cross}gcc"
    common_flags = [
        f"-march={arch}", "-mabi=ilp32", "-mstrict-align", "-O2",
        "-ffreestanding", "-fno-pic", "-fno-pie", "-msmall-data-limit=0",
        "-ffunction-sections", "-fdata-sections",
        "-DWOLFSSL_USER_SETTINGS",
        "-Wno-unused-function", "-Wno-unused-variable", "-Wno-maybe-uninitialized",
        f"-I{CONFIG_DIR}",
        f"-I{OVERRIDE_INC_DIR}",
        f"-I{WOLFSSL}",
        f"-I{CRYPTO_DIR}",
        f"-I{SHARED_ZKN_DIR}",
        f"-I{SHARED_ZKS_DIR}",
        f"-I{SHARED_COMMON_DIR}",
        f"-I{HARNESS_DIR}",
        f"-I{COMMON_DIR}",
    ] + list(extra_defines)

    sources = collect_sources(is_crypto, include_tls) + [
        COMMON_DIR / "bench.c",
        harness_c,
    ]
    objs = rc.compile_objects_cached(obj_dir, cc, common_flags, sources)
    rc.link_and_vmem(cross, arch, mem_size, objs, elf, vmem)
    return elf, vmem


def print_sizes(ref_elf, cry_elf):
    print("\n=== ELF Section Sizes ===")
    print(rc.run_cmd([f"{rc.cross_prefix()}size", ref_elf, cry_elf]).stdout.strip())


def cmd_test():
    elf, vmem = build_variant(
        "test", HARNESS_DIR / "test_wolfcrypt.c", CRYPTO_ARCH, MEM_SIZE,
        is_crypto=True, include_tls=False, extra_defines=("-DWOLFSSL_RV32_TEST",),
    )
    rc.verify_elf_instructions(elf, is_crypto=True, expected_insns=EXPECTED_FULL_INSNS)
    res, elapsed = rc.run_sim(vmem, MEM_SIZE, MAX_CYCLES, label="wolfssl/test")
    print(res.stdout.strip())
    tests = rc.parse_test_lines(res.stdout, "wolfssl/test", expected_names=EXPECTED_TESTS)
    print(f"\nwolfCrypt functional tests: {len(tests)}/{len(tests)} passed ({elapsed:.1f}s)")


def cmd_compare(mode, harness_name, title, include_tls, mem_size, max_cycles,
                expected_insns=EXPECTED_FULL_INSNS, extra_defines=()):
    harness = HARNESS_DIR / harness_name
    ref_elf, ref_vmem = build_variant(
        f"{mode}_reference", harness, REF_ARCH, mem_size,
        is_crypto=False, include_tls=include_tls,
        extra_defines=extra_defines,
    )
    cry_elf, cry_vmem = build_variant(
        f"{mode}_crypto", harness, CRYPTO_ARCH, mem_size,
        is_crypto=True, include_tls=include_tls,
        extra_defines=("-DWOLFSSL_RV32_CRYPTO", *extra_defines),
    )
    rc.verify_elf_instructions(ref_elf, is_crypto=False)
    rc.verify_elf_instructions(cry_elf, is_crypto=True, expected_insns=expected_insns)

    ref_res, t_ref = rc.run_sim(ref_vmem, mem_size, max_cycles, label=f"wolfssl/{mode}-ref")
    cry_res, t_cry = rc.run_sim(cry_vmem, mem_size, max_cycles, label=f"wolfssl/{mode}-crypto")

    suite = f"wolfssl-{mode.replace('_', '-')}"
    keys = rc.benchmark_keys(suite)
    ref_rows = rc.parse_bench_lines(ref_res.stdout, f"wolfssl/{mode}-ref", expected_keys=keys)
    cry_rows = rc.parse_bench_lines(cry_res.stdout, f"wolfssl/{mode}-crypto", expected_keys=keys)

    rc.print_comparison_table(
        f"{title} (ref {t_ref:.1f}s, crypto {t_cry:.1f}s)",
        ref_rows, cry_rows, name_width=20,
    )
    print_sizes(ref_elf, cry_elf)
    rc.export_benchmark(
        suite, ref_rows, cry_rows, elfs=(ref_elf, cry_elf), input_files=(harness,),
        configuration=[REF_ARCH, CRYPTO_ARCH, mem_size, max_cycles, *extra_defines],
    )


def main():
    parser = argparse.ArgumentParser(description="wolfSSL / wolfCrypt RV32 Zkn+Zks runner")
    parser.add_argument("mode", choices=["test", "bench", "tls", "tls-ecdsa", "dtls"])
    args = parser.parse_args()

    ensure_prerequisites()
    if args.mode == "test":
        cmd_test()
    elif args.mode == "bench":
        cmd_compare("bench", "bench_wolfcrypt.c", "wolfCrypt RV32 Zkn+Zks Primitives",
                    include_tls=False, mem_size=MEM_SIZE, max_cycles=MAX_CYCLES)
    elif args.mode == "tls":
        cmd_compare("tls", "bench_wolfssl_tls.c", "wolfSSL TLS 1.2 & TLS 1.3 Loopback",
                    include_tls=True, mem_size=TLS_MEM_SIZE, max_cycles=TLS_MAX_CYCLES)
    elif args.mode == "tls-ecdsa":
        cmd_compare("tls_ecdsa", "bench_wolfssl_tls.c", "wolfSSL TLS 1.2/1.3 Loopback (+ECDSA)",
                    include_tls=True, mem_size=TLS_MEM_SIZE, max_cycles=TLS_MAX_CYCLES,
                    extra_defines=("-DWOLFSSL_BENCH_ECDSA",))
    elif args.mode == "dtls":
        cmd_compare("dtls", "bench_wolfssl_dtls.c", "wolfSSL DTLS 1.3 Loopback",
                    include_tls=True, mem_size=TLS_MEM_SIZE, max_cycles=TLS_MAX_CYCLES,
                    expected_insns=EXPECTED_DTLS_INSNS)


if __name__ == "__main__":
    main()
