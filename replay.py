#!/usr/bin/env python3
"""Re-simulate or inspect a Drift Salvage or Ember Vault fixed-step trace."""

import argparse
import json
import math
import subprocess
import sys
from itertools import zip_longest
from pathlib import Path


ROOT = Path(__file__).resolve().parent
FIELDS = ("turn", "thrust", "brake", "fire", "pause", "restart", "focus_lost")
SEEDED_FIELDS = FIELDS + ("new_run", "advance")
DUNGEON = 1001
TRACE_FIELDS = {
    1: FIELDS, 2: SEEDED_FIELDS, 3: SEEDED_FIELDS + ("upgrade",),
    DUNGEON: ("move_x", "move_y", "fire", "pause", "restart", "focus_lost", "aim_x", "aim_y"),
}
CHOICES = {"turn": (-1, 0, 1), "upgrade": (0, 1, 2, 3, 4), "move_x": (-1, 0, 1), "move_y": (-1, 0, 1)}


def valid_control(key, value):
    if key in ("aim_x", "aim_y"):
        # Match the native world-space range; reject booleans, NaN and infinity.
        return type(value) in (float, int) and (value == 0 or 2**-126 <= abs(value) <= 2**36)
    return type(value) is int and value in CHOICES.get(key, (0, 1))


def records(path):
    with path.open() as file:
        header = json.loads(file.readline())
        if type(header.get("trace")) is not int or header["trace"] not in TRACE_FIELDS or header.get("hz") != 120:
            raise ValueError(f"{path}: expected Drift v1–3 or Dungeon 1001 at 120 Hz")
        dungeon = header["trace"] == DUNGEON
        seeded = header["trace"] in (2, 3)
        if not seeded and "seed" in header:
            raise ValueError(f"{path}: trace {header['trace']} has no seed")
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
                if dungeon and not isinstance(row["build"], dict):
                    raise ValueError(f"{path}: invalid build at tick {tick}")
            else:
                tick += 1
                keys = row["input"]
                if not isinstance(keys, dict) or keys.keys() != fields or not all(
                        valid_control(k, v) for k, v in keys.items()):
                    raise ValueError(f"{path}: invalid input at step {tick}")
            if row["tick"] != tick or (dungeon and type(row["tick"]) is not int):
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
    dungeon = header["trace"] == DUNGEON
    default = ROOT / ("build/dungeon/hot/titan" if dungeon else "build/hot/titan")
    command = [args.exe or default, "--replay"]
    fields = TRACE_FIELDS[header["trace"]]
    if header["trace"] in (2, 3):
        command += ["--seed", str(header["seed"])]

    def encode(keys):
        # Nine significant digits per aim component keep lines below Titan's 62-byte limit.
        values = (keys[k] for k in fields)
        controls = " ".join(f"{v:.8e}" if type(v) is float else str(v) for v in values)
        return ("D1 " if dungeon else "") + controls + "\n"

    data = "".join(encode(r["input"]) for r in rows if "input" in r)
    with args.output.open("xb") as out:
        subprocess.run(command, input=data.encode(), stdout=out, check=True)


def check_compatible(left, right):
    if (left["trace"] == DUNGEON) != (right["trace"] == DUNGEON):
        raise ValueError(f"tick 0: different games (trace {left['trace']} vs {right['trace']})")
    a, b = left.get("seed", "classic"), right.get("seed", "classic")
    if a != b:
        raise ValueError(f"tick 0: different initial seeds: {a} vs {b}")


MISSING = object()


def step_field(header, row, key):
    # Pre-shipyard v2 had no upgrade key, installed equipment or selection.
    if header["trace"] == 2:
        if key == "input":
            return {"upgrade": 0, **row["input"]}
        if key in ("upgrades", "selected"):
            return row.get(key, 0)
    return row.get(key, MISSING)


def float_telemetry(path):
    # Native %.9g can write a float as an integer. Rock slot 3 is integer HP.
    if path[0] == "rocks":
        return len(path) == 3 and path[2] in (0, 1, 2, 5)
    if path[0] == "dock":
        return len(path) == 2 and path[1] in ("x", "radius", "speed_limit")
    return path[0] in ("x", "y", "vx", "vy", "heading", "yaw_rate", "thrust", "shield", "field", "radius", "aim")


