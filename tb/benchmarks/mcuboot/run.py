#!/usr/bin/env python3

import argparse
from concurrent.futures import ThreadPoolExecutor
import os
import subprocess
import sys
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
MCUBOOT = HERE / "mcuboot"
BOOTUTIL = MCUBOOT / "boot/bootutil"
MBEDTLS = ROOT / "tb/benchmarks/mbedtls/mbedtls"
TF_PSA = MBEDTLS / "tf-psa-crypto"
MBEDTLS_CONFIG_DIR = ROOT / "tb/benchmarks/mbedtls/config"
MBEDTLS_CRYPTO_DIR = ROOT / "tb/benchmarks/mbedtls/crypto"
MBEDTLS_HARNESS_DIR = ROOT / "tb/benchmarks/mbedtls/harness"
SHARED_ZKN_DIR = ROOT / "tb/benchmarks/common/rv32_zkn"
COMMON_DIR = ROOT / "tb/benchmarks/algorithms/common"
CONFIG_DIR = HERE / "config"
HAL_DIR = HERE / "hal"
HARNESS_DIR = HERE / "harness"
BUILD = ROOT / "build/benchmarks/mcuboot"
GEN_DIR = BUILD / "gen"
TF_PSA_GEN_DIR = BUILD / "tf_psa_gen"
SIM = ROOT / "build/cv32e40x/Vcv32e40x_top"

sys.path.insert(0, str(HARNESS_DIR))
import gen_mcuboot_images  # noqa: E402

CROSS = os.getenv("CROSS_COMPILE", "riscv64-elf-")
REF_ARCH = "rv32im_zicsr"
CRYPTO_ARCH = "rv32im_zicsr_zbkb_zbkc_zbkx_zknd_zkne_zknh"

MEM_SIZE = 1572864
MAX_CYCLES = 400_000_000

RESULT_FORMAT = "{:<6} {:>10} {:>10} {:>5} {:>8} {:>8}"
COLUMNS = RESULT_FORMAT.format("Result", "Cycles", "Instr.", "CPI", "Cyc/B", "B/cyc")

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
    },
]


def run(command, check=True):
    result = subprocess.run(
        list(map(str, command)), cwd=ROOT, text=True,
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=300,
    )
    if check and result.returncode:
        raise RuntimeError(result.stdout)
    return result


def ensure_prerequisites():
    if not (BOOTUTIL / "src/loader.c").is_file():
        raise RuntimeError(
            "MCUboot submodule missing; run: git submodule update --init --recursive"
        )
    if not (TF_PSA / "include/psa/crypto.h").is_file():
        raise RuntimeError(
            "Mbed TLS / TF-PSA-Crypto submodule missing; run: git submodule update --init --recursive"
        )
    if not SIM.is_file():
        raise RuntimeError(
            f"Simulator missing ({SIM}); run: make cv32e40x-build"
        )


def ensure_tf_psa_generated():
    TF_PSA_GEN_DIR.mkdir(parents=True, exist_ok=True)
    if not (TF_PSA_GEN_DIR / "psa_crypto_driver_wrappers_no_static.c").is_file():
        run([
            sys.executable,
            TF_PSA / "scripts/generate_driver_wrappers.py",
            TF_PSA_GEN_DIR,
        ])
    if not (TF_PSA_GEN_DIR / "tf_psa_crypto_config_check_final.h").is_file():
        run([
            sys.executable,
            TF_PSA / "scripts/generate_config_checks.py",
            TF_PSA_GEN_DIR,
        ])
    if not (TF_PSA_GEN_DIR / "mbedtls_config_check_final.h").is_file():
        run([
            sys.executable,
            MBEDTLS / "scripts/generate_config_checks.py",
            TF_PSA_GEN_DIR,
        ])


