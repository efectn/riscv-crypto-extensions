#!/usr/bin/env python3
"""Minimal sv2v + Yosys FPGA synthesis and timing reporter."""

import argparse
import hashlib
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
RTL = ROOT / "rtl"
BUILD = ROOT / "build" / "synth"

TARGETS = {
    "gowin": ("synth_gowin -top {top} -noiopads", "t:DFF*"),
    "gw2a": ("synth_gowin -family gw2a -top {top} -noiopads", "t:DFF*"),
    "xc7": ("synth_xilinx -family xc7 -top {top} -noiopad -noclkbuf -flatten -abc9", "t:FD*"),
    "xcu": ("synth_xilinx -family xcu -top {top} -noiopad -noclkbuf -flatten -abc9", "t:FD*"),
    "xcup": ("synth_xilinx -family xcup -top {top} -noiopad -noclkbuf -flatten -abc9", "t:FD*"),
    "ecp5": ("synth_ecp5 -top {top} -noiopad", "t:TRELLIS_FF"),
    "ice40_hx": ("synth_ice40 -device hx -top {top}", "t:SB_DFF*"),
    "ice40_up": ("synth_ice40 -device u -top {top}", "t:SB_DFF*"),
}

UNITS = ["bitmap_unit", "clmul_unit", "xperm_unit", "aes_crypto_unit", "shangmi_crypto_unit", "nist_hash_unit", "shangmi_hash_unit"]
GROUPS = {
    "2cycle": ["aes_crypto_unit", "clmul_unit", "shangmi_crypto_unit"],
    "units": UNITS,
    "all": UNITS + ["crypto_decoder", "crypto_controller", "crypto_datapath", "crypto_coprocessor", "cv32e40x_core_only", "cv32e40x_top"],
}
ALIASES = {**{k: f"crypto_{k}" for k in ("decoder", "controller", "datapath", "coprocessor")}, "core": "cv32e40x_core_only", "top": "cv32e40x_top", "soc": "fpga_soc_top"}
TOP_MODS = {"cv32e40x_core_only", "cv32e40x_top"}
SOC_MODS = {"fpga_soc_top"}
FPGA_RTL = ROOT / "fpga" / "rtl"
IGNORE_CELLS = {"$scopeinfo", "GND", "VCC"}
BRAM_CELLS = ("BSRAM", "pROM", "SP", "DP", "SDPB", "RAMB18", "RAMB36")
AES_IMPLS = ("bram_tbox", "lut_case", "lut_tbox", "canright")
SM4_IMPLS = ("bram_tbox", "lut_case", "lut_tbox", "canright")
CLMUL_IMPLS = ("karatsuba", "reverse", "baseline")
SYNTH_DIR = pathlib.Path(__file__).resolve().parent
FPGA_CLOCK_GATE = SYNTH_DIR / "cv32e40x_fpga_clock_gate.sv"
CORE_ONLY_SV = SYNTH_DIR / "cv32e40x_core_only.sv"


def _impl_defines(aes_impl: str, sm4_impl: str, clmul_impl: str) -> list[str]:
    defs: list[str] = []
    if aes_impl == "lut_case":
        defs.append("-DAES_IMPL_LUT_CASE")
    elif aes_impl == "lut_tbox":
        defs.append("-DAES_IMPL_LUT_TBOX")
    elif aes_impl == "canright":
        defs.append("-DAES_IMPL_CANRIGHT")
    else:
        defs.append(f'-DAES_TBOX_HEX="{RTL / "units/misc/aes_tbox.hex"}"')

    if sm4_impl == "lut_case":
        defs.append("-DSM4_IMPL_LUT_CASE")
    elif sm4_impl == "lut_tbox":
        defs.append("-DSM4_IMPL_LUT_TBOX")
    elif sm4_impl == "canright":
        defs.append("-DSM4_IMPL_CANRIGHT")
    else:
        defs.append(f'-DSM4_TBOX_HEX="{RTL / "units/misc/sm4_tbox.hex"}"')

    if clmul_impl == "reverse":
        defs.append("-DCLMUL_IMPL_REVERSE")
    elif clmul_impl == "baseline":
        defs.append("-DCLMUL_IMPL_BASELINE")
    return defs


def _crypto_srcs() -> list[pathlib.Path]:
    return [
        RTL / "common/rv32_crypto_pkg.sv",
        RTL / "common/rv32_utils_pkg.sv",
        RTL / "common/fifo_ctrl.sv",
        *sorted((RTL / "units/misc").glob("*.sv")),
        *sorted((RTL / "units").glob("*.sv")),
        *(RTL / f"crypto_{n}.sv" for n in ("decoder", "issue_queue", "controller", "datapath", "coprocessor")),
    ]


