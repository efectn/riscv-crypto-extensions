#!/usr/bin/env python3
import argparse
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))

from synth.run_yosys import run_sv2v_top  # noqa: E402


def run_logged(command: list[str], build_dir: pathlib.Path, log_name: str, **kwargs) -> None:
    log_path = build_dir / log_name
    print(f"{command[0]} output: {log_path}", flush=True)
    with log_path.open("w", encoding="utf-8") as log:
        result = subprocess.run(command, cwd=build_dir, stdout=log, stderr=subprocess.STDOUT, **kwargs)
    if result.returncode:
        raise SystemExit(f"{command[0]} failed with exit status {result.returncode}. See {log_path}")


def main() -> None:
    argparse.ArgumentParser(description=__doc__).parse_args()

    missing = [tool for tool in ("sv2v", "yosys", "gw_sh") if not shutil.which(tool)]
    if missing:
        raise SystemExit(f"Required tools missing from PATH: {', '.join(missing)}")

    build_root = ROOT / "build" / "gowin"
    build_root.mkdir(parents=True, exist_ok=True)
    build_dir = pathlib.Path(tempfile.mkdtemp(prefix="run-", dir=build_root))

    print(f"Generating Verilog in {build_dir}", flush=True)
    run_sv2v_top(
        build_dir / "fpga_soc_top.src.v",
        "bram_tbox",
        "bram_tbox",
        "karatsuba",
        include_soc=True,
        extra_defines=("-DGOWIN_RPLL",),
    )

    # Resolve sv2v's hierarchical OBI references before feeding Verilog to Gowin.
    run_logged(
        [
            "yosys", "-Q", "-T", "-p",
            "read_verilog -lib +/gowin/cells_sim.v; read_verilog fpga_soc_top.src.v; "
            "hierarchy -check -top fpga_soc_top; "
            "proc; flatten; opt; write_verilog -noattr -norename fpga_soc_top.v",
        ],
        build_dir,
        "flatten.log",
    )

    env = os.environ.copy()
    if sys.platform.startswith("linux"):
        env["QT_QPA_PLATFORM"] = "offscreen"
        env.pop("DISPLAY", None)
        env.pop("WAYLAND_DISPLAY", None)
    run_logged(["gw_sh", str(ROOT / "fpga" / "gowin" / "build.tcl")], build_dir, "gowin.log", env=env)

    pnr_dir = build_dir / "impl" / "pnr"
    bitstream = pnr_dir / "fpga_soc_top.fs"
    if not bitstream.is_file() or bitstream.stat().st_size == 0:
        raise SystemExit(f"Gowin did not produce a bitstream. See {build_dir / 'gowin.log'}")
    print(f"Bitstream: {bitstream}")
    print(f"Timing report: {pnr_dir / 'fpga_soc_top.tr.html'}")


if __name__ == "__main__":
    main()
