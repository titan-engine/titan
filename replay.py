#!/usr/bin/env python3
"""Re-simulate or inspect a Drift Salvage fixed-step trace."""

import argparse
import json
import subprocess
import sys
from pathlib import Path


ROOT = Path(__file__).resolve().parent
FIELDS = ("turn", "thrust", "brake", "fire", "pause", "restart", "focus_lost")
SEEDED_FIELDS = FIELDS + ("new_run", "advance")
TRACE_FIELDS = {1: FIELDS, 2: SEEDED_FIELDS, 3: SEEDED_FIELDS + ("upgrade",)}
CHOICES = {"turn": (-1, 0, 1), "upgrade": (0, 1, 2, 3, 4)}


def records(path):
    with path.open() as file:
        header = json.loads(file.readline())
        if type(header.get("trace")) is not int or header["trace"] not in TRACE_FIELDS or header.get("hz") != 120:
            raise ValueError(f"{path}: expected Titan trace v1, v2 or v3 at 120 Hz")
        seeded = header["trace"] >= 2
        if seeded and (type(header.get("seed")) is not int or not 1 <= header["seed"] <= 0xffffffff):
            raise ValueError(f"{path}: invalid run seed")
        fields = set(TRACE_FIELDS[header["trace"]])
        yield header
        tick = 0
        for line in file:
            row = json.loads(line)
            if "build" in row:
                if "input" in row:
                    raise ValueError(f"{path}: build marker mixed with input at tick {tick}")
            else:
                tick += 1
                keys = row["input"]
                if keys.keys() != fields or any(
                        type(v) is not int or v not in CHOICES.get(k, (0, 1))
                        for k, v in keys.items()):
                    raise ValueError(f"{path}: invalid input at step {tick}")
            if row["tick"] != tick:
                raise ValueError(f"{path}: expected tick {tick}, got {row['tick']}")
            yield row
        if not tick:
            raise ValueError(f"{path}: no steps recorded")


def events(rows):
    previous = None
    build = {}
    for row in rows:
        t = row["tick"]
        if "build" in row:
            changed = [k for k, v in row["build"].items() if build.get(k) != v]
            build = row["build"]
            yield {"tick": t, "kind": "build", "changed": changed, "images": build}
            continue
        # Input is latched at the start; contacts and telemetry are post-step.
        keys = row["input"]
        if previous is None:
            previous = dict.fromkeys(keys, 0)
        if keys != previous:
            yield {"tick": t - 1, "kind": "input", "changes": {k: v for k, v in keys.items() if previous[k] != v}}
            previous = keys
        for event in row["events"]:
            yield {"tick": t, **event}


def run(args, header, rows):
    # Only feed the initial seed and inputs, never captured simulation state.
    command = [args.exe, "--replay"]
    fields = TRACE_FIELDS[header["trace"]]
    if header["trace"] >= 2:
        command += ["--seed", str(header["seed"])]
    data = "".join(" ".join(str(r["input"][k]) for k in fields) + "\n" for r in rows if "input" in r)
    with args.output.open("xb") as out:
        subprocess.run(command, input=data.encode(), stdout=out, check=True)


def timeline(path):
    rows = records(path)
    header = next(rows)
    data = list(rows)
    return {"name": path.name, **header, "events": list(events(data)),
            "steps": [r for r in data if "input" in r]}


def view(args):
    runs = [timeline(args.trace)]
    if args.compare:
        runs.append(timeline(args.compare))
        # A v2 source replayed on a v3 build has an explicit idle upgrade key.
        first, second = (run["steps"] for run in runs)
        if len(first) != len(second) or any(
                {"upgrade": 0, **a["input"]} != {"upgrade": 0, **b["input"]}
                for a, b in zip(first, second)):
            raise ValueError("cannot overlay runs with different inputs or lengths")
    template = (ROOT / "misc/replay.html").read_text()
    payload = json.dumps(runs, separators=(",", ":"), allow_nan=False).replace("<", "\\u003c")
    with args.output.open("x") as out:
        out.write(template.replace("/*TRACES*/", payload))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    simulate = commands.add_parser("run", help="replay inputs into a new trace")
    extract = commands.add_parser("events", help="emit timed events as JSON lines")
    render = commands.add_parser("view", help="write a standalone HTML scrubber")
    for command in (simulate, extract, render):
        command.add_argument("trace", type=Path)
    simulate.add_argument("output", type=Path)
    simulate.add_argument("--exe", type=Path, default=ROOT / "build/hot/titan")
    render.add_argument("output", type=Path)
    render.add_argument("--compare", type=Path, help="overlay another run of the same inputs")
    args = parser.parse_args()
    if args.command == "view":
        return view(args)
    rows = records(args.trace)
    header = next(rows)
    if args.command == "run":
        return run(args, header, rows)
    for event in events(rows):
        print(json.dumps({**event, "seconds": event["tick"] / header["hz"]}))


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, TypeError, KeyError, AttributeError, subprocess.CalledProcessError) as exc:
        sys.exit(f"replay: {exc}")
