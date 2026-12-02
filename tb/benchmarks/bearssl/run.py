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
BEARSSL = HERE / "bearssl"
CRYPTO_DIR = HERE / "crypto"
SHARED_CRYPTO_DIR = ROOT / "tb/benchmarks/common/rv32_zkn"
HARNESS_DIR = HERE / "harness"
COMMON_DIR = ROOT / "tb/benchmarks/algorithms/common"
BUILD = ROOT / "build/benchmarks/bearssl"
SIM = ROOT / "build/cv32e40x/Vcv32e40x_top"

CROSS = os.getenv("CROSS_COMPILE", "riscv64-elf-")
REF_ARCH = "rv32im_zicsr"
CRYPTO_ARCH = "rv32im_zicsr_zbkb_zbkc_zbkx_zknd_zkne_zknh"
MEM_SIZE = 262144
TLS_MEM_SIZE = 524288
MAX_CYCLES = 100_000_000
TLS_MAX_CYCLES = 500_000_000

RESULT_FORMAT = "{:<6} {:>8} {:>8} {:>5} {:>8} {:>8}"
COLUMNS = RESULT_FORMAT.format("Result", "Cycles", "Instr.", "CPI", "Cyc/B", "B/cyc")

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


def run(command, check=True):
    result = subprocess.run(
        list(map(str, command)), cwd=ROOT, text=True,
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=180,
    )
    if check and result.returncode:
        raise RuntimeError(result.stdout)
    return result


def ensure_prerequisites():
    if not (BEARSSL / "inc/bearssl.h").is_file():
        raise RuntimeError(
            "BearSSL submodule missing; run: git submodule update --init --recursive"
        )
    if not SIM.is_file():
        raise RuntimeError(
            f"Simulator missing ({SIM}); run: make cv32e40x-build"
        )


def compile_elf(name, arch, sources, defines=(), extra_includes=(), mem_size=MEM_SIZE):
    dest = BUILD / name
    dest.mkdir(parents=True, exist_ok=True)
    elf, vmem = dest / "main.elf", dest / "main.vmem"
    cmd = [
        CROSS + "gcc", f"-march={arch}", "-mabi=ilp32", "-mstrict-align", "-O2",
        "-ffreestanding", "-fno-pic", "-fno-pie", "-msmall-data-limit=0",
        "-ffunction-sections", "-fdata-sections",
        "-DBR_LE_UNALIGNED=0", "-DBR_BE_UNALIGNED=0", "-DBR_64=0", "-DBR_LOMUL=0",
        *defines,
        f"-I{BEARSSL / 'inc'}", f"-I{BEARSSL / 'src'}",
        f"-I{CRYPTO_DIR}", f"-I{SHARED_CRYPTO_DIR}", f"-I{HARNESS_DIR}", f"-I{COMMON_DIR}",
        *(f"-I{inc}" for inc in extra_includes),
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
    sources = (
        [BEARSSL / s for s in BEARSSL_COMMON_SRCS + BEARSSL_SW_SRCS]
        + RV32ZKN_SRCS
        + [HARNESS_DIR / "test_bearssl.c"]
    )
    elf, vmem = compile_elf("test", CRYPTO_ARCH, sources)

    failed = False

    def on_line(line):
        nonlocal failed
        _, name, status = line.split()
        print(f"  {name:<22} {status}", flush=True)
        if status != "PASS":
            failed = True

    result = simulate(vmem, "bearssl/test", "TEST ", on_line)
    if failed or result.returncode != 0:
        raise RuntimeError(f"BearSSL tests failed (rc={result.returncode})\n{result.stdout}")
    return 0


def format_result(row, size):
    cycles, instructions, status = row
    cpi = f"{cycles / instructions:.2f}" if instructions else "-"
    cpb = f"{cycles / size:.2f}" if size and cycles else "-"
    bpc = f"{size / cycles:.5f}" if size and cycles else "-"
    return RESULT_FORMAT.format(status, cycles, instructions, cpi, cpb, bpc)


def run_bench_variant(variant, on_result=None):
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

    rows = {}

    def receive(line):
        _, test, size, cycles, instructions, status = line.split()
        size, cycles, instructions = (int(x, 16) for x in (size, cycles, instructions))
        if not cycles or not instructions:
            status = "FAIL"
        if (test, size) in rows:
            raise RuntimeError(f"bearssl/{variant}: duplicate test {test}/{size}")
        rows[test, size] = (cycles, instructions, status)
        if on_result:
            on_result(test, size, rows[test, size])

    result = simulate(vmem, f"bearssl/{variant}", "BENCH ", receive)
    failed = any(row[2] != "PASS" for row in rows.values())
    if not rows or result.returncode != int(failed):
        raise RuntimeError(f"bearssl/{variant}: incomplete run\n{result.stdout}")
    return elf, rows


def run_tls_variant(variant, on_result=None):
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

    rows = {}

    def receive(line):
        _, test, size, cycles, instructions, status = line.split()
        size, cycles, instructions = (int(x, 16) for x in (size, cycles, instructions))
        if not cycles or not instructions:
            status = "FAIL"
        if (test, size) in rows:
            raise RuntimeError(f"bearssl/tls-{variant}: duplicate test {test}/{size}")
        rows[test, size] = (cycles, instructions, status)
        if on_result:
            on_result(test, size, rows[test, size])

    result = simulate(
        vmem, f"bearssl/tls-{variant}", "BENCH ", receive,
        mem_size=TLS_MEM_SIZE, max_cycles=TLS_MAX_CYCLES,
    )
    failed = any(row[2] != "PASS" for row in rows.values())
    if not rows or result.returncode != int(failed):
        raise RuntimeError(f"bearssl/tls-{variant}: incomplete run\n{result.stdout}")
    return elf, rows


def print_bench_table(run_variant_fn):
    crypto_elf, crypto_rows = run_variant_fn("crypto")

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

    ref_elf, ref_rows = run_variant_fn("reference", show_result)
    if ref_rows.keys() != crypto_rows.keys():
        raise RuntimeError("bearssl: reference/crypto test mismatch")

    print("\nBinary sizes (bytes):", flush=True)
    print(run([CROSS + "size", ref_elf, crypto_elf]).stdout.strip(), flush=True)
    return int(failed)


def cmd_bench():
    return print_bench_table(run_bench_variant)


def cmd_tls():
    return print_bench_table(run_tls_variant)


def main():
    parser = argparse.ArgumentParser(description="BearSSL bare-metal test and benchmark runner")
    parser.add_argument("mode", choices=("test", "bench", "tls"), help="Run tests, micro-benchmarks, or TLS 1.2 benchmark")
    args = parser.parse_args()

    ensure_prerequisites()
    if args.mode == "test":
        return cmd_test()
    if args.mode == "tls":
        return cmd_tls()
    return cmd_bench()


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except KeyboardInterrupt:
        print("\nInterrupted.", file=sys.stderr)
        raise SystemExit(130)
