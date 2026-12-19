"""Opt-in native smoke test and deterministic baseline comparisons (no speed targets)."""

import copy
import json
import statistics
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from misc import benchmark


class BenchmarkTests(unittest.TestCase):
    def test_native_report(self):
        command = [sys.executable, "-m", "misc.benchmark"]
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "baseline.json"
            path.write_bytes(subprocess.check_output(command))
            report = json.loads(subprocess.check_output([*command, "--baseline", path]))
            baseline = json.loads(path.read_text())
        config = report["config"]
        self.assertEqual(config, baseline["config"])
        self.assertEqual(set(report["comparison"]["games"]), {"drift", "dungeon"})
        self.assertEqual(config["drift"]["seed"], 86)
        self.assertGreater(config["drift"]["cargo"], 0)
        self.assertGreater(config["dungeon"]["kills"], 0)
        self.assertEqual(config["warmup"], 2)
        self.assertEqual(config["trials"], 9)
        steps = config["steps_per_episode"] * config["episodes_per_trial"]
        self.assertEqual(steps, 480 * 256)
        for game in ("drift", "dungeon"):
            row = report["results"][game]
            times = row["elapsed_ns"]
            self.assertEqual(len(times), config["trials"])
            self.assertGreater(min(times), 0)
            self.assertEqual(row["median_ns_per_step"], statistics.median(times) / steps)


class ComparisonTests(unittest.TestCase):
    def setUp(self):
        self.baseline = {"schema": 1, "revision": "before", "config": {"workload": 1}, "results": {
            "drift": {"median_ns_per_step": 200}, "dungeon": {"median_ns_per_step": 100}}}
        self.report = copy.deepcopy(self.baseline)
        self.report["results"]["drift"]["median_ns_per_step"] = 180
        self.report["results"]["dungeon"]["median_ns_per_step"] = 125

    def test_comparison_is_advisory_unless_requested(self):
        self.assertFalse(benchmark.compare(self.report, self.baseline, None))
        changes = self.report["comparison"]["games"]
        self.assertEqual(changes["drift"]["change_pct"], -10)
        self.assertEqual(changes["dungeon"]["change_pct"], 25)
        self.assertFalse(benchmark.compare(self.report, self.baseline, 25))
        self.assertTrue(benchmark.compare(self.report, self.baseline, 24))

    def test_reject_incompatible_or_invalid_baselines(self):
        for bad in [None, {}, {**self.baseline, "schema": 2}, {**self.baseline, "config": {}},
                    {**self.baseline, "results": {}}]:
            with self.assertRaises(ValueError):
                benchmark.compare(self.report, bad, None)
        for invalid in [0, -1, True, "100", float("nan"), float("inf")]:
            self.baseline["results"]["drift"]["median_ns_per_step"] = invalid
            with self.assertRaises(ValueError):
                benchmark.compare(self.report, self.baseline, None)
