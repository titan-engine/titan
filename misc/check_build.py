"""Check link boundaries, instance lifetimes and independent in-process swaps."""

import select
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from publish import publish


DEPENDENCIES = {
    "titan": {"libtitan_engine.so"},
    "libtitan_engine.so": {"libtitan_game.so", "libtitan_audio.so"},
    "libtitan_game.so": {"libtitan_physics.so", "libtitan_audio.so"},
    "libtitan_physics.so": set(),
    "libtitan_audio.so": set(),
}


def check_manifest(directory):
    # Each publication must describe its own four images, not the other game's.
    expected = set()
    for name in DEPENDENCIES.keys() - {"titan"}:
        info = (directory / name).stat()
        expected.add(f"{name} {info.st_dev} {info.st_ino} {info.st_mtime_ns}")
    if set((directory / "titan.ready").read_text().splitlines()) != expected:
        sys.exit(f"{directory}: manifest does not match local hot libraries")


def check_baseline(exe, game="drift"):
    mode = exe.parent.name
    dependencies = DEPENDENCIES.copy()
    if game in ("fixture", "dungeon") and mode == "dynamic":
        dependencies["libtitan_game.so"] = {"libtitan_audio.so"}
        del dependencies["libtitan_physics.so"]  # no consumer in this graph
    if mode == "hot":
        check_manifest(exe.parent)
    for file in ("titan",) if mode == "static" else dependencies:
        dynamic = subprocess.check_output(["readelf", "-d", exe.parent / file], text=True)
        modules = {line.split("[")[1].split("]")[0] for line in dynamic.splitlines()
                   if "(NEEDED)" in line and "libtitan_" in line}
        expected = dependencies[file] if mode == "dynamic" else set()
        if modules != expected:
            sys.exit(f"{exe.parent / file}: expected {expected}, got {modules}")

    output = subprocess.check_output([exe], cwd="/", input="\ntick\n\n", text=True, timeout=5)
    if output != ("7\n14\n21\n" if game == "fixture" else "1\n2\n3\n"):
        sys.exit(f"{exe}: unexpected ticks: {output!r}")
    print(f"{game}-{mode}: OK")


def check_reload(hot, dynamic):
    # Publish by rename into a private copy and synchronize on each completed tick.
    with tempfile.TemporaryDirectory(dir=hot.parent) as tmp:
        directory = Path(tmp)
        for file in DEPENDENCIES:
            shutil.copy(hot.parent / file, directory)
        with subprocess.Popen([directory / "titan"], cwd="/", stdin=subprocess.PIPE,
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True) as process:
            def tick(expected, command):
                process.stdin.write(command + "\ntick\n")
                process.stdin.flush()
                if not select.select([process.stdout], [], [], 5)[0]:
                    sys.exit(f"{command}: timed out waiting for {expected}")
                line = process.stdout.readline()
                if line != f"{expected}\n":
                    sys.exit(f"{command}: expected {expected}, got {line!r}")

            def publish(name, source):
                candidate = directory / "candidate.tmp"
                shutil.copy(hot.parent / source, candidate)
                candidate.replace(directory / f"libtitan_{name}.so")

            try:
                tick(1, "r")  # an unchanged reload must not mask the next build
                publish("physics", "test/physics_fast.so")
                tick(11, "r physics")
                publish("physics", "test/physics_schema.so")
                tick(21, "reload physics")

                # The files on disk now differ from BOTH running children. A new
                # engine must reuse their handles and slots, not reopen them.
                publish("game", "test/game_fast.so")
                publish("engine", "libtitan_engine.so")
                tick(31, "reload engine")
                publish("engine", "test/schema.so")
                tick(41, "r")
                tick(61, "r game")  # new game imports the live +10 physics
                publish("game", "test/game_schema.so")
                tick(81, "reload game")
                publish("physics", "libtitan_physics.so")
                tick(83, "r physics")  # same new game, original physics

                publish("engine", "test/step.so")
                tick(103, "reload")
                publish("engine", dynamic.parent / "libtitan_physics.so")  # no query symbol
                tick(123, "r")
                (directory / "libtitan_engine.so").unlink()
                tick(143, "r")
                publish("engine", "libtitan_engine.so")
                tick(145, "r")
                _, log = process.communicate("q\n", timeout=5)
                if (process.returncode or log.count("Engine reloaded.") != 3 or
                        log.count("Reload rejected") != 5 or "Incompatible engine state" not in log):
                    sys.exit(f"hot: unexpected reload log:\n{log}")
            finally:
                if process.poll() is None:
                    process.kill()
    print("independent reload and rollback: OK")


