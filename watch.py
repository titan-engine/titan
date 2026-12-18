#!/usr/bin/env python3
"""Build Titan's hot target on save, optionally running the engine alongside it."""

import argparse
import os
import signal
import subprocess
import sys
import time
from pathlib import Path


ROOT = Path(__file__).resolve().parent
POLL_SECONDS = 0.05


def snapshot(root):
    # Watch inputs only. In particular, never feed build.ninja, generated C or
    # the publication marker back into the build loop.
    paths = [root / "configure.py", root / "titan.h"]
    paths.extend((root / "misc").glob("*.py"))
    paths.extend(p for p in (root / "src").rglob("*") if p.suffix in {".c", ".h", ".inc", ".inl"})
    files = {}
    for path in paths:
        try:
            info = path.stat()
        except FileNotFoundError:  # an editor may be replacing the file
            continue
        files[path] = (info.st_ino, info.st_mtime_ns, info.st_size)
    return files


def build():
    # Let Ninja regenerate an existing graph with its saved compiler settings.
    if not Path("build.ninja").exists():
        if subprocess.call([sys.executable, "configure.py"], stdin=subprocess.DEVNULL):
            return False
    return subprocess.call(["ninja", "hot"], stdin=subprocess.DEVNULL) == 0


def watch(run, play=False, record=None, seed=None):
    engine = None
    previous = None
    pending = False
    print("Watching Titan sources. Ctrl+C to stop.", file=sys.stderr, flush=True)
    try:
        while engine is None or engine.poll() is None:
            current = snapshot(ROOT)
            if current != previous:
                previous = current
                pending = True
            elif pending:
                # Wait for one quiet interval. Build synchronously, keeping the
                # pre-build snapshot so an edit during Ninja schedules another pass.
                pending = False
                if not build():
                    print("Build failed. Waiting for the next save.", file=sys.stderr, flush=True)
                elif run and engine is None:
                    command = ["build/hot/titan"] + (["--play"] if play else [])
                    if record:
                        command += ["--record", record]
                    if seed is not None:
                        command += ["--seed", str(seed)]
                    engine = subprocess.Popen(command)
            time.sleep(POLL_SECONDS)
        return engine.returncode
    finally:
        if engine is not None and engine.poll() is None:
            engine.terminate()
            engine.wait()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--run", action="store_true", help="start the headless counter and watch until it exits")
    mode.add_argument("--play", action="store_true", help="start the salvage game and rebuild while playing")
    parser.add_argument("--record", type=Path, metavar="FILE", help="save fixed steps to a new file with --play")
    parser.add_argument("--seed", type=int, help="reproduce a run with --play (1..4294967295)")
    args = parser.parse_args()
    if args.seed is not None and (not args.play or not 1 <= args.seed <= 0xffffffff):
        parser.error("--seed requires --play and a number from 1 to 4294967295")
    if args.record and not args.play:
        parser.error("--record requires --play")
    record = args.record.absolute() if args.record else None
    os.chdir(ROOT)
    signal.signal(signal.SIGTERM, signal.default_int_handler)
    try:
        sys.exit(watch(args.run or args.play, args.play, record, args.seed))
    except KeyboardInterrupt:
        sys.exit(130)
    except OSError as exc:
        sys.exit(f"watch: {exc}")
