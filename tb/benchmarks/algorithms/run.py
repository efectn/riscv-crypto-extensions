#!/usr/bin/env python3

import os
import subprocess
import sys
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
BUILD = ROOT / "build/benchmarks"
CROSS = os.getenv("CROSS_COMPILE", "riscv64-elf-")
CRYPTO = "rv32im_zicsr_zbkb_zbkc_zbkx_zknd_zkne_zknh_zksed_zksh"
RESULT_FORMAT = "{:<6} {:>8} {:>8} {:>5} {:>8} {:>8}"
COLUMNS = RESULT_FORMAT.format("Result", "Cycles", "Instr.", "CPI", "Cyc/B", "B/cyc")

def simulate(command, label, expected, on_line):
    output = []
    errors = []
    started = time.monotonic()
    completed = 0
    print(f"Running {label} (0/{expected})...", file=sys.stderr, flush=True)

    def read_output(process):
        nonlocal completed
        try:
            for line in process.stdout:
                output.append(line)
                if line.startswith("BENCH "):
                    completed += 1
                    on_line(line)
        except Exception as error:
            errors.append(error)
            process.kill()

    with subprocess.Popen(list(map(str, command)), cwd=ROOT, text=True,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT) as process:
        reader = threading.Thread(target=read_output, args=(process,))
        reader.start()
        try:
            process.wait(timeout=180)
        finally:
            if process.poll() is None:
                process.kill()
            process.wait()
            reader.join()

    if errors:
        raise errors[0]

    elapsed = time.monotonic() - started
    print(f"{label}: {completed}/{expected} completed in {elapsed:.1f}s",
          file=sys.stderr, flush=True)
    return subprocess.CompletedProcess(command, process.returncode, "".join(output))

def run(command, check=True):
    result = subprocess.run(
        list(map(str, command)), cwd=ROOT, text=True,
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=180,
    )
    if check and result.returncode:
        raise RuntimeError(result.stdout)
    return result

def benchmark(algorithm, variant, on_result=None):
    source = HERE / algorithm / f"{algorithm}_{variant}"
    dest = BUILD / f"{algorithm}_{variant}"
    dest.mkdir(parents=True, exist_ok=True)
    elf, vmem = dest / "main.elf", dest / "main.vmem"
    crypto_arch = "rv32im_zicsr_zbkb" if algorithm == "chacha20" else CRYPTO
    arch = crypto_arch if variant == "crypto" else "rv32im_zicsr"
    sources = sorted(source.glob("*.c")) + [
        p for p in sorted(source.glob("*.S")) if p.name != "aes_common.S"
    ]
    run([
        CROSS + "gcc", f"-march={arch}", "-mabi=ilp32", "-mstrict-align", "-O2",
        "-ffreestanding", "-fno-pic", "-fno-pie", "-msmall-data-limit=0",
        "-ffunction-sections", "-fdata-sections",
        f"-I{HERE / algorithm}", f"-I{HERE / 'common'}",
        "-nostdlib", "-nostartfiles", "-static", "-Wl,--gc-sections",
        "-Wl,--defsym=__memory_size=65536", "-T", ROOT / "sim_model/linker.ld",
        ROOT / "sim_model/crt0.S", HERE / "common/bench.c",
        HERE / algorithm / "main.c", *sources, "-lc", "-lgcc", "-o", elf,
    ])
    disassembly = run([CROSS + "objdump", "-d", elf]).stdout
    crypto_ops = ("aes32", "sha256", "sha512", "sm3p", "sm4ed", "sm4ks")
    if algorithm == "chacha20":
        crypto_ops = ("rol", "ror", "rori")
    instructions = [
        line.split("\t")[2] for line in disassembly.splitlines()
        if len(line.split("\t")) >= 3
    ]
    if any(op.startswith(crypto_ops) for op in instructions) != (variant == "crypto"):
        raise RuntimeError(f"{algorithm}/{variant}: unexpected crypto instructions")
    run([CROSS + "objcopy", "-O", "verilog", "--verilog-data-width=4", elf, vmem])
    expected = {
        "aes": 61, "sm4": 25, "sha256": 17, "sha512": 17, "sm3": 20, "chacha20": 25,
    }[algorithm]
    rows = {}

    def receive(line):
        _, test, size, cycles, instructions, status = line.split()
        size, cycles, instructions = (int(x, 16) for x in (size, cycles, instructions))
        if not cycles or not instructions:
            status = "FAIL"
        if (test, size) in rows:
            raise RuntimeError(f"{algorithm}/{variant}: duplicate test {test}/{size}")
        rows[test, size] = cycles, instructions, status
        if on_result:
            on_result(test, size, rows[test, size])

    result = simulate([
        ROOT / "build/cv32e40x/Vcv32e40x_top", "0", vmem, "65536", "10000000",
    ], f"{algorithm}/{variant}", expected, receive)
    failed = any(row[2] != "PASS" for row in rows.values())
    if len(rows) != expected or result.returncode != int(failed):
        raise RuntimeError(f"{algorithm}/{variant}: incomplete run\n{result.stdout}")
    return rows

def format_result(row, size):
    cycles, instructions, status = row
    cpi = f"{cycles / instructions:.2f}" if instructions else "-"
    cpb = f"{cycles / size:.2f}" if size and cycles else "-"
    bpc = f"{size / cycles:.5f}" if size and cycles else "-"
    return RESULT_FORMAT.format(status, cycles, instructions, cpi, cpb, bpc)

def main():
    print("Building CV32E40X simulator...", flush=True)
    run(["make", "cv32e40x-build"])
    prefix = f"{'Algorithm':<9} {'Test':<15} {'Bytes':>5}"
    print(f"{'':{len(prefix)}} | {'Reference':^{len(COLUMNS)}} | {'Crypto':^{len(COLUMNS)}} |")
    print(f"{prefix} | {COLUMNS} | {COLUMNS} | Speedup", flush=True)
    failed = False
    for algorithm in ("aes", "sha256", "sha512", "sm3", "sm4", "chacha20"):
        crypto = benchmark(algorithm, "crypto")

        def show_result(test, size, ref):
            nonlocal failed
            opt = crypto[test, size]
            ok = ref[2] == opt[2] == "PASS"
            failed |= not ok
            speedup = f"{ref[0] / opt[0]:.2f}x" if ok and test != "overhead" else "-"
            print(
                f"{algorithm:<9} {test:<15} {size:>5} | {format_result(ref, size)} | "
                f"{format_result(opt, size)} | {speedup:>7}", flush=True,
            )

        reference = benchmark(algorithm, "reference", show_result)
        if reference.keys() != crypto.keys():
            raise RuntimeError(f"{algorithm}: reference/crypto test mismatch")
    return int(failed)

if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except KeyboardInterrupt:
        print("\nBenchmark interrupted.", file=sys.stderr)
        raise SystemExit(130)
