#!/usr/bin/env python3
"""Cocotb runner for RV32 Scalar Cryptography RTL unit and integration tests."""

import argparse
import os
import pathlib
import sys

from cocotb_tools.runner import get_results, get_runner

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
RTL_DIR = ROOT / "rtl"
CV32_DIR = RTL_DIR / "cv32e40x"
TB_DIR = ROOT / "tb" / "cocotb"
BUILD_DIR = ROOT / "build"
WAVE_DIR = ROOT / "waves"

AES_IMPLS = ("bram_tbox", "lut_case", "lut_tbox", "canright")
SM4_IMPLS = ("bram_tbox", "lut_case", "lut_tbox", "canright")
CLMUL_IMPLS = ("karatsuba", "reverse", "baseline")

TESTS = (
    "bitmap_unit",
    "nist_hash_unit",
    "shangmi_hash_unit",
    "aes_crypto_unit",
    "shangmi_crypto_unit",
    "clmul_unit",
    "xperm_unit",
    "fifo_ctrl",
    "decoder",
    "datapath",
    "controller",
    "coprocessor",
)

QUEUE_DEPTH_TESTS = {"controller", "coprocessor"}


def _test_spec(test_name: str) -> tuple[str, list[pathlib.Path]]:
    """Return (hdl_toplevel, ordered_verilog_sources) for a test."""
    misc_srcs = sorted((RTL_DIR / "units" / "misc").glob("*.sv"))
    unit_srcs = sorted((RTL_DIR / "units").glob("*.sv"))
    cv32_pkg = CV32_DIR / "rtl" / "include" / "cv32e40x_pkg.sv"

    if test_name == "fifo_ctrl":
        return "fifo_ctrl", [RTL_DIR / "common" / "fifo_ctrl.sv"]

    if test_name == "datapath":
        return "crypto_datapath", [
            cv32_pkg,
            RTL_DIR / "common" / "rv32_crypto_pkg.sv",
            RTL_DIR / "common" / "rv32_utils_pkg.sv",
            *misc_srcs,
            *unit_srcs,
            RTL_DIR / "crypto_datapath.sv",
        ]

    if test_name == "controller":
        return "crypto_controller", [
            RTL_DIR / "common" / "fifo_ctrl.sv",
            RTL_DIR / "crypto_issue_queue.sv",
            RTL_DIR / "crypto_controller.sv",
        ]

    if test_name == "coprocessor":
        return "crypto_coprocessor", [
            cv32_pkg,
            RTL_DIR / "common" / "rv32_crypto_pkg.sv",
            RTL_DIR / "common" / "rv32_utils_pkg.sv",
            RTL_DIR / "common" / "fifo_ctrl.sv",
            *misc_srcs,
            *unit_srcs,
            RTL_DIR / "crypto_decoder.sv",
            RTL_DIR / "crypto_issue_queue.sv",
            RTL_DIR / "crypto_controller.sv",
            RTL_DIR / "crypto_datapath.sv",
            RTL_DIR / "crypto_coprocessor.sv",
        ]

    extra_sources = {
        "clmul_unit": [
            "units/misc/clmul_cores.sv",
        ],
        "aes_crypto_unit": [
            "units/misc/aes_mixcolumn.sv",
            "units/misc/aes_sbox.sv",
            "units/misc/aes_sbox_canright.sv",
            "units/misc/aes_tbox.sv",
            "units/misc/aes_tbox_bram.sv",
            "units/misc/aes_cores.sv",
        ],
        "shangmi_crypto_unit": [
            "units/misc/sm4_sbox.sv",
            "units/misc/sm4_sbox_canright.sv",
            "units/misc/sm4_tbox.sv",
            "units/misc/sm4_tbox_bram.sv",
            "units/misc/sm4_cores.sv",
        ],
    }

    if test_name == "decoder":
        toplevel = "crypto_decoder"
        unit_src = "crypto_decoder.sv"
    else:
        toplevel = test_name
        unit_src = f"units/{test_name}.sv"

    rel_sources = [
        "common/rv32_crypto_pkg.sv",
        "common/rv32_utils_pkg.sv",
        *extra_sources.get(test_name, []),
        unit_src,
    ]
    return toplevel, [RTL_DIR / rel for rel in rel_sources]


def _impl_defines(aes_impl: str, sm4_impl: str, clmul_impl: str) -> dict[str, int]:
    defines: dict[str, int] = {}
    if aes_impl != "bram_tbox":
        defines[f"AES_IMPL_{aes_impl.upper()}"] = 1
    if sm4_impl != "bram_tbox":
        defines[f"SM4_IMPL_{sm4_impl.upper()}"] = 1
    if clmul_impl != "karatsuba":
        defines[f"CLMUL_IMPL_{clmul_impl.upper()}"] = 1
    return defines


def _sim_build_dir(
    test_name: str,
    aes_impl: str,
    sm4_impl: str,
    clmul_impl: str,
    queue_depth: int,
    waves: bool,
) -> pathlib.Path:
    parts = [f"sim_{test_name}"]
    if aes_impl != "bram_tbox":
        parts.append(f"aes_{aes_impl}")
    if sm4_impl != "bram_tbox":
        parts.append(f"sm4_{sm4_impl}")
    if clmul_impl != "karatsuba":
        parts.append(f"clmul_{clmul_impl}")
    if test_name in QUEUE_DEPTH_TESTS and queue_depth != 2:
        parts.append(f"qd{queue_depth}")
    if waves:
        parts.append("waves")
    return BUILD_DIR / "_".join(parts)


