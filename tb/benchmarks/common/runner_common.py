#!/usr/bin/env python3
"""Shared build, simulation, output-validation, and reporting helpers for RV32 benchmark runners."""

from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import threading
import time

COMMON_DIR = Path(__file__).resolve().parent
ROOT = COMMON_DIR.parents[2]
SIM = ROOT / "build/cv32e40x/Vcv32e40x_top"
ALGO_COMMON_DIR = ROOT / "tb/benchmarks/algorithms/common"
CRT0_SRC = ROOT / "sim_model/crt0.S"
LINKER_LD = ROOT / "sim_model/linker.ld"
BENCH_CASES = COMMON_DIR / "benchmark_cases.json"

RESULT_FORMAT = "{:<6} {:>8} {:>8} {:>5} {:>8} {:>8}"
COLUMNS = RESULT_FORMAT.format("Result", "Cycles", "Instr.", "CPI", "Cyc/B", "B/cyc")

ALL_CRYPTO_MNEMONICS = (
    "aes32esi", "aes32esmi", "aes32dsi", "aes32dsmi",
    "sha256sig0", "sha256sig1", "sha256sum0", "sha256sum1",
    "sha512sig0h", "sha512sig0l", "sha512sig1h", "sha512sig1l",
    "sha512sum0r", "sha512sum1r",
    "clmul", "clmulh",
    "sm3p0", "sm3p1",
    "sm4ed", "sm4ks",
)


def cross_prefix() -> str:
    return os.getenv("CROSS_COMPILE", "riscv64-elf-")


def run_cmd(command, cwd=ROOT, timeout=300, check=True):
    res = subprocess.run(
        list(map(str, command)),
        cwd=cwd,
        text=True,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        timeout=timeout,
    )
    if check and res.returncode != 0:
        raise RuntimeError(
            f"Command failed ({res.returncode}): {' '.join(map(str, command))}\n{res.stdout}"
        )
    return res


def ensure_file(path: Path, message: str):
    if not path.is_file():
        raise RuntimeError(message)


def ensure_sim(sim_path: Path = SIM):
    ensure_file(sim_path, f"Simulator missing ({sim_path}); run: make cv32e40x-build")


def file_sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def _parse_depfile(dep_path: Path) -> list[Path]:
    """Parse a GCC -MMD -MP Makefile dependency file into prerequisite paths."""
    text = dep_path.read_text(encoding="utf-8", errors="replace")
    text = text.replace("\\\n", " ")
    deps = []
    for line in text.splitlines():
        if ":" not in line:
            continue
        _, rhs = line.split(":", 1)
        for token in rhs.split():
            if token:
                deps.append(Path(token))
    return deps


def _needs_rebuild(obj: Path, dep: Path, src: Path, root: Path) -> bool:
    if not obj.is_file() or not dep.is_file():
        return True
    obj_mtime = obj.stat().st_mtime
    if src.stat().st_mtime > obj_mtime:
        return True
    try:
        prereqs = _parse_depfile(dep)
    except OSError:
        return True
    if not prereqs:
        return True
    for p in prereqs:
        full = p if p.is_absolute() else (root / p)
        if not full.is_file() or full.stat().st_mtime > obj_mtime:
            return True
    return False


def compile_objects_cached(obj_dir: Path, cc: str, common_flags: list[str],
                           sources: list[Path], crt0_src: Path = CRT0_SRC,
                           root: Path = ROOT) -> list[Path]:
    """Compile sources into obj_dir using GCC depfiles and a compiler+flags signature."""
    obj_dir.mkdir(parents=True, exist_ok=True)

    executable = shutil.which(cc)
    if executable is None:
        raise FileNotFoundError(f"Compiler not found: {cc}")
    compiler = Path(executable).resolve()
    sig_payload = json.dumps({
        "cc": cc, "compiler": str(compiler), "compiler_sha256": file_sha256(compiler),
        "flags": list(map(str, common_flags)),
    }, sort_keys=True)
    sig_hash = hashlib.sha256(sig_payload.encode("utf-8")).hexdigest()
    sig_file = obj_dir / "build_flags.sig"
    prev_sig = sig_file.read_text(encoding="utf-8").strip() if sig_file.is_file() else ""
    force_all = prev_sig != sig_hash
    if force_all:
        for stale in obj_dir.glob("*.o"):
            stale.unlink(missing_ok=True)
        for stale in obj_dir.glob("*.d"):
            stale.unlink(missing_ok=True)

    objs: list[Path] = []
    tasks: list[list[str]] = []

    all_inputs: list[tuple[Path, str]] = [(crt0_src, "crt0")]
    for src in sources:
        rel = src.relative_to(root) if src.is_relative_to(root) else src
        stem = str(rel).replace("/", "__")
        all_inputs.append((src, stem))

    for src, stem in all_inputs:
        obj = obj_dir / f"{stem}.o"
        dep = obj_dir / f"{stem}.d"
        objs.append(obj)
        if force_all or _needs_rebuild(obj, dep, src, root):
            tasks.append([
                cc, *common_flags,
                "-MMD", "-MP", "-MF", str(dep),
                "-c", str(src), "-o", str(obj),
            ])

    if tasks:
        max_workers = max(1, min(len(tasks), os.cpu_count() or 4))
        with ThreadPoolExecutor(max_workers=max_workers) as pool:
            list(pool.map(lambda cmd: run_cmd(cmd, cwd=root), tasks))

    sig_file.write_text(sig_hash + "\n", encoding="utf-8")
    return objs


