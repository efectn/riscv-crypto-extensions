#!/usr/bin/env python3
"""Publish validated benchmark result artifacts and their run history."""

import argparse
import hashlib
import json
import math
from pathlib import Path
import shutil
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tb/benchmarks/common"))
import runner_common as rc  # noqa: E402

SUITES = {
    "algorithms": "Algorithms",
    "bearssl-bench": "BearSSL Primitives",
    "bearssl-tls": "BearSSL TLS 1.2",
    "mbedtls-bench": "Mbed TLS Primitives",
    "mbedtls-tls": "Mbed TLS TLS 1.2/1.3",
    "wolfssl-bench": "wolfCrypt Primitives",
    "wolfssl-tls": "wolfSSL TLS 1.2/1.3",
    "wolfssl-tls-ecdsa": "wolfSSL TLS with ECDSA",
    "wolfssl-dtls": "wolfSSL DTLS 1.3",
    "wolfboot-bench": "wolfBoot Secure Boot",
    "mcuboot-bench": "MCUboot Secure Boot",
    "instructions": "Instruction Streams",
    "synthesis": "FPGA Synthesis",
}


# These historical runners used the same synthesis commands and existing metrics.
# They added modules, selectable RTL implementations or BRAM reporting.
LEGACY_SYNTH_RUNNERS = {
    "719b5f442a60490bb4c5789575fd09b3de69661727d2caf45ea24d96e2507977",  # 12468b7
    "5add943b5c63b5299614a869adcc40bc8ad6a09fc6312ded386e821c57fd6c62",  # 42e7320
    "19d617bcad0b85b94484436490962710c027eb78aea78a44ac0a6ea3c888801d",  # 0476184
    "a26a8528bc33e304b165b15778cd63ee562a269c67d392792b51062c5d6bcfa2",  # 249f1fb
    "19917c6b976036ea9eddac85375eaaac4867f69123911769809a98477044854a",  # 3188146
}


def comparison_id(comparison: dict, kind: str) -> str:
    if kind == "synthesis":
        inputs = comparison.get("workload_inputs", {})
        method = comparison.get("measurement_method")
        if method is None and inputs.get("run_yosys.py") in LEGACY_SYNTH_RUNNERS:
            method = "yosys-abc9-v1"
        if method:
            comparison = {**comparison, "measurement_method": method,
                          "workload_inputs": {key: value for key, value in inputs.items()
                                              if key != "run_yosys.py"}}
    return hashlib.sha256(json.dumps(comparison, sort_keys=True).encode()).hexdigest()


