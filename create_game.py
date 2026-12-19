#!/usr/bin/env python3
"""Create a playable Titan game and register its builds and test."""

import argparse
import os
import re
import shutil
import tempfile
from contextlib import ExitStack
from pathlib import Path

from configure import GAMES, MODES, STATIC_TESTS


ROOT = Path(__file__).resolve().parent
TEMPLATE = ROOT / "misc/game_template"


def register(config, name):
    entries = {
        "    # New games": (
            f'    "{name}": Module(\n'
            f'        ("games/{name}/game.c",), deps=("audio",), api=GAME_API, libs=("GL", "m"),\n'
            '        defines=("TITAN_GAME_STATE_VERSION=1",)),\n'
        ),
        "    # New game tests": f'    "{name}": ("{name}",),\n',
    }
    for marker, entry in entries.items():
        if config.count(marker + "\n") != 1:
            raise ValueError(f"expected one '{marker.strip()}' marker in configure.py")
        config = config.replace(marker + "\n", entry + marker + "\n")
    return config


def create(name):
    if not re.fullmatch(r"[a-z][a-z0-9_]{0,31}", name):
        raise ValueError("use 1-32 lowercase ASCII letters, digits or underscores, starting with a letter")
    if name in GAMES or name in STATIC_TESTS or name in (*MODES, "all", "check", "fixture", "wayland"):
        raise ValueError(f"game name already registered or reserved: {name}")

    game = ROOT / "games" / name
    test = ROOT / "tests" / f"{name}.c"
    config = ROOT / "configure.py"
    for path in (game.parent, test.parent, config):
        if path.is_symlink():
            raise ValueError(f"refusing to write through symlink: {path}")
    for path in (game, test, ROOT / "build" / name):
        if os.path.lexists(path):
            raise ValueError(f"already exists: {path}")

    original = config.read_text()
    updated = register(original, name)
    title = name.replace("_", " ").upper()
    files = {game / "game.c": "game.c", game / "game.h": "game.h", test: "test.c"}
    # Publish the registry last. Roll back only paths this invocation created.
    with tempfile.TemporaryDirectory(dir=ROOT) as tmp, ExitStack() as cleanup:
        new_config = Path(tmp) / "configure.py"
        new_config.write_text(updated)
        shutil.copymode(config, new_config)
        game.mkdir()
        cleanup.callback(game.rmdir)
        for path, template in files.items():
            source = (TEMPLATE / template).read_text()
            with path.open("x") as output:
                cleanup.callback(path.unlink)
                output.write(source.replace("@name@", name).replace("@NAME@", name.upper()).replace("@TITLE@", title))
        if config.read_text() != original:
            raise ValueError("configure.py changed during generation; try again")
        new_config.replace(config)
        cleanup.pop_all()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("name", metavar="NAME", help="lowercase game identifier, e.g. spark_run")
    name = parser.parse_args().name
    try:
        create(name)
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    print(f"Created games/{name}/ and tests/{name}.c; registered in configure.py.")
    print(f"Play: ./watch.py --play {name}")
    print("Test: ./configure.py (if needed), then ninja check")


if __name__ == "__main__":
    main()
