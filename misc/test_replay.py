"""Exercise the native fixed-step path without SDL or a display."""

import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

import replay


def simulate(inputs, mode="hot", seed=None):
    args = [f"build/{mode}/titan", "--replay"]
    if seed is not None:
        args += ["--seed", str(seed)]
    result = subprocess.run(args, input=inputs, text=True,
                            capture_output=True, check=True, timeout=5)
    return [json.loads(line) for line in result.stdout.splitlines()]


class ReplayTests(unittest.TestCase):
    def test_unsupported_game(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)/"fixture.jsonl"
            for mode in ("hot", "dynamic", "static"):
                exe = f"build/fixture/{mode}/titan"
                for args in (["--replay"], ["--play", "--record", path]):
                    with self.subTest(mode=mode, args=args):
                        result = subprocess.run([exe, *args], input="", text=True, capture_output=True, timeout=5)
                        self.assertNotEqual(result.returncode, 0)
                        self.assertIn("does not support recording or replay", result.stderr)
                        self.assertEqual(result.stdout, "")
                        self.assertFalse(path.exists())

    def test_invalid_native_input(self):
        classic = "0 0 0 0 0 0 0"
        seeded = classic + " 0 0"
        for seed, first, bad in [
            (None, classic, seeded + "\n"),
            (None, classic, "-2 0 0 0 0 0 0\n"),
            (None, classic, "0 2 0 0 0 0 0\n"),
            (None, classic, classic + " " * 64 + "\n"),
            (42, seeded, classic + "\n"),
            (42, seeded, classic + " 0 2\n"),
            (42, seeded, seeded + " 10\n"),
            (42, seeded, seeded + " 0 junk\n"),
            (42, seeded, seeded),
        ]:
            with self.subTest(seed=seed, bad=bad):
                with self.assertRaises(subprocess.CalledProcessError) as invalid:
                    simulate(first + "\n" + bad, mode="static", seed=seed)
                self.assertIn("Invalid replay input at tick 1", invalid.exception.stderr)
                self.assertEqual(len(invalid.exception.stdout.splitlines()), 2)  # header + first step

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

    def test_seeded_run(self):
        idle = "0 0 0 0 0 0 0 0 0\n"
        burn = "0 1 0 0 0 0 0 0 0\n"
        retry = "0 0 0 0 0 1 0 0 0\n"
        new = "0 0 0 0 0 0 0 1 0\n"
        inputs = idle + burn * 45 + retry + new + burn * 10 + retry
        seed = 4294967295
        header, build, *steps = simulate(inputs, seed=seed)
        self.assertEqual((header["trace"], header["seed"]), (3, seed))
        self.assertFalse(steps[0]["dock"]["open"])
        self.assertGreater(steps[0]["dock"]["speed_limit"], 0)
        self.assertEqual((steps[0]["haul"], steps[0]["bank"]), (0, 0))
        self.assertEqual(steps[0]["rocks"], steps[46]["rocks"])
        self.assertNotEqual(steps[47]["seed"], seed)
        self.assertNotEqual(steps[47]["rocks"], steps[0]["rocks"])
        self.assertEqual(steps[-1]["rocks"], steps[47]["rocks"])
        for mode in ("static", "dynamic"):
            self.assertEqual(simulate(idle, mode, seed)[1]["rocks"], steps[0]["rocks"])
        with tempfile.TemporaryDirectory() as tmp:
            src, dst = Path(tmp)/"flight", Path(tmp)/"replay"
            src.write_text("".join(json.dumps(r) + "\n" for r in [header, build, *steps]))
            subprocess.run([sys.executable, "replay.py", "run", src, dst], check=True, timeout=5)
            self.assertEqual(list(replay.records(dst)), [header, build, *steps])

    def test_upgrade_inputs(self):
        # Outside the shipyard, record presses but don't install anything.
        inputs = "".join(f"0 0 0 0 0 0 0 0 0 {i}\n" for i in range(5))
        header, build, *steps = simulate(inputs, seed=42)
        self.assertEqual([s["input"]["upgrade"] for s in steps], list(range(5)))
        self.assertTrue(all(not s["upgrades"] and not s["selected"] for s in steps))
        with tempfile.TemporaryDirectory() as tmp:
            src, dst, html = (Path(tmp)/name for name in ("old", "new", "view"))
            row = steps[0]
            old = {**row, "input": {k: v for k, v in row["input"].items() if k != "upgrade"}}
            src.write_text(json.dumps({**header, "trace": 2}) + "\n" + json.dumps(old) + "\n")
            cli = [sys.executable, "replay.py"]
            subprocess.run([*cli, "run", src, dst], check=True, timeout=5)
            self.assertEqual(list(replay.records(dst)), [header, build, row])
            subprocess.run([*cli, "view", src, html, "--compare", dst], check=True, timeout=5)
            row["input"]["upgrade"] = 5
            src.write_text(json.dumps(header) + "\n" + json.dumps(row) + "\n")
            with self.assertRaisesRegex(ValueError, "invalid input"):
                list(replay.records(src))
        with self.assertRaises(subprocess.CalledProcessError) as invalid:
            simulate("0 0 0 0 0 0 0 0 0 5\n", seed=42)
        self.assertIn("Invalid replay input", invalid.exception.stderr)

    def test_mineral_run(self):
        # Seed 86 puts a rich asteroid directly in the firing lane.
        inputs = "0 1 0 1 0 0 0 0 0\n" * 120
        for mode in ("hot", "dynamic", "static"):
            with self.subTest(mode=mode):
                rows = [r for r in simulate(inputs, mode, 86) if "input" in r]
                split = next(r for r in rows if any(e["kind"] == "fracture" for e in r["events"]))
                pieces = split["rocks"][-3:]
                self.assertTrue(all(r[3:5] == [1, "fragment"] and r[5] > 0 for r in pieces))
                events = list(replay.events(rows))
                mineral = next(e for e in events if e["kind"] == "mineral_bonus")
                self.assertEqual(mineral["points"], 200)
                self.assertEqual(split["rocks"][mineral["rock"]][4], "rich")
                self.assertEqual((rows[-1]["cargo"], rows[-1]["haul"], rows[-1]["bank"]), (1, 300, 0))
                self.assertEqual(rows[-1]["hull"], 4)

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
