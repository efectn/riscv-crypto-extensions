#!/usr/bin/env python3
"""Cocotb runner for Tang Nano 20K FPGA SoC RTL unit and integration tests."""

import argparse
import os
import pathlib
import shutil
import sys

from cocotb_tools.runner import get_results, get_runner

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
RTL_DIR = ROOT / "rtl"
CV32_DIR = RTL_DIR / "cv32e40x"
FPGA_RTL = ROOT / "fpga" / "rtl"
FPGA_TB = ROOT / "fpga" / "tb"
BUILD_DIR = ROOT / "build" / "fpga_sim"
WAVE_DIR = ROOT / "waves"

UART_SRCS = [
    FPGA_RTL / "uart" / "uart_baud_gen.sv",
    FPGA_RTL / "uart" / "uart_rx.sv",
    FPGA_RTL / "uart" / "uart_tx.sv",
    FPGA_RTL / "uart" / "uart_fifo.sv",
    FPGA_RTL / "uart" / "uart_core.sv",
]

TESTS = (
    "crc32",
    "uart_core",
    "uart_core_27m",
    "bram_sp",
    "gpio_debounce",
    "uart_bootloader",
    "fpga_soc_e2e",
)


def _cpu_crypto_srcs() -> list[pathlib.Path]:
    cv32_rtl = CV32_DIR / "rtl"
    cv32_if = [cv32_rtl / "cv32e40x_if_c_obi.sv", cv32_rtl / "cv32e40x_if_xif.sv"]
    return [
        cv32_rtl / "include" / "cv32e40x_pkg.sv",
        *cv32_if,
        *[p for p in sorted(cv32_rtl.glob("*.sv")) if p not in cv32_if],
        ROOT / "synth" / "cv32e40x_fpga_clock_gate.sv",
        RTL_DIR / "common" / "rv32_crypto_pkg.sv",
        RTL_DIR / "common" / "rv32_utils_pkg.sv",
        *sorted((RTL_DIR / "units" / "misc").glob("*.sv")),
        *sorted((RTL_DIR / "units").glob("*.sv")),
        RTL_DIR / "common" / "fifo_ctrl.sv",
        RTL_DIR / "crypto_issue_queue.sv",
        RTL_DIR / "crypto_decoder.sv",
        RTL_DIR / "crypto_controller.sv",
        RTL_DIR / "crypto_datapath.sv",
        RTL_DIR / "crypto_coprocessor.sv",
        RTL_DIR / "cv32e40x_top.sv",
    ]


def _test_spec(test_name: str) -> tuple[str, str, list[pathlib.Path], dict[str, int]]:
    """Return (hdl_toplevel, test_module, sources, parameters)."""
    if test_name == "crc32":
        return "crc32", "test_crc32", [FPGA_RTL / "crc32.sv"], {}

    if test_name == "uart_core":
        return (
            "uart_core",
            "test_uart_core",
            UART_SRCS,
            {"CLK_FREQ_HZ": 1_600_000, "BAUD_RATE": 100_000},
        )

    if test_name == "uart_core_27m":
        return (
            "uart_core",
            "test_uart_core",
            UART_SRCS,
            {"CLK_FREQ_HZ": 27_000_000, "BAUD_RATE": 115_200},
        )

    if test_name == "bram_sp":
        return "bram_sp", "test_bram", [FPGA_RTL / "bram_sp.sv"], {}

    if test_name == "gpio_debounce":
        return "gpio_debounce", "test_gpio_debounce", [FPGA_RTL / "gpio_debounce.sv"], {"DEBOUNCE_CYCLES": 5}

    if test_name == "uart_bootloader":
        return (
            "uart_bootloader",
            "test_uart_bootloader",
            [FPGA_RTL / "crc32.sv", FPGA_RTL / "uart_bootloader.sv"],
            {"CLK_FREQ_HZ": 27_000_000, "IMEM_WORDS": 256, "DMEM_WORDS": 256, "RX_TIMEOUT_CYCLES": 64},
        )

    if test_name == "fpga_soc_e2e":
        fpga_srcs = [
            *UART_SRCS,
            FPGA_RTL / "crc32.sv",
            FPGA_RTL / "bram_sp.sv",
            FPGA_RTL / "gpio_debounce.sv",
            FPGA_RTL / "uart_bootloader.sv",
            FPGA_RTL / "soc_bus_interconnect.sv",
            FPGA_RTL / "fpga_soc_top.sv",
        ]
        return (
            "fpga_soc_top",
            "test_fpga_soc_e2e",
            [*_cpu_crypto_srcs(), *fpga_srcs],
            {
                "CLK_FREQ_HZ": 1_600_000,
                "BAUD_RATE": 100_000,
                "DEBOUNCE_CYCLES": 5,
                "IMEM_WORDS": 4096,
                "DMEM_WORDS": 4096,
            },
        )

    raise ValueError(f"Unknown test: {test_name}")