def link_and_vmem(cross: str, arch: str, mem_size: int, objs: list[Path],
                  elf: Path, vmem: Path, linker_ld: Path = LINKER_LD):
    run_cmd([
        f"{cross}gcc", f"-march={arch}", "-mabi=ilp32",
        "-nostdlib", "-nostartfiles", "-static", "-Wl,--gc-sections",
        f"-Wl,--defsym=__memory_size={mem_size}",
        "-T", linker_ld,
        *objs, "-lc", "-lgcc", "-o", elf,
    ])
    run_cmd([f"{cross}objcopy", "-O", "verilog", "--verilog-data-width=4", elf, vmem])


def run_sim(vmem: Path, mem_size: int, max_cycles: int, label: str = None,
            prefix: str = None, on_line=None, timeout: int = 600,
            progress_interval: float = None, sim_path: Path = SIM,
            check_rc: bool = True):
    """Run the Verilator CV32E40X simulator with optional line streaming and timeout."""
    output: list[str] = []
    errors: list[Exception] = []
    started = time.monotonic()
    completed = 0
    if label:
        print(f"Running {label}...", file=sys.stderr, flush=True)

    def read_output(proc):
        nonlocal completed
        try:
            for line in proc.stdout:
                output.append(line)
                if prefix and line.startswith(prefix):
                    completed += 1
                    if on_line:
                        on_line(line)
        except Exception as err:
            errors.append(err)
            proc.kill()

    command = [str(sim_path), "0", str(vmem), str(mem_size), str(max_cycles)]
    with subprocess.Popen(
        command, cwd=ROOT, text=True,
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
    ) as proc:
        reader = threading.Thread(target=read_output, args=(proc,))
        reader.start()
        try:
            deadline = (started + timeout) if timeout is not None else None
            while reader.is_alive():
                if deadline is not None:
                    remaining = deadline - time.monotonic()
                    if remaining <= 0:
                        proc.kill()
                        raise subprocess.TimeoutExpired(command, timeout)
                    wait_slice = min(remaining, progress_interval) if progress_interval else remaining
                else:
                    wait_slice = progress_interval if progress_interval else 1.0
                reader.join(timeout=wait_slice)
                if reader.is_alive() and progress_interval and label:
                    elapsed = time.monotonic() - started
                    print(
                        f"  {label}: running ({elapsed:.0f}s, {completed} done)",
                        file=sys.stderr, flush=True,
                    )
            rc = proc.wait(timeout=10)
        finally:
            if proc.poll() is None:
                proc.kill()
            proc.wait()
            reader.join()

    if errors:
        raise errors[0]

    elapsed = time.monotonic() - started
    joined = "".join(output)
    if label and prefix:
        print(f"{label}: {completed} items in {elapsed:.1f}s", file=sys.stderr, flush=True)
    if check_rc and rc != 0:
        raise RuntimeError(f"{label or vmem} failed with exit code {rc} ({elapsed:.1f}s):\n{joined}")
    return subprocess.CompletedProcess(command, rc, joined), elapsed


