#!/usr/bin/env python3
"""Generate Titan's native Linux or macOS Ninja build graph."""

import argparse
import os
import shlex
import shutil
import subprocess
import sys
import tempfile
from dataclasses import dataclass
from pathlib import Path

from misc import ninja_syntax as ninja


@dataclass(frozen=True)
class Module:
    sources: tuple[str, ...]
    deps: tuple[str, ...] = ()
    api: str = ""
    libs: tuple[str, ...] = ()
    defines: tuple[str, ...] = ()


DARWIN = sys.platform == "darwin"
LIB_SUFFIX = ".dylib" if DARWIN else ".so"
DEFAULT_GAME = "drift"
GAME_API = "src/game/game.h"
GAMES = {
    "drift": Module(("games/drift/game.c", "games/drift/flight.c", "games/drift/render.c",
                     "games/drift/sound.c", "games/drift/trace.c"),
                    deps=("physics", "audio"), api=GAME_API, libs=("GL", "m"),
                    defines=("TITAN_GAME_STATE_VERSION=8",)),
    "dungeon": Module(("games/dungeon/game.c", "games/dungeon/room.c", "games/dungeon/render.c",
                       "games/dungeon/sound.c"), deps=("audio",), api=GAME_API, libs=("GL", "m"),
                      defines=("TITAN_GAME_STATE_VERSION=0xD001",)),
}
# Only the executable stays resident in hot builds.
EXECUTABLE = Module(("src/bootstrap/main.c",), deps=("engine",))
# Exercise a different implementation and import graph without offering it for play.
FIXTURE = Module(("tests/fixture/game.c",), deps=("audio",), api=GAME_API)
STATIC_TESTS = {
    "drift": ("instances", "flight", "audio"),
    "dungeon": ("dungeon", "dungeon_presentation", "dungeon_game"),
}


def reachable(modules, roots):
    # Keep first-visit order for diagnostics; the hot registry loads dependencies first.
    selected = {}
    visiting = set()

    def visit(name):
        if name in visiting:
            raise ValueError(f"cyclic module dependency: {name}")
        if name in selected:
            return
        if name not in modules:
            raise ValueError(f"unknown module: {name}")
        visiting.add(name)
        selected[name] = modules[name]
        for dep in modules[name].deps:
            visit(dep)
        visiting.remove(name)

    for root in roots:
        visit(root)
    return selected


def modules_for(game):
    # The engine always imports "game". Select its provider at build time.
    return reachable({
        "engine": Module(("src/engine/engine.c", "src/engine/window.c", "src/engine/profile.c"),
                         deps=("game", "audio"), api="src/engine/engine.h", libs=("SDL2", "GL")),
        "game": game,
        "audio": Module(("src/audio/audio.c",), api="src/audio/audio.h", libs=("m",)),
        "physics": Module(("src/physics/physics.c",), api="src/physics/physics.h", libs=("m",)),
    }, EXECUTABLE.deps)


def output_dir(game, mode):
    return f"build/{mode}" if game == DEFAULT_GAME else f"build/{game}/{mode}"


# Test-only generations, built by `ninja check` without touching the live library.
TEST_IMAGES = {
    "step": ("engine", "ENGINE_STEP=10"),
    "schema": ("engine", "ENGINE_STATE_VERSION=10"),
    "audio_schema": ("audio", "TITAN_AUDIO_STATE_VERSION=2"),
    "game_fast": ("game", "GAME_SPEED=2"),
    "game_schema": ("game", "TITAN_GAME_STATE_VERSION=9"),
    "physics_fast": ("physics", "PHYSICS_SCALE=10"),
    "physics_schema": ("physics", "TITAN_PHYSICS_STATE_VERSION=2"),
}
MODES = ("static", "dynamic", "hot")


@dataclass(frozen=True)
class Compiler:
    command: str
    tiny: bool


def shell(args):
    return ninja.escape(shlex.join(args))