def load_suite(path: Path) -> dict:
    result = json.loads(path.read_text(encoding="utf-8"))
    suite = path.stem
    if result.get("schema_version") != 1 or result.get("suite") != suite or suite not in SUITES:
        raise ValueError(f"{path}: invalid benchmark artifact version or suite")
    kind = result.get("kind", "comparison")
    if kind not in ("comparison", "microbenchmark", "synthesis"):
        raise ValueError(f"{path}: invalid benchmark kind {kind!r}")

    comparison = result.get("comparison")
    req_meta = ("yosys", "sv2v", "target") if kind == "synthesis" else ("compiler", "verilator")
    if (not isinstance(comparison, dict)
            or not all(isinstance(comparison.get(key), str) and comparison[key] for key in req_meta)
            or not isinstance(comparison.get("configuration"), list)
            or not comparison["configuration"]
            or not isinstance(comparison.get("workload_inputs"), dict)
            or not comparison["workload_inputs"]):
        raise ValueError(f"{path}: missing comparison metadata")

    rows = []
    keys = set()
    if kind == "synthesis":
        int_fields = ("luts", "ffs", "muxes", "carries", "depth")
        opt_int_fields = ("brams",)
        flt_fields = ("delay_ns", "fmax_mhz")
        req_fields = {"name", *int_fields, *flt_fields}
        allowed_fields = req_fields | set(opt_int_fields)
        for raw in result["rows"]:
            if not (req_fields <= set(raw) <= allowed_fields):
                raise ValueError(f"{path}: unexpected synthesis row fields")
            name = raw["name"]
            if not isinstance(name, str) or not name or name in keys:
                raise ValueError(f"{path}: invalid or duplicate module {name!r}")
            keys.add(name)
            brams = raw.get("brams")
            if (any(type(raw[f]) is not int or raw[f] < 0 for f in int_fields)
                    or ("brams" in raw and (type(brams) is not int or brams < 0))):
                raise ValueError(f"{path}: invalid resource counts for {name}")
            if any(raw[f] is not None and (not isinstance(raw[f], (int, float)) or raw[f] <= 0) for f in flt_fields):
                raise ValueError(f"{path}: invalid timing for {name}")
            rows.append({**raw, "id": name, "target": comparison["target"], "status": "PASS"})
        if not rows:
            raise ValueError(f"{path}: empty synthesis rows")
    elif kind == "microbenchmark":
        for raw in result["rows"]:
            if set(raw) != {"name", "crypto_ops", "cycles", "instrs"}:
                raise ValueError(f"{path}: unexpected benchmark row fields")
            name, crypto_ops, cycles, instrs = raw["name"], raw["crypto_ops"], raw["cycles"], raw["instrs"]
            if not isinstance(name, str) or type(crypto_ops) is not int or crypto_ops < 0:
                raise ValueError(f"{path}: invalid workload identity")
            key = name, crypto_ops
            if key in keys:
                raise ValueError(f"{path}: duplicate workload {key}")
            keys.add(key)
            if type(cycles) is not int or cycles <= 0 or type(instrs) is not int or instrs <= 0:
                raise ValueError(f"{path}: invalid counters for {key}")
            rows.append({
                **raw, "id": name, "status": "PASS",
                "cpi": cycles / instrs,
                "cycles_per_crypto": cycles / crypto_ops if crypto_ops else None,
            })
    else:
        counter_fields = ("ref_cycles", "ref_instrs", "crypto_cycles", "crypto_instrs")
        for raw in result["rows"]:
            if set(raw) != {"name", "bytes", *counter_fields}:
                raise ValueError(f"{path}: unexpected benchmark row fields")
            name, nbytes = raw["name"], raw["bytes"]
            if not isinstance(name, str) or type(nbytes) is not int or nbytes < 0:
                raise ValueError(f"{path}: invalid workload identity")
            key = name, nbytes
            if key in keys:
                raise ValueError(f"{path}: duplicate workload {key}")
            keys.add(key)
            counts = [raw[field] for field in counter_fields]
            if any(type(count) is not int or count <= 0 for count in counts):
                raise ValueError(f"{path}: invalid counters for {key}")
            ref_cycles, ref_instrs, crypto_cycles, crypto_instrs = counts
            rows.append({
                **raw, "id": f"{name}@{nbytes}" if nbytes else name,
                "ref_status": "PASS", "crypto_status": "PASS",
                "ref_cpi": ref_cycles / ref_instrs, "crypto_cpi": crypto_cycles / crypto_instrs,
                "ref_cpb": ref_cycles / nbytes if nbytes else None,
                "crypto_cpb": crypto_cycles / nbytes if nbytes else None,
                "speedup": ref_cycles / crypto_cycles,
            })
    if kind != "synthesis":
        expected = rc.benchmark_keys(suite, published=True)
        if keys != expected:
            raise ValueError(f"{path}: missing workloads {sorted(expected - keys)}, unexpected {sorted(keys - expected)}")

    sizes = []
    for size in result.get("sizes", []):
        sections = {name: size[name] for name in ("text", "rodata", "data", "bss")}
        if any(type(value) is not int or value < 0 for value in sections.values()):
            raise ValueError(f"{path}: invalid ELF size for {size['label']}")
        sizes.append({"label": size["label"], **sections, "total": sum(sections.values())})

    return {
        "id": suite, "label": SUITES[suite], "kind": kind, "order": list(SUITES).index(suite),
        "comparison_id": comparison_id(comparison, kind), "comparison": comparison,
        "simulator_sha256": result.get("simulator_sha256", ""),
        "rows": rows, "sizes": sizes,
    }