def parse_test_lines(output: str, label: str, expected_names=None, min_count: int = 1) -> list[tuple[str, str]]:
    """Parse and strictly validate `TEST <name> <PASS|FAIL>` lines."""
    results: list[tuple[str, str]] = []
    seen: set[str] = set()
    for line in output.splitlines():
        if not line.startswith("TEST "):
            continue
        parts = line.split()
        if len(parts) != 3 or parts[2] not in ("PASS", "FAIL"):
            raise RuntimeError(f"{label}: malformed TEST line: {line!r}")
        name, status = parts[1], parts[2]
        if name in seen:
            raise RuntimeError(f"{label}: duplicate TEST entry {name!r}")
        seen.add(name)
        results.append((name, status))

    if len(results) < min_count:
        raise RuntimeError(f"{label}: expected at least {min_count} TEST rows, got {len(results)}")

    if expected_names is not None:
        exp_set = set(expected_names)
        missing = sorted(exp_set - seen)
        extra = sorted(seen - exp_set)
        if missing or extra:
            raise RuntimeError(
                f"{label}: TEST set mismatch (missing={missing}, unexpected={extra})"
            )

    failed = [name for name, st in results if st != "PASS"]
    if failed:
        raise RuntimeError(f"{label}: failed tests: {failed}")
    return results


def benchmark_keys(suite: str, *, published: bool = False) -> set[tuple[str, int]]:
    cases = json.loads(BENCH_CASES.read_text(encoding="utf-8"))
    if not published:
        return {("overhead", 0)} | {
            (name, size) for name, sizes in cases[suite].items() for size in sizes
        }
    groups = [(group, workloads) for group, workloads in cases.items()
              if group == suite or group.startswith(suite + "/")]
    if not groups:
        raise ValueError(f"Unknown benchmark suite: {suite}")
    return {
        (f"{group.split('/')[1]}/{name}" if suite == "algorithms" else name, size)
        for group, workloads in groups for name, sizes in workloads.items() for size in sizes
    }


def parse_bench_lines(output: str, label: str, expected_keys=None) -> list[tuple[str, int, int, int, str]]:
    """Parse and strictly validate `BENCH <name> <bytes_hex> <cycles_hex> <instr_hex> <PASS|FAIL>` lines."""
    rows: list[tuple[str, int, int, int, str]] = []
    seen_pairs: set[tuple[str, int]] = set()

    for line in output.splitlines():
        if not line.startswith("BENCH "):
            continue
        parts = line.split()
        if len(parts) != 6 or parts[5] not in ("PASS", "FAIL"):
            raise RuntimeError(f"{label}: malformed BENCH line: {line!r}")
        name = parts[1]
        if any(re.fullmatch(r"[0-9a-f]{16}", field) is None for field in parts[2:5]):
            raise RuntimeError(f"{label}: invalid hex in BENCH line: {line!r}")
        nbytes, cycles, instrs = (int(field, 16) for field in parts[2:5])
        status = parts[5]
        if cycles == 0 or instrs == 0:
            status = "FAIL"

        key = (name, nbytes)
        if key in seen_pairs:
            raise RuntimeError(f"{label}: duplicate BENCH row {name}/{nbytes}")
        seen_pairs.add(key)
        rows.append((name, nbytes, cycles, instrs, status))

    if not rows:
        raise RuntimeError(f"{label}: no BENCH rows emitted")

    if expected_keys is not None:
        expected = set(expected_keys)
        missing = sorted(expected - seen_pairs)
        extra = sorted(seen_pairs - expected)
        if missing or extra:
            raise RuntimeError(
                f"{label}: BENCH set mismatch (missing={missing}, unexpected={extra})"
            )

    bad = [r for r in rows if r[4] != "PASS"]
    if bad:
        raise RuntimeError(f"{label}: failing or zero-counter BENCH rows: {bad}")
    return rows


def match_bench_rows(ref_rows, cry_rows, label: str):
    """Verify reference and crypto benchmark rows match 1-to-1 in name, byte count, and validity."""
    if len(ref_rows) != len(cry_rows) or not ref_rows:
        raise RuntimeError(f"{label}: row count mismatch (ref={len(ref_rows)}, crypto={len(cry_rows)})")
    for r, c in zip(ref_rows, cry_rows):
        if r[0] != c[0] or r[1] != c[1]:
            raise RuntimeError(f"{label}: row mismatch: ref={r[:2]} vs crypto={c[:2]}")
        if any(row[1] < 0 or row[2] <= 0 or row[3] <= 0 or row[4] != "PASS" for row in (r, c)):
            raise RuntimeError(f"{label}: invalid row {r[0]}: ref={r} crypto={c}")


