# Titan

A modular game engine in C. Its first playable prototype, **Drift Salvage**, uses lit 3D meshes with movement and collisions on a 2D plane. Hot builds can replace engine, game, physics and audio code mid-flight. See [PLAN.md](PLAN.md) for the architecture.

## Build on Linux or macOS

You'll need Python 3.9+ and Ninja. Only playing needs a display and OpenGL 2.1 compatibility support.

**macOS:** Install the Xcode Command Line Tools (`xcode-select --install`) for Apple Clang, the OpenGL framework and `otool`. Then install the dependencies with Homebrew:

```sh
brew install ninja pkgconf sdl2
```

Homebrew's SDL2 compatibility package works. Titan uses `pkg-config sdl2`, skips Wayland and uses Apple Clang for all three modes. OpenGL is deprecated on macOS; Titan uses the legacy 2.1 context, not a core profile.

**Linux:** Install GCC, Clang or TinyCC and the SDL2 and desktop OpenGL development files (`libsdl2-dev` and `libgl-dev` on Ubuntu). `ninja check` also needs `readelf` from binutils.

On either platform:

```sh
./configure.py
ninja                       # default: dynamic
./build/dynamic/titan --play
ninja check                 # build, inspect and run all three modes
./watch.py --play           # Drift Salvage with hot reload
./watch.py --play dungeon   # Dungeon with hot reload
```

| Target | How Titan modules are linked | Default settings |
| --- | --- | --- |
| `ninja static` | Module objects linked into `build/static/titan` | System compiler, release |
| `ninja dynamic` | Shared libraries linked at build time | TinyCC if available, debug |
| `ninja hot` | Shared libraries loaded explicitly with `dlopen` | TinyCC if available, debug |

`ninja all` builds all three without running them. Each executable lives in `build/<mode>/` alongside its libraries. Static linking applies to Titan modules, not libc.

Drift Salvage is the default. To name it explicitly, use `ninja drift-static`, `ninja drift-dynamic` or `ninja drift-hot`. These build the same files as the short targets above. Other games use `ninja <game>-<mode>` and get their own `build/<game>/<mode>/` directory, including hot bindings, libraries and `titan.ready`. Selection happens at build time, not inside a running engine.

On Wayland, Titan marks both games as `game` before showing the window. Desktops can use this hint to keep touchpad aiming active while movement keys are held. `./configure.py` enables it when `pkg-config`, `wayland-scanner`, the Wayland client development files and `content-type-v1.xml` are available (Ubuntu: `pkg-config libwayland-dev libwayland-bin wayland-protocols`). Check for `Wayland game hint: enabled` and restart the game after rebuilding. `--no-wayland` omits the hint without disabling SDL's Wayland backend. X11 and compositors without this protocol still work.

## Play Drift Salvage

```sh
./watch.py --play           # build, play and hot-reload on save
./watch.py --play drift     # same command with the game named explicitly
```

Break asteroids with the ship's guns and fly near the glowing cores to pull them aboard. Six cores open the mothership's bay on the left. **Brake with S and fly into the green ring at 2.0 units/s or less** to dock automatically. Any heading works. A fast pass gives a warning, not a penalty. On capture the carrier aligns your ship and closes its clamps. Your haul is already safe, so you can press **Enter** to skip straight to the next sector. A run has five sectors. Each starts with a fresh ship and adds one asteroid to the previous count, with a faster range of drift speeds.

The first six cores are worth 100 points each. Each extra core is worth 250. Watch the mineral seams:

- **Orange** asteroids break into two fast fragments and a normal core.
- **Violet** asteroids release three fragments and a violet core worth **200 additional points**. It still counts as one core.
- **Red fragments** can damage your hull after a brief 0.35-second grace period. Clear them with one shot. They never drop cores or split again.