def probe_tcc(cc):
    """Some TinyCC targets can compile objects but can't load a native .so."""
    cc = os.path.abspath(shutil.which(cc))
    with tempfile.TemporaryDirectory() as tmp:
        def run(*args, source=""):
            subprocess.run(args, cwd=tmp, input=source, text=True, check=True,
                           capture_output=True, timeout=10)

        run(cc, "-fPIC", "-shared", "-o", "libprobe.so", "-x", "c", "-",
            source="int probe(void) { return 42; }")
        run(cc, "-o", "probe", "-x", "c", "-", "-L.", "-lprobe", "-Wl,-rpath=$ORIGIN",
            source="int probe(void); int main(void) { return probe() != 42; }")
        run("./probe")


def compilers(parser, override, sanitize):
    system = override or next((c for c in ("cc", "gcc", "clang", "tcc") if shutil.which(c)), None)
    if not system or not shutil.which(system):
        parser.error(f"compiler not found: {system or 'cc, gcc, clang or tcc'}")
    try:
        macros = subprocess.check_output([system, "-dM", "-E", "-x", "c", "-"],
                                         input="", text=True)
    except (OSError, subprocess.CalledProcessError) as exc:
        parser.error(f"cannot identify compiler: {exc}")
    is_tcc = "__TINYC__" in macros
    if not is_tcc and "__GNUC__" not in macros and "__clang__" not in macros:
        parser.error("expected GCC, Clang or TinyCC")

    if sanitize and is_tcc:
        parser.error("TinyCC does not support --sanitize; use --cc gcc or --cc clang")
    default = Compiler(system, is_tcc)
    if DARWIN:
        if is_tcc:
            parser.error("use Apple Clang on macOS")
        return default, default
    if not is_tcc and (sanitize or override or not shutil.which("tcc")):
        return default, default

    candidate = default if is_tcc else Compiler("tcc", True)
    try:
        probe_tcc(candidate.command)
    except (OSError, subprocess.SubprocessError) as exc:
        detail = getattr(exc, "stderr", None) or str(exc)
        if is_tcc:
            parser.error(f"TinyCC shared library probe failed: {detail}")
        print(f"TinyCC probe failed; using {system}: {detail}", file=sys.stderr)
        return default, default
    return default, candidate


@dataclass(frozen=True)
class Package:
    cflags: list[str]
    libs: list[str]


def wayland_protocol(w):
    def package(option, name):
        return subprocess.check_output(["pkg-config", option, name], text=True, stderr=subprocess.DEVNULL).strip()

    if not shutil.which("wayland-scanner"):
        return None
    try:
        directory = package("--variable=pkgdatadir", "wayland-protocols")
        cflags = shlex.split(package("--cflags", "wayland-client"))
        libs = shlex.split(package("--libs", "wayland-client"))
    except (FileNotFoundError, subprocess.CalledProcessError):
        return None
    xml = Path(directory) / "staging/content-type/content-type-v1.xml"
    if not xml.is_file():
        return None
    w.rule("wayland", "wayland-scanner $kind $in $out", description="WAYLAND $out")
    for suffix, kind in (("h", "client-header"), ("c", "private-code")):
        w.build(f"build/wayland/content-type-v1.{suffix}", "wayland", str(xml), variables={"kind": kind})
    return Package(cflags, libs)


def sdl2_package(parser):
    if not DARWIN:
        return Package([], ["-lSDL2"])

    def flags(option):
        return shlex.split(subprocess.check_output(["pkg-config", option, "sdl2"], text=True))

    try:
        return Package(flags("--cflags"), flags("--libs"))
    except (OSError, subprocess.CalledProcessError):
        parser.error("SDL2 not found; try brew install pkgconf sdl2")


