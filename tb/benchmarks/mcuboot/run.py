#!/usr/bin/env python3

import argparse
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(ROOT / "tb/benchmarks/common"))

import runner_common as rc  # noqa: E402

MCUBOOT = HERE / "mcuboot"
BOOTUTIL = MCUBOOT / "boot/bootutil"
MBEDTLS = ROOT / "tb/benchmarks/mbedtls/mbedtls"
TF_PSA = MBEDTLS / "tf-psa-crypto"
MBEDTLS_CONFIG_DIR = ROOT / "tb/benchmarks/mbedtls/config"
MBEDTLS_CRYPTO_DIR = ROOT / "tb/benchmarks/mbedtls/crypto"
MBEDTLS_HARNESS_DIR = ROOT / "tb/benchmarks/mbedtls/harness"
SHARED_ZKN_DIR = ROOT / "tb/benchmarks/common/rv32_zkn"
COMMON_DIR = rc.ALGO_COMMON_DIR
CONFIG_DIR = HERE / "config"
HAL_DIR = HERE / "hal"
HARNESS_DIR = HERE / "harness"
BUILD = ROOT / "build/benchmarks/mcuboot"
GEN_DIR = BUILD / "gen"
TF_PSA_GEN_DIR = BUILD / "tf_psa_gen"

sys.path.insert(0, str(HARNESS_DIR))
import gen_mcuboot_images  # noqa: E402

REF_ARCH = "rv32im_zicsr"
CRYPTO_ARCH = "rv32im_zicsr_zbkb_zbkc_zbkx_zknd_zkne_zknh"

MEM_SIZE = 1572864
MAX_CYCLES = 400_000_000

REPLACED_BUILTIN_SRCS = {
    "aes.c", "gcm.c", "sha256.c", "sha512.c", "chacha20.c",
}
SKIP_CORE_SRCS = {
    "psa_its_file.c", "psa_crypto_storage.c",
}

BOOTUTIL_SRCS = [
    "bootutil_area.c",
    "bootutil_find_key.c",
    "bootutil_img_hash.c",
    "bootutil_img_security_cnt.c",
    "bootutil_loader.c",
    "bootutil_misc.c",
    "bootutil_public.c",
    "caps.c",
    "encrypted.c",
    "encrypted_psa.c",
    "fault_injection_hardening.c",
    "image_ecdsa.c",
    "image_rsa.c",
    "image_validate.c",
    "loader.c",
    "swap_misc.c",
    "swap_move.c",
    "swap_scratch.c",
    "tlv.c",
]

PROFILES = [
    {
        "name": "rsa2048_sha256_kw_swap",
        "defines": [
            "-DMCUBOOT_PROFILE_RSA2048_KW_SWAP",
            "-DMCUBOOT_SIGN_RSA",
            "-DMCUBOOT_SIGN_RSA_LEN=2048",
            "-DMCUBOOT_ENC_IMAGES",
            "-DMCUBOOT_ENCRYPT_KW",
            "-DMCUBOOT_SWAP_USING_MOVE",
            "-DMCUBOOT_HW_ROLLBACK_PROT",
        ],
        "expected_insns": ("aes32esmi", "aes32dsmi", "sha256sum0"),
        "expected_tests": (
            "cold-boot-rsa2048-valid",
            "cold-boot-payload-tamper",
            "cold-boot-prot-tlv-tamper",
            "cold-boot-rsa2048-badsig",
            "anti-rollback-downgrade-reject",
            "enc-key-tlv-corrupt-reject",
            "ota-swap-move-enc-upgrade",
            "ota-swap-move-enc-revert",
            "ota-swap-move-powerfail-recovery",
        ),
    },
    {
        "name": "rsa2048_sha256_kw_overwrite",
        "defines": [
            "-DMCUBOOT_PROFILE_RSA2048_KW_OVERWRITE",
            "-DMCUBOOT_SIGN_RSA",
            "-DMCUBOOT_SIGN_RSA_LEN=2048",
            "-DMCUBOOT_ENC_IMAGES",
            "-DMCUBOOT_ENCRYPT_KW",
            "-DMCUBOOT_OVERWRITE_ONLY",
        ],
        "expected_insns": ("aes32esmi", "aes32dsmi", "sha256sum0"),
        "expected_tests": (
            "ota-overwrite-rsa2048-aes128",
        ),
    },
    {
        "name": "ecdsa384_sha384_kw256_swap",
        "defines": [
            "-DMCUBOOT_PROFILE_EC384_KW256_SWAP",
            "-DMCUBOOT_SIGN_EC384",
            "-DMCUBOOT_ENC_IMAGES",
            "-DMCUBOOT_ENCRYPT_KW",
            "-DMCUBOOT_AES_256",
            "-DMCUBOOT_SWAP_USING_MOVE",
        ],
        "expected_insns": ("aes32esmi", "aes32dsmi", "sha512sum0r"),
        "expected_tests": (
            "ota-sha384-kw256-aes256-decrypt",
            "enc-kw256-corrupt-reject",
        ),
    },
    {
        "name": "ecdsa256_sha256_ecies_swap",
        "defines": [
            "-DMCUBOOT_PROFILE_EC256_ECIES_SWAP",
            "-DMCUBOOT_SIGN_EC256",
            "-DMCUBOOT_ENC_IMAGES",
            "-DMCUBOOT_ENCRYPT_EC256",
            "-DMCUBOOT_AES_256",
            "-DMCUBOOT_SWAP_USING_MOVE",
            "-DCONFIG_BOOT_ECDSA_PSA",
        ],
        "expected_insns": ("aes32esmi", "sha256sum0"),
        "expected_tests": (
            "cold-boot-ecdsa256-valid",
            "ota-ecies-p256-aes256-decrypt",
            "enc-ecies-mac-corrupt-reject",
        ),
    },
]