Try `./watch.py --play --seed 86` and hold **W + Space** to break a violet asteroid straight ahead. Your **haul** is at risk until you dock: lose your hull and you lose the haul, but your **bank** from previous sectors stays safe. Retrying a completed sector replaces that sector's payout. Starting a new run resets the bank.

Each launch picks a new run seed, shown below the sector number. To play the same sequence of fields again, use `./watch.py --play --seed 42` or `./build/hot/titan --play --seed 42`, substituting any seed from 1 to 4294967295. The seed and sector determine the layout, not how you flew the previous sector.

| Controls | Action |
| --- | --- |
| A / D or Left / Right | Turn |
| W / Up | Thrust |
| S / Down | Brake |
| Space | Fire (hold to repeat) |
| Esc or P | Pause / resume |
| R | Retry this sector with its original layout |
| N | New seed, back to sector one |
| 1–4 | Select a shipyard upgrade after docking, or press again to deselect |
| Enter | Launch the next sector and buy the selected upgrade, if any |
| M | Mute / unmute |
| F1 | Toggle the engine profiler (debug builds) |
| Q | Quit |

Let go of thrust to coast. The ship keeps drifting even as you turn; releasing the turn key fires counter-thrusters to steady the nose. Hold **S** to brake in the direction opposite your drift, regardless of where you're aiming. Braking takes priority over thrust.

Try changing `ENGINE_FORCE`, `TURN_ACCEL`, `COUNTER_TORQUE`, `COAST_DRAG` or `BRAKE_FORCE` in [flight.c](games/drift/flight.c) while playing. [window.c](src/engine/window.c) keeps the SDL window, OpenGL context and 120 Hz simulation clock alive across swaps. [render.c](games/drift/render.c) draws the prototype with the immediate-mode OpenGL helpers in [draw.h](src/draw.h).

### Shipyard

After docking in sectors 1–4, wait for the clamps to close to see the shipyard. Pick one affordable part, or press **Enter** without a selection to save your points. The shipyard previews the bank balance after purchase. You pay only when you launch. Pause to check installed parts.

| Key | Upgrade | Cost | Effect |
| --- | --- | ---: | --- |
| 1 | Reinforced hull | 1,000 | Five hull points instead of four |
| 2 | Improved tractor | 600 | Pull cores from 4.3 units away instead of 3.6 |
| 3 | Rapid cannon | 850 | 20% shorter firing cooldown |
| 4 | Maneuvering jets | 600 | 20% stronger braking |

Each part can be bought once per run. **R** restores the bank and equipment you started this sector with, discarding any pending purchase. **N** starts a fresh run without upgrades.

### Sound

The thruster sound follows actual engine and maneuvering jet output. Guns, hits, explosions, hull damage and salvage pickups use synthesized effects. Tweak the cues in [sound.c](games/drift/sound.c) or the stereo mixer in [audio.c](src/audio/audio.c) while playing. No sound files or additional packages are needed. If SDL can't open an output device, the game continues silently. `ninja check` mixes samples offline without opening a device.

## Play Dungeon: Ember Vault

```sh
./watch.py --play dungeon   # build, play and hot-reload on save
# Or build and run directly:
ninja dungeon-dynamic
./build/dungeon/dynamic/titan --play
```

Clear all six enemies, then walk north through the open door. Use the pillars for cover. Move with **WASD**, aim the in-game crosshair with the **mouse**, and tap or hold the **left button** to fire. **Esc** or **P** pauses and resumes. Losing focus pauses automatically; release the mouse button before firing again. **R** retries the room, even while paused. **M** toggles sound and **Q** quits.

Record a room in any build, then replay headlessly from the fixed layout:

```sh
./watch.py --play dungeon --record build/vault.jsonl   # Q to finish
./replay.py events build/vault.jsonl
./replay.py run build/vault.jsonl build/rerun.jsonl    # defaults to build/dungeon/hot/titan
```

