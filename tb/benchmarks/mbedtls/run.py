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
MBEDTLS = HERE / "mbedtls"
TF_PSA = MBEDTLS / "tf-psa-crypto"
CONFIG_DIR = HERE / "config"
CRYPTO_DIR = HERE / "crypto"
SHARED_CRYPTO_DIR = ROOT / "tb/benchmarks/common/rv32_zkn"
HARNESS_DIR = HERE / "harness"
BEARSSL_HARNESS_DIR = ROOT / "tb/benchmarks/bearssl/harness"
COMMON_DIR = ROOT / "tb/benchmarks/algorithms/common"
BUILD = ROOT / "build/benchmarks/mbedtls"
GEN_DIR = BUILD / "gen"
SIM = ROOT / "build/cv32e40x/Vcv32e40x_top"

CROSS = os.getenv("CROSS_COMPILE", "riscv64-elf-")
REF_ARCH = "rv32im_zicsr"
CRYPTO_ARCH = "rv32im_zicsr_zbkb_zbkc_zbkx_zknd_zkne_zknh"
MEM_SIZE = 524288
TLS_MEM_SIZE = 786432
MAX_CYCLES = 100_000_000
TLS_MAX_CYCLES = 200_000_000

RESULT_FORMAT = "{:<6} {:>8} {:>8} {:>5} {:>8} {:>8}"
COLUMNS = RESULT_FORMAT.format("Result", "Cycles", "Instr.", "CPI", "Cyc/B", "B/cyc")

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


def run(command, check=True):
    result = subprocess.run(
        list(map(str, command)), cwd=ROOT, text=True,
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=300,
    )
    if check and result.returncode:
        raise RuntimeError(result.stdout)
    return result


def ensure_prerequisites():
    if not (TF_PSA / "include/psa/crypto.h").is_file():
        raise RuntimeError(
            "Mbed TLS / TF-PSA-Crypto submodule missing; run: git submodule update --init --recursive"
        )
    if not SIM.is_file():
        raise RuntimeError(
            f"Simulator missing ({SIM}); run: make cv32e40x-build"
        )


def ensure_generated_files():
    GEN_DIR.mkdir(parents=True, exist_ok=True)
    if not (GEN_DIR / "psa_crypto_driver_wrappers_no_static.c").is_file():
        run([
            sys.executable,
            TF_PSA / "scripts/generate_driver_wrappers.py",
            GEN_DIR,
        ])
    if not (GEN_DIR / "tf_psa_crypto_config_check_final.h").is_file():
        run([
            sys.executable,
            TF_PSA / "scripts/generate_config_checks.py",
            GEN_DIR,
        ])
    if not (GEN_DIR / "mbedtls_config_check_final.h").is_file():
        run([
            sys.executable,
            MBEDTLS / "scripts/generate_config_checks.py",
            GEN_DIR,
        ])


def collect_sources(is_crypto, include_tls=False):
    sources = []

    for p in sorted((TF_PSA / "core").glob("*.c")):
        if p.name not in SKIP_CORE_SRCS:
            sources.append(p)
    sources.append(GEN_DIR / "psa_crypto_driver_wrappers_no_static.c")

    for subdir in ("platform", "utilities", "extras", "dispatch"):
        d = TF_PSA / subdir
        if d.is_dir():
            sources.extend(sorted(d.glob("*.c")))

    for p in sorted((TF_PSA / "drivers/builtin/src").glob("*.c")):
        if is_crypto and p.name in REPLACED_BUILTIN_SRCS:
            continue
        sources.append(p)

    if is_crypto:
        sources.extend(RV32ZKN_SRCS)

    if include_tls:
        for p in sorted((MBEDTLS / "library").glob("*.c")):
            if p.name not in SKIP_LIB_SRCS:
                sources.append(p)

    return sources


def compile_elf(name, arch, sources, mem_size=MEM_SIZE):
    dest = BUILD / name
    dest.mkdir(parents=True, exist_ok=True)
    elf, vmem = dest / "main.elf", dest / "main.vmem"
    cmd = [
        CROSS + "gcc", f"-march={arch}", "-mabi=ilp32", "-mstrict-align", "-O2",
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
        f"-I{HARNESS_DIR}",
        f"-I{BEARSSL_HARNESS_DIR}",
        f"-I{COMMON_DIR}",
        "-nostdlib", "-nostartfiles", "-static", "-Wl,--gc-sections",
        f"-Wl,--defsym=__memory_size={mem_size}",
        "-T", ROOT / "sim_model/linker.ld",
        ROOT / "sim_model/crt0.S",
        *sources, "-lc", "-lgcc", "-o", elf,
    ]
    run(cmd)
    run([CROSS + "objcopy", "-O", "verilog", "--verilog-data-width=4", elf, vmem])
    return elf, vmem