def ensure_prerequisites():
    rc.ensure_file(
        BOOTUTIL / "src/loader.c",
        "MCUboot submodule missing; run: git submodule update --init --recursive",
    )
    rc.ensure_file(
        TF_PSA / "include/psa/crypto.h",
        "Mbed TLS / TF-PSA-Crypto submodule missing; run: git submodule update --init --recursive",
    )
    rc.ensure_sim()


def collect_sources(is_crypto, harness_src, include_bench=False):
    extra_crypto = sorted(SHARED_ZKN_DIR.glob("*.c")) + sorted(MBEDTLS_CRYPTO_DIR.glob("*.c"))
    sources = rc.collect_tf_psa_sources(
        TF_PSA, TF_PSA_GEN_DIR, is_crypto,
        SKIP_CORE_SRCS, REPLACED_BUILTIN_SRCS, extra_crypto,
    )
    for src in BOOTUTIL_SRCS:
        sources.append(BOOTUTIL / "src" / src)

    sources.extend([
        HAL_DIR / "hal_flash_sim.c",
        HAL_DIR / "hal_keys_sim.c",
        harness_src,
    ])
    if include_bench:
        sources.append(COMMON_DIR / "bench.c")
    return sources


def compile_elf(name, arch, profile, is_crypto, harness_src, include_bench=False):
    dest = BUILD / name
    dest.mkdir(parents=True, exist_ok=True)
    elf, vmem = dest / "main.elf", dest / "main.vmem"
    sources = collect_sources(is_crypto, harness_src, include_bench=include_bench)
    cross = rc.cross_prefix()

    cmd = [
        cross + "gcc", f"-march={arch}", "-mabi=ilp32", "-mstrict-align", "-O2",
        "-ffreestanding", "-fno-pic", "-fno-pie", "-msmall-data-limit=0",
        "-ffunction-sections", "-fdata-sections",
        '-DMBEDTLS_CONFIG_FILE="bench_mbedtls_config.h"',
        '-DTF_PSA_CRYPTO_CONFIG_FILE="mcuboot_psa_config.h"',
        *profile["defines"],
        # Local config/ MUST precede upstream bootutil/include (for aes_kw.h override)
        f"-I{CONFIG_DIR}",
        f"-I{HAL_DIR}",
        f"-I{HARNESS_DIR}",
        f"-I{GEN_DIR}",
        f"-I{BOOTUTIL / 'include'}",
        f"-I{BOOTUTIL / 'src'}",
        f"-I{MBEDTLS_CONFIG_DIR}",
        f"-I{TF_PSA_GEN_DIR}",
        f"-I{MBEDTLS / 'include'}",
        f"-I{TF_PSA / 'include'}",
        f"-I{TF_PSA / 'core'}",
        f"-I{TF_PSA / 'drivers/builtin/include'}",
        f"-I{TF_PSA / 'drivers/builtin/src'}",
        f"-I{TF_PSA / 'drivers/pqcp/include'}",
        f"-I{TF_PSA / 'dispatch'}",
        f"-I{TF_PSA / 'extras'}",
        f"-I{TF_PSA / 'platform'}",
        f"-I{TF_PSA / 'utilities'}",
        f"-I{SHARED_ZKN_DIR}",
        f"-I{MBEDTLS_HARNESS_DIR}",
        f"-I{COMMON_DIR}",
        "-nostdlib", "-nostartfiles", "-static", "-Wl,--gc-sections",
        f"-Wl,--defsym=__memory_size={MEM_SIZE}",
        "-T", rc.LINKER_LD,
        rc.CRT0_SRC,
        *sources, "-lc", "-lgcc", "-o", elf,
    ]
    rc.run_cmd(cmd)
    rc.run_cmd([cross + "objcopy", "-O", "verilog", "--verilog-data-width=4", elf, vmem])
    return elf, vmem


