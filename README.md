# Titan

A modular game engine in C. The headless demo advances a counter through `engine → game → physics`. Hot builds can replace any one of those modules without restarting the process or losing the counter. See [PLAN.md](PLAN.md) for the architecture.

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

`ninja all` builds all three without running them. Each executable lives in `build/<mode>/` alongside its libraries. Static linking applies to Titan modules, not libc.

## Optional rebuild on save

```sh
./watch.py --run
```

This builds `hot`, starts Titan once and rebuilds on save until you quit Titan or press Ctrl+C. Run `./watch.py` without `--run` to watch in a separate terminal for an already running engine. Both commands reuse your configured compiler settings and run `configure.py` with defaults only when `build.ninja` is missing.

The watcher uses only Python's standard library. It watches C sources and headers under `src/`, `titan.h`, `configure.py` and Python files under `misc/`. It groups rapid saves and runs one Ninja build at a time. If compilation fails, fix the error and save again. The running engine keeps its last successful build.

## Try automatic hot reload

1. Run `ninja hot && ./build/hot/titan`. Press **Enter** once. The counter prints `1`.
2. In [physics.c](src/physics/physics.c), change `PHYSICS_SCALE` from `1` to `10`. Run `ninja hot` in another terminal.
3. Titan reloads automatically, even while waiting for input. Press **Enter** to tick. The same world now prints `11`.
4. In [game.c](src/game/game.c), set `GAME_SPEED` to `2`. Run `ninja hot` again, then tick. The new game code uses the live physics implementation and prints `31`.
5. Type `q` to quit. Restore both constants to `1` before running `ninja check`.

With `./watch.py --run`, skip the manual Ninja commands above. The hot engine checks `build/hot/titan.ready` between ticks and every 100 ms while idle. Ninja replaces that manifest only after the whole hot target links. Titan checks the exact libraries listed there and validates all replacements before switching any of them. A failed build, stale manifest or incompatible candidate leaves the running code and state intact. Fix the issue and rebuild to retry. Changes to the permanent bootstrap require a restart.

All modes accept `tick` or an empty line to advance and `quit`, `q` or EOF to exit. For manual testing, `r physics`, `r game` and `r engine` (`r` alone) still load individual files directly, bypassing the publication check. `reload` also works in place of `r`. `ninja check` exercises both paths in private copies.

## Instance ownership

The engine creates a `Game`; each game creates a private `PhysicsWorld`. The APIs expose opaque pointers and paired create/destroy functions. There is no global game or world, and the loader doesn't allocate a state block per module. The caller supplies a `TitanAllocator` from the same allocation domain at creation and destruction. Neither instance retains the allocator or its callbacks.

The [bootstrap](src/bootstrap/main.c) retains only the engine image, its API slot and an opaque root. The engine keeps a generated registry of child images and stable API slots. A reload replaces code, not objects. Shutdown destroys the game and world before unloading game and physics. The [Linux loader](src/hot/image.c) pins files next to the executable through `/proc/self/fd`. Always publish by rename, as Ninja does here. Never overwrite a mapped library in place.

## Configuration

With no compiler override, the generator tries a native TinyCC shared-library build and run for the two development modes. If that fails, it uses the system compiler. `--cc` or `CC` selects one compiler for all modes, with `--cc` taking priority.

```sh
./configure.py --cc clang --lto   # Clang in all modes; LTO only for static
./configure.py --cc gcc --profile debug
./configure.py --cc tcc
./configure.py                    # restore automatic selection
```

Run Ninja after configuring. No clean step is needed when changing compilers or flags. `--profile debug` or `--profile release` overrides all modes. Release defines `NDEBUG` and enables `-O3` on GCC and Clang. `--lto` requires GCC or Clang with a compatible linker. TinyCC gets neither optimization nor LTO flags.

Ninja regenerates its graph when the generator changes and tracks C headers through compiler depfiles.

## Continuous integration

[GitHub Actions](.github/workflows/ci.yml) runs `ninja check` on Linux x86-64 and ARM64 for pull requests and pushes to `main`. Every job checks static, dynamic and hot builds, including reload and rollback. GCC and Clang use LTO for static builds. TinyCC runs without LTO. A separate Clang debug job runs AddressSanitizer and UndefinedBehaviorSanitizer.

To reproduce the sanitizer checks locally with Clang or GCC:

```sh
./configure.py --cc clang --profile debug --sanitize
ninja check
```

`--sanitize` instruments the executable, libraries and replacement modules. Restart any running hot process when switching instrumentation. Run `./configure.py` again to restore the normal compiler defaults.

## Module APIs

Declare each module's sources, public header (`api`) and direct dependencies (`deps`) in `configure.py`. In the public header, include `titan.h` and mark only the functions that cross the module boundary:

```c
#include "titan.h"

#include <stdint.h>

typedef struct PhysicsWorld PhysicsWorld;
TITAN_API uint64_t physics_step(PhysicsWorld *world, uint64_t step);
```

Implement and call `physics_step` normally. `TITAN_API` expands to nothing in C. Only hot builds scan the marked prototypes and generate a function table, provider query and consumer wrappers in `build/hot/generated/`. No Clang tooling or Python packages are needed. Editing a `.c` file doesn't regenerate bindings.

Use unconditional prototypes with named parameters, `(void)` for no arguments, pointers instead of arrays and typedefs for callbacks. Variadic exports aren't supported. The scanner reads the designated header directly; it doesn't expand macros or follow includes. The query checks table size and a fingerprint of the ordered signatures and dependency names, **not** the layout of types behind those names. Bump `TITAN_GAME_STATE_VERSION` or `TITAN_PHYSICS_STATE_VERSION` in the corresponding public header before changing an incompatible private layout, even if its size is unchanged. The loader rejects a version mismatch without touching live objects. Restart after incompatible changes; state migration isn't implemented.

## License

Titan is [MIT licensed](LICENSE). The vendored [Ninja generator helper](misc/ninja_syntax.py) is distributed under [Apache 2.0](misc/LICENSE.ninja_syntax).
