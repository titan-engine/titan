"""Linux and macOS windowed smoke test. Run `python3 -m misc.check_window` (see tests/window.md)."""

import argparse
import os
import select
import shlex
import shutil
import subprocess
import sys
import tempfile
from itertools import groupby
from pathlib import Path

from configure import DARWIN, LIB_SUFFIX
from misc.publish import publish
from replay import records

ROOT = Path(__file__).resolve().parents[1]
BAD_AUDIO = f"build/hot/test/audio_schema{LIB_SUFFIX}"


def build(work):
    # Even configuring or linking hot in the checkout could affect a live game.
    for name in ("src", "games", "misc", "titan.h"):
        (work / name).symlink_to(ROOT / name)
    shutil.copy(ROOT / "configure.py", work)
    cc = os.environ.get("CC", "cc")
    subprocess.run([sys.executable, "configure.py", "--cc", cc], cwd=work, check=True, timeout=30)
    subprocess.run(["ninja", "--quiet", "hot", "dungeon-hot", BAD_AUDIO],
                   cwd=work, check=True, timeout=120)
    if DARWIN:
        sdl = subprocess.check_output(["pkg-config", "--cflags", "--libs", "sdl2"], text=True)
        flags = ["-dynamiclib", *shlex.split(sdl), "-framework", "OpenGL"]
    else:
        flags = ["-shared", "-fPIC", "-ldl", "-lm"]
    for name in ("window", "dungeon_cursor"):
        gl = ["-lGL"] if not DARWIN and name == "dungeon_cursor" else []
        subprocess.run([cc, "-Wall", "-Wextra", "-I.", ROOT / f"tests/{name}.c",
                        "-o", name + LIB_SUFFIX, *flags, *gl], cwd=work, check=True, timeout=30)


def live_inodes(pid, published):
    if DARWIN:
        # dyld maps anonymous copies. Check the original files that the hot
        # loader pins for the lifetime of those images, even after rename.
        output = subprocess.check_output(["lsof", "-nP", "-p", str(pid), "-Fi"], timeout=10)
        return published & {int(line[1:]) for line in output.splitlines() if line.startswith(b"i")}
    # Linux maps the published images directly, including any leaked images.
    maps = Path(f"/proc/{pid}/maps").read_bytes().splitlines()
    return {int(line.split()[4]) for line in maps
            if line.rsplit(b"/", 1)[-1].startswith(b"libtitan_")}


def play(work, video, *, dungeon=False):
    hot = work / ("build/dungeon/hot" if dungeon else "build/hot")
    libraries = {p.stem.removeprefix("libtitan_"): p for p in hot.glob(f"libtitan_*{LIB_SUFFIX}")}
    probe = ("dungeon_cursor" if dungeon else "window") + LIB_SUFFIX
    env = dict(os.environ, SDL_VIDEODRIVER=video, SDL_AUDIODRIVER="dummy")
    if DARWIN:
        env.update(DYLD_INSERT_LIBRARIES=str(work / probe), SDL_MAC_BACKGROUND_APP="1",
                   SDL_VIDEO_DRIVER=video, SDL_AUDIO_DRIVER="dummy")
    else:
        env["LD_PRELOAD"] = "./" + probe
    command = [hot / "titan", "--play"]
    bad = {"audio": work / BAD_AUDIO}
    if dungeon:
        swaps = [{"game": libraries["game"]}, {"engine": libraries["engine"]}]
        # The second engine must not go live until we repair the audio image.
        bad["engine"] = libraries["engine"]
    else:
        command.extend(["--record", "run.jsonl", "--seed", "42"])
        swaps = [libraries]
    shutil.copy(libraries["audio"], work / "good")
    with (work / "game.log").open("w+") as log, subprocess.Popen(
            command, cwd=work, env=env, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            stderr=log, bufsize=0) as game:
        def checkpoint(expected):
            if not select.select([game.stdout], [], [], 15)[0]:
                sys.exit("Timed out waiting for rendered frames and non-silent audio")
            if game.stdout.read(1) != b">":
                sys.exit("Game exited before the next window checkpoint")
            live = live_inodes(game.pid, published)
            if live != expected:
                sys.exit(f"{hot}: expected live image inodes {expected}, got {live}")

        try:
            expected = {p.stat().st_ino for p in libraries.values()}
            published = expected.copy()
            checkpoint(expected)
            for replacements in (*swaps, bad, {"audio": work / "good"}):
                for name, source in replacements.items():
                    shutil.copy(source, work / "candidate")
                    (work / "candidate").replace(libraries[name])
                publish(hot / "titan.ready", libraries.values())
                current = {p.stat().st_ino for p in libraries.values()}
                published.update(current)
                if replacements is not bad:
                    expected = current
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
    videos = ("cocoa",) if DARWIN else ("offscreen", "x11", "wayland")
    parser.add_argument("--video", choices=videos, default=videos[0])
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as temp:
        directory = Path(temp)
        build(directory)
        play(directory, args.video)
        play(directory, args.video, dungeon=True)
