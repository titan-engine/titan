"""Check the Linux link boundaries, headless loop and in-process engine reload."""

import select
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path


LIBRARY = "libtitan_engine.so"


def check_baseline(exe):
    mode = exe.parent.name
    dynamic = subprocess.check_output(["readelf", "-d", exe], text=True)
    modules = [line for line in dynamic.splitlines() if "(NEEDED)" in line and "libtitan_" in line]
    if mode == "dynamic":
        if len(modules) != 1 or f"[{LIBRARY}]" not in modules[0]:
            sys.exit(f"dynamic: expected only {LIBRARY}, got {modules}")
    elif modules:
        sys.exit(f"{mode}: unexpected Titan dependencies: {modules}")

    # Find the engine relative to the binary, not the working directory.
    output = subprocess.check_output([exe], cwd="/", input="\ntick\n\n", text=True, timeout=5)
    if output != "1\n2\n3\n":
        sys.exit(f"{mode}: unexpected ticks: {output!r}")
    print(f"{mode}: OK")


def check_reload(hot, dynamic):
    # Never replace the developer's running build. Publish into a private copy
    # by rename, just like Ninja, and synchronize on each completed tick.
    with tempfile.TemporaryDirectory(dir=hot.parent) as tmp:
        exe = Path(tmp) / "titan"
        library = Path(tmp) / LIBRARY
        shutil.copy(hot, exe)
        shutil.copy(hot.parent / LIBRARY, library)
        with subprocess.Popen([exe], cwd="/", stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE, text=True) as process:
            def tick(expected, commands=""):
                process.stdin.write(commands + "tick\n")
                process.stdin.flush()
                if not select.select([process.stdout], [], [], 5)[0]:
                    sys.exit(f"hot: timed out waiting for {expected}")
                line = process.stdout.readline()
                if line != f"{expected}\n":
                    sys.exit(f"hot: expected {expected}, got {line!r}")

            def replace(source, expected):
                candidate = library.with_suffix(".tmp")
                shutil.copy(source, candidate)
                candidate.replace(library)
                tick(expected, "reload\n")

            try:
                tick(1, "r\n")  # an unchanged reload must not mask the next build
                replace(hot.parent / "test/step.so", 11)
                replace(hot.parent / "test/schema.so", 21)  # incompatible state
                replace(dynamic.parent / LIBRARY, 31)       # no hot query symbol
                library.unlink()
                tick(41, "r\n")                           # missing candidate
                replace(hot.parent / LIBRARY, 42)           # recover after failures
                _, log = process.communicate("q\n", timeout=5)
                if (process.returncode or log.count("Engine reloaded.") != 2 or
                        log.count("Reload rejected") != 3 or "Incompatible engine state" not in log):
                    sys.exit(f"hot: unexpected reload log:\n{log}")
            finally:
                if process.poll() is None:
                    process.kill()
    print("engine reload and rollback: OK")


if not shutil.which("readelf"):
    sys.exit("ninja check requires readelf (binutils)")

executables = [Path(arg).resolve() for arg in sys.argv[1:]]
for exe in executables:
    check_baseline(exe)
by_mode = {exe.parent.name: exe for exe in executables}
check_reload(by_mode["hot"], by_mode["dynamic"])
