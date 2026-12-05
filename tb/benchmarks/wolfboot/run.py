#!/usr/bin/env python3

import argparse
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(ROOT / "tb/benchmarks/common"))

import runner_common as rc  # noqa: E402

WOLFBOOT = HERE / "wolfboot"
WOLFSSL = ROOT / "tb/benchmarks/wolfssl/wolfssl"
WOLFSSL_INC_DIR = ROOT / "tb/benchmarks/wolfssl/include"
WOLFSSL_CRYPTO_DIR = ROOT / "tb/benchmarks/wolfssl/crypto"
WOLFSSL_HARNESS_DIR = ROOT / "tb/benchmarks/wolfssl/harness"
SHARED_ZKN_DIR = ROOT / "tb/benchmarks/common/rv32_zkn"
SHARED_ZKS_DIR = ROOT / "tb/benchmarks/common/rv32_zks"
COMMON_DIR = rc.ALGO_COMMON_DIR
CONFIG_DIR = HERE / "config"
HAL_DIR = HERE / "hal"
HARNESS_DIR = HERE / "harness"
BUILD = ROOT / "build/benchmarks/wolfboot"
GEN_DIR = BUILD / "gen"

sys.path.insert(0, str(HARNESS_DIR))
import gen_boot_images  # noqa: E402

REF_ARCH = "rv32im_zicsr"
CRYPTO_ARCH = "rv32im_zicsr_zbkb_zbkc_zbkx_zknd_zkne_zknh_zksed_zksh"

MEM_SIZE = 1048576
MAX_CYCLES = 200_000_000

WOLFCRYPT_SRCS = [
    "aes.c", "sha256.c", "sha512.c", "hash.c", "hmac.c", "cmac.c",
    "pwdbased.c", "chacha.c", "poly1305.c", "chacha20_poly1305.c",
    "random.c", "memory.c", "wc_port.c", "error.c", "logging.c", "coding.c",
    "asn.c", "wolfmath.c", "ecc.c", "curve25519.c",
    "ed25519.c", "fe_operations.c", "ge_operations.c", "sp_int.c", "sp_c32.c",
    "cryptocb.c",
]

WOLFBOOT_SRCS = [
    "image.c",
    "libwolfboot.c",
]

COMMON_WOLFBOOT_DEFINES = [
    "-D__WOLFBOOT",
    "-DEXT_FLASH",
    "-DPART_UPDATE_EXT",
    "-DPART_SWAP_EXT",
    "-DEXT_ENCRYPTED",
    "-DCUSTOM_ENCRYPT_KEY",
]

PROFILES = [
    {
        "name": "ed25519_sha256_aes128",
        "defines": COMMON_WOLFBOOT_DEFINES + [
            "-DWB_PROFILE_ED25519_SHA256_AES128",
            "-DWOLFBOOT_HASH_SHA256",
            "-DWOLFBOOT_SIGN_ED25519",
            "-DENCRYPT_WITH_AES128",
        ],
        "expected_insns": ("aes32esmi", "sha256sum0", "sha512sum0r"),
        "expected_tests": (
            "boot-integrity-sha256-valid",
            "boot-integrity-sha256-tamper",
            "boot-auth-ed25519-valid",
            "boot-auth-ed25519-badsig",
            "ota-decrypt-aes128",
        ),
    },
    {
        "name": "ecc256_sha384_aes256",
        "defines": COMMON_WOLFBOOT_DEFINES + [
            "-DWB_PROFILE_ECC256_SHA384_AES256",
            "-DWOLFBOOT_HASH_SHA384",
            "-DWOLFBOOT_SIGN_ECC256",
            "-DENCRYPT_WITH_AES256",
        ],
        "expected_insns": ("aes32esmi", "sha512sum0r"),
        "expected_tests": (
            "boot-auth-ecc256-valid",
            "boot-auth-ecc256-badsig",
        ),
    },
    {
        "name": "ed25519_sha256_chacha",
        "defines": COMMON_WOLFBOOT_DEFINES + [
            "-DWB_PROFILE_ED25519_SHA256_CHACHA",
            "-DWOLFBOOT_HASH_SHA256",
            "-DWOLFBOOT_SIGN_ED25519",
            "-DENCRYPT_WITH_CHACHA",
        ],
        "expected_insns": ("rori",),
        "expected_tests": (
            "ota-decrypt-chacha20",
        ),
    },
]


def ensure_prerequisites():
    rc.ensure_file(
        WOLFBOOT / "include/image.h",
        "wolfBoot submodule missing; run: git submodule update --init --recursive",
    )
    rc.ensure_file(
        WOLFSSL / "wolfssl/wolfcrypt/aes.h",
        "wolfSSL submodule missing; run: git submodule update --init --recursive",
    )
    rc.ensure_sim()
    gen_boot_images.generate()


def collect_sources(is_crypto):
    sources = [WOLFSSL / "wolfcrypt/src" / name for name in WOLFCRYPT_SRCS]
    sources.extend(WOLFBOOT / "src" / name for name in WOLFBOOT_SRCS)
    sources.append(HAL_DIR / "hal_rv32_sim.c")

    if is_crypto:
        sources.extend(sorted(SHARED_ZKN_DIR.glob("*.c")))
        sources.extend(sorted(SHARED_ZKS_DIR.glob("*.c")))
        sources.append(WOLFSSL_CRYPTO_DIR / "wolfcrypt_rv32_cb.c")

    return sources