def difference(left, right, tolerance, path):
    if isinstance(left, dict) and isinstance(right, dict):
        # Report an event kind change before differences in its payload.
        for key in sorted(left.keys() | right.keys(), key=lambda k: (k != "kind", k)):
            mismatch = difference(left.get(key, MISSING), right.get(key, MISSING), tolerance, (*path, key))
            if mismatch:
                return mismatch
        return None
    if isinstance(left, list) and isinstance(right, list):
        for i, (a, b) in enumerate(zip_longest(left, right, fillvalue=MISSING)):
            mismatch = difference(a, b, tolerance, (*path, i))
            if mismatch:
                return mismatch
        return None
    if type(left) in (float, int) and type(right) in (float, int):
        if left == right or (float_telemetry(path) and abs(left - right) <= tolerance):
            return None
    elif type(left) is type(right) and left == right:
        return None

    def show(value):
        return "<missing>" if value is MISSING else json.dumps(value, sort_keys=True)

    field = path[0] + "".join(f"[{k}]" if isinstance(k, int) else f".{k}" for k in path[1:])
    return f"{field}: {show(left)} != {show(right)}"


def diff(args, header, rows):
    other = records(args.other)
    second = next(other)
    check_compatible(header, second)

    pairs = zip_longest((r for r in rows if "input" in r), (r for r in other if "input" in r))
    for tick, (a, b) in enumerate(pairs, 1):
        if a is None or b is None:
            print(f"tick {tick}: step: {'present' if a else '<end>'} != {'present' if b else '<end>'}")
            return 1
        telemetry = (a.keys() | b.keys()) - {"tick", "input", "events"}
        for key in ("input", "events", *sorted(telemetry)):
            mismatch = difference(step_field(header, a, key), step_field(second, b, key), args.tolerance, (key,))
            if mismatch:
                print(f"tick {tick}: {mismatch}")
                return 1
    print(f"match: {tick} steps")
    return 0


def timeline(path):
    rows = records(path)
    header = next(rows)
    if header["trace"] == DUNGEON:
        raise ValueError("view only supports Drift Salvage; use events for Ember Vault")
    data = list(rows)
    return {"name": path.name, **header, "events": list(events(data)),
            "steps": [r for r in data if "input" in r]}


def view(args):
    runs = [timeline(args.trace)]
    if args.compare:
        runs.append(timeline(args.compare))
        check_compatible(*runs)
        first, second = (run["steps"] for run in runs)
        if len(first) != len(second) or any(
                step_field(runs[0], a, "input") != step_field(runs[1], b, "input")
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
    render = commands.add_parser("view", help="write a standalone Drift Salvage HTML scrubber")
    compare = commands.add_parser("diff", help="report the first differing step in two traces")
    for command in (simulate, extract, render, compare):
        command.add_argument("trace", type=Path)
    simulate.add_argument("output", type=Path)
    simulate.add_argument("--exe", type=Path, help="override the recorded game's hot executable")
    render.add_argument("output", type=Path)
    render.add_argument("--compare", type=Path, help="overlay another run of the same inputs")
    compare.add_argument("other", type=Path)
    compare.add_argument("--tolerance", "--atol", type=float, default=0,
                         help="absolute tolerance for floating-point telemetry (default: 0)")
    args = parser.parse_args()
    if args.command == "diff" and (not math.isfinite(args.tolerance) or args.tolerance < 0):
        compare.error("tolerance must be finite and nonnegative")
    if args.command == "view":
        return view(args)
    rows = records(args.trace)
    header = next(rows)
    if args.command == "run":
        return run(args, header, rows)
    if args.command == "diff":
        return diff(args, header, rows)
    for event in events(rows):
        print(json.dumps({**event, "seconds": event["tick"] / header["hz"]}))


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, TypeError, KeyError, AttributeError, subprocess.CalledProcessError) as exc:
        sys.exit(f"replay: {exc}")
