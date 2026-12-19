"""Exercise the scaffold and all three link modes outside the checkout."""

import shutil
import subprocess
import sys
import tempfile
from itertools import count
from pathlib import Path

from configure import GAMES, MODES


ROOT = Path(__file__).resolve().parents[1]


def check(work):
    for script in ("create_game.py", "configure.py", "watch.py", "titan.h"):
        shutil.copy(ROOT / script, work)
    for directory in ("misc", "src"):
        shutil.copytree(ROOT / directory, work / directory, ignore=shutil.ignore_patterns("__pycache__"))
    (work / "games").mkdir()
    (work / "tests").mkdir()

    def run(*command, **kwargs):
        return subprocess.run(command, cwd=work, check=True, text=True, timeout=90, **kwargs)

    def snapshot():
        paths = [work / "configure.py", *work.glob("games/**/*"), *work.glob("tests/**/*")]
        return {path: path.read_bytes() if path.is_file() else None for path in paths}

    def reject(name):
        before = snapshot()
        result = subprocess.run(["./create_game.py", name], cwd=work, capture_output=True, timeout=5)
        if result.returncode != 2 or snapshot() != before:
            sys.exit(f"expected clean rejection of game name {name!r}")

    for name in ("", "../escape", "a/b", "1up", "Foo", "two words", "x"*33, "fixture", "drift", "hot"):
        reject(name)
    (work / "tests/taken.c").write_text("keep me")
    reject("taken")
    (work / "games/occupied").mkdir()
    reject("occupied")

    name = next(f"spark_{i}" for i in count() if f"spark_{i}" not in GAMES)
    # A late template read failure must roll back the game directory.
    template = work / "misc/game_template/test.c"
    template.unlink()
    reject(name)
    shutil.copy(ROOT / "misc/game_template/test.c", template)

    # Start with an existing build graph. Ninja must pick up the registration
    # without losing the compiler/profile options of the outer build.
    run("./configure.py", *sys.argv[1:])
    run("./create_game.py", name)
    reject(name)
    test = f"build/{name}/static/test/{name}"
    run("ninja", "--quiet", *(f"{name}-{mode}" for mode in MODES), test)
    run(test)
    for mode in MODES:
        command = ["./watch.py", "--run", name] if mode == "hot" else [f"build/{name}/{mode}/titan"]
        result = run(*command, input="tick\ntick\nq\n", stdout=subprocess.PIPE)
        if not result.stdout.endswith("1\n2\n"):
            sys.exit(f"{name}-{mode}: unexpected ticks: {result.stdout!r}")
    print("game creation, watcher, static test and all link modes: OK")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tmp:
        check(Path(tmp))
