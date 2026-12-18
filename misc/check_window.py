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
    subprocess.run([cc, "-Wall", "-Wextra", "-shared", "-fPIC", ROOT / "tests/dungeon_cursor.c",
                    "-o", "cursor.so", "-ldl", "-lGL"], cwd=work, check=True, timeout=30)


def play(work, video):
    hot = work / "build/hot"
    libraries = {p.stem.removeprefix("libtitan_"): p for p in hot.glob("libtitan_*.so")}
    env = dict(os.environ, LD_PRELOAD="./probe.so", SDL_VIDEODRIVER=video, SDL_AUDIODRIVER="dummy")
    command = [hot / "titan", "--play", "--record", "run.jsonl", "--seed", "42"]
    with (work / "game.log").open("w+") as log, subprocess.Popen(
            command, cwd=work, env=env, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            stderr=log, bufsize=0) as game:
        def checkpoint():
            if not select.select([game.stdout], [], [], 15)[0]:
                sys.exit("Timed out waiting for rendered frames and non-silent audio")
            if game.stdout.read(1) != b">":
                sys.exit("Game exited before the next window checkpoint")

        try:
            # Replace every image, reject incompatible audio, then recover with good audio.
            shutil.copy(libraries["audio"], work / "good.so")
            for replacements in (libraries, {"audio": hot / "test/audio_schema.so"},
                                 {"audio": work / "good.so"}):
                checkpoint()
                for name, source in replacements.items():
                    shutil.copy(source, work / "candidate")
                    (work / "candidate").replace(libraries[name])
                publish(hot / "titan.ready", libraries.values())
                game.stdin.write(b"r")
            checkpoint()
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
        env = dict(os.environ, LD_PRELOAD="./cursor.so", SDL_VIDEODRIVER=args.video, SDL_AUDIODRIVER="dummy")
        subprocess.run(["build/dungeon/hot/titan", "--play"], cwd=directory, env=env, check=True, timeout=15)
        print("Dungeon crosshair, pause and pointer focus: OK")