Dungeon v1 uses trace **1001**, without a seed. Each 120 Hz step records movement, world-space aim relative to the player, fire after release gating, and pause, retry and focus loss. Input applies at tick N−1; events and player telemetry are at N, including paused and retry steps. `run` feeds only controls, not captured state or hot build changes. Use `--exe build/dungeon/static/titan` or `--exe build/dungeon/dynamic/titan` after building `dungeon-static` or `dungeon-dynamic`. The HTML viewer and flight report are Drift-only.

## Keyboard and mouse bindings

Use `--play --bindings FILE` with any build or with `watch.py`. Without a file, both games keep the controls above. For example:

```sh
printf 'thrust = I UP\nfire = LMB SPACE\nupgrade_1 = F\n' > drift.keys
./watch.py --play drift --bindings drift.keys --seed 86

printf 'move_up = W UP\nfire = SPACE RMB\npause = TAB ESC\n' > dungeon.keys
./build/dungeon/dynamic/titan --play --bindings dungeon.keys
```

Each line replaces **all** buttons for one action: `action = PRIMARY [ALTERNATE]`. Names are case-sensitive. Whitespace around `=` is optional, `#` starts a comment, and blank lines are fine. Omitted actions keep their defaults. The HUD shows the first button. To swap two actions, set both in the same file.

| Game | Held actions (physical positions) | One-shot actions (layout symbols) |
| --- | --- | --- |
| Drift | `turn_left`, `turn_right`, `thrust`, `brake`, `fire` | `pause`, `retry`, `new_run`, `advance`, `upgrade_1` through `upgrade_4` |
| Dungeon | `move_up`, `move_left`, `move_down`, `move_right`, `fire` | `pause`, `retry` |

- Keyboard: `A`–`Z` except `M` and `Q`, `0`–`9`, `KP0`–`KP9`, `LEFT`, `RIGHT`, `UP`, `DOWN`, `SPACE`, `ESC`, `ENTER`, `KPENTER`, `TAB`, `BACKSPACE`, `LSHIFT`, `RSHIFT`, `LCTRL`, `RCTRL`, `LALT`, `RALT`. Each is a single button, not a modifier chord. Mute, quit and the debug profiler are engine shortcuts, not game actions.
- Mouse: `LMB`, `MMB`, `RMB` (left, middle, right) work in either column. Fire also catches quick taps. Dungeon always aims with the pointer and requires it inside the window to shoot.
- Held keys use **US position names** in the file and HUD, even on other layouts. Shortcuts use the symbol the layout produces. A bound position wins a collision: the US A position on AZERTY moves left rather than quitting on Q. Use another binding for a shadowed shortcut or close the window to quit. Drift's default upgrade and advance shortcuts also accept the corresponding keypad keys. The last upgrade pressed in a tick wins, including mouse presses.

Titan rejects unreadable files, lines over 255 bytes, unknown actions or buttons, duplicate actions and buttons used twice (including inherited defaults) before opening the window or creating a recording. Bindings load once per game instance and survive compatible code reloads; restart to pick up file edits. Recordings still store the resulting controls. Replay neither needs nor accepts a bindings file.

## Engine profiler

Press **F1** while playing a debug build (the default for `hot` and `dynamic`). Sampling continues while hidden. The graph shows the last 120 frame intervals, newest on the right, with a 16.7 ms line. Amber bars exceed roughly one 60 Hz frame, red bars exceed two, and the graph clips at 40 ms.

- **FPS** and timings average up to 30 completed frames. **Update** includes fixed steps and recording, **Mix** covers audio refill, **Draw** measures game rendering calls and **Swap** includes waiting for presentation. These are elapsed milliseconds on the main thread, not GPU timings.
- **Steps** is the current frame's simulation tick count. **Drop** totals time discarded by the 100 ms catch-up cap. **Queue** is audio left before refill. **Empty** counts observations of an empty queue after startup or unmuting, not an exact device underrun count.
- In `hot` mode the four module numbers are live generations, starting at one. Green means the latest swap succeeded; red means it was rejected. The last reload time excludes compilation. Rejected builds increment **Reject** without advancing any generation.

