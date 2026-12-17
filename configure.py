#!/usr/bin/env python3
"""Generate Titan's native Linux Ninja build graph."""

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


# Only the executable stays resident in hot builds.
MODULES = {
    "hello": Module(("hello.c",)),
}
EXECUTABLE = Module(("main.c",), deps=("hello",))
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


def compilers(parser, override):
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

    default = Compiler(system, is_tcc)
    if not is_tcc and (override or not shutil.which("tcc")):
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


def write_mode(w, mode, compiler, profile, lto):
    cc = shell([compiler.command])
    out = f"build/{mode}"
    debug = profile == "debug" or (profile is None and mode != "static")
    cflags = ["-std=c11", "-Wall", "-Wextra", f"-DTITAN_{mode.upper()}"]
    cflags.append("-MD" if compiler.tiny else "-MMD")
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
    if mode != "static":
        ldflags += [f"-L{out}", "-Wl,-rpath=$ORIGIN"]

    def compile_objects(name, module, shared=False):
        flags = cflags + (["-fPIC"] if shared else [])
        objects = []
        for src in module.sources:
            obj = f"{out}/obj/{name}/{src}.o"
            w.build(obj, "cc", src, variables={"cc": cc, "cflags": shell(flags)})
            objects.append(obj)
        return objects

    libs = {name: f"{out}/libtitan_{name}.so" for name in MODULES}

    def link(target, objects, deps, extra=(), order_only=None):
        # Hot imports are bound at runtime; never create a DT_NEEDED edge to them.
        linked = deps if mode == "dynamic" else ()
        flags = [*ldflags, *extra, *(f"-ltitan_{dep}" for dep in linked)]
        w.build(target, "link", objects, implicit=[libs[d] for d in linked],
                order_only=order_only, variables={"cc": cc, "ldflags": shell(flags)})

    objects = compile_objects("main", EXECUTABLE)
    for name, module in MODULES.items():
        parts = compile_objects(name, module, shared=mode != "static")
        if mode == "static":
            objects.extend(parts)
        else:
            link(libs[name], parts, module.deps, ["-shared"])

    exe = f"{out}/titan"
    if mode == "hot":
        link(exe, objects, (), ["-ldl"], order_only=list(libs.values()))
    else:
        link(exe, objects, EXECUTABLE.deps)
    w.build(mode, "phony", exe)
    settings = "debug" if debug else "release"
    if mode == "static" and lto:
        settings += ", LTO"
    print(f"{mode:7} {compiler.command} ({settings})")
    return exe


def main():
    os.chdir(Path(__file__).resolve().parent)
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", default=os.environ.get("CC"), help="compiler for all modes (overrides CC)")
    parser.add_argument("--profile", choices=("debug", "release"), help="override all modes' optimization defaults")
    parser.add_argument("--lto", action="store_true", help="enable LTO for static builds (GCC or Clang)")
    args = parser.parse_args()
    if not sys.platform.startswith("linux"):
        parser.error("only native Linux builds are supported so far")
    system, dev = compilers(parser, args.cc)
    if args.lto and system.tiny:
        parser.error("TinyCC does not support LTO; use --cc gcc or --cc clang")

    regen = [sys.executable, "configure.py"]
    if args.cc:
        regen += ["--cc", args.cc]
    if args.profile:
        regen += ["--profile", args.profile]
    if args.lto:
        regen.append("--lto")

    with open("build.ninja", "w") as f:
        w = ninja.Writer(f, width=120)
        w.comment("Generated by configure.py. Edit the generator, not this file.")
        w.variable("builddir", "build")
        w.rule("regenerate", shell(regen), description="REGENERATE build.ninja", generator=True)
        w.build("build.ninja", "regenerate", ["configure.py", "misc/ninja_syntax.py"])
        w.rule("cc", "$cc $cflags -MF $out.d -c $in -o $out", description="CC $out",
               depfile="$out.d", deps="gcc")
        # Never truncate a shared object that might still be mapped by a running process.
        w.rule("link", "$cc $in $ldflags -o $out.tmp && mv -f $out.tmp $out", description="LINK $out")
        w.rule("smoke", shell([sys.executable, "misc/check_build.py"]) + " $in",
               description="CHECK executables and module dependencies")
        exes = []
        for mode in MODES:
            compiler = system if mode == "static" else dev
            exes.append(write_mode(w, mode, compiler, args.profile, args.lto))
        w.build("all", "phony", exes)
        w.build("check", "smoke", exes, implicit="misc/check_build.py")
        w.default("dynamic")


if __name__ == "__main__":
    main()