def run_sv2v(out_v: pathlib.Path, aes_impl: str, sm4_impl: str, clmul_impl: str) -> None:
    srcs = [RTL / "cv32e40x/rtl/include/cv32e40x_pkg.sv", *_crypto_srcs()]
    deps = [*srcs, RTL / "units/misc/aes_tbox.hex", RTL / "units/misc/sm4_tbox.hex"]
    out_v.parent.mkdir(parents=True, exist_ok=True)
    if not out_v.exists() or out_v.stat().st_mtime < max(p.stat().st_mtime for p in deps):
        subprocess.run(["sv2v", *_impl_defines(aes_impl, sm4_impl, clmul_impl), *extra_defines, "-w", str(out_v), *map(str, srcs)], check=True)


def _fpga_soc_srcs() -> list[pathlib.Path]:
    return [
        FPGA_RTL / "uart/uart_baud_gen.sv",
        FPGA_RTL / "uart/uart_rx.sv",
        FPGA_RTL / "uart/uart_tx.sv",
        FPGA_RTL / "uart/uart_fifo.sv",
        FPGA_RTL / "uart/uart_core.sv",
        FPGA_RTL / "crc32.sv",
        FPGA_RTL / "bram_sp.sv",
        FPGA_RTL / "gpio_debounce.sv",
        FPGA_RTL / "uart_bootloader.sv",
        FPGA_RTL / "soc_bus_interconnect.sv",
        FPGA_RTL / "fpga_soc_top.sv",
    ]


def run_sv2v_top(out_v: pathlib.Path, aes_impl: str, sm4_impl: str, clmul_impl: str, queue_depth: int = 2, include_soc: bool = False, extra_defines: tuple[str, ...] = ()) -> None:
    cv32_rtl = RTL / "cv32e40x/rtl"
    pkg = cv32_rtl / "include/cv32e40x_pkg.sv"
    if not pkg.exists():
        sys.exit("Error: CV32E40X sources missing; run: git submodule update --init --recursive")
    raw_cv32 = sorted(cv32_rtl.glob("*.sv"))
    soc_srcs = _fpga_soc_srcs() if include_soc else []
    deps = [pkg, *raw_cv32, FPGA_CLOCK_GATE, CORE_ONLY_SV, *_crypto_srcs(), *soc_srcs,
            RTL / "units/misc/aes_tbox.hex", RTL / "units/misc/sm4_tbox.hex",
            RTL / "cv32e40x_top.sv", pathlib.Path(__file__)]
    out_v.parent.mkdir(parents=True, exist_ok=True)
    if out_v.exists() and out_v.stat().st_mtime >= max(p.stat().st_mtime for p in deps):
        return

    # sv2v type-checks dead generate branches in cv32e40x_mpu; split IF/LSU variants into one temp file.
    mpu = (cv32_rtl / "cv32e40x_mpu.sv").read_text(encoding="utf-8")
    gen = re.compile(r"generate\s+if \(IF_STAGE\) begin: mpu_if(.*?)end\s+else begin: mpu_lsu(.*?)end\s+endgenerate", re.S)
    m = gen.search(mpu) or sys.exit("Error: IF_STAGE generate block not found in cv32e40x_mpu.sv")
    patch_v = out_v.with_name("_cv32_mpu_split.sv")
    patch_v.write_text("\n".join([
        gen.sub(m.group(1), mpu).replace("module cv32e40x_mpu ", "module cv32e40x_mpu_if ", 1),
        gen.sub(m.group(2), mpu).replace("module cv32e40x_mpu ", "module cv32e40x_mpu_lsu ", 1),
        (cv32_rtl / "cv32e40x_if_stage.sv").read_text(encoding="utf-8").replace("cv32e40x_mpu\n", "cv32e40x_mpu_if\n"),
        (cv32_rtl / "cv32e40x_load_store_unit.sv").read_text(encoding="utf-8").replace("cv32e40x_mpu\n", "cv32e40x_mpu_lsu\n"),
    ]), encoding="utf-8")

    top_sv = RTL / "cv32e40x_top.sv"
    if queue_depth != 2:
        top_sv = out_v.with_name(f"_cv32e40x_top_qd{queue_depth}.sv")
        top_sv.write_text(
            (RTL / "cv32e40x_top.sv").read_text(encoding="utf-8").replace(
                "CRYPTO_QUEUE_DEPTH = 2", f"CRYPTO_QUEUE_DEPTH = {queue_depth}", 1
            ),
            encoding="utf-8",
        )

    skip = {"cv32e40x_if_c_obi.sv", "cv32e40x_if_xif.sv", "cv32e40x_mpu.sv", "cv32e40x_if_stage.sv", "cv32e40x_load_store_unit.sv"}
    srcs = [pkg, cv32_rtl / "cv32e40x_if_c_obi.sv", cv32_rtl / "cv32e40x_if_xif.sv",
            *[p for p in raw_cv32 if p.name not in skip], patch_v, FPGA_CLOCK_GATE, CORE_ONLY_SV, *_crypto_srcs(), top_sv, *soc_srcs]
    subprocess.run(["sv2v", *_impl_defines(aes_impl, sm4_impl, clmul_impl), *extra_defines, "-w", str(out_v), *map(str, srcs)], check=True)