def collect_sources(is_crypto, harness_src, include_bench=False):
    sources = []

    for p in sorted((TF_PSA / "core").glob("*.c")):
        if p.name not in SKIP_CORE_SRCS:
            sources.append(p)
    sources.append(TF_PSA_GEN_DIR / "psa_crypto_driver_wrappers_no_static.c")

    for subdir in ("platform", "utilities", "extras", "dispatch"):
        d = TF_PSA / subdir
        if d.is_dir():
            sources.extend(sorted(d.glob("*.c")))

    for p in sorted((TF_PSA / "drivers/builtin/src").glob("*.c")):
        if is_crypto and p.name in REPLACED_BUILTIN_SRCS:
            continue
        sources.append(p)

    if is_crypto:
        sources.extend(sorted(SHARED_ZKN_DIR.glob("*.c")))
        sources.extend(sorted(MBEDTLS_CRYPTO_DIR.glob("*.c")))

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

    cmd = [
        CROSS + "gcc", f"-march={arch}", "-mabi=ilp32", "-mstrict-align", "-O2",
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
        "-T", ROOT / "sim_model/linker.ld",
        ROOT / "sim_model/crt0.S",
        *sources, "-lc", "-lgcc", "-o", elf,
    ]
    run(cmd)
    run([CROSS + "objcopy", "-O", "verilog", "--verilog-data-width=4", elf, vmem])
    return elf, vmem


def simulate(vmem, label, prefix):
    output = []
    errors = []
    started = time.monotonic()
    completed = 0
    print(f"Running {label}...", file=sys.stderr, flush=True)

    def read_output(process):
        nonlocal completed
        try:
            for line in process.stdout:
                output.append(line)
                if line.startswith(prefix):
                    completed += 1
        except Exception as error:
            errors.append(error)
            process.kill()

    command = [SIM, "0", vmem, str(MEM_SIZE), str(MAX_CYCLES)]
    with subprocess.Popen(list(map(str, command)), cwd=ROOT, text=True,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT) as process:
        reader = threading.Thread(target=read_output, args=(process,))
        reader.start()
        while reader.is_alive():
            reader.join(timeout=15.0)
            if reader.is_alive():
                elapsed = time.monotonic() - started
                print(f"  {label}: running ({elapsed:.0f}s, {completed} done)",
                      file=sys.stderr, flush=True)
        returncode = process.wait()

    if errors:
        raise errors[0]
    joined = "".join(output)
    if returncode != 0:
        raise RuntimeError(f"{label} failed with exit code {returncode}:\n{joined}")
    return joined


def check_instructions(elf, expected_insns, is_crypto):
    disasm = run([CROSS + "objdump", "-d", elf]).stdout
    if is_crypto:
        missing = [i for i in expected_insns if i not in disasm]
        if missing:
            raise RuntimeError(f"Missing expected RV32 crypto instructions in {elf}: {missing}")
    else:
        forbidden = ("aes32esmi", "aes32esi", "aes32dsmi", "aes32dsi",
                     "sha256sum0", "sha512sum0r")
        found = [i for i in forbidden if i in disasm]
        if found:
            raise RuntimeError(f"Reference ELF {elf} unexpectedly contains crypto insns: {found}")


def elf_sizes(elf):
    out = run([CROSS + "size", "-A", elf]).stdout
    secs = {}
    for line in out.splitlines():
        parts = line.split()
        if len(parts) >= 2 and parts[0].startswith("."):
            try:
                secs[parts[0]] = int(parts[1])
            except ValueError:
                pass
    return {
        "text": secs.get(".text", 0),
        "rodata": secs.get(".rodata", 0),
        "data": secs.get(".data", 0),
        "bss": secs.get(".bss", 0),
    }


def parse_bench_rows(text):
    rows = []
    for line in text.splitlines():
        if not line.startswith("BENCH "):
            continue
        _, name, bytes_h, cyc_h, ins_h, status = line.split()
        if status != "PASS":
            raise RuntimeError(f"Benchmark {name} reported {status}")
        rows.append((name, int(bytes_h, 16), int(cyc_h, 16), int(ins_h, 16), status))
    if not rows:
        raise RuntimeError("No BENCH rows parsed from simulator output")
    return rows


def fmt_result(status, bytes_n, cycles, instr):
    cpi = cycles / instr if instr else 0.0
    if bytes_n > 0:
        cpb = f"{cycles / bytes_n:8.2f}"
        bpc = f"{bytes_n / cycles:8.3f}"
    else:
        cpb = f"{'-':>8}"
        bpc = f"{'-':>8}"
    return RESULT_FORMAT.format(status, cycles, instr, f"{cpi:5.2f}", cpb, bpc)


def _run_test_profile(profile):
    pname = profile["name"]
    elf, vmem = compile_elf(
        f"test_{pname}", CRYPTO_ARCH, profile, True, HARNESS_DIR / "test_mcuboot.c",
    )
    check_instructions(elf, profile["expected_insns"], True)
    out = simulate(vmem, f"test:{pname}", "TEST ")
    results = []
    for line in out.splitlines():
        if line.startswith("TEST "):
            parts = line.strip().split()
            if len(parts) == 3:
                results.append((parts[1], parts[2]))
    return pname, results


