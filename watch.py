#!/usr/bin/env python3
"""Build Titan's hot target on save, optionally running the engine alongside it."""

import argparse
import os
import signal
import subprocess
import sys
import time
from pathlib import Path

from configure import DEFAULT_GAME, GAMES, output_dir


ROOT = Path(__file__).resolve().parent
POLL_SECONDS = 0.05


def snapshot(root, game=DEFAULT_GAME):
    # Watch inputs only. In particular, never feed build.ninja, generated C or
    # the publication marker back into the build loop.
    paths = [root / "configure.py", root / "titan.h"]
    paths.extend((root / "misc").glob("*.py"))
    game_dirs = {(root / src).parent for src in GAMES[game].sources}
    for directory in {root / "src", *game_dirs}:
        for path in directory.rglob("*"):
            if path.suffix in {".c", ".h", ".inc", ".inl"}:
                paths.append(path)
    files = {}
    for path in paths:
        try:
            info = path.stat()
        except FileNotFoundError:  # an editor may be replacing the file
            continue
        files[path] = (info.st_ino, info.st_mtime_ns, info.st_size)
    return files


def build(game):
    # Let Ninja regenerate an existing graph with its saved compiler settings.
    if not Path("build.ninja").exists():
        if subprocess.call([sys.executable, "configure.py"], stdin=subprocess.DEVNULL):
            return False
    return subprocess.call(["ninja", f"{game}-hot"], stdin=subprocess.DEVNULL) == 0


def watch(run, play=False, record=None, seed=None, game=DEFAULT_GAME, *, audio_queue_frames=None, catch_up_ms=None):
    engine = None
    previous = None
    pending = False
    print("Watching Titan sources. Ctrl+C to stop.", file=sys.stderr, flush=True)
    try:
        while engine is None or engine.poll() is None:
            current = snapshot(ROOT, game)
            if current != previous:
                previous = current
                pending = True
            elif pending:
                # Wait for one quiet interval. Build synchronously, keeping the
                # pre-build snapshot so an edit during Ninja schedules another pass.
                pending = False
                if not build(game):
                    print("Build failed. Waiting for the next save.", file=sys.stderr, flush=True)
                elif run and engine is None:
                    command = [f"{output_dir(game, 'hot')}/titan"] + (["--play"] if play else [])
                    if record:
                        command += ["--record", record]
                    if seed is not None:
                        command += ["--seed", str(seed)]
                    if audio_queue_frames is not None:
                        command += ["--audio-queue-frames", str(audio_queue_frames)]
                    if catch_up_ms is not None:
                        command += ["--catch-up-ms", str(catch_up_ms)]
                    engine = subprocess.Popen(command)
            time.sleep(POLL_SECONDS)
        return engine.returncode
    finally:
        if engine is not None and engine.poll() is None:
            engine.terminate()
            engine.wait()


def parse_args(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", nargs="?", choices=GAMES, default=DEFAULT_GAME, help="game to build (default: %(default)s)")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--run", action="store_true", help="start the headless counter and watch until it exits")
    mode.add_argument("--play", action="store_true", help="start the game and rebuild while playing")
    parser.add_argument("--record", type=Path, metavar="FILE", help="save fixed steps to a new file with --play")
    parser.add_argument("--seed", type=int, help="reproduce a run with --play (1..4294967295)")
    parser.add_argument("--audio-queue-frames", type=int, metavar="N",
                        help="live audio target in 48 kHz stereo frames (512..8192, default 2048)")
    parser.add_argument("--catch-up-ms", type=int, metavar="N",
                        help="maximum elapsed milliseconds to simulate per frame (10..250, default 100)")
    args = parser.parse_args(argv)
    if args.audio_queue_frames is not None and (not args.play or not 512 <= args.audio_queue_frames <= 8192):
        parser.error("--audio-queue-frames requires --play and a number from 512 to 8192")
    if args.catch_up_ms is not None and (not args.play or not 10 <= args.catch_up_ms <= 250):
        parser.error("--catch-up-ms requires --play and a number from 10 to 250")
    if args.seed is not None and (not args.play or not 1 <= args.seed <= 0xffffffff):
        parser.error("--seed requires --play and a number from 1 to 4294967295")
    if args.record and not args.play:
        parser.error("--record requires --play")
    return args


if __name__ == "__main__":
    args = parse_args()
    record = args.record.absolute() if args.record else None
    os.chdir(ROOT)
    signal.signal(signal.SIGTERM, signal.default_int_handler)
    try:
        sys.exit(watch(args.run or args.play, args.play, record, args.seed, args.game,
                       audio_queue_frames=args.audio_queue_frames, catch_up_ms=args.catch_up_ms))
    except KeyboardInterrupt:
        sys.exit(130)
    except OSError as exc:
        sys.exit(f"watch: {exc}")