def synth_one(top: str, target: str, src_v: pathlib.Path, queue_depth: int = 2) -> dict:
    synth_cmd, ff_excl = TARGETS[target]
    out_dir = BUILD / target
    log_path = out_dir / f"{top}.log"
    stat_path = out_dir / f"{top}.stat.json"
    chparam = ""
    if queue_depth != 2 and top in ("crypto_controller", "crypto_coprocessor", "crypto_issue_queue"):
        chparam = f"chparam -set QUEUE_DEPTH {queue_depth} {top}; "
    cmd = (
        f"read_verilog {src_v.name}; {chparam}{synth_cmd.format(top=top)}; "
        f"tee -q -o {stat_path.name} stat -json; "
        f"select -set comb * {ff_excl} %d; ltp @comb; write_verilog -noattr {top}.v"
    )
    proc = subprocess.run(["yosys", "-q", "-l", log_path.name, "-p", cmd], cwd=out_dir, capture_output=True, text=True, check=True)

    log = log_path.read_text(encoding="utf-8")
    combined = f"{log}\n{proc.stdout}\n{proc.stderr}"
    delays = re.findall(r"(?:ABC:\s+)?[AF]:\s+Del\s*=\s*(\d+(?:\.\d+)?)\.\s+Ar\s*=", combined)
    delay_ps = float(delays[-1]) if delays else None

    raw_cells = json.loads(stat_path.read_text(encoding="utf-8")).get("design", {}).get("num_cells_by_type", {})
    cells = {k: int(v) for k, v in raw_cells.items() if k not in IGNORE_CELLS}

    ltp = re.search(r"Longest topological path in \S+ \(length=(\d+)\):\n((?:\s+\d+:.*\n)+)", log)
    return {
        "module": top,
        "delay_ns": delay_ps / 1000 if delay_ps else None,
        "fmax_mhz": 1e6 / delay_ps if delay_ps else None,
        "luts": sum(v for k, v in cells.items() if "LUT" in k and "MUX" not in k),
        "ffs": sum(v for k, v in cells.items() if any(t in k for t in ("DFF", "FD", "TRELLIS_FF"))),
        "muxes": sum(v for k, v in cells.items() if any(t in k for t in ("MUX", "PFUMX"))),
        "carries": sum(v for k, v in cells.items() if any(t in k for t in ("CARRY", "ALU", "CCU2"))),
        "brams": sum(v for k, v in cells.items() if any(k == p or k.startswith(p) for p in BRAM_CELLS)),
        "cells": cells,
        "depth": int(ltp.group(1)) if ltp else 0,
        "path": [l.strip() for l in ltp.group(2).splitlines()] if ltp else [],
        "log": log_path.relative_to(ROOT),
    }


def print_report(r: dict, target: str) -> None:
    timing = f"{r['delay_ns']:.3f} ns -> Est. Fmax: {r['fmax_mhz']:.1f} MHz [ABC9 pre-P&R]" if r["delay_ns"] else "N/A"
    print(f"\n=== {r['module']} [{target}] ===")
    print(f"Timing    : {timing}")
    print(f"Resources : LUT={r['luts']}  FF={r['ffs']}  MUX={r['muxes']}  CARRY/ALU={r['carries']}  BRAM={r['brams']}  Depth={r['depth']}")
    print("Cells     :", ", ".join(f"{k}:{v}" for k, v in sorted(r["cells"].items())))
    if r["path"]:
        print(f"Crit Path : {r['path'][0]}  ==>  {r['path'][-1]}")
        print("\n".join(f"  {line}" for line in r["path"]))
    print(f"Log       : {r['log']}")


def print_table(rows: list[dict], target: str) -> None:
    print(f"\nSummary [{target}] (ABC9 pre-P&R estimates)")
    print(f"{'Module':<22} {'LUTs':>6} {'FFs':>5} {'MUX':>5} {'CARRY':>5} {'BRAM':>4} {'Depth':>5} {'Delay(ns)':>10} {'Fmax(MHz)':>10}")
    print("-" * 80)
    for r in rows:
        d = f"{r['delay_ns']:.3f}" if r["delay_ns"] else "N/A"
        f = f"{r['fmax_mhz']:.1f}" if r["fmax_mhz"] else "N/A"
        print(f"{r['module']:<22} {r['luts']:>6} {r['ffs']:>5} {r['muxes']:>5} {r['carries']:>5} {r['brams']:>4} {r['depth']:>5} {d:>10} {f:>10}")


