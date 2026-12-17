# Titan

A modular game engine in C. The first headless engine runs a counter one frame at a time. In hot builds you can replace the engine itself without restarting the process or losing the counter. See [PLAN.md](PLAN.md) for the architecture.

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

## Try an engine reload

1. Run `ninja hot && ./build/hot/titan`. Press **Enter** to tick once. The counter prints `1`.
2. In [src/engine/engine.c](src/engine/engine.c), change `#define ENGINE_STEP 1` to `#define ENGINE_STEP 10`. Run `ninja hot` in another terminal.
3. In the running engine, type `r` and press **Enter** to load the new build. Press **Enter** again. The counter prints `11`.
4. Change `ENGINE_STATE_VERSION` to `2`, rebuild and reload again. The engine rejects the incompatible state layout. The next tick prints `21` because the previous build is still running.
5. Type `q` and press **Enter** to quit. Restore both constants to `1` before running `ninja check`.

All modes accept `tick` or an empty line to advance and `quit`, `q` or EOF to exit. Only hot mode accepts `reload` or `r`. Reload is manual; no filesystem watcher is running. `ninja check` exercises swaps and rejection in a private copy without replacing your engine.

The [bootstrap](src/bootstrap/main.c) holds the library handle, a stable API slot and an opaque state pointer. The engine owns the loop and the state. On Linux the bootstrap opens the library next to the executable and loads the pinned file through `/proc/self/fd`. Always publish builds by rename, as Ninja does here. Never overwrite a mapped library in place.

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

## Module APIs

Declare each module's sources, public header (`api`) and direct dependencies (`deps`) in `configure.py`. In the public header, include `titan.h` and mark only the functions that cross the module boundary:

```c
#include "titan.h"

typedef struct World World;
TITAN_API void physics_step(World *world, float dt);
```

Implement and call `physics_step` normally. `TITAN_API` expands to nothing in C. Only hot builds scan the marked prototypes and generate a function table, provider query and consumer wrappers in `build/hot/generated/`. No Clang tooling or Python packages are needed. Editing a `.c` file doesn't regenerate bindings.

Use unconditional prototypes with named parameters, `(void)` for no arguments, pointers instead of arrays and typedefs for callbacks. Variadic exports aren't supported. The scanner reads the designated header directly; it doesn't expand macros or follow includes. The query checks table size and a fingerprint of the ordered signatures, **not** the layout of types behind those names. Restart after changing public types or state layouts.

## License

Titan is [MIT licensed](LICENSE). The vendored [Ninja generator helper](misc/ninja_syntax.py) is distributed under [Apache 2.0](misc/LICENSE.ninja_syntax).