def run_test(test_name: str, args: argparse.Namespace) -> tuple[int, int]:
    toplevel, sources = _test_spec(test_name)
    for src in sources:
        if not src.is_file():
            if CV32_DIR in src.parents:
                sys.exit(
                    f"Missing CV32E40X source ({src}); run: git submodule update --init --recursive"
                )
            sys.exit(f"Missing RTL source: {src}")

    BUILD_DIR.mkdir(parents=True, exist_ok=True)
    WAVE_DIR.mkdir(parents=True, exist_ok=True)

    sim_build = _sim_build_dir(
        test_name,
        args.aes_impl,
        args.sm4_impl,
        args.clmul_impl,
        args.queue_depth,
        args.waves,
    )
    results_xml = BUILD_DIR / f"results_{test_name}.xml"
    wave_file = WAVE_DIR / f"{test_name}.fst"

    defines = _impl_defines(args.aes_impl, args.sm4_impl, args.clmul_impl)
    parameters = {"QUEUE_DEPTH": args.queue_depth} if test_name in QUEUE_DEPTH_TESTS else {}

    build_args = ["-Wall", "-Wno-UNUSEDPARAM"]
    test_args: list[str] = []
    if args.waves:
        build_args += ["--trace-fst", "--trace-structs"]
        test_args += ["--trace-file", str(wave_file)]

    # Guard against WAVES=0 in parent environment (cocotb_tools treats any non-empty string as True).
    if os.environ.get("WAVES") == "0":
        os.environ.pop("WAVES", None)

    pythonpath = str(TB_DIR)
    if existing_pp := os.environ.get("PYTHONPATH"):
        pythonpath = f"{pythonpath}{os.pathsep}{existing_pp}"

    runner = get_runner("verilator")
    runner.build(
        hdl_toplevel=toplevel,
        sources=sources,
        includes=[RTL_DIR / "common", RTL_DIR / "units"],
        defines=defines,
        parameters=parameters,
        build_args=build_args,
        timescale=("1ns", "1ps"),
        build_dir=sim_build,
        waves=args.waves,
        clean=args.clean,
    )
    runner.test(
        hdl_toplevel=toplevel,
        test_module=f"test_{test_name}",
        build_dir=sim_build,
        test_dir=ROOT,
        results_xml=str(results_xml),
        waves=args.waves,
        test_args=test_args,
        testcase=args.testcase,
        test_filter=args.test_filter,
        seed=args.seed,
        extra_env={
            "PYTHONPATH": pythonpath,
            "COCOTB_RESOLVE_X": "ZEROS",
        },
    )

    return get_results(results_xml)


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Run RV32 scalar crypto Cocotb tests.")
    parser.add_argument(
        "tests",
        nargs="*",
        help=f"Test name(s) or 'all' (supported: {', '.join(TESTS)})",
    )
    parser.add_argument("--all", action="store_true", help="Run all Cocotb tests")
    parser.add_argument("--list", action="store_true", help="List available tests and exit")
    parser.add_argument("--aes-impl", choices=AES_IMPLS, default="bram_tbox")
    parser.add_argument("--sm4-impl", choices=SM4_IMPLS, default="bram_tbox")
    parser.add_argument("--clmul-impl", choices=CLMUL_IMPLS, default="karatsuba")
    parser.add_argument("--queue-depth", type=int, default=2)
    parser.add_argument("--waves", action="store_true", help="Dump FST waveform under waves/")
    parser.add_argument("--testcase", default=None, help="Specific Cocotb testcase name(s)")
    parser.add_argument("--test-filter", default=None, help="Regex filter for Cocotb tests")
    parser.add_argument("--seed", default=None, help="Cocotb random seed")
    parser.add_argument("--clean", action="store_true", help="Clean sim_build before building")
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    if args.list:
        for name in TESTS:
            print(name)
        return 0

    if args.all or "all" in args.tests:
        selected = list(TESTS)
    elif args.tests:
        unknown = [t for t in args.tests if t not in TESTS]
        if unknown:
            sys.exit(f"Unknown test(s): {', '.join(unknown)} (supported: {', '.join(TESTS)})")
        selected = args.tests
    else:
        selected = ["bitmap_unit"]

    failed_suites: list[str] = []
    total_tests = 0
    total_failed = 0

    for test_name in selected:
        if len(selected) > 1:
            print(f"\n=== Cocotb: {test_name} ===", flush=True)
        num_tests, num_failed = run_test(test_name, args)
        total_tests += num_tests
        total_failed += num_failed
        if num_tests == 0 or num_failed > 0:
            failed_suites.append(f"{test_name} ({num_failed}/{num_tests} failed)")

    if len(selected) > 1:
        print(
            f"\nSummary: {len(selected) - len(failed_suites)}/{len(selected)} suites passed "
            f"({total_tests - total_failed}/{total_tests} tests).",
            flush=True,
        )

    if failed_suites:
        print(f"FAILED: {', '.join(failed_suites)}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