def _run_test_profile(profile):
    pname = profile["name"]
    elf, vmem = compile_elf(
        f"test_{pname}", CRYPTO_ARCH, profile, True, HARNESS_DIR / "test_mcuboot.c",
    )
    rc.verify_elf_instructions(elf, is_crypto=True, expected_insns=profile["expected_insns"])
    res, _ = rc.run_sim(
        vmem, MEM_SIZE, MAX_CYCLES,
        label=f"mcuboot/test:{pname}", prefix="TEST ", progress_interval=15.0,
        timeout=None,
    )
    results = rc.parse_test_lines(
        res.stdout, f"mcuboot/test:{pname}",
        expected_names=profile["expected_tests"],
    )
    return pname, results


def run_tests():
    max_workers = min(len(PROFILES), os.cpu_count() or 4)
    with ThreadPoolExecutor(max_workers=max_workers) as pool:
        profile_outputs = list(pool.map(_run_test_profile, PROFILES))

    passed = 0
    for pname, results in profile_outputs:
        for tname, status in results:
            print(f"  [{pname}] {tname:<36} {status}")
            passed += 1

    print(f"\nMCUboot functional & security tests: {passed} passed, 0 failed")


def _run_bench_job(job):
    profile, is_crypto = job
    pname = profile["name"]
    variant = "crypto" if is_crypto else "ref"
    arch = CRYPTO_ARCH if is_crypto else REF_ARCH
    elf, vmem = compile_elf(
        f"bench_{pname}_{variant}", arch, profile, is_crypto,
        HARNESS_DIR / "bench_mcuboot.c", include_bench=True,
    )
    rc.verify_elf_instructions(
        elf, is_crypto=is_crypto,
        expected_insns=profile["expected_insns"] if is_crypto else (),
    )
    res, _ = rc.run_sim(
        vmem, MEM_SIZE, MAX_CYCLES,
        label=f"mcuboot/bench:{pname}:{variant}", prefix="BENCH ", progress_interval=15.0,
        timeout=None,
    )
    keys = rc.benchmark_keys(f"mcuboot-bench/{pname}")
    rows = rc.parse_bench_lines(res.stdout, f"mcuboot/bench:{pname}:{variant}", expected_keys=keys)
    return pname, is_crypto, [r for r in rows if r[0] != "overhead"], elf


def run_benchmarks():
    jobs = [(p, is_crypto) for p in PROFILES for is_crypto in (False, True)]
    max_workers = min(len(jobs), os.cpu_count() or 4)
    with ThreadPoolExecutor(max_workers=max_workers) as pool:
        completed = list(pool.map(_run_bench_job, jobs))

    by_profile = {}
    for pname, is_crypto, rows, elf in completed:
        by_profile.setdefault(pname, {})[is_crypto] = (rows, elf)

    all_ref = []
    all_cry = []
    size_rows = []
    size_elves = []
    for profile in PROFILES:
        pname = profile["name"]
        ref_rows, ref_elf = by_profile[pname][False]
        cry_rows, cry_elf = by_profile[pname][True]
        rc.match_bench_rows(ref_rows, cry_rows, f"mcuboot/{pname}")
        all_ref.extend(ref_rows)
        all_cry.extend(cry_rows)
        size_elves.extend((ref_elf, cry_elf))
        size_rows.append((pname, rc.elf_sections(ref_elf), rc.elf_sections(cry_elf)))

    rc.print_comparison_table(
        "MCUboot End-to-End boot_go & Crypto-Phase Benchmarks (RV32 Zkn)",
        all_ref, all_cry, name_width=30, bpc_digits=3,
    )

    print("\nSimulator ELF Section Sizes (bytes; .rodata includes embedded test images):")
    print(f"{'Profile':<30} | {'Ref .text':>9} {'Cry .text':>9} | {'Ref .rodata':>11} {'Cry .rodata':>11} | {'Ref .bss':>9} {'Cry .bss':>9}")
    print("-" * 102)
    for pname, rs, cs in size_rows:
        print(
            f"{pname:<30} | {rs['text']:>9} {cs['text']:>9} | "
            f"{rs['rodata']:>11} {cs['rodata']:>11} | {rs['bss']:>9} {cs['bss']:>9}"
        )

    rc.export_benchmark(
        "mcuboot-bench", all_ref, all_cry, elfs=size_elves,
        input_files=(HARNESS_DIR / "bench_mcuboot.c", *sorted(GEN_DIR.glob("mcuboot_*.h"))),
        configuration=[REF_ARCH, CRYPTO_ARCH, MEM_SIZE, MAX_CYCLES, PROFILES],
    )


def main():
    parser = argparse.ArgumentParser(description="MCUboot RV32 Zkn test & benchmark runner")
    parser.add_argument("mode", choices=("test", "bench"))
    args = parser.parse_args()

    ensure_prerequisites()
    rc.ensure_tf_psa_generated(TF_PSA_GEN_DIR, MBEDTLS, TF_PSA)
    gen_mcuboot_images.generate_all(GEN_DIR)

    if args.mode == "test":
        run_tests()
    else:
        run_benchmarks()


if __name__ == "__main__":
    main()
