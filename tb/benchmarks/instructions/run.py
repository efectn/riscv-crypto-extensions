#!/usr/bin/env python3

import os
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(ROOT / "tb/benchmarks/common"))

import runner_common as rc  # noqa: E402

BUILD = ROOT / "build/benchmarks/instructions"
ARCH = "rv32im_zicsr_zbkb_zbkc_zbkx_zknd_zkne_zknh_zksed_zksh"
MEM_SIZE = 65536
MAX_CYCLES = 10_000_000
RESULT_FORMAT = "{:<24} {:>10} {:>10} {:>8} {:>14} {:>6}"

ASM_SOURCES = [
    HERE / "baseline.S",
    HERE / "back_to_back.S",
    HERE / "multi_unit.S",
    HERE / "alu_overlap.S",
    HERE / "lsu_overlap.S",
]


def build_firmware():
    BUILD.mkdir(parents=True, exist_ok=True)
    cross = rc.cross_prefix()
    elf, vmem = BUILD / "main.elf", BUILD / "main.vmem"
    rc.run_cmd([
        f"{cross}gcc", f"-march={ARCH}", "-mabi=ilp32", "-mstrict-align", "-O2", "-g",
        "-ffreestanding", "-fno-builtin", "-fno-pic", "-fno-pie", "-fno-stack-protector",
        "-msmall-data-limit=0", "-ffunction-sections", "-fdata-sections", "-Wall", "-Wextra",
        f"-I{rc.ALGO_COMMON_DIR}", "-nostdlib", "-nostartfiles", "-static",
        f"-Wl,--defsym=__memory_size={MEM_SIZE}", "-T", rc.LINKER_LD,
        f"-Wl,--gc-sections,-Map,{BUILD / 'main.map'}", rc.CRT0_SRC,
        HERE / "main.c", *ASM_SOURCES, rc.ALGO_COMMON_DIR / "bench.c",
        "-lc", "-lgcc", "-o", elf,
    ])
    rc.run_cmd([f"{cross}objcopy", "-O", "verilog", "--verilog-data-width=4", elf, vmem])
    return elf, vmem


def main():
    rc.ensure_sim()
    elf, vmem = build_firmware()
    # The simulator loads the BRAM T-boxes relative to the repository root.
    result = rc.run_cmd(
        [rc.SIM, os.environ.get("TRACE", "0"), vmem, MEM_SIZE, MAX_CYCLES, BUILD / "waveform.vcd"],
        check=False,
    )
    log = BUILD / "benchmark.log"
    log.write_text(result.stdout, encoding="utf-8")
    rows = rc.parse_bench_lines(result.stdout, str(log), rc.benchmark_keys("instructions"))
    if result.returncode != 0:
        raise RuntimeError(f"Simulator exited with status {result.returncode}. See {log}")

    print(RESULT_FORMAT.format("Case", "Cycles", "Retired", "CPI", "Cycles/crypto", "Status"))
    for name, crypto_ops, cycles, retired, status in rows:
        cyc_per_crypto = f"{cycles / crypto_ops:.3f}" if crypto_ops > 0 else "-"
        print(RESULT_FORMAT.format(name, cycles, retired, f"{cycles / retired:.3f}",
                                   cyc_per_crypto, status))

    rc.export_microbenchmark(
        "instructions", rows,
        elfs=(elf,),
        input_files=(HERE / "main.c", *ASM_SOURCES),
        configuration=[ARCH, MEM_SIZE, MAX_CYCLES],
    )


if __name__ == "__main__":
    main()