def run_test(test_name: str, args: argparse.Namespace) -> tuple[int, int]:
    toplevel, test_module, sources, parameters = _test_spec(test_name)
    BUILD_DIR.mkdir(parents=True, exist_ok=True)
    WAVE_DIR.mkdir(parents=True, exist_ok=True)

    sim_build = BUILD_DIR / (f"sim_{test_name}_waves" if args.waves else f"sim_{test_name}")
    if args.clean and sim_build.exists():
        shutil.rmtree(sim_build)

    results_xml = BUILD_DIR / f"results_{test_name}.xml"
    wave_file = WAVE_DIR / f"fpga_{test_name}.fst"

    build_args = ["-Wno-fatal"] if test_name == "fpga_soc_e2e" else ["-Wall", "-Wno-UNUSEDPARAM"]
    test_args: list[str] = []
    if args.waves:
        build_args += ["--trace-fst", "--trace-structs"]
        test_args += ["--trace-file", str(wave_file)]

    if os.environ.get("WAVES") == "0":
        os.environ.pop("WAVES", None)

    pythonpath = str(FPGA_TB)
    if existing_pp := os.environ.get("PYTHONPATH"):
        pythonpath = f"{pythonpath}{os.pathsep}{existing_pp}"

    extra_env = {"PYTHONPATH": pythonpath}
    if "CLK_FREQ_HZ" in parameters and "BAUD_RATE" in parameters:
        extra_env["UART_BIT_CLKS"] = str(parameters["CLK_FREQ_HZ"] / parameters["BAUD_RATE"])

    runner = get_runner("verilator")
    runner.build(
        hdl_toplevel=toplevel,
        sources=sources,
        parameters=parameters,
        build_args=build_args,
        timescale=("1ns", "1ps"),
        build_dir=sim_build,
        waves=args.waves,
    )
    runner.test(
        hdl_toplevel=toplevel,
        test_module=test_module,
        build_dir=sim_build,
        test_dir=ROOT,
        results_xml=results_xml,
        test_args=test_args,
        waves=args.waves,
        extra_env=extra_env,
    )
    return get_results(results_xml)


def main() -> int:
    parser = argparse.ArgumentParser(description="Run FPGA SoC Cocotb tests")
    parser.add_argument("tests", nargs="*", help="Test names or 'all'")
    parser.add_argument("--all", action="store_true", help="Run all FPGA tests")
    parser.add_argument("--waves", action="store_true", help="Enable FST waves")
    parser.add_argument("--clean", action="store_true", help="Clean sim build dirs first")
    args = parser.parse_args()

    selected = list(TESTS) if (args.all or not args.tests or "all" in args.tests) else args.tests
    total_tests = 0
    total_failed = 0
    for name in selected:
        if name not in TESTS:
            sys.exit(f"Unknown FPGA test '{name}'. Available: {', '.join(TESTS)}")
        n_tests, n_failed = run_test(name, args)
        total_tests += n_tests
        total_failed += n_failed

    print(f"\nFPGA Cocotb summary: {total_tests - total_failed}/{total_tests} passed")
    return 1 if total_failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
