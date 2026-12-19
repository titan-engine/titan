"""Summarize Drift Salvage sector attempts from recorded telemetry, without replaying inputs."""

import argparse
import sys
from dataclasses import dataclass
from pathlib import Path

import replay


@dataclass
class Attempt:
    last: dict
    result: str = "unfinished"
    ticks: int = 0
    fragments: int = 0
    other: int = 0

    def record(self, step):
        self.last = step
        self.ticks += 1
        for event in step["events"]:
            if event["kind"] != "hull_loss":
                continue
            rock = step["rocks"][event["rock"]]
            damage = event["from"] - event["to"]
            # Plain stones and pre-fracture recordings have only x, y, radius, hp.
            if len(rock) > 4 and rock[4] == "fragment":
                self.fragments += damage
            else:
                self.other += damage


def attempts(rows):
    flight = None
    for step in rows:
        if "build" in step:
            continue
        phase = step["phase"]
        if phase == "ready":
            # A reset row already describes the next ship, not the one being left.
            if flight is not None:
                if flight.result == "unfinished":
                    flight.result = "abandoned" if step["input"].get("new_run") else "retry"
                yield flight
                flight = None
            continue
        if phase == "paused" or (flight is not None and flight.result != "unfinished"):
            continue
        if flight is None:
            flight = Attempt(step)
        # Phases are post-step: the first lost/recovered tick was active flight.
        flight.record(step)
        if phase in ("lost", "recovered"):
            flight.result = phase
    if flight is not None:
        yield flight


def upgrades(mask):
    if mask is None:
        return "-"
    names = ("hull", "tractor", "cannon", "brakes", "shields", "pulse", "afterburner")
    return "+".join(name for i, name in enumerate(names) if mask & (1 << i)) or "none"


COLUMNS = "{:>3} {:>10} {:>6} {:<10} {:>9} {:>5} {:>4} {:>8} {:>9} {:>5} {:>5} {}"


def report(path):
    rows = replay.records(path)
    header = next(rows)
    print(f"{header['source']}: {path}")
    print(COLUMNS.format("#", "seed", "sector", "result", "active(s)", "cargo", "hull",
                         "frag-dmg", "other-dmg", "haul", "bank", "upgrades"))
    for number, flight in enumerate(attempts(rows), 1):
        s = flight.last
        print(COLUMNS.format(number, s.get("seed", "-"), s.get("sector", "-"), flight.result,
                             f"{flight.ticks / header['hz']:.3f}", s["cargo"], s["hull"],
                             flight.fragments, flight.other, s.get("haul", "-"), s.get("bank", "-"),
                             upgrades(s.get("upgrades"))))


def main():
    parser = argparse.ArgumentParser(description=__doc__, epilog=(
        "Only launched attempts count. Retry and abandoned mean a restart or new run before "
        "loss or recovery. Damage is hull lost to fragments vs other rocks. '-' means not recorded."))
    parser.add_argument("trace", type=Path, nargs="+", help="observed or replay JSONL recording")
    for path in parser.parse_args().trace:
        report(path)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, TypeError, KeyError, AttributeError, IndexError) as exc:
        sys.exit(f"flight_report: {exc}")
