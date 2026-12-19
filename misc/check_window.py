"""Linux windowed smoke test. Run `python3 -m misc.check_window` (see tests/window.md)."""

import argparse
import os
import select
import shutil
import subprocess
import sys
import tempfile
from itertools import groupby
from pathlib import Path

from misc.publish import publish
from replay import records

ROOT = Path(__file__).resolve().parents[1]


def build(work):
    # Even configuring or linking hot in the checkout could affect a live game.
    for name in ("src", "games", "misc", "titan.h"):
        (work / name).symlink_to(ROOT / name)
    shutil.copy(ROOT / "configure.py", work)
    cc = os.environ.get("CC", "cc")
    subprocess.run([sys.executable, "configure.py", "--cc", cc], cwd=work, check=True, timeout=30)
    subprocess.run(["ninja", "--quiet", "hot", "dungeon-hot", "build/hot/test/audio_schema.so"],
                   cwd=work, check=True, timeout=120)
    subprocess.run([cc, "-Wall", "-Wextra", "-shared", "-fPIC", ROOT / "tests/window.c",
                    "-o", "probe.so", "-ldl", "-lm"], cwd=work, check=True, timeout=30)
    subprocess.run([cc, "-Wall", "-Wextra", "-shared", "-fPIC", ROOT / "tests/gamepad.c",
                    "-o", "gamepad.so", "-ldl"], cwd=work, check=True, timeout=30)
    subprocess.run([cc, "-Wall", "-Wextra", "-shared", "-fPIC", "-I.", ROOT / "tests/dungeon_cursor.c",
                    "-o", "cursor.so", "-ldl", "-lGL", "-lm"], cwd=work, check=True, timeout=30)


def play(work, video, *, dungeon=False):
    hot = work / ("build/dungeon/hot" if dungeon else "build/hot")
    libraries = {p.stem.removeprefix("libtitan_"): p for p in hot.glob("libtitan_*.so")}
    probe = "./cursor.so" if dungeon else "./probe.so"
    env = dict(os.environ, LD_PRELOAD=probe, SDL_VIDEODRIVER=video, SDL_AUDIODRIVER="dummy")
    command = [hot / "titan", "--play"]
    bad = {"audio": work / "build/hot/test/audio_schema.so"}
    if dungeon:
        swaps = [{"game": libraries["game"]}, {"engine": libraries["engine"]}]
        # The second engine must not go live until we repair the audio image.
        bad["engine"] = libraries["engine"]
    else:
        command.extend(["--record", "run.jsonl", "--seed", "42"])
        swaps = [libraries]
    shutil.copy(libraries["audio"], work / "good.so")
    with (work / "game.log").open("w+") as log, subprocess.Popen(
            command, cwd=work, env=env, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            stderr=log, bufsize=0) as game:
        def checkpoint(expected):
            if not select.select([game.stdout], [], [], 15)[0]:
                sys.exit("Timed out waiting for rendered frames and non-silent audio")
            if game.stdout.read(1) != b">":
                sys.exit("Game exited before the next window checkpoint")
            # All images live in one directory. Even after rename, maps tells
            # us which inodes are actually loaded, including any leaked images.
            maps = Path(f"/proc/{game.pid}/maps").read_bytes().splitlines()
            live = {int(line.split()[4]) for line in maps
                    if line.rsplit(b"/", 1)[-1].startswith(b"libtitan_")}
            if live != expected:
                sys.exit(f"{hot}: expected live image inodes {expected}, got {live}")

        try:
            expected = {p.stat().st_ino for p in libraries.values()}
            checkpoint(expected)
            for replacements in (*swaps, bad, {"audio": work / "good.so"}):
                for name, source in replacements.items():
                    shutil.copy(source, work / "candidate")
                    (work / "candidate").replace(libraries[name])
                publish(hot / "titan.ready", libraries.values())
                if replacements is not bad:
                    expected = {p.stat().st_ino for p in libraries.values()}
                game.stdin.write(b"r")
                checkpoint(expected)
            closed, _ = game.communicate(b"q", timeout=10)
        finally:
            if game.poll() is None:
                game.kill()
                game.wait()
            log.seek(0)
            messages = log.read()
            print(messages, end="", file=sys.stderr)
            if video == "offscreen" and "Window startup failed" in messages:
                print("SDL offscreen GL unavailable; see tests/window.md for the Xvfb fallback.", file=sys.stderr)
        if game.returncode or closed not in (b"AG", b"GA"):
            sys.exit(f"Expected clean audio and GL shutdown, got {closed!r}, exit {game.returncode}")
        if messages.count("Reload rejected") != 1 or "audio: incompatible" not in messages:
            sys.exit("Expected exactly one incompatible audio rejection")

    if dungeon:
        print("Dungeon crosshair, pause, pointer focus, movement, audio, reload and rollback: OK")
    else:
        check_recording(work / "run.jsonl", set(libraries))