def write_mode(w, game, modules, mode, compiler, profile, lto, sanitize, wayland, sdl2):
    cc = shell([compiler.command])
    out = output_dir(game, mode)
    debug = profile == "debug" or (profile is None and mode != "static")
    cflags = ["-std=c11", "-Wall", "-Wextra", "-I.", f"-DTITAN_{mode.upper()}"]
    cflags.append("-MD" if compiler.tiny else "-MMD")
    if DARWIN:
        cflags.append("-D_DARWIN_C_SOURCE")
    cflags += sdl2.cflags
    ldflags = []
    if debug:
        cflags.append("-g")
        ldflags.append("-g")
    else:
        cflags.append("-DNDEBUG")
        if not compiler.tiny:
            cflags.append("-O3")
            ldflags.append("-O3")
    if lto and mode == "static":
        cflags.append("-flto")
        ldflags.append("-flto")
    if sanitize:
        # Instrument the bootstrap, every DSO and the replacement generations.
        sanitizers = "-fsanitize=address,undefined"
        cflags += [sanitizers, "-fno-omit-frame-pointer", "-fno-sanitize-recover=all"]
        ldflags.append(sanitizers)
    if mode != "static":
        ldflags.append(f"-L{out}")
        if not DARWIN:
            ldflags.append("-Wl,-rpath=$ORIGIN")

    generated = f"{out}/generated"
    if mode == "hot":
        for name, module in modules.items():
            outputs = [f"{generated}/{name}_{suffix}" for suffix in
                       ("names.h", "api.h", "provider.c", "imports.c")]
            w.build(outputs, "bindings", module.api, implicit=["misc/bindings.py", "misc/tokenizer.py"],
                    variables={"module": name, "dir": generated, "imports": shell(module.deps)})
        graph = [f"{name}:{' '.join(module.deps)}" for name, module in modules.items()]
        registry = [f"{generated}/registry.h", f"{generated}/module_list.h"]
        w.build(registry, "registry", implicit="misc/registry.py",
                variables={"graph": shell(graph)})

    def compile_objects(name, module, shared=False, variant=""):
        # A test image can override the game's state version without defining it twice.
        defines = {d.partition("=")[0]: d for d in module.defines}
        objdir = f"{out}/obj/{name}"
        if variant:
            override = TEST_IMAGES[variant][1]
            defines[override.partition("=")[0]] = override
            objdir += f"/{variant}"
        flags = cflags + [f"-D{define}" for define in defines.values()]
        if shared:
            flags.append("-fPIC")
        sources = list(module.sources)
        headers = []
        if name == "main" and wayland:
            flags += ["-DTITAN_WAYLAND", "-Ibuild/wayland", *wayland.cflags]
            sources += ["src/bootstrap/wayland.c", "build/wayland/content-type-v1.c"]
            headers.append("build/wayland/content-type-v1.h")
        if mode == "hot":
            # Give implementations and wrappers distinct symbols even on TinyCC,
            # which doesn't reliably honor ELF visibility attributes.
            flags += [f"-I{generated}", f"-DTITAN_LOCAL(fn)=titan_local_{name}_##fn"]
            if name in ("main", "engine"):
                sources.append("src/hot/image.c")
            if name == "engine":
                headers.extend(registry)
                headers.extend(f"{generated}/{dep}_api.h" for dep in modules
                               if dep not in module.deps and dep != name)
            if shared:
                sources.append(f"{generated}/{name}_provider.c")
            sources.extend(f"{generated}/{dep}_imports.c" for dep in module.deps)
            apis = (name, *module.deps) if shared else module.deps
            for api in apis:
                flags += ["-include", f"{generated}/{api}_names.h"]
                headers += [f"{generated}/{api}_names.h", f"{generated}/{api}_api.h"]
        objects = []
        for src in sources:
            obj = f"{objdir}/{src.removeprefix(out + '/')}.o"
            w.build(obj, "cc", src, implicit=headers, variables={"cc": cc, "cflags": shell(flags)})
            objects.append(obj)
        return objects

    libs = {name: f"{out}/libtitan_{name}{LIB_SUFFIX}" for name in modules}

    def libraries(names):
        flags = []
        for lib in dict.fromkeys(lib for name in names for lib in modules[name].libs):
            if lib == "SDL2":
                flags += sdl2.libs
            elif DARWIN and lib == "GL":
                flags += ["-framework", "OpenGL"]
            else:
                flags.append(f"-l{lib}")
        return flags

    def shared_flags(name):
        flags = (["-dynamiclib", f"-Wl,-install_name,@loader_path/{Path(libs[name]).name}"]
                 if DARWIN else ["-shared"])
        if name == "engine" and mode == "hot" and not DARWIN:
            flags.append("-ldl")
        return flags + libraries([name])

    def link(target, objects, deps, extra=(), order_only=None):
        # Hot imports are bound at runtime; never create a DT_NEEDED edge to them.
        linked = deps if mode == "dynamic" else ()
        flags = [*ldflags, *extra, *(f"-ltitan_{dep}" for dep in linked)]
        w.build(target, "link", objects, implicit=[libs[d] for d in linked],
                order_only=order_only, variables={"cc": cc, "ldflags": shell(flags)})

    objects = compile_objects("main", EXECUTABLE)
    module_objects = {}
    for name, module in modules.items():
        parts = compile_objects(name, module, shared=mode != "static")
        module_objects[name] = parts
        if mode == "static":
            objects.extend(parts)
        else:
            link(libs[name], parts, module.deps, shared_flags(name))

    exe = f"{out}/titan"
    platform = wayland.libs if wayland else []
    if mode == "hot":
        # SDL's compatibility layer uses process-wide state and cannot safely
        # be dlclosed. Keep the system library resident, not Titan window code.
        if DARWIN:
            resident = ["-Wl,-needed-lSDL2" if flag == "-lSDL2" else flag for flag in sdl2.libs]
        else:
            keep = [] if compiler.tiny else ["-Wl,--no-as-needed"]
            resident = ["-ldl", *keep, *sdl2.libs]
        link(exe, objects, (), resident + platform, order_only=list(libs.values()))
        # Publish only once the entire hot graph (including the bootstrap) linked.
        marker = f"{out}/titan.ready"
        w.build(marker, "publish", list(libs.values()), implicit=[exe, "misc/publish.py"])
        w.build(f"{game}-{mode}", "phony", marker)
    else:
        extra = libraries(modules) if mode == "static" else (["-lSDL2"] if wayland else [])
        link(exe, objects, EXECUTABLE.deps, extra + platform)
        w.build(f"{game}-{mode}", "phony", exe)

    if mode == "static" and game in STATIC_TESTS:
        test_modules = reachable(modules, ("game",))
        parts = [obj for name in test_modules for obj in module_objects[name]]
        for test in STATIC_TESTS[game]:
            tests = compile_objects("test", Module((f"tests/{test}.c",)))
            link(f"{out}/test/{test}", tests + parts, (), libraries(test_modules))

    # Keep the original aliases and shared infrastructure tests on Drift alone.
    if game != DEFAULT_GAME:
        return
    w.build(mode, "phony", f"{game}-{mode}")
    memory = compile_objects("test", Module(("tests/memory.c", "src/memory.c")))
    link(f"{out}/test/memory", memory, ())
    if mode == "hot":
        for variant, (name, _) in TEST_IMAGES.items():
            parts = compile_objects(name, modules[name], shared=True, variant=variant)
            link(f"{out}/test/{variant}{LIB_SUFFIX}", parts, (), shared_flags(name))

    settings = "debug" if debug else "release"
    if mode == "static" and lto:
        settings += ", LTO"
    if sanitize:
        settings += ", ASan + UBSan"
    print(f"{mode:7} {compiler.command} ({settings})")


