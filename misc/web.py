"""Build standalone browser versions of Titan games with Emscripten."""

import argparse
import os
import shutil
import subprocess
from pathlib import Path

from configure import GAMES, modules_for


def build(name):
    out = Path("build/web") / name
    out.mkdir(parents=True, exist_ok=True)
    game = GAMES[name]
    modules = modules_for(game)
    sources = [src for dep in ("game", *game.deps) for src in modules[dep].sources]
    # Regal implements the games' fixed-function OpenGL calls over WebGL.
    subprocess.run([
        "emcc", "-std=c11", "-Wall", "-Wextra", "-O2", "-DNDEBUG", "-DTITAN_STATIC", "-I.",
        *(f"-D{define}" for define in game.defines), "src/web/host.c", *sources,
        "--use-port=regal", "-lc++", "-lc++abi", "--no-entry", "-sENVIRONMENT=web",
        "-sMODULARIZE", "-sEXPORT_NAME=createTitan", "-sEXPORTED_RUNTIME_METHODS=ccall,UTF8ToString,HEAPF32",
        "-o", out / "titan.js",
    ], check=True)
    shutil.copyfile("src/web/index.html", out / "index.html")
    print(f"Built {out}/index.html")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", choices=GAMES, nargs="?", help="default: build both games")
    args = parser.parse_args()
    if not shutil.which("emcc"):
        parser.error("emcc not found; activate the Emscripten SDK first")
    os.chdir(Path(__file__).resolve().parents[1])
    for name in [args.game] if args.game else GAMES:
        build(name)


if __name__ == "__main__":
    main()
