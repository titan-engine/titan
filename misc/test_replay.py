"""Exercise the native fixed-step path without SDL or a display."""

import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

import replay
from configure import LIB_SUFFIX


def simulate(inputs, mode="hot", seed=None):
    args = [f"build/{mode}/titan", "--replay"]
    if seed is not None:
        args += ["--seed", str(seed)]
    result = subprocess.run(args, input=inputs, text=True,
                            capture_output=True, check=True, timeout=5)
    return [json.loads(line) for line in result.stdout.splitlines()]


class DiffTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.left, self.right, self.html = (Path(tmp.name)/name for name in ("left", "right", "view.html"))

    def compare(self, left, right, *args, status=1):
        for path, rows in ((self.left, left), (self.right, right)):
            path.write_text("".join(json.dumps(r) + "\n" for r in rows))
        result = subprocess.run([sys.executable, "replay.py", "diff", self.left, self.right, *args],
                                text=True, capture_output=True, timeout=5)
        self.assertEqual(result.returncode, status, result.stdout + result.stderr)
        return (result.stdout + result.stderr).strip()

    def test_first_step_not_build_or_source(self):
        header, first, second, third = simulate("0 0 0 0 0 0 0\n" * 3, "static")
        observed = [{**header, "source": "observed", "mode": "hot"}, {"tick": 0, "build": {"game": "a"}},
                    first, {"tick": 1, "build": {"game": "b"}}, second, third]
        replayed = [header, first, second, third]
        self.assertEqual(self.compare(observed, replayed, status=0), "match: 3 steps")
        self.assertEqual(self.compare(observed, replayed[:-1]), "tick 3: step: present != <end>")
        replayed[2] = {**second, "x": 1.25}
        replayed[3] = {**third, "input": {**third["input"], "fire": 1}}
        self.assertEqual(self.compare(observed, replayed), "tick 2: x: 0 != 1.25")
        self.assertEqual(self.compare(observed, replayed, "--tolerance", "2"), "tick 3: input.fire: 0 != 1")

    def test_dungeon_aim_and_events(self):
        header, row = simulate("D1 0 0 0 0 0 0 0 1\n", "dungeon/static")
        row["events"] = [{"kind": "hit", "enemy": 0}, {"kind": "hurt"}]
        changed = {**row, "aim": [0.00001, 1]}
        self.assertEqual(self.compare([header, row], [header, changed]), "tick 1: aim[0]: 0 != 1e-05")
        self.compare([header, row], [header, changed], "--atol", "1e-5", status=0)
        changed["events"] = row["events"][::-1]
        self.assertEqual(self.compare([header, row], [header, changed], "--atol", "1"),
                         'tick 1: events[0].kind: "hit" != "hurt"')
        changed["input"] = {**row["input"], "aim_x": 0.00001}
        self.assertEqual(self.compare([header, row], [header, changed], "--atol", "1"),
                         "tick 1: input.aim_x: 0.0 != 1e-05")

    def test_nested_telemetry_and_exact_event_payload(self):
        header, row = simulate("0 0 0 0 0 0 0 0 0\n", "static", seed=7)
        row["rocks"] = [[1, 2, 0.5, 3]]
        row["events"] = [{"kind": "too_fast", "speed": 5.25}]
        for change, expected in [
            ({"rocks": [[1, 2, 1.75, 3]]}, "rocks[0][2]: 0.5 != 1.75"),
            ({"rocks": [[1.25, 2, 0.5, 2]]}, "rocks[0][3]: 3 != 2"),
            ({"events": [{"kind": "too_fast", "speed": 5.26}]}, "events[0].speed: 5.25 != 5.26"),
            ({"events": []}, 'events[0]: {"kind": "too_fast", "speed": 5.25} != <missing>'),
            ({"seed": 8}, "seed: 7 != 8"),
            ({"dock": {**row["dock"], "open": 0}}, "dock.open: false != 0"),
            ({"extra": None}, "extra: <missing> != null"),
        ]:
            with self.subTest(expected=expected):
                result = self.compare([header, row], [header, {**row, **change}], "--atol", "1")
                self.assertEqual(result, f"tick 1: {expected}")

    def test_compatibility_and_validation(self):
        seeded = simulate("0 0 0 0 0 0 0 0 0\n", "static", seed=7)
        classic = simulate("0 0 0 0 0 0 0\n", "static")
        dungeon = simulate("D1 0 0 0 0 0 0 0 0\n", "dungeon/static")
        self.assertIn("different games", self.compare(classic, dungeon))
        self.assertIn("different initial seeds", self.compare(classic, seeded))
        for value in ("-1", "inf", "nan"):
            with self.subTest(value=value):
                self.assertIn("finite and nonnegative", self.compare(seeded, seeded, "--atol", value, status=2))
        other = [{**seeded[0], "seed": 8}, seeded[1]]
        self.assertIn("different initial seeds: 7 vs 8", self.compare(seeded, other))
        view = subprocess.run([sys.executable, "replay.py", "view", self.left, self.html, "--compare", self.right],
                              text=True, capture_output=True, timeout=5)
        self.assertNotEqual(view.returncode, 0)
        self.assertIn("different initial seeds", view.stderr)
        self.assertFalse(self.html.exists())