F1 never enters game input or recordings. Release builds omit profiling. Restart once when upgrading from a pre-profiler engine or switching between debug and release hot builds.

## Record and compare a flight

```sh
./watch.py --play --record build/flight.jsonl        # fly, then Q to finish
python3 -m misc.flight_report build/flight.jsonl     # one row per launched attempt
./replay.py events build/flight.jsonl                # timed JSON lines
./replay.py view build/flight.jsonl build/flight.html

# After editing the simulation:
ninja hot
./replay.py run build/flight.jsonl build/after.jsonl
./replay.py view build/flight.jsonl build/compare.html --compare build/after.jsonl
```

`misc.flight_report` reads one or more recordings without rerunning the simulation. It separates observed flights from replays and reports active time (excluding pauses), outcome, cargo, remaining hull, damage from fragments versus other rocks, haul, bank and installed upgrades. A dash means the recording lacks that field.

Open the HTML file locally. Jump to an input change, ignition, gunshot, rock hit or destruction, fracture, wall bounce, ship/rock contact, hull loss, pickup, mineral bonus, bay opening, fast approach, docking, upgrade purchase or build change. Scrub or step one tick at a time. Solid and dashed trails show the second before and after the selected tick. The two colors compare runs with identical inputs. No server, network or Python packages required. Use new output paths; the tools refuse to overwrite files. Short captures work best (roughly 5 MB/minute per run; the HTML loads all steps).

`--play --record FILE` works directly on all three Drift Salvage executables. It records **consumed game controls**, not keystrokes or video. Trace v3 starts with the initial seed and source (`observed` or `replay`). Each step row contains the controls (including new run, advance and the upgrade key), current seed and sector, ship state, phase, rocks (`[x,y,radius,hp]` by slot, optionally followed by `large`, `rich` or `fragment` and remaining fragment grace in seconds) and events. New traces also show the docking target, speed limit, haul, bank, pending selection and installed upgrades. V2 traces replay with the upgrade key idle, applying today's sector layout and extraction rules to the original inputs. V1 recordings still use the original hand-placed field and finish at six cores. `tick` counts completed 120 Hz steps, including idle, pause and restart. Input in row N applied at N−1; events and telemetry are at N. `events` reports both on that clock, in ticks and seconds. With the tuning from `b9c2a11`, the scripted test in [misc/test_replay.py](misc/test_replay.py) releases thrust at 144, bounces at 168 and loses hull at 210. This is a test case, not a player recording.

`run` drives the native simulation headlessly from its normal reset, with only the initial seed and recorded inputs. It uses `build/hot/titan` by default (override with `--exe build/static/titan`) and does not reload during replay. Hot traces mark the live engine, game, physics and audio images at startup and after accepted swaps using device, inode and modification time. These markers don't archive code. A single-build replay cannot reconstruct a sequence of swaps, and different reset conditions, tuning, compilers or floating-point behavior can cause divergence. Keep the observed file as the original outcome. Restart Titan once when upgrading from a pre-shipyard build: the game state and controls changed.

## Optional rebuild on save

```sh
./watch.py --run
```

`--run` launches the headless counter instead of the game. Both `--run` and `--play` build `hot`, start Titan once and rebuild on save until you quit Titan or press Ctrl+C. Run `./watch.py` without `--run` to watch in a separate terminal for an already running engine. Both commands reuse your configured compiler settings and run `configure.py` with defaults only when `build.ninja` is missing.

The optional game name works with all three forms: `./watch.py drift`, `./watch.py --run drift` and `./watch.py --play drift`. The watcher uses only Python's standard library. It watches the selected game's source directories, shared C sources and headers under `src/`, `titan.h`, `configure.py` and Python files under `misc/`. It groups rapid saves and runs one Ninja build at a time. If compilation fails, fix the error and save again. The running engine keeps its last successful build.