def verify_elf_instructions(elf: Path, is_crypto: bool, expected_insns=(),
                            forbidden_insns=None, cross: str = None):
    """Check disassembly of an ELF for expected (crypto) or forbidden (reference) instructions."""
    prefix = cross if cross is not None else cross_prefix()
    dis = run_cmd([f"{prefix}objdump", "-d", elf]).stdout
    tokens = set(re.findall(r"(?:^|[\t ])([a-z][a-z0-9.]+)\t", dis, re.MULTILINE))
    if not is_crypto:
        check_set = forbidden_insns if forbidden_insns is not None else ALL_CRYPTO_MNEMONICS
        found = [m for m in check_set if m in tokens]
        if found:
            raise RuntimeError(f"Reference ELF {elf} unexpectedly contains crypto instructions: {found}")
    else:
        missing = [m for m in expected_insns if m not in tokens]
        if missing:
            present = sorted(tokens.intersection(set(ALL_CRYPTO_MNEMONICS) | set(expected_insns)))
            raise RuntimeError(
                f"Crypto ELF {elf} missing expected instructions: {missing} (found: {present})"
            )


def format_bench_result(status: str, nbytes: int, cycles: int, instrs: int,
                        bpc_digits: int = 4) -> str:
    cpi = f"{cycles / instrs:5.2f}" if instrs else f"{'-':>5}"
    if nbytes > 0 and cycles > 0:
        cpb = f"{cycles / nbytes:8.2f}"
        bpc = f"{nbytes / cycles:8.{bpc_digits}f}"
    else:
        cpb = f"{'-':>8}"
        bpc = f"{'-':>8}"
    return RESULT_FORMAT.format(status, cycles, instrs, cpi, cpb, bpc)


def print_comparison_table(title: str, ref_rows, cry_rows, name_width: int = 22,
                           bpc_digits: int = 4):
    match_bench_rows(ref_rows, cry_rows, title)
    print(f"\n=== {title} ===")
    print(
        f"{'Test':<{name_width}} {'Bytes':>6} | "
        f"{'Reference: ' + COLUMNS:<48} | "
        f"{'Crypto: ' + COLUMNS:<48} | {'Speedup':>7}"
    )
    print("-" * (name_width + 119))
    for r, c in zip(ref_rows, cry_rows):
        name, nbytes = r[0], r[1]
        sp = f"{r[2] / c[2]:6.2f}x" if (c[2] and name != "overhead") else f"{'-':>7}"
        print(
            f"{name:<{name_width}} {nbytes:>6} | "
            f"{format_bench_result(r[4], nbytes, r[2], r[3], bpc_digits)} | "
            f"{format_bench_result(c[4], nbytes, c[2], c[3], bpc_digits)} | {sp}"
        )


def elf_sections(elf: Path) -> dict[str, int]:
    sections = dict.fromkeys(("text", "rodata", "data", "bss"), 0)
    for line in run_cmd([cross_prefix() + "size", "-A", elf]).stdout.splitlines():
        fields = line.split()
        if len(fields) >= 2 and fields[0].startswith(".") and fields[0][1:] in sections:
            sections[fields[0][1:]] = int(fields[1])
    return sections


def export_benchmark(suite, ref_rows, cry_rows, *, elfs=(), input_files=(), configuration):
    """Write the validated measurements for Pages when BENCHMARK_RESULTS is set."""
    output = os.getenv("BENCHMARK_RESULTS")
    if not output:
        return
    match_bench_rows(ref_rows, cry_rows, suite)
    rows = [
        {"name": r[0], "bytes": r[1], "ref_cycles": r[2], "ref_instrs": r[3],
         "crypto_cycles": c[2], "crypto_instrs": c[3]}
        for r, c in zip(ref_rows, cry_rows) if r[0] != "overhead" and not r[0].endswith("/overhead")
    ]
    keys = {(row["name"], row["bytes"]) for row in rows}
    if len(keys) != len(rows) or keys != benchmark_keys(suite, published=True):
        raise RuntimeError(f"{suite}: exported workload set does not match benchmark_cases.json")
    verilator = os.getenv("BENCHMARK_VERILATOR_VERSION")
    if not verilator:
        verilator = run_cmd(["verilator", "--version"]).stdout.strip()
    payload = {
        "schema_version": 1,
        "suite": suite,
        "comparison": {
            "compiler": run_cmd([cross_prefix() + "gcc", "--version"]).stdout.splitlines()[0],
            "verilator": verilator,
            "configuration": configuration,
            "workload_inputs": {
                str(path.relative_to(ROOT)): file_sha256(path)
                for path in (*input_files, ALGO_COMMON_DIR / "bench.c", ALGO_COMMON_DIR / "bench.h")
            },
        },
        "simulator_sha256": file_sha256(SIM),
        "rows": rows,
        "sizes": [{"label": elf.parent.name, **elf_sections(elf)} for elf in elfs],
    }
    destination = Path(output)
    destination.write_text(json.dumps(payload, indent=2) + "\n", encoding="utf-8")