class DungeonReplayTests(unittest.TestCase):
    def test_live_round_trip(self):
        # Real live controls (including a high-DPI pointer, catch-up, focus
        # loss + retry, and a held trigger across resume and retry).
        capture = subprocess.check_output(["build/dungeon/static/test/dungeon_game", "--record"], timeout=5)
        steps = [json.loads(line) for line in capture.splitlines()]
        self.assertEqual(steps[0]["input"], dict(move_x=-1, move_y=1, fire=1, pause=0, restart=0,
                                                 focus_lost=0, aim_x=4, aim_y=0))
        self.assertEqual(steps[1]["input"]["fire"], 0)
        focus = next(i for i, s in enumerate(steps) if s["input"]["focus_lost"])
        self.assertEqual([s["phase"] for s in steps[focus:focus+3]], ["paused", "paused", "fight"])
        self.assertTrue(all(s["room_tick"] == steps[focus-1]["room_tick"] for s in steps[focus:focus+3]))
        self.assertFalse(steps[focus+3]["input"]["fire"])
        retries = [s for s in steps if {"kind": "restart"} in s["events"]]
        self.assertEqual(len(retries), 2)
        for retry in retries:
            self.assertEqual(retry["room_tick"], 0)
            self.assertFalse(steps[retry["tick"]]["input"]["fire"])
        self.assertEqual(steps[-1]["input"]["aim_y"], 0)  # Outside the window.

        header = {"trace": 1001, "hz": 120, "mode": "hot", "source": "observed"}
        original = [header, {"tick": 0, "build": {"game": "first"}}, {**steps[0], "hp": -1, "x": 999},
                    {"tick": 1, "build": {"game": "second"}}, *steps[1:]]
        cli = [sys.executable, "replay.py"]
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp)/"room"
            src.write_text("".join(json.dumps(r) + "\n" for r in original))
            lines = subprocess.check_output([*cli, "events", src], timeout=5).splitlines()
            events = list(map(json.loads, lines))
            self.assertEqual(events[1]["tick"], 0)
            self.assertEqual(events[1]["changes"]["aim_x"], 4)
            self.assertIn({"tick": 1, "kind": "fire", "seconds": 1/120}, events)
            self.assertEqual([e["tick"] for e in events if e["kind"] == "build"], [0, 1])
            html = Path(tmp)/"view.html"
            result = subprocess.run([*cli, "view", src, html], capture_output=True, timeout=5)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn(b"view only supports Drift", result.stderr)
            self.assertFalse(html.exists())
            for mode in ("hot", "dynamic", "static"):
                with self.subTest(mode=mode):
                    dst = Path(tmp)/mode
                    override = [] if mode == "hot" else ["--exe", f"build/dungeon/{mode}/titan"]
                    subprocess.run([*cli, "run", src, dst, *override], check=True, timeout=5)
                    start, *rows = replay.records(dst)
                    self.assertEqual(start, {**header, "mode": mode, "source": "replay"})
                    if mode == "hot":
                        build = rows.pop(0)
                        self.assertEqual(build["tick"], 0)
                        self.assertEqual(set(build["build"]), {"engine", "game", "physics", "audio"})
                    self.assertEqual(len(rows), len(steps))
                    for actual, expected in zip(rows, steps):
                        # Fused multiply-add can change the last bit of normalized aim
                        # across builds. The world-space input must match exactly.
                        if mode != "static":
                            for axis in (0, 1):
                                self.assertAlmostEqual(actual["aim"][axis], expected["aim"][axis], places=6)
                            actual = {**actual, "aim": expected["aim"]}
                        self.assertEqual(actual, expected)

    def test_combat_events(self):
        # Shoot the western hound, then stand still through a sentry attack.
        inputs = "D1 0 0 1 0 0 0 -9 3\n" * 120 + "D1 0 0 0 0 0 0 0 0\n" * 800
        _, *steps = simulate(inputs, "dungeon/static")
        events = [e for s in steps for e in s["events"]]
        for kind in ("hit", "kill"):
            self.assertIn({"kind": kind, "enemy": 0}, events)
        self.assertIn({"kind": "volley", "enemy": 4}, events)
        self.assertEqual(events[-2:], [{"kind": "hurt"}, {"kind": "lost"}])
        self.assertEqual((steps[-1]["hp"], steps[-1]["phase"]), (0, "lost"))

    def test_invalid_controls(self):
        idle = "D1 0 0 0 0 0 0 0 0\n"
        for bad in ("0 0 0 0 0 0 0\n", "D1 -2 0 0 0 0 0 0 0\n", "D1 0 0 2 0 0 0 0 0\n",
                    "D1 0 0 0 0 0 0 1\n", "D1 0 0 0 0 0 0 0 NaN\n", "D1 0 0 0 0 0 0 1e30 0\n",
                    "D1 0 0 0 0 0 0 0 1junk\n", idle.rstrip()):
            with self.subTest(bad=bad), self.assertRaises(subprocess.CalledProcessError) as invalid:
                simulate(idle + bad, "dungeon/static")
            self.assertIn("Invalid replay input at tick 1", invalid.exception.stderr)
            self.assertEqual(len(invalid.exception.stdout.splitlines()), 2)
        with self.assertRaises(subprocess.CalledProcessError):
            simulate(idle, "static")  # The other game cannot read Dungeon controls.

        header, row = simulate(idle, "dungeon/static")
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp)/"room"
            for key, value in (("move_y", 2), ("fire", True), ("pause", -1), ("aim_x", "0"),
                               ("aim_y", float("inf")), ("aim_x", float("nan")), ("extra", 0)):
                bad = {**row, "input": {**row["input"], key: value}}
                src.write_text(json.dumps(header) + "\n" + json.dumps(bad) + "\n")
                with self.subTest(key=key, value=value), self.assertRaisesRegex(ValueError, "invalid input"):
                    list(replay.records(src))
            for h, r in (({**header, "seed": 1}, row), (header, {**row, "tick": 0}),
                         (header, {**row, "build": {}}), (header, {"tick": 1, "build": {}})):
                src.write_text(json.dumps(h) + "\n" + json.dumps(r) + "\n")
                with self.assertRaises(ValueError):
                    list(replay.records(src))


class ReplayTests(unittest.TestCase):
    def test_hot_trace_identifies_published_files(self):
        # The Darwin loader maps private copies, but the trace should identify
        # the same original inodes and nanosecond timestamps as titan.ready.
        _, build = simulate("")
        expected = {}
        for module in ("engine", "game", "physics", "audio"):
            info = Path("build/hot", f"libtitan_{module}{LIB_SUFFIX}").stat()
            seconds, nanos = divmod(info.st_mtime_ns, 1_000_000_000)
            expected[module] = f"{info.st_dev}:{info.st_ino}:{seconds}.{nanos:09d}"
        self.assertEqual(build, {"tick": 0, "build": expected})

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
            old = {k: v for k, v in row.items() if k not in ("upgrades", "selected")}
            old["input"] = {k: v for k, v in row["input"].items() if k != "upgrade"}
            src.write_text(json.dumps({**header, "trace": 2}) + "\n" + json.dumps(old) + "\n")
            cli = [sys.executable, "replay.py"]
            subprocess.run([*cli, "run", src, dst], check=True, timeout=5)
            self.assertEqual(list(replay.records(dst)), [header, build, row])
            subprocess.check_output([*cli, "diff", src, dst], timeout=5)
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