def build_variant(tag, harness_c, arch, is_crypto, profile_defines, extra_defines=()):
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
        "-Wno-implicit-function-declaration",
        f"-I{CONFIG_DIR}",
        f"-I{HAL_DIR}",
        f"-I{HARNESS_DIR}",
        f"-I{GEN_DIR}",
        f"-I{WOLFBOOT / 'include'}",
        f"-I{WOLFSSL_INC_DIR}",
        f"-I{WOLFSSL}",
        f"-I{WOLFSSL_CRYPTO_DIR}",
        f"-I{WOLFSSL_HARNESS_DIR}",
        f"-I{SHARED_ZKN_DIR}",
        f"-I{SHARED_ZKS_DIR}",
        f"-I{COMMON_DIR}",
    ] + list(profile_defines) + list(extra_defines)

    sources = collect_sources(is_crypto) + [
        COMMON_DIR / "bench.c",
        harness_c,
    ]
    objs = rc.compile_objects_cached(obj_dir, cc, common_flags, sources)
    rc.link_and_vmem(cross, arch, MEM_SIZE, objs, elf, vmem)
    return elf, vmem


def cmd_test():
    total = 0
    for prof in PROFILES:
        pname = prof["name"]
        elf, vmem = build_variant(
            f"test_{pname}", HARNESS_DIR / "test_wolfboot.c", CRYPTO_ARCH, True,
            prof["defines"], extra_defines=("-DWOLFBOOT_RV32_TEST",),
        )
        rc.verify_elf_instructions(elf, is_crypto=True, expected_insns=prof["expected_insns"])
        res, elapsed = rc.run_sim(vmem, MEM_SIZE, MAX_CYCLES, label=f"wolfboot/test:{pname}")
        print(f"--- wolfBoot security tests [{pname}] ({elapsed:.1f}s) ---")
        tests = rc.parse_test_lines(
            res.stdout, f"wolfboot/test:{pname}",
            expected_names=prof["expected_tests"],
        )
        for name, status in tests:
            print(f"TEST {name} {status}")
        total += len(tests)

    print(f"\nAll {total} wolfBoot security tests passed.")


def cmd_bench():
    ref_rows = []
    cry_rows = []
    size_elves = []

    for idx, prof in enumerate(PROFILES):
        pname = prof["name"]
        ref_elf, ref_vmem = build_variant(
            f"bench_{pname}_ref", HARNESS_DIR / "bench_wolfboot.c",
            REF_ARCH, False, prof["defines"],
        )
        cry_elf, cry_vmem = build_variant(
            f"bench_{pname}_crypto", HARNESS_DIR / "bench_wolfboot.c",
            CRYPTO_ARCH, True, prof["defines"],
            extra_defines=("-DWOLFBOOT_RV32_CRYPTO",),
        )
        rc.verify_elf_instructions(ref_elf, is_crypto=False)
        rc.verify_elf_instructions(cry_elf, is_crypto=True, expected_insns=prof["expected_insns"])
        size_elves.extend([ref_elf, cry_elf])

        ref_res, ref_s = rc.run_sim(ref_vmem, MEM_SIZE, MAX_CYCLES, label=f"wolfboot/{pname}-ref")
        cry_res, cry_s = rc.run_sim(cry_vmem, MEM_SIZE, MAX_CYCLES, label=f"wolfboot/{pname}-crypto")
        print(f"wolfBoot [{pname}]: ref {ref_s:.1f}s, crypto {cry_s:.1f}s")

        keys = rc.benchmark_keys(f"wolfboot-bench/{pname}")
        r_parsed = rc.parse_bench_lines(ref_res.stdout, f"wolfboot/{pname}-ref", expected_keys=keys)
        c_parsed = rc.parse_bench_lines(cry_res.stdout, f"wolfboot/{pname}-crypto", expected_keys=keys)
        rc.match_bench_rows(r_parsed, c_parsed, f"wolfboot/{pname}")
        if idx > 0:
            r_parsed = [r for r in r_parsed if r[0] != "overhead"]
            c_parsed = [c for c in c_parsed if c[0] != "overhead"]
        ref_rows.extend(r_parsed)
        cry_rows.extend(c_parsed)

    rc.print_comparison_table(
        "wolfBoot Secure Boot & Encrypted OTA Phases (RV32 Zkn)",
        ref_rows, cry_rows, name_width=22,
    )

    print("\n=== Simulator ELF Section Sizes (note: .rodata includes embedded test firmware images) ===")
    print(rc.run_cmd([f"{rc.cross_prefix()}size", *size_elves]).stdout.strip())
    rc.export_benchmark(
        "wolfboot-bench", ref_rows, cry_rows, elfs=size_elves,
        input_files=(HARNESS_DIR / "bench_wolfboot.c", *sorted(GEN_DIR.glob("boot_images_*.h"))),
        configuration=[REF_ARCH, CRYPTO_ARCH, MEM_SIZE, MAX_CYCLES, PROFILES],
    )


def main():
    parser = argparse.ArgumentParser(description="wolfBoot RV32 Zkn test & benchmark runner")
    parser.add_argument("mode", choices=("test", "bench"))
    args = parser.parse_args()
    ensure_prerequisites()
    if args.mode == "test":
        cmd_test()
    else:
        cmd_bench()


if __name__ == "__main__":
    main()