## Try automatic hot reload with the headless counter

1. Run `ninja hot && ./build/hot/titan`. Press **Enter** once. The counter prints `1`.
2. In [physics.c](src/physics/physics.c), change `PHYSICS_SCALE` from `1` to `10`. Run `ninja hot` in another terminal.
3. Titan reloads automatically, even while waiting for input. Press **Enter** to tick. The same world now prints `11`.
4. In [game.c](games/drift/game.c), set `GAME_SPEED` to `2`. Run `ninja hot` again, then tick. The new game code uses the live physics implementation and prints `31`.
5. Type `q` to quit. Restore both constants to `1` before running `ninja check`.

With `./watch.py --run`, skip the manual Ninja commands above. The hot engine checks `build/hot/titan.ready` between ticks and every 100 ms while idle. Ninja replaces that manifest only after the whole hot target links. Titan checks the exact libraries listed there and validates all replacements before switching any of them. A failed build, stale manifest or incompatible candidate leaves the running code and state intact. Fix the issue and rebuild to retry. Changes to the permanent bootstrap require a restart.

With no arguments, all modes accept `tick` or an empty line to advance and `quit`, `q` or EOF to exit. For manual testing, `r physics`, `r game`, `r audio` and `r engine` (`r` alone) still load individual files directly, bypassing the publication check. `reload` also works in place of `r`. `ninja check` exercises both paths in private copies.

## Instance ownership

The engine creates a `Game`. Drift creates a private `PhysicsWorld`; Dungeon stores its `Room` directly in the game instance. The APIs expose opaque pointers and paired create/destroy functions. There is no global game or world, and the loader doesn't allocate a state block per module. The caller supplies a `TitanAllocator` from the same allocation domain at creation and destruction. Neither instance retains the allocator or its callbacks.

The [bootstrap](src/bootstrap/main.c) retains only the engine image, its API slot and an opaque root. The system SDL library stays linked for the process lifetime, but window management belongs to the reloadable engine. The engine keeps a generated registry of child images and stable API slots. A reload replaces code, not objects. Shutdown destroys the game and world, closes the audio device and releases the mixer before unloading their modules. The [hot loader](src/hot/image.c) pins the original libraries next to the executable for manifest checks and trace identities. Linux loads `.so` files through `/proc/self/fd`. On macOS, linked `.dylib` files use `@loader_path`; hot builds copy each generation from its open descriptor to a unique private file so dyld sees a new image. The copy preserves the linker signature and is unlinked after loading. Always publish by rename, as Ninja does here. Never overwrite a mapped library in place.

## Configuration

On Linux with no compiler override, the generator tries a native TinyCC shared-library build and run for the two development modes. If that fails, it uses the system compiler. `--cc` or `CC` selects one compiler for all modes, with `--cc` taking priority.

```sh
./configure.py --cc clang --lto   # Clang in all modes; LTO only for static
./configure.py --cc gcc --profile debug
./configure.py --cc tcc
./configure.py                    # restore automatic selection
```

Run Ninja after configuring. No clean step is needed when changing compilers or flags. `--profile debug` or `--profile release` overrides all modes. Release defines `NDEBUG` and enables `-O3` on GCC and Clang. `--lto` requires GCC or Clang with a compatible linker. TinyCC gets neither optimization nor LTO flags.

Ninja regenerates its graph when the generator changes and tracks C headers through compiler depfiles.

## Continuous integration

[GitHub Actions](.github/workflows/ci.yml) runs `ninja check` on macOS (Apple Clang) and Linux x86-64 and ARM64 (GCC, Clang and TinyCC) for pull requests and pushes to `main`. These jobs check static, dynamic and hot builds, including reload and rollback. GCC and Clang use LTO for static builds. TinyCC runs without LTO. Linux also runs Clang debug builds with AddressSanitizer and UndefinedBehaviorSanitizer.