def merge_history(existing: list, new_entry: dict, max_runs: int) -> list:
    # Retries of an Actions run replace that run. Separate dispatches keep their own datasets.
    run_url = new_entry["run_url"]
    history = []
    for entry in existing:
        if run_url and entry.get("run_url") == run_url:
            continue
        # The site carries the current raw logs. Older logs belong to their Actions run.
        suites = {suite_id: {key: value for key, value in suite.items() if key != "raw_log"}
                  for suite_id, suite in entry["suites"].items()}
        synthesis = suites.get("synthesis")
        if synthesis and synthesis.get("kind") == "synthesis" and synthesis.get("comparison"):
            synthesis["comparison_id"] = comparison_id(synthesis["comparison"], "synthesis")
        history.append({**entry, "suites": suites})
    return [*history, new_entry][-max_runs:]


def read_history(path: Path | None) -> list:
    if path is None:
        return []
    loaded = json.loads(path.read_text(encoding="utf-8"))
    if isinstance(loaded, dict):
        if loaded.get("schema_version") not in (1, 2):
            raise ValueError(f"{path}: unsupported history schema")
        loaded = loaded["runs"]
    if not isinstance(loaded, list):
        raise ValueError(f"{path}: invalid benchmark history")
    return loaded


def main():
    parser = argparse.ArgumentParser(description="Build GitHub Pages benchmark dashboard")
    parser.add_argument("--results-dir", type=Path, required=True, help="Directory containing suite JSON artifacts")
    parser.add_argument("--logs-dir", type=Path, help="Directory containing the matching suite logs")
    parser.add_argument("--template-dir", type=Path, required=True)
    parser.add_argument("--out-dir", type=Path, required=True)
    parser.add_argument("--prev-history", type=Path)
    parser.add_argument("--expected-matrix", help="Actions matrix JSON with the suites selected for this run")
    parser.add_argument("--commit", required=True)
    parser.add_argument("--commit-msg", default="")
    parser.add_argument("--branch", default="main")
    parser.add_argument("--timestamp", required=True)
    parser.add_argument("--run-url", default="")
    parser.add_argument("--max-runs", type=int, default=20)
    args = parser.parse_args()
    if args.max_runs < 1:
        parser.error("--max-runs must be positive")

    logs = args.logs_dir or args.results_dir
    suites = {}
    for path in sorted(args.results_dir.glob("*.json")):
        suite = load_suite(path)
        log = logs / f"{path.stem}.log"
        if not log.is_file():
            raise ValueError(f"Missing log for {path.stem}: {log}")
        suite["raw_log"] = f"logs/{log.name}"
        suites[path.stem] = suite

    if not suites:
        raise ValueError(f"No benchmark results found in {args.results_dir}")
    if args.expected_matrix:
        expected = {job["id"] for job in json.loads(args.expected_matrix)["include"]}
        if set(suites) != expected:
            raise ValueError(f"Expected suites {sorted(expected)}, got {sorted(suites)}")

    workloads = [row for suite in suites.values() for row in suite["rows"]]
    speedup_rows = [row for row in workloads if row.get("speedup") is not None]
    entry = {
        "commit": args.commit, "short_sha": args.commit[:7],
        "commit_msg": args.commit_msg.strip(), "branch": args.branch,
        "timestamp": args.timestamp, "run_url": args.run_url, "suites": suites,
        "summary": {
            "suites": len(suites), "workloads": len(workloads), "passed": len(workloads),
            "geomean_speedup": (
                math.exp(sum(math.log(row["speedup"]) for row in speedup_rows) / len(speedup_rows))
                if speedup_rows else None
            ),
            "max_speedup": max(row["speedup"] for row in speedup_rows) if speedup_rows else None,
        },
    }
    runs = merge_history(read_history(args.prev_history), entry, args.max_runs)

    shutil.copytree(args.template_dir, args.out_dir, dirs_exist_ok=True)
    data_dir = args.out_dir / "data"
    data_dir.mkdir(exist_ok=True)
    payload = {"schema_version": 2, "generated_at": args.timestamp, "runs": runs}
    (data_dir / "history.json").write_text(json.dumps(payload, indent=2) + "\n", encoding="utf-8")

    logs_out = args.out_dir / "logs"
    logs_out.mkdir(exist_ok=True)
    for suite in suites:
        name = f"{suite}.log"
        shutil.copy2(logs / name, logs_out / name)

    print(f"Built {args.out_dir}: {len(runs)} run(s), {len(suites)} suites, {len(workloads)} validated workloads")


if __name__ == "__main__":
    main()
