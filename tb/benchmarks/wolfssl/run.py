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
WOLFSSL = HERE / "wolfssl"
CONFIG_DIR = HERE / "config"
OVERRIDE_INC_DIR = HERE / "include"
CRYPTO_DIR = HERE / "crypto"
SHARED_ZKN_DIR = ROOT / "tb/benchmarks/common/rv32_zkn"
SHARED_ZKS_DIR = ROOT / "tb/benchmarks/common/rv32_zks"
HARNESS_DIR = HERE / "harness"
BEARSSL_HARNESS_DIR = ROOT / "tb/benchmarks/bearssl/harness"
COMMON_DIR = ROOT / "tb/benchmarks/algorithms/common"
BUILD = ROOT / "build/benchmarks/wolfssl"
SIM = ROOT / "build/cv32e40x/Vcv32e40x_top"

CROSS = os.getenv("CROSS_COMPILE", "riscv64-elf-")
REF_ARCH = "rv32im_zicsr"
CRYPTO_ARCH = "rv32im_zicsr_zbkb_zbkc_zbkx_zknd_zkne_zknh_zksed_zksh"

MEM_SIZE = 524288
TLS_MEM_SIZE = 1572864
MAX_CYCLES = 100_000_000
TLS_MAX_CYCLES = 500_000_000

RESULT_FORMAT = "{:<6} {:>8} {:>8} {:>5} {:>8} {:>8}"
COLUMNS = RESULT_FORMAT.format("Result", "Cycles", "Instr.", "CPI", "Cyc/B", "B/cyc")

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


def run(command, check=True):
    result = subprocess.run(
        list(map(str, command)), cwd=ROOT, text=True,
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=300,
    )
    if check and result.returncode:
        raise RuntimeError(result.stdout)
    return result


def ensure_prerequisites():
    if not (WOLFSSL / "wolfssl/ssl.h").is_file():
        raise RuntimeError(
            "wolfSSL submodule missing; run: git submodule update --init --recursive"
        )
    if not SIM.is_file():
        raise RuntimeError(
            f"Simulator missing ({SIM}); run: make cv32e40x-build"
        )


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
        f"-I{CONFIG_DIR}",
        f"-I{OVERRIDE_INC_DIR}",
        f"-I{WOLFSSL}",
        f"-I{CRYPTO_DIR}",
        f"-I{SHARED_ZKN_DIR}",
        f"-I{SHARED_ZKS_DIR}",
        f"-I{HARNESS_DIR}",
        f"-I{BEARSSL_HARNESS_DIR}",
        f"-I{COMMON_DIR}",
    ] + list(extra_defines)

    sources = collect_sources(is_crypto, include_tls) + [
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
        (CRYPTO_DIR / "wolfcrypt_rv32_cb.h").stat().st_mtime,
    )
    for src in sources:
        rel = src.relative_to(ROOT)
        obj_name = str(rel).replace("/", "__") + ".o"
        obj = obj_dir / obj_name
        objs.append(obj)
        if not obj.is_file() or obj.stat().st_mtime < max(src.stat().st_mtime, cfg_mtime):
            tasks.append(([cc, *common_flags, "-c", src, "-o", obj], obj))

    # Compile in parallel for fast rebuilds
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
        f"-Wl,--defsym=__memory_size={mem_size}",
        "-T", ROOT / "sim_model/linker.ld",
        *objs, "-lc", "-lgcc", "-o", elf,
    ])
    run([f"{CROSS}objcopy", "-O", "verilog", "--verilog-data-width=4", elf, vmem])
    return elf, vmem


def run_sim(vmem, mem_size, max_cycles):
    t0 = time.monotonic()
    res = subprocess.run(
        [str(SIM), "0", str(vmem), str(mem_size), str(max_cycles)],
        cwd=ROOT, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
        timeout=600,
    )
    elapsed = time.monotonic() - t0
    if res.returncode != 0:
        raise RuntimeError(f"Simulator exited with {res.returncode} ({elapsed:.1f}s):\n{res.stdout}")
    return res.stdout, elapsed


