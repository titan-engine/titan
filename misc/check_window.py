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
    subprocess.run(["ninja", "--quiet", "hot", "dungeon-hot", "build/hot/test/audio_schema.so",
                    "build/hot/test/schema.so"],
                   cwd=work, check=True, timeout=120)
    subprocess.run([cc, "-Wall", "-Wextra", "-shared", "-fPIC", "-I.", ROOT / "tests/window.c",
                    "-o", "probe.so", "-ldl", "-lm"], cwd=work, check=True, timeout=30)
    subprocess.run([cc, "-Wall", "-Wextra", "-shared", "-fPIC", "-I.", ROOT / "tests/dungeon_cursor.c",
                    "-o", "cursor.so", "-ldl", "-lGL", "-lm"], cwd=work, check=True, timeout=30)


def play(work, video, *, dungeon=False):
    hot = work / ("build/dungeon/hot" if dungeon else "build/hot")
    libraries = {p.stem.removeprefix("libtitan_"): p for p in hot.glob("libtitan_*.so")}
    probe = "./cursor.so" if dungeon else "./probe.so"
    env = dict(os.environ, LD_PRELOAD=probe, SDL_VIDEODRIVER=video, SDL_AUDIODRIVER="dummy")
    command = [hot / "titan", "--play"]
    bad_audio = work / "build/hot/test/audio_schema.so"
    if not dungeon:
        command.extend(["--record", "run.jsonl", "--seed", "42"])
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

        def replace(name, source):
            shutil.copy(source, work / "candidate")
            (work / "candidate").replace(libraries[name])

        def swap(replacements, *, reject=False, overtake=None):
            nonlocal expected
            for name, source in replacements.items():
                replace(name, source)
            publish(hot / "titan.ready", libraries.values())
            if overtake:
                replace("engine", overtake)
            if not reject:
                expected = {p.stat().st_ino for p in libraries.values()}
            game.stdin.write(b"r")
            checkpoint(expected)

        try:
            expected = {p.stat().st_ino for p in libraries.values()}
            checkpoint(expected)
            if dungeon:
                swap({"game": libraries["game"]})
                swap({"engine": libraries["engine"]})
                swap({"engine": libraries["engine"], "audio": bad_audio}, reject=True)
            else:
                swap(libraries)
                swap({"audio": bad_audio}, reject=True)
                swap({"audio": work / "good.so"})
                # Reject in candidate resume, then in the bootstrap, then in a
                # candidate's child. Repairing only audio must commit both.
                shutil.copy(libraries["engine"], work / "engine.so")
                swap({"engine": hot / "test/schema.so"}, reject=True)
                swap({}, reject=True, overtake=work / "engine.so")
                swap({"audio": bad_audio}, reject=True)
            swap({"audio": work / "good.so"})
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
        diagnostics = {"audio: incompatible": 1} if dungeon else {
            "audio: incompatible": 2,
            "Incompatible engine state": 1,
            "engine: not from the published build": 1,
        }
        diagnostics["Reload rejected"] = sum(diagnostics.values())
        for message, count in diagnostics.items():
            if messages.count(message) != count:
                sys.exit(f"Expected {count} occurrences of {message!r}")

    if dungeon:
        print("Dungeon crosshair, pause, pointer focus, movement, audio, reload and rollback: OK")
    else:
        check_recording(work / "run.jsonl", set(libraries))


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
    if changes != [modules, modules, {"audio"}, {"engine", "audio"}]:
        sys.exit(f"Unexpected recorded build changes: {changes}")
    # (live generation, thrust, fire): rejections must not advance the build.
    # The first Space tap crosses a zero-step frame, then fires just once.
    if controls[:2] != [(1, 1, 1), (1, 1, 0)]:
        sys.exit(f"Lost or repeated a pending tap during catch-up: {controls[:2]}")
    stages = [keys for keys, _ in groupby(controls[1:])]
    if stages != [(1, 1, 0), (2, 1, 1), (2, 1, 0), (3, 1, 1),
                  (3, 1, 0), (3, 1, 1), (3, 1, 0), (4, 1, 1)]:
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
