"""Synthetic telemetry only: these are not playtest results."""

import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from misc import flight_report


def step(phase, **data):
    return {"phase": phase, "input": {}, "seed": 86, "sector": 1, "cargo": 0, "hull": 4,
            "haul": 0, "bank": 0, "events": [], **data}


class FlightReportTests(unittest.TestCase):
    def test_reset_while_paused_and_new_run(self):
        rows = [step("ready"), step("ready", input={"restart": 1}),
                step("flying", cargo=2, hull=3, haul=400), step("paused", input={"focus_lost": 1}),
                step("ready", input={"restart": 1}), step("ready"),
                step("flying"), step("ready", seed=99, input={"new_run": 1, "restart": 1}),
                step("flying", seed=99), step("paused", seed=99)]
        flights = list(flight_report.attempts(rows))
        self.assertEqual([(f.last["seed"], f.result, f.ticks) for f in flights],
                         [(86, "retry", 1), (86, "abandoned", 1), (99, "unfinished", 1)])
        self.assertEqual(flights[0].last["haul"], 400)
        self.assertEqual(list(flight_report.attempts([step("ready")])), [])

    def test_terminal_step_and_damage(self):
        rocks = [[0, 0, 1, 1], [1, 0, 1, 1, "rich"], [0, 1, 0.36, 1, "fragment"]]
        rows = [step("flying", rocks=rocks, hull=3, events=[
                    {"kind": "collision", "rock": 2},
                    {"kind": "hull_loss", "rock": 0, "from": 4, "to": 3}]),
                step("flying", rocks=rocks, hull=1, events=[
                    {"kind": "hull_loss", "rock": 1, "from": 3, "to": 1}]),
                step("lost", rocks=rocks, hull=0, events=[
                    {"kind": "hull_loss", "rock": 2, "from": 1, "to": 0}]),
                step("lost", hull=0), step("ready", input={"restart": 1}),
                step("flying"), step("recovered", cargo=6, haul=800, bank=800),
                step("recovered"), step("ready", sector=2, input={"advance": 1})]
        lost, won = flight_report.attempts(rows)
        self.assertEqual((lost.result, lost.ticks, lost.fragments, lost.other), ("lost", 3, 1, 3))
        self.assertEqual((won.result, won.ticks, won.fragments, won.other), ("recovered", 2, 0, 0))
        self.assertEqual(won.last["bank"], 800)

    def test_recorded_upgrades_not_button_presses(self):
        header = {"trace": 3, "seed": 86, "hz": 120, "source": "observed"}
        controls = dict(turn=0, thrust=0, brake=0, fire=0, pause=0, restart=0, focus_lost=0,
                        new_run=0, advance=0)
        rows = [step("ready", tick=1, input={**controls, "upgrade": 2}, upgrades=5),
                step("flying", tick=2, input={**controls, "upgrade": 4, "fire": 1}, upgrades=5, hull=5)]
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "upgrades.jsonl"
            path.write_text("".join(json.dumps(r) + "\n" for r in [header, *rows]))
            output = subprocess.check_output([sys.executable, "-m", "misc.flight_report", path],
                                             text=True, timeout=5)
            self.assertEqual(output.split()[-1], "hull+cannon")
        self.assertEqual(flight_report.upgrades(10), "tractor+brakes")
        self.assertEqual(flight_report.upgrades(112), "shields+pulse+afterburner")
        self.assertEqual(flight_report.upgrades(0), "none")

    def test_cli_sources_timing_and_validation(self):
        with tempfile.TemporaryDirectory() as tmp:
            observed, rerun = Path(tmp) / "flight", Path(tmp) / "replay"
            header = {"trace": 2, "seed": 86, "hz": 120, "source": "observed"}
            controls = dict(turn=0, thrust=0, brake=0, fire=0, pause=0, restart=0, focus_lost=0)
            rows = [step("ready"), step("flying", input={"fire": 1}),
                    step("paused", input={"pause": 1}), step("paused"),
                    step("flying", input={"pause": 1}), step("recovered", cargo=6, haul=600, bank=600)]
            for tick, row in enumerate(rows, 1):
                row["tick"] = tick
                row["input"] = {**controls, "new_run": 0, "advance": 0, **row["input"]}
            rows.insert(2, {"tick": 2, "build": {"game": "new"}})
            observed.write_text("".join(json.dumps(r) + "\n" for r in [header, *rows]))
            classic = [{"trace": 1, "hz": 120, "source": "replay"},
                       {"tick": 1, "input": {**controls, "fire": 1}, "phase": "flying",
                        "cargo": 1, "hull": 4, "events": []}]
            rerun.write_text("".join(json.dumps(r) + "\n" for r in classic))
            cli = [sys.executable, "-m", "misc.flight_report"]
            output = subprocess.check_output([*cli, observed, rerun], text=True, timeout=5)
            source, _, first, replay_source, _, second = output.splitlines()
            self.assertEqual(source, f"observed: {observed}")
            self.assertEqual(replay_source, f"replay: {rerun}")
            self.assertEqual(first.split(), "1 86 1 recovered 0.025 6 4 0 0 600 600 -".split())
            self.assertEqual(second.split(), "1 - - unfinished 0.008 1 4 0 0 - - -".split())
            with observed.open("a") as out:
                print(json.dumps(rows[-1]), file=out)
            bad = subprocess.run([*cli, observed], text=True, capture_output=True, timeout=5)
            self.assertNotEqual(bad.returncode, 0)
            self.assertIn("expected tick 7", bad.stderr)