def gamepad(work, video, *, dungeon=False):
    hot = work / ("build/dungeon/hot" if dungeon else "build/hot")
    env = dict(os.environ, LD_PRELOAD="./gamepad.so", SDL_VIDEODRIVER=video, SDL_AUDIODRIVER="dummy",
               SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS="1")
    path = work / ("vault-pad.jsonl" if dungeon else "drift-pad.jsonl")
    with subprocess.Popen([hot / "titan", "--play", "--seed", "42", "--record", path], cwd=work, env=env,
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE) as game:
        try:
            if not select.select([game.stdout], [], [], 15)[0] or game.stdout.read(1) != b">":
                sys.exit("Missing gamepad checkpoint")
            images = list(hot.glob("libtitan_*.so"))
            for image in images:
                shutil.copy(image, work / "candidate")
                (work / "candidate").replace(image)
            publish(hot / "titan.ready", images)
            game.communicate(b"r", timeout=15)
        finally:
            if game.poll() is None:
                game.kill()
        if game.returncode:
            sys.exit("Virtual gamepad probe failed")

    header, *rows = records(path)
    steps = [r for r in rows if "input" in r]
    keys = [r["input"] for r in steps]
    if len(steps) != 26 or [r["tick"] for r in rows if "build" in r] != [0, 4]:
        sys.exit(f"Unexpected gamepad steps or swaps: {rows}")
    axis = "move_x" if dungeon else "turn"
    if (keys[0][axis] or not 0.3 < abs(keys[2][axis]) < 0.6 or keys[2][axis] != keys[4][axis]
            or [k["fire"] for k in keys[4:8]] != [1, 0, 0, 0]
            or [i for i, k in enumerate(keys) if k["restart"]] != [24]
            or [i for i, k in enumerate(keys) if k["focus_lost"]] != [10, 20]
            or [i for i, k in enumerate(keys) if k["pause"]] != [16]
            or any(k[axis] or k["fire"] for k in keys[10:18] + keys[20:])
            or any(r["phase"] != "paused" for r in steps[10:16] + steps[20:24])):
        sys.exit(f"Lost or stale virtual gamepad controls: {keys}")
    if dungeon:
        if not (keys[2]["move_y"] > 0 and -0.71 < keys[2]["aim_x"] < -0.70 and 0.70 < keys[2]["aim_y"] < 0.71
                and keys[8]["fire"] and keys[18][axis] == -1):
            sys.exit(f"Unexpected twin-stick inputs: {keys}")
    elif not (0.6 < keys[8]["thrust"] < 0.8 and 0.5 < keys[18]["brake"] < 0.8 and keys[18][axis] == 1):
        sys.exit(f"Unexpected flight controls: {keys}")
    rerun = path.with_suffix(".rerun")
    subprocess.run([sys.executable, ROOT / "replay.py", "run", path, rerun, "--exe", hot / "titan"],
                   check=True, timeout=10)
    if [r for r in records(rerun) if "input" in r] != steps:
        sys.exit("Virtual gamepad replay diverged")
    print(f"Virtual gamepad, focus, hotplug, reload and replay (trace {header['trace']}): OK")


def check_recording(path, modules):
    rows = records(path)
    header = next(rows)
    if header.get("seed") != 42 or header.get("source") != "observed" or header.get("mode") != "hot":
        sys.exit(f"Unexpected recording: {header}")
    previous, changes, controls = {}, [], []
    for row in rows:
        if "build" in row:
            current = row["build"]
            changes.append({k for k in current if current[k] != previous.get(k)})
            previous = current
        else:
            # Both upgrade keys stay held. Only the last press wins, once.
            if row["input"]["upgrade"] != (0 if controls else 2):
                sys.exit(f"Unexpected upgrade input at tick {row['tick']}: {row['input']}")
            controls.append((len(changes), row["input"]["thrust"], row["input"]["fire"]))
    if changes != [modules, modules, {"audio"}]:
        sys.exit(f"Unexpected recorded build changes: {changes}")
    # (live generation, thrust, fire): the rejection must leave generation 2 live.
    # The first Space tap crosses a zero-step frame, then fires just once.
    if controls[:2] != [(1, 1, 1), (1, 1, 0)]:
        sys.exit(f"Lost or repeated a pending tap during catch-up: {controls[:2]}")
    stages = [keys for keys, _ in groupby(controls[1:])]
    if stages != [(1, 1, 0), (2, 1, 1), (2, 1, 0), (3, 1, 1)]:
        sys.exit(f"Unexpected recorded input stages: {stages}")
    print(f"Window, GL, audio, reload, rollback and recording ({len(controls)} steps): OK")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--video", choices=("offscreen", "x11", "wayland"), default="offscreen")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as temp:
        directory = Path(temp)
        build(directory)
        play(directory, args.video)
        play(directory, args.video, dungeon=True)
        gamepad(directory, args.video)
        gamepad(directory, args.video, dungeon=True)