def main():
    os.chdir(Path(__file__).resolve().parent)
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", default=os.environ.get("CC"), help="compiler for all modes (overrides CC)")
    parser.add_argument("--profile", choices=("debug", "release"), help="override all modes' optimization defaults")
    parser.add_argument("--lto", action="store_true", help="enable LTO for static builds (GCC or Clang)")
    parser.add_argument("--sanitize", action="store_true", help="enable ASan and UBSan in all modes (Linux, GCC or Clang)")
    parser.add_argument("--no-wayland", action="store_true", help="omit optional Wayland game content hints")
    args = parser.parse_args()
    if not DARWIN and not sys.platform.startswith("linux"):
        parser.error("only native Linux and macOS builds are supported")
    if DARWIN and args.sanitize:
        # Under ASan, Homebrew's SDL2 compatibility library can fail to locate
        # SDL3 and open a modal error dialog before main, even in headless tests.
        parser.error("--sanitize is Linux-only; use --profile debug on macOS")
    sdl2 = sdl2_package(parser)
    system, dev = compilers(parser, args.cc, args.sanitize)
    if args.lto and system.tiny:
        parser.error("TinyCC does not support LTO; use --cc gcc or --cc clang")

    regen = [sys.executable, "configure.py"]
    if args.cc:
        regen += ["--cc", args.cc]
    if args.profile:
        regen += ["--profile", args.profile]
    if args.lto:
        regen.append("--lto")
    if args.sanitize:
        regen.append("--sanitize")
    if args.no_wayland:
        regen.append("--no-wayland")

    with open("build.ninja", "w") as f:
        w = ninja.Writer(f, width=120)
        w.comment("Generated by configure.py. Edit the generator, not this file.")
        w.variable("builddir", "build")
        w.rule("regenerate", shell(regen), description="REGENERATE build.ninja", generator=True)
        w.build("build.ninja", "regenerate", ["configure.py", "misc/ninja_syntax.py"])
        w.rule("bindings", shell([sys.executable, "-m", "misc.bindings"]) + " $module $in $dir $imports",
               description="BIND $module", restat=True)
        w.rule("registry", shell([sys.executable, "-m", "misc.registry"]) + " $out $graph",
               description="GENERATE $out")
        w.rule("cc", "$cc $cflags -MF $out.d -c $in -o $out", description="CC $out",
               depfile="$out.d", deps="gcc")
        # Never truncate a shared object that might still be mapped by a running process.
        w.rule("link", "$cc $in $ldflags -o $out.tmp && mv -f $out.tmp $out", description="LINK $out")
        w.rule("publish", shell([sys.executable, "misc/publish.py"]) + " $out $in",
               description="PUBLISH $out")
        tests = ["misc.test_bindings", "misc.test_watch", "misc.test_replay", "misc.test_flight_report"]
        w.rule("smoke", shell([sys.executable, "-m", "unittest", *tests]) + " && " +
               shell([sys.executable, "-m", "misc.check_build"]) + " $in",
               description="CHECK executables and module dependencies")
        wayland = None if DARWIN or args.no_wayland else wayland_protocol(w)
        print("Wayland game hint:", "enabled" if wayland else "disabled")
        for game, module in {**GAMES, "fixture": FIXTURE}.items():
            modules = modules_for(module)
            for mode in MODES:
                compiler = system if mode == "static" else dev
                write_mode(w, game, modules, mode, compiler, args.profile, args.lto, args.sanitize, wayland, sdl2)
        w.build("all", "phony", list(MODES))
        exes = [f"build/{mode}/titan" for mode in MODES]
        fixtures = [*(f"fixture-{mode}" for mode in MODES), *(f"dungeon-{mode}" for mode in MODES),
                    *(f"{output_dir(game, 'static')}/test/{test}"
                      for game, tests in STATIC_TESTS.items() for test in tests),
                    *(f"build/{mode}/test/memory" for mode in MODES),
                    *(f"build/hot/test/{v}{LIB_SUFFIX}" for v in TEST_IMAGES)]
        w.build("check", "smoke", exes, implicit=["misc/check_build.py", "misc/test_bindings.py",
                                                 "watch.py", "misc/test_watch.py", "replay.py", "misc/replay.html",
                                                 "misc/test_replay.py", "misc/flight_report.py", "misc/test_flight_report.py",
                                                 "build/hot/titan.ready", *fixtures])
        w.default("dynamic")


if __name__ == "__main__":
    main()
