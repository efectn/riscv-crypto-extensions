#!/usr/bin/env python3

import argparse
import os
import subprocess
import sys
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
WOLFBOOT = HERE / "wolfboot"
WOLFSSL = ROOT / "tb/benchmarks/wolfssl/wolfssl"
WOLFSSL_INC_DIR = ROOT / "tb/benchmarks/wolfssl/include"
WOLFSSL_CRYPTO_DIR = ROOT / "tb/benchmarks/wolfssl/crypto"
WOLFSSL_HARNESS_DIR = ROOT / "tb/benchmarks/wolfssl/harness"
SHARED_ZKN_DIR = ROOT / "tb/benchmarks/common/rv32_zkn"
SHARED_ZKS_DIR = ROOT / "tb/benchmarks/common/rv32_zks"
COMMON_DIR = ROOT / "tb/benchmarks/algorithms/common"
CONFIG_DIR = HERE / "config"
HAL_DIR = HERE / "hal"
HARNESS_DIR = HERE / "harness"
BUILD = ROOT / "build/benchmarks/wolfboot"
GEN_DIR = BUILD / "gen"
SIM = ROOT / "build/cv32e40x/Vcv32e40x_top"

sys.path.insert(0, str(HARNESS_DIR))
import gen_boot_images  # noqa: E402

CROSS = os.getenv("CROSS_COMPILE", "riscv64-elf-")
REF_ARCH = "rv32im_zicsr"
CRYPTO_ARCH = "rv32im_zicsr_zbkb_zbkc_zbkx_zknd_zkne_zknh_zksed_zksh"

MEM_SIZE = 1048576
MAX_CYCLES = 200_000_000

RESULT_FORMAT = "{:<6} {:>8} {:>8} {:>5} {:>8} {:>8}"
COLUMNS = RESULT_FORMAT.format("Result", "Cycles", "Instr.", "CPI", "Cyc/B", "B/cyc")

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
    if not (WOLFBOOT / "src/image.c").is_file():
        raise RuntimeError(
            "wolfBoot submodule missing; run: git submodule update --init --recursive"
        )
    if not (WOLFSSL / "wolfssl/ssl.h").is_file():
        raise RuntimeError(
            "wolfSSL submodule missing; run: git submodule update --init --recursive"
        )
    if not SIM.is_file():
        raise RuntimeError(
            f"Simulator missing ({SIM}); run: make cv32e40x-build"
        )
    gen_boot_images.generate()


def collect_sources(is_crypto):
    sources = [WOLFBOOT / "src" / name for name in WOLFBOOT_SRCS]
    sources.append(HAL_DIR / "hal_rv32_sim.c")
    sources.extend(WOLFSSL / "wolfcrypt/src" / name for name in WOLFCRYPT_SRCS)
    sources.append(WOLFSSL_CRYPTO_DIR / "sm3_wolfcrypt.c")
    sources.append(WOLFSSL_CRYPTO_DIR / "sm4_wolfcrypt.c")

    if is_crypto:
        sources.extend(sorted(SHARED_ZKN_DIR.glob("*.c")))
        sources.extend(sorted(SHARED_ZKS_DIR.glob("*.c")))
        sources.append(WOLFSSL_CRYPTO_DIR / "wolfcrypt_rv32_cb.c")

    return sources


