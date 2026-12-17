# Titan

A modular game engine in C. The current program is a build smoke test: it runs the same hello-world module three ways. See [PLAN.md](PLAN.md) for the architecture and reload protocol.

## Build on Linux

You'll need Python 3.9+, Ninja and a native C compiler (GCC, Clang or TinyCC). `ninja check` also needs `readelf` from binutils.

```sh
./configure.py
ninja                       # default: dynamic
./build/dynamic/titan
ninja check                 # build, inspect and run all three modes
```

| Target | How Titan modules are linked | Default settings |
| --- | --- | --- |
| `ninja static` | Module objects linked into `build/static/titan` | System compiler, release |
| `ninja dynamic` | Shared libraries linked at build time | TinyCC if available, debug |
| `ninja hot` | Shared libraries loaded explicitly with `dlopen` | TinyCC if available, debug |

`ninja all` builds all three without running them. Each executable lives in `build/<mode>/` alongside its libraries. **Hot currently loads one generation; live replacement isn't implemented yet.** Static linking applies to Titan modules, not libc.

## Configuration

With no compiler override, the generator tries a native TinyCC shared-library build and run for the two development modes. If that fails, it uses the system compiler. `--cc` or `CC` selects one compiler for all modes, with `--cc` taking priority.

```sh
./configure.py --cc clang --lto   # Clang in all modes; LTO only for static
./configure.py --cc gcc --profile debug
./configure.py --cc tcc
./configure.py                    # restore automatic selection
```

Run Ninja after configuring. No clean step is needed when changing compilers or flags. `--profile debug` or `--profile release` overrides all modes. Release defines `NDEBUG` and enables `-O3` on GCC and Clang. `--lto` requires GCC or Clang with a compatible linker. TinyCC gets neither optimization nor LTO flags.

Declare modules and their direct dependencies in `configure.py`. Ninja regenerates its graph when the generator changes and tracks C headers through compiler depfiles.

## License

Titan is [MIT licensed](LICENSE). The vendored [Ninja generator helper](misc/ninja_syntax.py) is distributed under [Apache 2.0](misc/LICENSE.ninja_syntax).
