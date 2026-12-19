"""Check link boundaries, instance lifetimes and independent in-process swaps."""

import select
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from configure import DARWIN, EXE_SUFFIX, LIB_SUFFIX, WINDOWS
from misc.publish import publish


def library(name):
    return f"libtitan_{name}{LIB_SUFFIX}"


def test_image(variant):
    return f"test/{variant}{LIB_SUFFIX}"


DEPENDENCIES = {
    "titan": {library("engine")},
    library("engine"): {library("game"), library("audio")},
    library("game"): {library("physics"), library("audio")},
    library("physics"): set(),
    library("audio"): set(),
}


def check_manifest(directory):
    # Each publication must describe its own four images, not the other game's.
    expected = set()
    for name in DEPENDENCIES.keys() - {"titan"}:
        info = (directory / name).stat()
        expected.add(f"{name} {info.st_dev} {info.st_ino} {info.st_mtime_ns}")
    if set((directory / "titan.ready").read_text().splitlines()) != expected:
        sys.exit(f"{directory}: manifest does not match local hot libraries")


def linked_modules(path):
    if WINDOWS:
        output = subprocess.check_output(["objdump", "-p", path], text=True)
        return {line.split(":", 1)[1].strip() for line in output.splitlines()
                if "DLL Name:" in line and "titan" in line.lower()}
    if not DARWIN:
        dynamic = subprocess.check_output(["readelf", "-d", path], text=True)
        return {line.split("[")[1].split("]")[0] for line in dynamic.splitlines()
                if "(NEEDED)" in line and "libtitan_" in line}

    output = subprocess.check_output(["otool", "-L", path], text=True)
    names = [line.strip().split(" (compatibility version")[0] for line in output.splitlines()[1:]]
    # otool lists LC_ID_DYLIB first; it isn't a dependency.
    if path.suffix == LIB_SUFFIX and names.pop(0) != f"@loader_path/{path.name}":
        sys.exit(f"{path}: wrong install name")
    if path.name == "titan" and path.parent.name == "hot":
        if not any(Path(name).name.startswith("libSDL2") for name in names):
            sys.exit(f"{path}: expected a resident SDL2 dependency")
    modules = {name for name in names if "libtitan_" in name}
    if any(not name.startswith("@loader_path/") for name in modules):
        sys.exit(f"{path}: expected loader-relative dependencies, got {modules}")
    return {name.removeprefix("@loader_path/") for name in modules}


def check_baseline(exe, game="drift"):
    mode = exe.parent.name
    dependencies = DEPENDENCIES.copy()
    if game in ("fixture", "dungeon") and mode == "dynamic":
        dependencies[library("game")] = {library("audio")}
        del dependencies[library("physics")]  # no consumer in this graph
    if mode == "hot":
        check_manifest(exe.parent)
    for file in (exe.name,) if mode == "static" else dependencies:
        modules = linked_modules(exe.parent / file)
        expected = dependencies[file] if mode == "dynamic" else set()
        if modules != expected:
            sys.exit(f"{exe.parent / file}: expected {expected}, got {modules}")

    output = subprocess.check_output([exe], cwd=exe.anchor, input="\ntick\n\n", text=True, timeout=5)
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
                candidate.replace(directory / library(name))

            try:
                tick(1, "r")  # an unchanged reload must not mask the next build
                publish("physics", test_image("physics_fast"))
                tick(11, "r physics")
                publish("physics", test_image("physics_schema"))
                tick(21, "reload physics")

                # The files on disk now differ from BOTH running children. A new
                # engine must reuse their handles and slots, not reopen them.
                publish("game", test_image("game_fast"))
                publish("engine", library("engine"))
                tick(31, "reload engine")
                publish("engine", test_image("schema"))
                tick(41, "r")
                tick(61, "r game")  # new game imports the live +10 physics
                publish("game", test_image("game_schema"))
                tick(81, "reload game")
                publish("physics", library("physics"))
                tick(83, "r physics")  # same new game, original physics

                publish("engine", test_image("step"))
                tick(103, "reload")
                publish("engine", dynamic.parent / library("physics"))  # no query symbol
                tick(123, "r")
                (directory / library("engine")).unlink()
                tick(143, "r")
                publish("engine", library("engine"))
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
            target = directory / library(name)
            source = test_image(variant) if variant else target.name
            shutil.copy(hot.parent / source, directory / "link.tmp")
            (directory / "link.tmp").replace(target)

        def reject_startup(name):
            result = subprocess.run([directory / "titan"], cwd="/", input="tick\n", text=True,
                                    capture_output=True, timeout=5)
            if (result.returncode != 1 or result.stdout or
                    f"{name}: not from the published build" not in result.stderr):
                sys.exit(f"hot: expected startup to reject unpublished {name}: {result}")
            publish(marker, libraries)

        # Keep the correct device and inode but skew the manifest by one ns.
        audio = directory / library("audio")
        info = audio.stat()
        prefix = f"{audio.name} {info.st_dev} {info.st_ino} "
        marker.write_text(marker.read_text().replace(prefix + str(info.st_mtime_ns),
                                                     prefix + str(info.st_mtime_ns + 1)))
        reject_startup("audio")

        # A link can overtake titan.ready before launch, not just during a swap.
        for name, variant in (("physics", "physics_fast"), ("engine", "step")):
            link(name, variant)
            reject_startup(name)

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


tests = ["misc.test_bindings", "misc.test_watch", "misc.test_replay", "misc.test_flight_report"]
subprocess.run([sys.executable, "-m", "unittest", *tests], check=True)

inspector = "objdump" if WINDOWS else "otool" if DARWIN else "readelf"
if not shutil.which(inspector):
    sys.exit(f"ninja check requires {inspector}")

executables = [Path(arg).resolve() for arg in sys.argv[1:]]
by_mode = {exe.parent.name: exe for exe in executables}
for mode, exe in by_mode.items():
    check_baseline(exe)
    for game in ("fixture", "dungeon"):
        check_baseline(Path("build", game).resolve() / mode / f"titan{EXE_SUFFIX}", game)
    subprocess.run([exe.parent / f"test/memory{EXE_SUFFIX}"], check=True, timeout=5)
print("virtual memory and arenas: OK")
subprocess.run([by_mode["static"].parent / f"test/instances{EXE_SUFFIX}"], check=True, timeout=5)
print("independent game instances and allocation cleanup: OK")
# The flight sweep simulates 5,000 sectors, including under debug sanitizers.
subprocess.run([by_mode["static"].parent / f"test/flight{EXE_SUFFIX}"], check=True, timeout=30)
print("flight, collisions, salvage and docking: OK")
subprocess.run([by_mode["static"].parent / f"test/audio{EXE_SUFFIX}"], check=True, timeout=5)
print("audio mixing and gameplay cues: OK")
for test in ("dungeon", "dungeon_presentation", "dungeon_game"):
    subprocess.run([Path("build/dungeon/static/test") / f"{test}{EXE_SUFFIX}"], check=True, timeout=5)
if "hot" in by_mode:
    check_reload(by_mode["hot"], by_mode["dynamic"])
    check_automatic(by_mode["hot"])