def build_variant(tag, harness_c, arch, is_crypto, profile_defines, extra_defines=()):
    out = BUILD / tag
    obj_dir = out / "obj"
    obj_dir.mkdir(parents=True, exist_ok=True)
    elf = out / "main.elf"
    vmem = out / "main.vmem"

    cc = f"{CROSS}gcc"
    common_flags = [
        f"-march={arch}", "-mabi=ilp32", "-mstrict-align", "-O2",
        "-ffreestanding", "-fno-pic", "-fno-pie", "-msmall-data-limit=0",
        "-ffunction-sections", "-fdata-sections",
        "-DWOLFSSL_USER_SETTINGS",
        "-Wno-unused-function", "-Wno-unused-variable", "-Wno-maybe-uninitialized",
        "-Wno-unused-but-set-variable",
        f"-I{CONFIG_DIR}",
        f"-I{GEN_DIR}",
        f"-I{HAL_DIR}",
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

    objs = []
    crt0_obj = obj_dir / "crt0.o"
    objs.append(crt0_obj)

    tasks = []
    if not crt0_obj.is_file() or crt0_obj.stat().st_mtime < (ROOT / "sim_model/crt0.S").stat().st_mtime:
        tasks.append(([cc, *common_flags, "-c", ROOT / "sim_model/crt0.S", "-o", crt0_obj], crt0_obj))

    cfg_mtime = max(
        (CONFIG_DIR / "user_settings.h").stat().st_mtime,
        (CONFIG_DIR / "target.h").stat().st_mtime,
        (HAL_DIR / "hal_rv32_sim.h").stat().st_mtime,
        (HARNESS_DIR / "wolfboot_harness.h").stat().st_mtime,
        (GEN_DIR / "boot_images_gen.h").stat().st_mtime,
    )
    for src in sources:
        rel = src.relative_to(ROOT)
        obj_name = str(rel).replace("/", "__") + ".o"
        obj = obj_dir / obj_name
        objs.append(obj)
        if not obj.is_file() or obj.stat().st_mtime < max(src.stat().st_mtime, cfg_mtime):
            tasks.append(([cc, *common_flags, "-c", src, "-o", obj], obj))

    if tasks:
        errors = []
        sem = threading.Semaphore(max(1, os.cpu_count() or 4))

        def worker(cmd):
            with sem:
                res = run(cmd, check=False)
                if res.returncode:
                    errors.append(res.stdout)

        threads = [threading.Thread(target=worker, args=(cmd,)) for cmd, _ in tasks]
        for t in threads:
            t.start()
        for t in threads:
            t.join()
        if errors:
            raise RuntimeError(errors[0])

    run([
        cc, f"-march={arch}", "-mabi=ilp32",
        "-nostdlib", "-nostartfiles", "-static", "-Wl,--gc-sections",
        f"-Wl,--defsym=__memory_size={MEM_SIZE}",
        "-T", ROOT / "sim_model/linker.ld",
        *objs, "-lc", "-lgcc", "-o", elf,
    ])
    run([f"{CROSS}objcopy", "-O", "verilog", "--verilog-data-width=4", elf, vmem])
    return elf, vmem


def run_sim(vmem):
    t0 = time.monotonic()
    res = subprocess.run(
        [str(SIM), "0", str(vmem), str(MEM_SIZE), str(MAX_CYCLES)],
        cwd=ROOT, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
        timeout=600,
    )
    elapsed = time.monotonic() - t0
    if res.returncode != 0:
        raise RuntimeError(f"Simulator exited with {res.returncode} ({elapsed:.1f}s):\n{res.stdout}")
    return res.stdout, elapsed


def verify_instructions(elf, is_crypto, expected_insns):
    dis = run([f"{CROSS}objdump", "-d", elf]).stdout
    crypto_mnemonics = [
        "aes32esi", "aes32esmi", "aes32dsi", "aes32dsmi",
        "sha256sig0", "sha256sum0", "sha512sig0l", "sha512sum0r",
        "clmul", "rol", "ror", "rori", "sm3p0", "sm4ed", "sm4ks",
    ]
    found = [m for m in crypto_mnemonics if f"\t{m}\t" in dis or f" {m}\t" in dis]
    if not is_crypto and found:
        raise RuntimeError(f"Reference ELF {elf} unexpectedly contains crypto instructions: {found}")
    if is_crypto:
        missing = [m for m in expected_insns if m not in found]
        if missing:
            raise RuntimeError(
                f"Crypto ELF {elf} missing expected instructions: {missing} (found: {found})"
            )


def parse_bench(output):
    rows = []
    for line in output.splitlines():
        parts = line.split()
        if len(parts) == 6 and parts[0] == "BENCH":
            rows.append((
                parts[1],
                int(parts[2], 16),
                int(parts[3], 16),
                int(parts[4], 16),
                parts[5],
            ))
    return rows


def fmt_result(status, nbytes, cycles, instrs):
    cpi = cycles / instrs if instrs else 0.0
    if nbytes > 0:
        cpb = f"{cycles / nbytes:8.2f}"
        bpc = f"{nbytes / cycles:8.4f}" if cycles else f"{0.0:8.4f}"
    else:
        cpb = f"{'-':>8}"
        bpc = f"{'-':>8}"
    return RESULT_FORMAT.format(status, cycles, instrs, f"{cpi:5.2f}", cpb, bpc)


def print_table(title, ref_rows, cry_rows):
    print(f"\n=== {title} ===")
    print(f"{'Test':<22} {'Bytes':>6} | {'Reference: ' + COLUMNS:<48} | {'Crypto: ' + COLUMNS:<48} | {'Speedup':>7}")
    print("-" * 141)
    if len(ref_rows) != len(cry_rows):
        raise RuntimeError(f"Row count mismatch: ref={len(ref_rows)} crypto={len(cry_rows)}")
    failed = False
    for r, c in zip(ref_rows, cry_rows):
        if r[0] != c[0] or r[1] != c[1]:
            raise RuntimeError(f"Row mismatch: {r} vs {c}")
        name, nbytes = r[0], r[1]
        if r[4] != "PASS" or c[4] != "PASS" or r[2] == 0 or c[2] == 0:
            failed = True
        sp = (r[2] / c[2]) if c[2] else 0.0
        print(f"{name:<22} {nbytes:>6} | {fmt_result(r[4], nbytes, r[2], r[3])} | {fmt_result(c[4], nbytes, c[2], c[3])} | {sp:6.2f}x")
    if failed:
        raise RuntimeError(f"{title}: one or more benchmark rows failed")


def cmd_test():
    all_tests = []
    for prof in PROFILES:
        tag = f"test_{prof['name']}"
        elf, vmem = build_variant(
            tag, HARNESS_DIR / "test_wolfboot.c", CRYPTO_ARCH, True,
            prof["defines"], extra_defines=("-DWOLFBOOT_RV32_TEST",),
        )
        verify_instructions(elf, True, prof["expected_insns"])
        out, elapsed = run_sim(vmem)
        print(f"--- wolfBoot security tests [{prof['name']}] ({elapsed:.1f}s) ---")
        for line in out.splitlines():
            if line.startswith("TEST "):
                print(line)
                all_tests.append(line)

    if len(all_tests) < 8:
        raise RuntimeError(f"Expected at least 8 TEST rows, got {len(all_tests)}")
    if any(not line.endswith(" PASS") for line in all_tests):
        raise RuntimeError("One or more wolfBoot functional security tests failed")
    print(f"\nAll {len(all_tests)} wolfBoot security tests passed.")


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
        verify_instructions(ref_elf, False, ())
        verify_instructions(cry_elf, True, prof["expected_insns"])
        size_elves.extend([ref_elf, cry_elf])

        print(f"Running wolfBoot [{pname}] reference...")
        ref_out, ref_s = run_sim(ref_vmem)
        print(f"  done in {ref_s:.1f}s")

        print(f"Running wolfBoot [{pname}] crypto...")
        cry_out, cry_s = run_sim(cry_vmem)
        print(f"  done in {cry_s:.1f}s")

        r_parsed = parse_bench(ref_out)
        c_parsed = parse_bench(cry_out)
        if idx > 0:
            # Keep only the first profile's overhead row
            r_parsed = [r for r in r_parsed if r[0] != "overhead"]
            c_parsed = [c for c in c_parsed if c[0] != "overhead"]
        ref_rows.extend(r_parsed)
        cry_rows.extend(c_parsed)

    print_table("wolfBoot Secure Boot & Encrypted OTA Benchmarks (RV32 Zkn)", ref_rows, cry_rows)

    print("\n=== ELF Section Sizes (Bootloader Flash Footprint) ===")
    print(run([f"{CROSS}size", *size_elves]).stdout.strip())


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
