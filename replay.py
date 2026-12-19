#!/usr/bin/env python3
"""Re-simulate or inspect a Drift Salvage or Ember Vault fixed-step trace."""

import argparse
import errno
import json
import os
import subprocess
import sys
import tempfile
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
        if dungeon and "seed" in header:
            raise ValueError(f"{path}: Dungeon traces have no seed")
        seeded = header["trace"] in (2, 3)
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


def replay_controls(command, controls, out):
    # Each control fits in one atomic pipe write. Don't buffer any writes
    # that could fail again on close and mask a late trace validation error.
    with subprocess.Popen(command, stdin=subprocess.PIPE, stdout=out, bufsize=0) as child:
        try:
            child.stdin.writelines(controls)
            child.stdin.close()
            status = child.wait()
        except BrokenPipeError:
            # Prefer the native exit status, but even a clean early exit
            # isn't success if we couldn't deliver all the controls.
            status = child.wait(timeout=1)
            if not status:
                raise
        finally:
            if child.returncode is None:
                child.kill()  # The context manager closes stdin and reaps it.
    if status:
        raise subprocess.CalledProcessError(status, command)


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
        return (("D1 " if dungeon else "") + controls + "\n").encode("ascii")

    if os.path.lexists(args.output):
        raise FileExistsError(errno.EEXIST, os.strerror(errno.EEXIST), args.output)
    controls = (encode(r["input"]) for r in rows if "input" in r)
    with tempfile.TemporaryDirectory(dir=args.output.parent) as tmp:
        staged = Path(tmp) / "trace"
        with staged.open("xb") as out:
            replay_controls(command, controls, out)
        # Publish only a complete replay, without replacing even a file
        # created while Titan was running.
        os.link(staged, args.output)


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
    render = commands.add_parser("view", help="write a standalone Drift Salvage HTML scrubber")
    for command in (simulate, extract, render):
        command.add_argument("trace", type=Path)
    simulate.add_argument("output", type=Path)
    simulate.add_argument("--exe", type=Path, help="override the recorded game's hot executable")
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
    except (OSError, ValueError, TypeError, KeyError, AttributeError, subprocess.SubprocessError) as exc:
        sys.exit(f"replay: {exc}")