A Linux-only job exercises the window, audio device and hot swaps together. Run `python3 -m misc.check_window` locally. This [offscreen Linux smoke test](tests/window.md) uses a private build and doesn't touch a live game.

To reproduce the sanitizer checks on Linux with Clang or GCC (`--sanitize` is disabled on macOS because Homebrew's SDL2 compatibility library can show a startup error dialog under ASan):

```sh
./configure.py --cc clang --profile debug --sanitize
ninja check
```

`--sanitize` instruments the executable, libraries and replacement modules. Restart any running hot process when switching instrumentation. Run `./configure.py` again to restore the normal compiler defaults.

## Module APIs

Keep each game's sources and private headers in its own directory, like [Drift](games/drift/) and [Dungeon](games/dungeon/). To add a game, implement [the shared game API](src/game/game.h) and add a `Module` to `GAMES` in [configure.py](configure.py) with `api=GAME_API`, its sources, direct Titan dependencies (`deps`) and system libraries (`libs`). This registers the Ninja targets and watcher name. `ninja check` also builds a [test-only counter](tests/fixture/game.c) in all three modes to check selection and hot manifest isolation. It isn't a playable game.

Initialize the game's default controls in `game_create`. For live overrides, `game_load_bindings` receives the requested path and returns zero on failure. `game_uses_position` identifies physical keys that should not trigger layout shortcuts. The two games share [binding helpers](src/game/bindings.h) but keep their own action lists and instance state. Restart older processes after upgrading to this game API and input layout.

Recording and replay are opt-in. Before opening a recording or emitting replay output, Titan asks the new game for `game_trace_format`: return a positive output version and set the header seed (zero to omit it). Return zero from both `game_trace_format` and `game_replay_step` to reject `--record` and `--replay`, as the fixture does. Restart running hot builds when moving to this API.

Titan owns the JSONL stream, header, build markers and 120 Hz clock. The game writes one row per recorded step at the supplied `GameTrace.tick`, without advancing it. `game_replay_step` receives one line of consumed controls from stdin (up to 62 bytes before the required newline, passed without LF). Validate before stepping; return zero on invalid input or one after applying and recording the step. Drift keeps those controls private and shares its update between live input and replay. [replay.py](replay.py) is its trace reader, not a universal game input format.

Declare each module's sources, public header (`api`) and direct dependencies (`deps`) in `configure.py`. In the public header, include `titan.h` and mark only the functions that cross the module boundary:

```c
#include "titan.h"

#include <stdint.h>

typedef struct PhysicsWorld PhysicsWorld;
TITAN_API uint64_t physics_step(PhysicsWorld *world, uint64_t step);
```

Implement and call `physics_step` normally. `TITAN_API` expands to nothing in C. Only hot builds scan the marked prototypes and generate a function table, provider query and consumer wrappers in `build/hot/generated/`. No Clang tooling or Python packages are needed. Editing a `.c` file doesn't regenerate bindings.

Use unconditional prototypes with named parameters, `(void)` for no arguments, pointers instead of arrays and typedefs for callbacks. Variadic exports aren't supported. The scanner reads the designated header directly; it doesn't expand macros or follow includes. The query checks table size and a fingerprint of the ordered signatures and dependency names, **not** the layout of types behind those names. Before changing an incompatible private layout, bump `TITAN_GAME_STATE_VERSION` in that game's module definition in `configure.py` or `TITAN_PHYSICS_STATE_VERSION` in `physics.h`, even if the size is unchanged. The loader rejects a version mismatch without touching live objects. Restart after incompatible changes; state migration isn't implemented.

## License

Titan is [MIT licensed](LICENSE). The vendored [Ninja generator helper](misc/ninja_syntax.py) is distributed under [Apache 2.0](misc/LICENSE.ninja_syntax).
