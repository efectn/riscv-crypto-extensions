"""Regression checks for the runner and Pages benchmark contracts."""

import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

import build_pages
import runner_common as rc


class RunnerTests(unittest.TestCase):
    def test_missing_or_duplicate_tests(self):
        for output in ("", "TEST a PASS\n", "TEST a PASS\nTEST a PASS\n"):
            with self.subTest(output=output), self.assertRaises(RuntimeError):
                rc.parse_test_lines(output, "synthetic", expected_names=("a", "b"))

    def test_bad_benchmark_rows(self):
        valid = "BENCH a 0000000000000040 0000000000000100 0000000000000080 PASS\n"
        for output in ("", valid * 2, valid.replace("0000000000000080", "0000000000000000"),
                       valid.replace("0000000000000100", "-1"), valid.replace("PASS", "FAIL")):
            with self.subTest(output=output), self.assertRaises(RuntimeError):
                rc.parse_bench_lines(output, "synthetic")

        self.assertEqual(len(rc.parse_bench_lines(valid, "synthetic", {("a", 64)})), 1)
        for expected in ({("a", 64), ("b", 64)}, {("a", 128)}):
            with self.assertRaisesRegex(RuntimeError, "BENCH set mismatch"):
                rc.parse_bench_lines(valid, "synthetic", expected)

    def test_variants_must_process_same_byte_count(self):
        with self.assertRaisesRegex(RuntimeError, "row mismatch"):
            rc.match_bench_rows([("a", 64, 100, 80, "PASS")], [("a", 128, 100, 80, "PASS")], "synthetic")

    def test_compiler_replaced_at_same_path_invalidates_objects(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp)
            compiler = root / "test-cc"
            source = root / "sample.c"
            startup = root / "startup.S"
            source.write_text("int sample = VALUE;\n", encoding="utf-8")
            startup.write_text(".text\n", encoding="utf-8")

            def compile_with_value(value):
                compiler.write_text(f'#!/bin/sh\nexec cc -DVALUE={value} "$@"\n', encoding="utf-8")
                compiler.chmod(0o700)
                _, obj = rc.compile_objects_cached(root / "obj", str(compiler), [], [source], startup, root)
                return obj.read_bytes()

            self.assertNotEqual(compile_with_value(1), compile_with_value(2))