def write_benchmark_json(path: pathlib.Path, target: str, rows: list[dict]) -> None:
    yosys_v = subprocess.run(["yosys", "-V"], capture_output=True, text=True, check=True).stdout.strip().splitlines()[0]
    sv2v_v = subprocess.run(["sv2v", "--version"], capture_output=True, text=True, check=True).stdout.strip().splitlines()[0]
    script_sha = hashlib.sha256(pathlib.Path(__file__).read_bytes()).hexdigest()
    payload = {
        "schema_version": 1,
        "suite": "synthesis",
        "kind": "synthesis",
        "comparison": {
            "yosys": yosys_v,
            "sv2v": sv2v_v,
            "target": target,
            # Bump when synthesis commands or existing metric definitions change.
            "measurement_method": "yosys-abc9-v1",
            "configuration": [target],
            "workload_inputs": {"run_yosys.py": script_sha},
        },
        "rows": [
            {k: r[k] for k in ("name", "luts", "ffs", "muxes", "carries", "brams", "depth", "delay_ns", "fmax_mhz")}
            for r in [{**row, "name": row["module"]} for row in rows]
        ],
        "sizes": [],
    }
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(payload, indent=2) + "\n", encoding="utf-8")


def main() -> int:
    ap = argparse.ArgumentParser(description="sv2v + Yosys FPGA synthesis & timing report")
    ap.add_argument("--target", default="gowin", choices=sorted(TARGETS))
    ap.add_argument("--aes-impl", default=os.environ.get("AES_IMPL", "bram_tbox"), choices=AES_IMPLS)
    ap.add_argument("--sm4-impl", default=os.environ.get("SM4_IMPL", "bram_tbox"), choices=SM4_IMPLS)
    ap.add_argument("--clmul-impl", default=os.environ.get("CLMUL_IMPL", "karatsuba"), choices=CLMUL_IMPLS)
    ap.add_argument("--queue-depth", type=int, default=2)
    ap.add_argument("--summary-only", action="store_true")
    ap.add_argument("--json", type=pathlib.Path, default=None, help="Write benchmark artifact JSON")
    ap.add_argument("modules", nargs="+")
    args = ap.parse_args()

    for tool in ("sv2v", "yosys"):
        if not shutil.which(tool):
            sys.exit(f"Error: '{tool}' not found on PATH.")

    mods = list(dict.fromkeys(m for arg in args.modules for m in GROUPS.get(arg, [ALIASES.get(arg, arg)])))
    parts = [p for p in ("" if args.aes_impl == "bram_tbox" else f"aes_{args.aes_impl}",
                         "" if args.sm4_impl == "bram_tbox" else f"sm4_{args.sm4_impl}",
                         "" if args.clmul_impl == "karatsuba" else f"clmul_{args.clmul_impl}") if p]
    suffix = ("_" + "_".join(parts)) if parts else ""
    qd_suffix = "" if args.queue_depth == 2 else f"_qd{args.queue_depth}"
    crypto_v = BUILD / args.target / f"crypto{suffix}.v"
    top_v = BUILD / args.target / f"cv32e40x_top{suffix}{qd_suffix}.src.v"
    soc_v = BUILD / args.target / f"fpga_soc_top{suffix}{qd_suffix}.src.v"
    if any(m not in TOP_MODS and m not in SOC_MODS for m in mods):
        run_sv2v(crypto_v, args.aes_impl, args.sm4_impl, args.clmul_impl)
    if any(m in TOP_MODS for m in mods):
        run_sv2v_top(top_v, args.aes_impl, args.sm4_impl, args.clmul_impl, args.queue_depth)
    if any(m in SOC_MODS for m in mods):
        run_sv2v_top(soc_v, args.aes_impl, args.sm4_impl, args.clmul_impl, args.queue_depth, include_soc=True)

    rows = []
    for mod in mods:
        print(f"[yosys:{args.target}] {mod}...", flush=True)
        src_v = soc_v if mod in SOC_MODS else (top_v if mod in TOP_MODS else crypto_v)
        row = synth_one(mod, args.target, src_v, args.queue_depth)
        rows.append(row)
        if not args.summary_only or len(mods) == 1:
            print_report(row, args.target)

    if len(rows) > 1:
        print_table(rows, args.target)

    json_out = args.json or (pathlib.Path(os.environ["BENCHMARK_RESULTS"]) if os.environ.get("BENCHMARK_RESULTS") else None)
    if json_out:
        write_benchmark_json(json_out, args.target, rows)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
