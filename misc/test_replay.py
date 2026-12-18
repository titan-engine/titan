"""Exercise the native fixed-step path without SDL or a display."""

import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

import replay


def simulate(inputs, mode="hot"):
    result = subprocess.run([f"build/{mode}/titan", "--replay"], input=inputs, text=True,
                            stdout=subprocess.PIPE, check=True, timeout=5)
    return [json.loads(line) for line in result.stdout.splitlines()]


class ReplayTests(unittest.TestCase):
    def test_coast_into_wall(self):
        # Scripted approximation, not a player recording. On b9c2a11 the ship
        # bounced at 168 and lost hull at 210. Tuning can move those events.
        coast = "0 0 0 0 0 0 0\n"
        inputs = "-1 0 0 0 0 0 0\n" * 12 + coast * 12 + "0 1 0 0 0 0 0\n" * 120 + coast * 186
        for mode in ("hot", "dynamic", "static"):
            with self.subTest(mode=mode):
                header, *rows = simulate(inputs, mode)
                self.assertEqual(header, {"trace": 1, "hz": 120, "mode": mode, "source": "replay"})
                events = list(replay.events(rows))
                self.assertIn({"tick": 144, "kind": "input", "changes": {"thrust": 0}}, events)
                steps = [r for r in rows if "input" in r]
                bounce = next(r["tick"] for r in steps if r["vy"] < 0)
                self.assertIn({"tick": bounce, "kind": "bounce", "wall": "top"}, events)
                damage = next(r for r in steps if r["hull"] == 3)
                collision, loss = damage["events"]
                self.assertEqual(collision["kind"], "collision")
                self.assertEqual(loss, {"kind": "hull_loss", "rock": collision["rock"], "from": 4, "to": 3})

    def test_round_trip(self):
        header, build, *steps = simulate("0 1 0 1 0 0 0\n" * 120 + "0 0 0 0 0 0 1\n"
                                         "1 0 1 0 1 0 0\n0 0 0 0 0 1 0\n")
        self.assertEqual(set(build["build"]), {"engine", "game", "physics", "audio"})
        events = [e for s in steps for e in s["events"]]
        self.assertIn({"kind": "ignition"}, events)
        self.assertIn({"kind": "fire"}, events)
        for kind in ("hit", "destroyed", "pickup"):
            self.assertIn({"kind": kind, "rock": 0}, events)
        self.assertEqual([s["phase"] for s in steps[-3:]], ["paused", "flying", "ready"])
        # Simulate different observed telemetry and a mid-flight build change.
        original = [{**header, "source": "observed"}, build, {**steps[0], "x": 999},
                    {"tick": 1, "build": {**build["build"], "game": "new"}}, *steps[1:]]
        with tempfile.TemporaryDirectory() as tmp:
            src, dst, html = (Path(tmp) / name for name in ("capture", "rerun", "view.html"))
            src.write_text("".join(json.dumps(r) + "\n" for r in original))
            cli = [sys.executable, "replay.py"]
            subprocess.run([*cli, "run", src, dst], check=True, timeout=5)
            self.assertEqual(list(replay.records(dst)), [header, build, *steps])
            subprocess.run([*cli, "view", src, html, "--compare", dst], check=True, timeout=5)
            self.assertIn('"changed":["game"]', html.read_text())
            self.assertNotIn("/*TRACES*/", html.read_text())
            result = subprocess.run([*cli, "run", src, src], stderr=subprocess.PIPE, timeout=5)
            self.assertNotEqual(result.returncode, 0)
            self.assertEqual(list(replay.records(src)), original)
            src.write_text(json.dumps(header) + "\n" + json.dumps(steps[1]))
            with self.assertRaisesRegex(ValueError, "expected tick 1"):
                list(replay.records(src))
