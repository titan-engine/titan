#!/usr/bin/env python3
"""Re-simulate or inspect a Titan trace, or race a Drift Salvage ghost."""

import argparse
import json
import struct
import subprocess
import sys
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
    with path.open("rb") as file:
        # Even a full belt with simultaneous events fits comfortably. Don't
        # allocate an entire untrusted file for a missing newline.
        def read_row():
            line = file.readline(65537)
            if not line:
                return None
            if len(line) > 65536:
                raise ValueError(f"{path}: trace line exceeds 64 KiB")
            row = json.loads(line)
            if not isinstance(row, dict):
                raise ValueError(f"{path}: expected a JSON object")
            return row

        header = read_row() or {}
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
        while (row := read_row()) is not None:
            if "build" in row:
                if "input" in row:
                    raise ValueError(f"{path}: build marker mixed with input at tick {tick}")
                if not isinstance(row["build"], dict):
                    raise ValueError(f"{path}: invalid build at tick {tick}")
            else:
                tick += 1
                keys = row["input"]
                if not isinstance(keys, dict) or keys.keys() != fields or not all(
                        valid_control(k, v) for k, v in keys.items()):
                    raise ValueError(f"{path}: invalid input at step {tick}")
            if type(row["tick"]) is not int or row["tick"] != tick:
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


# Private local pipe to Drift, not a second recording format. Native byte order,
# fixed-width fields, no padding. One post-step sample per active 120 Hz tick.
GHOST_HEADER = struct.Struct("=4sIIII")
GHOST_POSE = struct.Struct("=fffI")
GHOST_LIMIT = 120 * 60 * 15


def ghost_track(path, attempt):
    rows = records(path)
    header = next(rows)
    if header["trace"] not in (2, 3):
        raise ValueError("race requires a seeded Drift Salvage v2 or v3 recording")
    if attempt < 1:
        raise ValueError("attempt numbers start at 1")
    seed, sector, phase, cargo = header["seed"], 1, "ready", 0
    track = bytearray(GHOST_HEADER.size)
    number = ticks = 0
    for row in rows:
        if "build" in row:
            continue
        keys = row["input"]
        current = row["phase"]
        # Only a reset can change the matching field. A new run wins over
        # retry, and retry wins over advancing from a recovered sector.
        reset = keys["new_run"] or keys["restart"]
        if keys["new_run"]:
            seed, sector = row["seed"], 1
        elif not reset and phase == "recovered" and sector < 5 and keys["advance"]:
            sector += 1
            reset = True
        if (type(row["seed"]) is not int or not 1 <= row["seed"] <= 0xffffffff or row["seed"] != seed
                or type(row["sector"]) is not int or row["sector"] != sector):
            raise ValueError(f"invalid ghost seed or sector at tick {row['tick']}")
        if reset:
            allowed = ("ready",)
        elif phase in ("lost", "recovered"):
            allowed = (phase,)
        else:
            allowed = ("ready" if phase == "ready" else "paused", "flying", "lost", "recovered")
        if current not in allowed:
            raise ValueError(f"invalid ghost phase at tick {row['tick']}")
        previous, phase = phase, current
        if phase == "ready":
            cargo = 0
            continue
        if phase == "paused" or previous in ("lost", "recovered"):
            continue
        if previous == "ready":
            number += 1
        pose = row["x"], row["y"], row["heading"]
        # Contacts can briefly push the ship just outside the belt.
        if (not all(type(v) in (float, int) and abs(v) <= limit for v, limit in zip(pose, (18, 11, 100000)))
                or type(row["cargo"]) is not int or not cargo <= row["cargo"] <= 14
                or (phase == "recovered" and row["cargo"] < 6)):
            raise ValueError(f"invalid ghost telemetry at tick {row['tick']}")
        cargo = row["cargo"]
        if number == attempt:
            if ticks >= GHOST_LIMIT:
                raise ValueError("ghost exceeds 15 minutes of active flight")
            ticks += 1
            track.extend(GHOST_POSE.pack(*pose, cargo))
            last_phase = phase
            target = seed, sector
    if not ticks:
        raise ValueError(f"no launched attempt {attempt} in {path}")
    result = {"lost": 1, "recovered": 2}.get(last_phase, 0)
    GHOST_HEADER.pack_into(track, 0, b"DSG1", *target, ticks, result)
    return target, track


def race(args):
    (seed, sector), track = ghost_track(args.trace, args.attempt)
    command = [args.exe or ROOT / "build/hot/titan", "--play", "--seed", str(seed), "--ghost-stdin"]
    if args.record:
        command += ["--record", args.record]
    print(f"Racing attempt {args.attempt}: seed {seed}, sector {sector}", flush=True)
    subprocess.run(command, input=track, check=True)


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
    compete = commands.add_parser("race", help="fly against a recorded Drift Salvage attempt")
    compete.add_argument("--attempt", type=int, default=1, help="flight_report attempt number (default: 1)")
    compete.add_argument("--exe", type=Path, help="override build/hot/titan")
    compete.add_argument("--record", type=Path, help="save your own flight to a new trace")
    for command in (simulate, extract, render, compete):
        command.add_argument("trace", type=Path)
    simulate.add_argument("output", type=Path)
    simulate.add_argument("--exe", type=Path, help="override the recorded game's hot executable")
    render.add_argument("output", type=Path)
    render.add_argument("--compare", type=Path, help="overlay another run of the same inputs")
    args = parser.parse_args()
    if args.command == "race":
        return race(args)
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
    except (OSError, ValueError, TypeError, KeyError, AttributeError, RecursionError, subprocess.CalledProcessError) as exc:
        sys.exit(f"replay: {exc}")