class PagesTests(unittest.TestCase):
    def setUp(self):
        scratch = TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.path = Path(scratch.name) / "bearssl-tls.json"
        self.payload = {
            "schema_version": 1,
            "suite": self.path.stem,
            "comparison": {
                "compiler": "synthetic gcc", "verilator": "synthetic verilator",
                "configuration": [65536], "workload_inputs": {"harness.c": "sha256"},
            },
            "simulator_sha256": "sha256",
            "rows": [
                {"name": name, "bytes": size, "ref_cycles": 100, "ref_instrs": 80,
                 "crypto_cycles": 30, "crypto_instrs": 20}
                for name, size in sorted(rc.benchmark_keys(self.path.stem, published=True))
            ],
            "sizes": [{"label": "reference", "text": 11, "rodata": 13, "data": 17, "bss": 19}],
        }

    def load(self):
        self.path.write_text(json.dumps(self.payload), encoding="utf-8")
        return build_pages.load_suite(self.path)

    def test_reject_partial_and_invalid_results(self):
        removed = self.payload["rows"].pop()
        with self.assertRaisesRegex(ValueError, "missing workloads"):
            self.load()
        self.payload["rows"].append(removed)
        removed["crypto_cycles"] = 0
        with self.assertRaisesRegex(ValueError, "invalid counters"):
            self.load()
        removed["crypto_cycles"] = 30
        removed["crypto_status"] = "FAIL"
        with self.assertRaisesRegex(ValueError, "unexpected benchmark row fields"):
            self.load()

    def test_exact_counters_and_comparison_fingerprint(self):
        first = self.load()
        self.assertEqual(first["rows"][0]["speedup"], 100 / 30)
        self.assertEqual(first["sizes"][0]["rodata"], 13)
        self.assertEqual(first["sizes"][0]["data"], 17)
        self.payload["rows"][0]["crypto_cycles"] = 29
        self.assertEqual(first["comparison_id"], self.load()["comparison_id"])
        self.payload["comparison"]["compiler"] = "other GCC"
        self.assertNotEqual(first["comparison_id"], self.load()["comparison_id"])

    def test_separate_dispatches_of_same_commit_keep_their_own_suites(self):
        first = {"commit": "abc", "run_url": "first", "suites": {"mbedtls-bench": {}}}
        second = {"commit": "abc", "run_url": "second", "suites": {"bearssl-tls": {}}}
        self.assertEqual(build_pages.merge_history([first], second, 20), [first, second])
        self.assertEqual(build_pages.merge_history([first, second], second, 20), [first, second])

    def test_historical_suite_links_to_its_run_without_reusing_the_latest_log(self):
        first = {"run_url": "first", "suites": {"bearssl-tls": {"raw_log": "logs/bearssl-tls.log"}}}
        second = {"run_url": "second", "suites": {}}
        archived = build_pages.merge_history([first], second, 20)[0]
        self.assertEqual(archived["run_url"], "first")
        self.assertNotIn("raw_log", archived["suites"]["bearssl-tls"])
        self.assertIn("raw_log", first["suites"]["bearssl-tls"])

    def test_microbenchmark_suite_validation_and_derived_metrics(self):
        with TemporaryDirectory() as tmp:
            path = Path(tmp) / "instructions.json"
            payload = {
                "schema_version": 1,
                "suite": "instructions",
                "kind": "microbenchmark",
                "comparison": {
                    "compiler": "synthetic gcc", "verilator": "synthetic verilator",
                    "configuration": ["rv32im", 65536, 10000000],
                    "workload_inputs": {"main.c": "sha256"},
                },
                "simulator_sha256": "sha256",
                "rows": [
                    {"name": name, "crypto_ops": ops, "cycles": 10000, "instrs": 4610}
                    for name, ops in sorted(rc.benchmark_keys("instructions", published=True))
                ],
                "sizes": [{"label": "instructions", "text": 100, "rodata": 20, "data": 16, "bss": 16}],
            }
            path.write_text(json.dumps(payload), encoding="utf-8")
            loaded = build_pages.load_suite(path)
            self.assertEqual(loaded["kind"], "microbenchmark")
            by_name = {r["name"]: r for r in loaded["rows"]}
            self.assertIsNone(by_name["xor_chained"]["cycles_per_crypto"])
            self.assertAlmostEqual(by_name["aes32esmi_chained"]["cycles_per_crypto"], 10000 / 4096)
            self.assertAlmostEqual(by_name["aes32esmi_chained"]["cpi"], 10000 / 4610)

    def test_synthesis_suite_validation(self):
        with TemporaryDirectory() as tmp:
            path = Path(tmp) / "synthesis.json"
            payload = {
                "schema_version": 1,
                "suite": "synthesis",
                "kind": "synthesis",
                "comparison": {
                    "yosys": "Yosys 0.66", "sv2v": "sv2v v0.0.12", "target": "gowin",
                    "configuration": ["gowin"], "workload_inputs": {"run_yosys.py": "sha256"},
                },
                "rows": [
                    {"name": "aes_crypto_unit", "luts": 353, "ffs": 72, "muxes": 243, "carries": 2,
                     "brams": 1, "depth": 11, "delay_ns": 7.696, "fmax_mhz": 129.9},
                    {"name": "bitmap_unit", "luts": 210, "ffs": 33, "muxes": 40, "carries": 0,
                     "depth": 9, "delay_ns": 9.440, "fmax_mhz": 105.9},
                ],
                "sizes": [],
            }
            path.write_text(json.dumps(payload), encoding="utf-8")
            loaded = build_pages.load_suite(path)
            self.assertEqual(loaded["kind"], "synthesis")
            self.assertEqual(loaded["rows"][0]["target"], "gowin")
            self.assertEqual(loaded["rows"][0]["id"], "aes_crypto_unit")
            self.assertEqual(loaded["rows"][0]["brams"], 1)
            self.assertNotIn("brams", loaded["rows"][1])

    def test_synthesis_history_compares_across_reporting_changes(self):
        comparison = {"yosys": "Yosys 0.66", "sv2v": "sv2v v0.0.12",
                      "target": "gowin", "configuration": ["gowin"]}
        current = {**comparison, "measurement_method": "yosys-abc9-v1",
                   "workload_inputs": {"run_yosys.py": "current runner"}}
        expected_id = build_pages.comparison_id(current, "synthesis")
        legacy = {**comparison, "workload_inputs": {
            "run_yosys.py": "5add943b5c63b5299614a869adcc40bc8ad6a09fc6312ded386e821c57fd6c62"}}
        old = {"run_url": "old", "suites": {"synthesis": {
            "kind": "synthesis", "comparison": legacy, "comparison_id": "archived"}}}
        new = {"run_url": "new", "suites": {}}
        suite = build_pages.merge_history([old], new, 20)[0]["suites"]["synthesis"]
        self.assertEqual(suite["comparison_id"], expected_id)
        self.assertEqual(suite["comparison"], legacy)
        for change in ({"yosys": "other Yosys"}, {"sv2v": "other sv2v"}, {"target": "xc7"},
                       {"configuration": ["gowin", "different settings"]},
                       {"measurement_method": "yosys-abc9-v2"}):
            self.assertNotEqual(build_pages.comparison_id({**current, **change}, "synthesis"), expected_id)
        unknown = {**legacy, "workload_inputs": {"run_yosys.py": "unknown runner"}}
        self.assertNotEqual(build_pages.comparison_id(unknown, "synthesis"), expected_id)


if __name__ == "__main__":
    unittest.main()
