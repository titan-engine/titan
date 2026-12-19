#!/usr/bin/env python3
"""Build Titan's hot target on save, optionally running the engine alongside it."""

import argparse
import datetime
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


def watch(run, play=False, record=None, seed=None, game=DEFAULT_GAME, daily=None):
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
                    if daily is not None:
                        command += ["--daily"] if daily is True else ["--daily", daily]
                    engine = subprocess.Popen(command)
            time.sleep(POLL_SECONDS)
        return engine.returncode
    finally:
        if engine is not None and engine.poll() is None:
            engine.terminate()
            engine.wait()


def daily_date(text):
    try:
        if datetime.date.fromisoformat(text).isoformat() == text:
            return text
    except ValueError:
        pass
    raise argparse.ArgumentTypeError("expected a valid UTC date (YYYY-MM-DD)")


def parse_args(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", nargs="?", choices=GAMES, default=DEFAULT_GAME, help="game to build (default: %(default)s)")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--run", action="store_true", help="start the headless counter and watch until it exits")
    mode.add_argument("--play", action="store_true", help="start the game and rebuild while playing")
    parser.add_argument("--record", type=Path, metavar="FILE", help="save fixed steps to a new file with --play")
    field = parser.add_mutually_exclusive_group()
    field.add_argument("--seed", type=int, help="reproduce a run with --play (1..4294967295)")
    field.add_argument("--daily", nargs="?", const=True, type=daily_date, metavar="YYYY-MM-DD",
                       help="play Drift's daily challenge (default: today in UTC)")
    args = parser.parse_args(argv)
    if args.seed is not None and (not args.play or not 1 <= args.seed <= 0xffffffff):
        parser.error("--seed requires --play and a number from 1 to 4294967295")
    if args.daily is not None and (not args.play or args.game != "drift"):
        parser.error("--daily requires --play with Drift Salvage")
    if args.record and not args.play:
        parser.error("--record requires --play")
    return args


if __name__ == "__main__":
    args = parse_args()
    record = args.record.absolute() if args.record else None
    os.chdir(ROOT)
    signal.signal(signal.SIGTERM, signal.default_int_handler)
    try:
        sys.exit(watch(args.run or args.play, args.play, record, args.seed, args.game, args.daily))
    except KeyboardInterrupt:
        sys.exit(130)
    except OSError as exc:
        sys.exit(f"watch: {exc}")