def check_automatic(hot):
    with tempfile.TemporaryDirectory(dir=hot.parent) as tmp:
        directory = Path(tmp)
        for file in DEPENDENCIES:
            shutil.copy(hot.parent / file, directory)
        marker = directory / "titan.ready"
        libraries = [directory / name for name in DEPENDENCIES if name != "titan"]
        publish(marker, libraries)

        def link(name, variant=None):
            target = directory / f"libtitan_{name}.so"
            source = f"test/{variant}.so" if variant else target.name
            shutil.copy(hot.parent / source, directory / "link.tmp")
            (directory / "link.tmp").replace(target)

        # A link can overtake titan.ready before launch, not just during a swap.
        for name, variant in (("physics", "physics_fast"), ("engine", "step")):
            link(name, variant)
            result = subprocess.run([directory / "titan"], cwd="/", input="tick\n", text=True,
                                    capture_output=True, timeout=5)
            if (result.returncode != 1 or result.stdout or
                    f"{name}: not from the published build" not in result.stderr):
                sys.exit(f"hot: expected startup to reject unpublished {name}: {result}")
            publish(marker, libraries)

        # Both replacements now belong to the same publication.
        output = subprocess.check_output([directory / "titan"], cwd="/", input="tick\n", text=True, timeout=5)
        if output != "100\n":
            sys.exit(f"hot: unexpected tick after republishing: {output!r}")
        link("physics")
        link("engine")
        publish(marker, libraries)

        with subprocess.Popen([directory / "titan"], cwd="/", stdin=subprocess.PIPE,
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, bufsize=0) as process:
            def expect(prefix):
                if not select.select([process.stdout], [], [], 5)[0]:
                    sys.exit(f"auto: timed out waiting for {prefix!r}")
                line = process.stdout.readline().decode()
                if not line.startswith(prefix):
                    sys.exit(f"auto: expected {prefix!r}, got {line!r}")

            def tick(value, command=b"tick\n"):
                process.stdin.write(command)
                expect(f"{value}\n")

            try:
                tick(1)
                link("physics", "physics_fast")
                link("game", "game_fast")
                tick(2)  # link outputs alone aren't a completed build
                publish(marker, libraries)
                expect("Modules reloaded.")  # idle, no tick or reload command
                tick(22)

                # The engine and physics are compatible, but game isn't. Neither
                # of the first two changes may escape, and rejection is one-shot.
                link("engine", "step")
                link("physics")
                link("game", "game_schema")
                publish(marker, libraries)
                expect("game: incompatible")
                expect("Reload rejected")
                tick(42)

                # A partial line must neither block nor disappear across a swap.
                process.stdin.write(b"ti")
                link("game")
                publish(marker, libraries)
                expect("Engine reloaded.")
                tick(52, b"ck\n")

                # A subsequent link overtook the marker. Never mix generations.
                link("physics", "physics_fast")
                publish(directory / "staged", libraries)
                link("game", "game_fast")
                (directory / "staged").replace(marker)
                expect("game: not from the published build")
                expect("Reload rejected")
                tick(62)
                publish(marker, libraries)
                expect("Modules reloaded.")
                tick(262)
                link("engine")
                publish(marker, libraries)
                expect("Engine reloaded.")
                tick(282)
                link("audio", "audio_schema")
                publish(marker, libraries)
                expect("audio: incompatible")
                expect("Reload rejected")
                tick(302)
                link("audio")
                publish(marker, libraries)
                expect("Modules reloaded.")
                tick(322)
                output, _ = process.communicate(b"q\n", timeout=5)
                if process.returncode or output:
                    sys.exit(f"auto: unexpected exit {process.returncode}: {output!r}")
            finally:
                if process.poll() is None:
                    process.kill()
    print("automatic publication, coordinated swaps and rollback: OK")


if not shutil.which("readelf"):
    sys.exit("ninja check requires readelf (binutils)")

executables = [Path(arg).resolve() for arg in sys.argv[1:]]
by_mode = {exe.parent.name: exe for exe in executables}
for mode, exe in by_mode.items():
    check_baseline(exe)
    for game in ("fixture", "dungeon"):
        check_baseline(Path("build", game).resolve() / mode / "titan", game)
    subprocess.run([exe.parent / "test/memory"], check=True, timeout=5)
print("virtual memory and arenas: OK")
subprocess.run([by_mode["static"].parent / "test/instances"], check=True, timeout=5)
print("independent game instances and allocation cleanup: OK")
# The flight sweep simulates 5,000 sectors, including under debug sanitizers.
subprocess.run([by_mode["static"].parent / "test/flight"], check=True, timeout=30)
print("flight, collisions, salvage and docking: OK")
subprocess.run([by_mode["static"].parent / "test/audio"], check=True, timeout=5)
print("audio mixing and gameplay cues: OK")
for test in ("dungeon", "dungeon_presentation", "dungeon_game"):
    subprocess.run([Path("build/dungeon/static/test") / test], check=True, timeout=5)
check_reload(by_mode["hot"], by_mode["dynamic"])
check_automatic(by_mode["hot"])