def verify_instructions(elf, is_crypto):
    dis = run([f"{CROSS}objdump", "-d", elf]).stdout
    crypto_mnemonics = [
        "aes32esi", "aes32esmi", "aes32dsi", "aes32dsmi",
        "sha256sig0", "sha256sum0", "sha512sig0l", "sha512sum0r",
        "clmul", "sm3p0", "sm4ed", "sm4ks",
    ]
    found = [m for m in crypto_mnemonics if f"\t{m}\t" in dis or f" {m}\t" in dis]
    if not is_crypto and found:
        raise RuntimeError(f"Reference ELF unexpectedly contains crypto instructions: {found}")
    if is_crypto:
        missing = [m for m in ("aes32esmi", "sha256sum0", "clmul", "sm3p0", "sm4ed") if m not in found]
        if missing:
            raise RuntimeError(f"Crypto ELF missing expected instructions: {missing} (found: {found})")


def parse_bench(output):
    rows = []
    for line in output.splitlines():
        parts = line.split()
        if len(parts) == 6 and parts[0] == "BENCH":
            name = parts[1]
            nbytes = int(parts[2], 16)
            cycles = int(parts[3], 16)
            instrs = int(parts[4], 16)
            status = parts[5]
            rows.append((name, nbytes, cycles, instrs, status))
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
    print(f"{'Test':<20} {'Bytes':>6} | {'Reference: ' + COLUMNS:<48} | {'Crypto: ' + COLUMNS:<48} | {'Speedup':>7}")
    print("-" * 139)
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
        print(f"{name:<20} {nbytes:>6} | {fmt_result(r[4], nbytes, r[2], r[3])} | {fmt_result(c[4], nbytes, c[2], c[3])} | {sp:6.2f}x")
    if failed:
        raise RuntimeError(f"{title}: one or more benchmark rows failed")


def print_sizes(ref_elf, cry_elf):
    print("\n=== ELF Section Sizes ===")
    print(run([f"{CROSS}size", ref_elf, cry_elf]).stdout.strip())


def cmd_test():
    elf, vmem = build_variant(
        "test", HARNESS_DIR / "test_wolfcrypt.c", CRYPTO_ARCH, MEM_SIZE,
        is_crypto=True, include_tls=False, extra_defines=("-DWOLFSSL_RV32_TEST",),
    )
    verify_instructions(elf, is_crypto=True)
    out, elapsed = run_sim(vmem, MEM_SIZE, MAX_CYCLES)
    print(out.strip())
    tests = [line.split() for line in out.splitlines() if line.startswith("TEST ")]
    if not tests:
        raise RuntimeError("No TEST lines emitted")
    bad = [t for t in tests if len(t) != 3 or t[2] != "PASS"]
    print(f"\nwolfCrypt functional tests: {len(tests) - len(bad)}/{len(tests)} passed ({elapsed:.1f}s)")
    if bad:
        raise RuntimeError(f"Failed tests: {bad}")


def cmd_compare(mode, harness_name, title, include_tls, mem_size, max_cycles,
                check_sm=True, extra_defines=()):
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
    verify_instructions(ref_elf, is_crypto=False)
    if check_sm:
        verify_instructions(cry_elf, is_crypto=True)

    ref_out, t_ref = run_sim(ref_vmem, mem_size, max_cycles)
    cry_out, t_cry = run_sim(cry_vmem, mem_size, max_cycles)

    ref_rows = parse_bench(ref_out)
    cry_rows = parse_bench(cry_out)
    if not ref_rows or not cry_rows:
        raise RuntimeError(f"Missing BENCH output.\nREF:\n{ref_out}\nCRYPTO:\n{cry_out}")

    print_table(f"{title} (ref {t_ref:.1f}s, crypto {t_cry:.1f}s)", ref_rows, cry_rows)
    print_sizes(ref_elf, cry_elf)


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
        cmd_compare("tls", "bench_wolfssl_tls.c", "wolfSSL TLS 1.2 / TLS 1.3 Loopback",
                    include_tls=True, mem_size=TLS_MEM_SIZE, max_cycles=TLS_MAX_CYCLES)
    elif args.mode == "tls-ecdsa":
        cmd_compare("tls_ecdsa", "bench_wolfssl_tls.c", "wolfSSL TLS 1.2 / TLS 1.3 + ECDSA Loopback",
                    include_tls=True, mem_size=TLS_MEM_SIZE, max_cycles=TLS_MAX_CYCLES,
                    extra_defines=("-DWOLFSSL_TLS_INCLUDE_ECDSA",))
    elif args.mode == "dtls":
        cmd_compare("dtls", "bench_wolfssl_dtls.c", "wolfSSL DTLS 1.3 Loopback",
                    include_tls=True, mem_size=TLS_MEM_SIZE, max_cycles=TLS_MAX_CYCLES,
                    check_sm=False)


if __name__ == "__main__":
    main()
