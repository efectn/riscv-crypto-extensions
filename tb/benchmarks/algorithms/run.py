#!/usr/bin/env python3

import os
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(ROOT / "tb/benchmarks/common"))

import runner_common as rc  # noqa: E402

BUILD = ROOT / "build/benchmarks"
CROSS = rc.cross_prefix()
ALGORITHMS = ("aes", "sha256", "sha512", "sm3", "sm4", "chacha20")
REF_ARCH = "rv32im_zicsr"
MEM_SIZE = 65536
MAX_CYCLES = 10_000_000
CRYPTO = "rv32im_zicsr_zbkb_zbkc_zbkx_zknd_zkne_zknh_zksed_zksh"
COLUMNS = rc.COLUMNS

def benchmark(algorithm, variant):
    source = HERE / algorithm / f"{algorithm}_{variant}"
    dest = BUILD / f"{algorithm}_{variant}"
    dest.mkdir(parents=True, exist_ok=True)
    elf, vmem = dest / "main.elf", dest / "main.vmem"
    crypto_arch = "rv32im_zicsr_zbkb" if algorithm == "chacha20" else CRYPTO
    arch = crypto_arch if variant == "crypto" else REF_ARCH
    sources = sorted(source.glob("*.c")) + [
        p for p in sorted(source.glob("*.S")) if p.name != "aes_common.S"
    ]
    rc.run_cmd([
        CROSS + "gcc", f"-march={arch}", "-mabi=ilp32", "-mstrict-align", "-O2",
        "-ffreestanding", "-fno-pic", "-fno-pie", "-msmall-data-limit=0",
        "-ffunction-sections", "-fdata-sections",
        f"-I{HERE / algorithm}", f"-I{HERE / 'common'}",
        "-nostdlib", "-nostartfiles", "-static", "-Wl,--gc-sections",
        f"-Wl,--defsym=__memory_size={MEM_SIZE}", "-T", ROOT / "sim_model/linker.ld",
        ROOT / "sim_model/crt0.S", HERE / "common/bench.c",
        HERE / algorithm / "main.c", *sources, "-lc", "-lgcc", "-o", elf,
    ])
    disassembly = rc.run_cmd([CROSS + "objdump", "-d", elf]).stdout
    crypto_ops = ("aes32", "sha256", "sha512", "sm3p", "sm4ed", "sm4ks")
    if algorithm == "chacha20":
        crypto_ops = ("rol", "ror", "rori")
    instructions = [
        line.split("\t")[2] for line in disassembly.splitlines()
        if len(line.split("\t")) >= 3
    ]
    if any(op.startswith(crypto_ops) for op in instructions) != (variant == "crypto"):
        raise RuntimeError(f"{algorithm}/{variant}: unexpected crypto instructions")
    rc.run_cmd([CROSS + "objcopy", "-O", "verilog", "--verilog-data-width=4", elf, vmem])
    label = f"{algorithm}/{variant}"
    result, _ = rc.run_sim(vmem, MEM_SIZE, MAX_CYCLES, label=label, prefix="BENCH ", timeout=180)
    rows = rc.parse_bench_lines(result.stdout, label, expected_keys=rc.benchmark_keys(f"algorithms/{algorithm}"))
    return elf, rows


def main():
    sim_bin = ROOT / "build/cv32e40x/Vcv32e40x_top"
    if not (os.getenv("SKIP_SIM_BUILD") == "1" and sim_bin.is_file()):
        print("Building CV32E40X simulator...", flush=True)
        rc.run_cmd(["make", "cv32e40x-build"])
    prefix = f"{'Algorithm':<9} {'Test':<15} {'Bytes':>5}"
    print(f"{'':{len(prefix)}} | {'Reference':^{len(COLUMNS)}} | {'Crypto':^{len(COLUMNS)}} |")
    print(f"{prefix} | {COLUMNS} | {COLUMNS} | Speedup", flush=True)
    all_ref = []
    all_crypto = []
    elfs = []
    for algorithm in ALGORITHMS:
        crypto_elf, crypto = benchmark(algorithm, "crypto")
        ref_elf, reference = benchmark(algorithm, "reference")
        rc.match_bench_rows(reference, crypto, algorithm)
        elfs.extend((ref_elf, crypto_elf))
        for r, c in zip(reference, crypto):
            name, size = r[:2]
            speedup = f"{r[2] / c[2]:.2f}x" if name != "overhead" else "-"
            print(
                f"{algorithm:<9} {name:<15} {size:>5} | "
                f"{rc.format_bench_result(r[4], size, r[2], r[3], 5)} | "
                f"{rc.format_bench_result(c[4], size, c[2], c[3], 5)} | {speedup:>7}",
                flush=True,
            )
            all_ref.append((f"{algorithm}/{name}", *r[1:]))
            all_crypto.append((f"{algorithm}/{name}", *c[1:]))
    rc.export_benchmark(
        "algorithms", all_ref, all_crypto, elfs=elfs,
        input_files=tuple(HERE / algorithm / name for algorithm in ALGORITHMS
                          for name in ("main.c", "vectors.h")),
        configuration=[REF_ARCH, CRYPTO, "rv32im_zicsr_zbkb", MEM_SIZE, MAX_CYCLES],
    )
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except KeyboardInterrupt:
        print("\nBenchmark interrupted.", file=sys.stderr)
        raise SystemExit(130)