def export_microbenchmark(suite, bench_rows, *, elfs=(), input_files=(), configuration):
    """Write validated single-variant microbenchmark measurements when BENCHMARK_RESULTS is set."""
    output = os.getenv("BENCHMARK_RESULTS")
    if not output:
        return
    rows = [
        {"name": r[0], "crypto_ops": r[1], "cycles": r[2], "instrs": r[3]}
        for r in bench_rows if r[0] != "overhead" and not r[0].endswith("/overhead")
    ]
    keys = {(row["name"], row["crypto_ops"]) for row in rows}
    if len(keys) != len(rows) or keys != benchmark_keys(suite, published=True):
        raise RuntimeError(f"{suite}: exported microbenchmark set does not match benchmark_cases.json")
    verilator = os.getenv("BENCHMARK_VERILATOR_VERSION")
    if not verilator:
        verilator = run_cmd(["verilator", "--version"]).stdout.strip()
    payload = {
        "schema_version": 1,
        "suite": suite,
        "kind": "microbenchmark",
        "comparison": {
            "compiler": run_cmd([cross_prefix() + "gcc", "--version"]).stdout.splitlines()[0],
            "verilator": verilator,
            "configuration": configuration,
            "workload_inputs": {
                str(path.relative_to(ROOT)): file_sha256(path)
                for path in (*input_files, ALGO_COMMON_DIR / "bench.c", ALGO_COMMON_DIR / "bench.h")
            },
        },
        "simulator_sha256": file_sha256(SIM),
        "rows": rows,
        "sizes": [{"label": elf.parent.name, **elf_sections(elf)} for elf in elfs],
    }
    destination = Path(output)
    destination.write_text(json.dumps(payload, indent=2) + "\n", encoding="utf-8")


def ensure_tf_psa_generated(gen_dir: Path, mbedtls_dir: Path, tf_psa_dir: Path):
    """Generate TF-PSA-Crypto driver wrappers and config checks when missing or stale."""
    gen_dir.mkdir(parents=True, exist_ok=True)
    jobs = [
        (
            gen_dir / "psa_crypto_driver_wrappers_no_static.c",
            tf_psa_dir / "scripts/generate_driver_wrappers.py",
        ),
        (
            gen_dir / "tf_psa_crypto_config_check_final.h",
            tf_psa_dir / "scripts/generate_config_checks.py",
        ),
        (
            gen_dir / "mbedtls_config_check_final.h",
            mbedtls_dir / "scripts/generate_config_checks.py",
        ),
    ]
    for out_file, script in jobs:
        if not out_file.is_file() or out_file.stat().st_mtime < script.stat().st_mtime:
            run_cmd([sys.executable, script, gen_dir])


def collect_tf_psa_sources(tf_psa_dir: Path, gen_dir: Path, is_crypto: bool,
                           skip_core_srcs: set[str], replaced_builtin_srcs: set[str],
                           extra_crypto_srcs: list[Path]) -> list[Path]:
    """Collect TF-PSA-Crypto core, dispatch, and builtin sources with optional RV32 crypto overrides."""
    sources: list[Path] = []
    for p in sorted((tf_psa_dir / "core").glob("*.c")):
        if p.name not in skip_core_srcs:
            sources.append(p)
    sources.append(gen_dir / "psa_crypto_driver_wrappers_no_static.c")

    for subdir in ("platform", "utilities", "extras", "dispatch"):
        d = tf_psa_dir / subdir
        if d.is_dir():
            sources.extend(sorted(d.glob("*.c")))

    for p in sorted((tf_psa_dir / "drivers/builtin/src").glob("*.c")):
        if is_crypto and p.name in replaced_builtin_srcs:
            continue
        sources.append(p)

    if is_crypto:
        sources.extend(extra_crypto_srcs)
    return sources
