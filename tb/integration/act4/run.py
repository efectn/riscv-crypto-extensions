
#!/usr/bin/env python3

import hashlib
import os
import platform
import re
import runpy
import shutil
import subprocess
import tempfile
from http.client import HTTPException
from pathlib import Path
from urllib.request import urlopen

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
ARCH_TESTS = HERE / "riscv-arch-tests"
CONFIG = HERE / "config"
WORK = ROOT / "build/act4"

EXTENSIONS = ("Zbkb", "Zbkc", "Zbkx", "Zknd", "Zkne", "Zknh", "Zksed", "Zksh")
MAX_CYCLES = 2_000_000
MEM_SIZE = 0x2000000
CROSS = os.getenv("CROSS_COMPILE", "riscv64-elf-")
LOCAL_SAIL = ROOT / "build/tools/sail/bin/sail_riscv_sim"
SAIL_VERSION = "0.16"
SAIL_ARCHIVE = "sail-riscv-Linux-x86_64.tar.gz"
SAIL_SHA256 = "f9bb8a32b8f3eddbdf69b3a29d96dff4ba1e77f45877165e0478418367da6bee"

def install_sail():
    if (platform.system(), platform.machine()) != ("Linux", "x86_64"):
        raise SystemExit(
            "Automatic Sail installation is available only on Linux x86-64. "
            "Install Sail and set SAIL to its executable."
        )

    url = f"https://github.com/riscv/sail-riscv/releases/download/{SAIL_VERSION}/{SAIL_ARCHIVE}"
    install_dir = LOCAL_SAIL.parents[1]
    print(f"Downloading Sail RISC-V {SAIL_VERSION} for Linux x86-64...", flush=True)
    try:
        install_dir.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=install_dir.parent, prefix="sail-") as temp:
            archive = Path(temp) / SAIL_ARCHIVE
            with urlopen(url, timeout=60) as response, archive.open("wb") as output:
                shutil.copyfileobj(response, output)
            if hashlib.sha256(archive.read_bytes()).hexdigest() != SAIL_SHA256:
                raise ValueError("release archive checksum mismatch")

            staged = Path(temp) / "install"
            staged.mkdir()
            subprocess.run(
                ["tar", "-xzf", archive, "-C", staged, "--strip-components=1"],
                check=True,
            )
            if not shutil.which(staged / "bin/sail_riscv_sim"):
                raise ValueError("release archive did not contain an executable sail_riscv_sim")
            try:
                staged.rename(install_dir)
            except OSError:
                if not shutil.which(LOCAL_SAIL):
                    raise
    except (OSError, HTTPException, subprocess.SubprocessError, ValueError) as exc:
        raise SystemExit(
            f"Could not install Sail {SAIL_VERSION}: {exc}\n"
            "Set SAIL to an existing executable or retry with GitHub access."
        ) from None

    return LOCAL_SAIL

def run(command, log, expected=(), timeout=120):
    with log.open("w") as output:
        subprocess.run(
            list(map(str, command)), cwd=ROOT, stdout=output,
            stderr=subprocess.STDOUT, check=True, timeout=timeout,
        )

    content = log.read_text()
    for message in expected:
        if message not in content:
            raise RuntimeError(f"Missing '{message}' in {log}")

def compile_test(test, output, defines, log):
    march = re.search(r"^# MARCH: (\S+)$", test.read_text(), re.M)
    if not march:
        raise ValueError(f"Missing MARCH in {test}")

    run([
        CROSS + "gcc", f"-march={march.group(1)}", "-mabi=ilp32",
        "-mcmodel=medany", "-O0", "-g", "-nostdlib", "-nostartfiles",
        "-static", "-fno-pic", "-fno-pie",
        "-Wl,--no-relax,--no-warn-rwx-segments",
        "-Wl,--defsym=__stack_size=128",
        f"-I{CONFIG}", f"-I{ARCH_TESTS / 'tests/env'}",
        f"-T{CONFIG / 'link.ld'}", "-DTEST_FLEN=0",
        f'-DTEST_FILE="{test.stem}"',
        *defines, str(test), "-o", output,
    ], log)

def run_test(test, process_signature, sail):
    dest = WORK / test.parent.name / test.stem
    dest.mkdir(parents=True, exist_ok=True)

    elf = dest / f"{test.stem}.elf"
    sig_elf = dest / f"{test.stem}.sig.elf"
    signature = dest / f"{test.stem}.sig"
    vmem = dest / f"{test.stem}.vmem"

    compile_test(test, sig_elf, [
        "-DSIGNATURE",
        "-DSAIL_CLINT_BASE_ADDRESS=0x2000000",
        "-DSAIL_SIMPLE_INTERRUPT_GENERATOR_BASE_ADDRESS=0xc000000",
    ], dest / "compile-reference.log")

    signature.unlink(missing_ok=True)
    run([
        sail, "--config", CONFIG / "sail.json",
        "--test-signature", signature, "--signature-granularity", "4",
        "--inst-limit", MAX_CYCLES, sig_elf,
    ], dest / "sail.log", ("SUCCESS", "RVCP-SUMMARY: TEST SIGRUN"))

    if not signature.is_file() or not signature.read_text().strip():
        raise RuntimeError("Sail produced an empty signature")

    process_signature(signature, 32)

    compile_test(test, elf, [
        "-DRVTEST_SELFCHECK",
        f'-DSIGNATURE_FILE="{signature.with_suffix(".results")}"',
    ], dest / "compile-selfcheck.log")

    run([
        CROSS + "objcopy", "-O", "verilog",
        "--verilog-data-width=4", elf, vmem,
    ], dest / "objcopy.log")

    run([
        ROOT / "build/cv32e40x/Vcv32e40x_top",
        0, vmem, MEM_SIZE, MAX_CYCLES,
    ], dest / "rtl.log", (
        "Program finished with return status: 0",
        "RVCP-SUMMARY: TEST PASSED",
    ))

def main():
    tests = sorted(
        test for ext in EXTENSIONS
        for test in (ARCH_TESTS / "tests/rv32i" / ext).glob("*.S")
    )
    if not tests:
        raise SystemExit("No tests found; initialize the ACT4 submodule")

    sail_override = os.getenv("SAIL")
    if sail_override:
        sail = shutil.which(sail_override)
        if sail is None:
            raise SystemExit(f"SAIL={sail_override!r} does not point to an executable.")
    else:
        sail = shutil.which("sail_riscv_sim") or shutil.which(LOCAL_SAIL) or install_sail()
    sail = Path(sail).absolute()

    WORK.mkdir(parents=True, exist_ok=True)
    print("Building CV32E40X + crypto simulator...", flush=True)
    run(["make", "cv32e40x-build"], WORK / "simulator-build.log", timeout=600)

    process_signature = runpy.run_path(
        str(ARCH_TESTS / "framework/src/act/sig_modify.py")
    )["process_signature_file"]

    failed = 0
    for test in tests:
        try:
            run_test(test, process_signature, sail)
            print(f"PASS {test.stem}", flush=True)
        except (subprocess.SubprocessError, OSError, RuntimeError, ValueError) as exc:
            failed += 1
            print(f"FAIL {test.stem}: {exc}\n  Logs: {WORK / test.parent.name / test.stem}", flush=True)

    print(f"{len(tests) - failed}/{len(tests)} passed. Logs: {WORK}")
    return int(failed > 0)


if __name__ == "__main__":
    raise SystemExit(main())