def simulate(vmem, label, prefix, on_line, mem_size=MEM_SIZE, max_cycles=MAX_CYCLES):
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
                    on_line(line)
        except Exception as error:
            errors.append(error)
            process.kill()

    command = [SIM, "0", vmem, str(mem_size), str(max_cycles)]
    with subprocess.Popen(list(map(str, command)), cwd=ROOT, text=True,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT) as process:
        reader = threading.Thread(target=read_output, args=(process,))
        reader.start()
        try:
            process.wait(timeout=600)
        finally:
            if process.poll() is None:
                process.kill()
            process.wait()
            reader.join()

    if errors:
        raise errors[0]

    elapsed = time.monotonic() - started
    print(f"{label}: {completed} items in {elapsed:.1f}s", file=sys.stderr, flush=True)
    return subprocess.CompletedProcess(command, process.returncode, "".join(output))


def cmd_test():
    sources = collect_sources(is_crypto=True, include_tls=False) + [
        HARNESS_DIR / "test_mbedtls.c",
    ]
    _, vmem = compile_elf("test", CRYPTO_ARCH, sources)

    failed = False

    def on_line(line):
        nonlocal failed
        _, name, status = line.split()
        print(f"  {name:<22} {status}", flush=True)
        if status != "PASS":
            failed = True

    result = simulate(vmem, "mbedtls/test", "TEST ", on_line)
    if failed or result.returncode != 0:
        raise RuntimeError(f"Mbed TLS tests failed (rc={result.returncode})\n{result.stdout}")
    return 0


def format_result(row, size):
    cycles, instructions, status = row
    cpi = f"{cycles / instructions:.2f}" if instructions else "-"
    cpb = f"{cycles / size:.2f}" if size and cycles else "-"
    bpc = f"{size / cycles:.5f}" if size and cycles else "-"
    return RESULT_FORMAT.format(status, cycles, instructions, cpi, cpb, bpc)


def run_variant(kind, variant, on_result=None):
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

    rows = {}

    def receive(line):
        _, test, size, cycles, instructions, status = line.split()
        size, cycles, instructions = (int(x, 16) for x in (size, cycles, instructions))
        if not cycles or not instructions:
            status = "FAIL"
        if (test, size) in rows:
            raise RuntimeError(f"mbedtls/{kind}-{variant}: duplicate test {test}/{size}")
        rows[test, size] = (cycles, instructions, status)
        if on_result:
            on_result(test, size, rows[test, size])

    result = simulate(
        vmem, f"mbedtls/{kind}-{variant}", "BENCH ", receive,
        mem_size=mem_size, max_cycles=max_cycles,
    )
    failed = any(row[2] != "PASS" for row in rows.values())
    if not rows or result.returncode != int(failed):
        raise RuntimeError(f"mbedtls/{kind}-{variant}: incomplete run\n{result.stdout}")
    return elf, rows


def run_comparison(kind):
    crypto_elf, crypto_rows = run_variant(kind, "crypto")

    prefix = f"{'Test':<18} {'Bytes':>5}"
    print(f"{'':{len(prefix)}} | {'Reference':^{len(COLUMNS)}} | {'Crypto':^{len(COLUMNS)}} |")
    print(f"{prefix} | {COLUMNS} | {COLUMNS} | Speedup", flush=True)

    failed = False

    def show_result(test, size, ref):
        nonlocal failed
        opt = crypto_rows[test, size]
        ok = ref[2] == opt[2] == "PASS"
        failed |= not ok
        speedup = f"{ref[0] / opt[0]:.2f}x" if ok and test != "overhead" else "-"
        print(
            f"{test:<18} {size:>5} | {format_result(ref, size)} | "
            f"{format_result(opt, size)} | {speedup:>7}",
            flush=True,
        )

    ref_elf, ref_rows = run_variant(kind, "reference", show_result)
    if ref_rows.keys() != crypto_rows.keys():
        raise RuntimeError("mbedtls: reference/crypto test mismatch")

    print("\nBinary sizes (bytes):", flush=True)
    print(run([CROSS + "size", ref_elf, crypto_elf]).stdout.strip(), flush=True)
    return int(failed)


def main():
    parser = argparse.ArgumentParser(description="Mbed TLS 4.x bare-metal test and benchmark runner")
    parser.add_argument("mode", choices=("test", "bench", "tls"), help="Run tests, benchmarks, or TLS 1.2/1.3 benchmark")
    args = parser.parse_args()

    ensure_prerequisites()
    ensure_generated_files()
    if args.mode == "test":
        return cmd_test()
    return run_comparison(args.mode)


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except KeyboardInterrupt:
        print("\nInterrupted.", file=sys.stderr)
        raise SystemExit(130)