def run_tests():
    max_workers = min(len(PROFILES), os.cpu_count() or 4)
    with ThreadPoolExecutor(max_workers=max_workers) as pool:
        profile_outputs = list(pool.map(_run_test_profile, PROFILES))

    passed = 0
    failed = 0
    for pname, results in profile_outputs:
        for tname, status in results:
            print(f"  [{pname}] {tname:<36} {status}")
            if status == "PASS":
                passed += 1
            else:
                failed += 1

    print(f"\nMCUboot functional & security tests: {passed} passed, {failed} failed")
    if failed or passed == 0:
        sys.exit(1)


def _run_bench_job(job):
    profile, is_crypto = job
    pname = profile["name"]
    variant = "crypto" if is_crypto else "ref"
    arch = CRYPTO_ARCH if is_crypto else REF_ARCH
    elf, vmem = compile_elf(
        f"bench_{pname}_{variant}", arch, profile, is_crypto,
        HARNESS_DIR / "bench_mcuboot.c", include_bench=True,
    )
    check_instructions(elf, profile["expected_insns"], is_crypto)
    out = simulate(vmem, f"bench:{pname}:{variant}", "BENCH ")
    rows = [r for r in parse_bench_rows(out) if r[0] != "overhead"]
    return pname, is_crypto, rows, elf_sizes(elf)


def run_benchmarks():
    jobs = [(p, is_crypto) for p in PROFILES for is_crypto in (False, True)]
    max_workers = min(len(jobs), os.cpu_count() or 4)
    with ThreadPoolExecutor(max_workers=max_workers) as pool:
        completed = list(pool.map(_run_bench_job, jobs))

    by_profile = {}
    for pname, is_crypto, rows, sizes in completed:
        by_profile.setdefault(pname, {})[is_crypto] = (rows, sizes)

    all_rows = []
    size_rows = []
    for profile in PROFILES:
        pname = profile["name"]
        ref_rows, ref_sizes = by_profile[pname][False]
        cry_rows, cry_sizes = by_profile[pname][True]
        if [r[0] for r in ref_rows] != [r[0] for r in cry_rows]:
            raise RuntimeError(f"Mismatched benchmark cases for {pname}")
        for r, c in zip(ref_rows, cry_rows):
            all_rows.append((r, c))
        size_rows.append((pname, ref_sizes, cry_sizes))

    hdr = f"{'Workload':<30} | {'Reference (' + COLUMNS + ')':<51} | {'Crypto (' + COLUMNS + ')':<51} | {'Speedup':>7}"
    print("\n" + hdr)
    print("-" * len(hdr))
    for r, c in all_rows:
        name, r_b, r_cyc, r_ins, r_st = r
        _, c_b, c_cyc, c_ins, c_st = c
        speedup = r_cyc / c_cyc if c_cyc else 0.0
        print(
            f"{name:<30} | {fmt_result(r_st, r_b, r_cyc, r_ins):<51} | "
            f"{fmt_result(c_st, c_b, c_cyc, c_ins):<51} | {speedup:6.2f}x"
        )

    print("\nELF Section Sizes (bytes):")
    print(f"{'Profile':<30} | {'Ref .text':>9} {'Cry .text':>9} | {'Ref .rodata':>11} {'Cry .rodata':>11} | {'Ref .bss':>9} {'Cry .bss':>9}")
    print("-" * 102)
    for pname, rs, cs in size_rows:
        print(
            f"{pname:<30} | {rs['text']:>9} {cs['text']:>9} | "
            f"{rs['rodata']:>11} {cs['rodata']:>11} | {rs['bss']:>9} {cs['bss']:>9}"
        )


def main():
    parser = argparse.ArgumentParser(description="MCUboot RV32 Zkn test & benchmark runner")
    parser.add_argument("mode", choices=("test", "bench"))
    args = parser.parse_args()

    ensure_prerequisites()
    ensure_tf_psa_generated()
    gen_mcuboot_images.generate_all(GEN_DIR)

    if args.mode == "test":
        run_tests()
    else:
        run_benchmarks()


if __name__ == "__main__":
    main()
