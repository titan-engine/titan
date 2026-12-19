# Titan: one C API, three ways to link it

Titan runs **Drift Salvage** and **Dungeon: Ember Vault** on Linux and macOS. Both use the same engine and game API. The build selects the game and how modules call each other; gameplay code doesn't branch on the link mode.

The design test is still `physics_step(world, step)`. Changing its implementation in a hot build shouldn't require rebuilding or reloading Drift. In a static build the optimizer should see an ordinary C call without needing LTO to remove a dispatch table.

The build graph, linked modes, engine and child swaps, rollback and rebuild-on-save loop are implemented. See the [README](README.md) for setup and controls, [verification](#verification) for the tests that enforce these contracts and [remaining work](#remaining-work-and-limits) for current limits.

## One game per build

[configure.py](configure.py) declares each game's sources, public API, direct Titan dependencies, system libraries and private state version. The bootstrap calls `engine`; the engine imports `game` and `audio`. Each entry in `GAMES` supplies a different implementation of [the game API](src/game/game.h), not a new engine entry point or a runtime game selector.

| Game provider | Direct imports | Ninja targets and output |
| --- | --- | --- |
| [Drift Salvage](games/drift/game.c) | `physics`, `audio` | `drift-<mode>` or `<mode>` → `build/<mode>/` |
| [Ember Vault](games/dungeon/game.c) | `audio` | `dungeon-<mode>` → `build/dungeon/<mode>/` |
| [Test fixture](tests/fixture/game.c) | `audio` | `fixture-<mode>` → `build/fixture/<mode>/`; not playable |

Each output directory has its own `titan` executable and, where applicable, libraries, generated bindings and publication marker. `ninja` defaults to Drift `dynamic`; `ninja all` builds Drift in all three modes. `ninja check` covers all three providers. Dungeon doesn't call physics, but **every hot registry and manifest still includes engine, game, physics and audio**. A dynamic Dungeon executable has no Titan physics dependency.

[watch.py](watch.py) watches shared inputs and the selected game's source directories, not generated outputs. It serializes hot builds and optionally launches one process after the first success: `./watch.py --play` for Drift, `./watch.py --play dungeon` for Ember Vault, or `./watch.py --run` for the headless counter. Neither the engine nor the bootstrap watches source files or invokes the compiler.

## What the call resolves to

| Mode | How `physics_step` reaches its implementation | Default profile |
| --- | --- | --- |
| `static` | Titan objects linked into the executable; system libraries need not be static | Release |
| `dynamic` | A normal link-time dependency from Drift's game library to the physics library | Debug |
| `hot` | A wrapper compiled into Drift calls through a stable physics API slot; no link-time Titan dependency | Debug |

Ninja regenerates the graph and tracks included headers with compiler depfiles. Link mode, compiler and profile are separate choices. Linux defaults to the system compiler for static builds and tries TinyCC for development builds with a native shared-library probe. macOS uses Apple Clang by default. `--cc` overrides `CC`; `--profile` applies to all modes. `--lto` is static-only. TinyCC gets neither LTO nor `-O3`.

### Hot bindings

Implement and call the function normally. The declaration in [physics.h](src/physics/physics.h) is the source of truth:

```c
TITAN_API uint64_t physics_step(PhysicsWorld *world, uint64_t step);
```

Only hot builds run [bindings.py](misc/bindings.py). It scans marked prototypes in the designated header, not preprocessed C or included headers. Keep prototypes unconditional, name parameters and use typedefs for callbacks. The generator emits module-local names, a typed table, a `titan_physics_get_api` query and forwarding definitions for consumers. Distinct names avoid symbol collisions even on TinyCC. Lookup happens at load time, not per tick. The extra indirect call is a reason to keep tight loops inside modules.

[registry.py](misc/registry.py) generates the engine's child slots, dependency-first loading, import binding and reverse-order shutdown. **Replace a slot's contents, never its address.** A consumer binds to the persistent slot, not a candidate table or a particular provider image. Swapping physics leaves Drift bound; swapping Drift binds the new consumer again. Even a forwarding wrapper becomes invalid when its consumer unloads.

## What survives a reload

The [bootstrap](src/bootstrap/main.c) is the permanent Titan executable in hot mode. It holds the engine image, its API slot and an opaque `void *` root. It never interprets, allocates or frees that root. Static and dynamic builds call the linked `engine_run` directly.

SDL stays linked for the process lifetime so reloading the engine can't unload SDL's process-wide state. The frame loop and window management remain reloadable.

On Linux the bootstrap can also provide [Wayland surface hooks](src/bootstrap/wayland.c). They live in the executable because Wayland retains pointers to generated interface descriptions for the lifetime of the proxy. The optional hint marks the window as a game before first show so the compositor can keep touchpad aiming active while movement keys are held. The engine detaches it before destroying the window.

The [engine](src/engine/engine.c) creates the root on first entry, resumes it after a swap and destroys it on exit. It retains the game, window, trace and debug profiler. Hot builds also retain the child registry, observed manifest descriptor and partial counter command. Replacing the engine doesn't rerun startup or reopen unchanged children.

- **Instances belong to callers, not the registry.** The engine owns a `Game *`. Drift owns a `PhysicsWorld *` and embeds `Flight`; Dungeon embeds `Room`. The window owns the audio device and an opaque `AudioMixer *`. Pass a borrowed `TitanAllocator` from the same allocation domain to create and destroy. Don't retain allocator callbacks. Destroy instances before closing their modules.
- **Persistent data must outlive the code that wrote it.** Outside managed slots, don't retain addresses of unloadable functions, globals, strings or cleanup hooks. For example, `game_title()` returns a borrowed string; the engine refreshes the SDL title after an accepted swap. Constructors and API queries must not change live state during staging.
- **Compatibility is more than size.** The provider query checks the table size and a fingerprint of the module name, direct dependencies and ordered function signatures. The loader checks required entries, import ABIs and child state versions. A replacement engine checks the root version and size, registry fingerprint and imports before using retained modules.
- **Version what the generator can't see.** Fingerprints don't inspect typedef layouts or private objects. Bump `TITAN_GAME_STATE_VERSION` in the relevant game declaration, the physics or audio state version in its header, or `ENGINE_STATE_VERSION` for incompatible engine state, even at equal size. Coordinate both sides of shared layout changes such as `TitanInput`. Rebuild and restart for incompatible changes, bootstrap edits, instrumentation changes or a debug/release switch.

## Publishing and accepting a hot build

1. **Publish by rename.** Link each output to a sibling temporary file and rename it into place. Never truncate a mapped image. Only after the entire hot target links, including the executable, does [publish.py](misc/publish.py) atomically replace `titan.ready`. It lists each library's name, device, inode and nanosecond modification time. A failed build can leave new files on disk without publishing them.
2. **Pin the observed build.** The [loader](src/hot/image.c) finds siblings relative to the executable, not the working directory. Startup checks the engine and children against the marker if present. The running engine checks for a new marker between frames or counter ticks and every 100 ms while waiting for input. It keeps the marker open even on rejection, so it won't retry the same publication continuously.
3. **Validate before switching.** Compare opened descriptors with that marker, including unchanged siblings. Reject a file overtaken by a later link. Skip a live device/inode pair before `dlopen`. Open changed images with `RTLD_NOW | RTLD_LOCAL`, query into temporary tables and bind imports to live slot addresses. Don't run gameplay during staging.
4. **Commit at a safe point.** Only after all checks pass, update slots and handles and close superseded images. On failure discard the candidates and continue with the old code and objects. This protects against build, load and compatibility failures, not crashes or arbitrary bugs in accepted native code.

The original library descriptor stays open until `dlclose` on both platforms. It identifies the publication and the running image in traces, even when the path on disk changes.

| Platform | Linked libraries | How hot generations coexist |
| --- | --- | --- |
| Linux | ELF `.so` files with `$ORIGIN` lookup | Load `/proc/self/fd/<fd>` so old and new inodes have distinct paths. |
| macOS | Mach-O `.dylib` files with `@loader_path` install names | Copy the signed bytes from the pinned descriptor to a unique private file so dyld sees a fresh path and inode. Unlink the copy after `dlopen`. |

**Children only:** If the published engine still matches, the running engine stages and commits the changed children together. The bootstrap never regains control.

**Engine changed:** The engine returns `ENGINE_RELOAD` with the root and a borrowed manifest descriptor. The bootstrap loads the candidate alongside the old engine and validates its [entry API](src/engine/engine.h). The candidate's `engine_resume` checks retained state, binds imports and stages any changed children from that same publication. Accepting those children is the last fallible step before switching engines. On rejection the old engine resumes with untouched slots. An engine never unloads itself from its own call stack.

Manual counter commands (`r engine`, `r game`, `r physics`, `r audio`) bypass the manifest and target one image only. This is how tests can replace the engine while deliberately leaving different child files on disk.

## A windowed frame

[window.c](src/engine/window.c) owns the SDL window, OpenGL 2.1 context, input snapshot and fixed-step accumulator. A frame polls events, runs zero or more 120 Hz updates, refills audio, draws the game and optional profiler, then presents. At most 100 ms of elapsed time enters the accumulator per frame, bounding catch-up after a debugger stop or slow swap.

### Input and presentation

The engine lends a [TitanInput](src/input.h) snapshot to `game_update_live` for one step. Physical key positions drive movement; layout-aware shortcut symbols preserve the order of distinct last presses. [Button edges](src/engine/input_state.h) accumulate until a step consumes them. A tap can be both pressed and released without being held. Subsequent catch-up steps see held state without repeating edges. Focus loss clears pending presses, releases held controls and signals the game. Quit, mute and debug F1 are engine controls.

Pointer coordinates use the full drawable in pixels, top left origin, even on high-DPI displays. `game_draw` gets the latest focused, in-window pointer or `NULL`, so the crosshair can move even on a frame without a tick. The engine hides the system cursor only when a pointer was supplied and the game returned `CURSOR_DRAWN`. [Viewport helpers](src/viewport.h) map pixels back to the centered, Y-up world without stretching it.

### Audio and profiler

Games translate step events into cues using a mixer borrowed for that update. The [audio module](src/audio/audio.h) copies tone parameters; voice phase, envelopes and noise state survive compatible swaps. The main thread mixes 48 kHz float stereo and queues copies to SDL, never a callback into reloadable code. The 2,048-frame target covers about 43 ms; longer stalls can underrun. A missing device isn't fatal.

The [debug profiler](src/engine/profile.c) samples even when hidden. F1 toggles the overlay after game rendering, without entering simulation input or traces. The root keeps a history of 120 frames. The overlay averages update, mix, draw and swap timings over up to 30 completed frames. These are main-thread times, not GPU measurements. It also tracks steps, discarded time and queue depth; an empty queue observation isn't an exact underrun count.

Hot reload timing includes the trip through the bootstrap and back, not compilation. Only a changed live descriptor advances a generation. Rejection increments the failure count without advancing generations. No profiler labels, callbacks or GL resources need to survive a swap. Release builds omit the profiler and have a different root size.

## Game rules and replay

Both games turn live input into private controls and share their simulation step with replay. The engine doesn't interpret a thrust key, an upgrade or a shot. The games share [geometry](src/titan_math.h), projection and [drawing helpers](src/draw.h), but own their rules, rendering and sound cues.

### Drift Salvage

[Flight](games/drift/flight.c) stays planar; only the renderer adds depth. A nonzero 32-bit run seed and sector determine the shuffled spawn cells independently of particle randomness. Retries regenerate the same field. New run and advance are simulation inputs.

Original rock slots become cores. Large and rich rocks append two and three fragments respectively. Fragments start moving next step, get brief grace against the ship only, never split and yield no salvage. Stable slots let a 64-bit event mask cover 14 originals plus 42 fragments. Rich cores add points, not extra quota credit.

Solid rocks deflect from the carrier. Six cores open the pad; position and speed, not heading or a button, determine docking. Only docking banks the haul. Between sectors one through four, selection previews a shipyard purchase; advancing commits at most one. Retry restores the sector-entry bank and equipment, while a new run resets both.

### Dungeon: Ember Vault

The [room](games/dungeon/room.c) has a fixed layout. Defeating all six enemies opens the north exit. The [game adapter](games/dungeon/game.c) converts the pointer to a world-space aim vector relative to the player. It gates held fire across pause and retry; focus loss wins over competing actions. Replay consumes the resulting fire control and aim, not mouse coordinates or device state. The room clock can pause or reset without resetting the trace clock.

### Trace contract

`game_trace_format` opts in with a positive output version and optional seed. Zero rejects recording and replay before opening a recording or emitting a replay header. The engine owns the JSONL stream, header, build markers and tick count. The game writes one row per recorded step at the supplied `GameTrace.tick`, including paused and retry steps. **Row N applies controls at N−1 and reports events and telemetry at N.**

| Trace | Reset and controls |
| --- | --- |
| Drift v1 | Seed zero internally: original hand-placed field and win at quota. |
| Drift v2 | Initial seed, new run and advance. Replay uses current sector and extraction rules with no upgrade key. |
| Drift v3 | Seeded run plus the consumed upgrade key (0 or 1–4). Rows also report selection, installed parts and purchase events. |
| Dungeon v1 (`1001`) | No seed. Movement, aim, fire, pause, restart and focus loss. Native control lines carry a `D1` tag. |

[replay.py](replay.py) supports `events` and `run` for both games. `run` feeds only the initial seed when applicable and validated controls to the matching executable's headless `--replay` path. The engine requires a newline after at most 62 bytes and passes the line without it to `game_replay_step` for validation before stepping. Replay doesn't use a window, wall clock or reload polling. The HTML viewer and [flight report](misc/flight_report.py) are Drift-only.

Hot traces identify the live images at startup and after accepted swaps. Markers don't archive code or advance the clock. A single-build replay can't recreate a sequence of swaps, and tuning or floating-point differences can change outcomes. Keep the observed trace as the original result.

## Verification

- **Headless:** Run `./configure.py` then `ninja check`. [Build checks](misc/check_build.py) inspect dependencies with `readelf` or `otool`, verify isolated manifests and run each provider in all modes. Both games count `1, 2, 3`; the fixture counts `7, 14, 21`. Native tests cover memory and arenas, instance cleanup, flight, room logic, presentation, input and offline mixing. Python tests cover bindings, watching, [replay](misc/test_replay.py) and flight reports.
- **Reload and rollback:** In private copies, Drift ticks `1, 11, 21` after switching to faster physics and rejecting a schema mismatch. Further swaps exercise retained children, rebound game imports, missing symbols and files. Automatic tests cover stale startup markers, unpublished links, idle detection, partial commands, whole-build rejection and recovery, including incompatible audio.
- **Windowed:** Separately, `python3 -m misc.check_window` runs [both hot games on Linux](tests/window.md) with offscreen SDL, dummy audio and controlled input. It checks rendering, queued sound, cursor and profiler behavior, rejection and recovery while retaining the GL context and audio device.
- **[CI](.github/workflows/ci.yml):** Linux x86-64 and ARM64 run GCC and Clang with static LTO, TinyCC, and Clang debug with ASan and UBSan. macOS runs Apple Clang with static LTO. The offscreen job is Linux-only.

## Remaining work and limits

- **Platform coverage:** macOS has headless build and reload checks, not the Linux window probe. Native Wayland hint behavior still needs a compositor check; the [window test notes](tests/window.md) describe it.
- **Incompatible state:** There is no migration or mixed-version graph. A restart is the recovery path. Supporting migration would require a way to validate and convert live instances without losing rollback.
- **Concurrency:** Reload assumes a main-thread safe point. A table copy isn't synchronization. Before adding workers or asynchronous Titan callbacks, drain outstanding work, detach callbacks and thread-local cleanup hooks, and park threads outside retiring images. Refuse a swap if that can't be guaranteed.
- **Game-specific tooling:** A new provider can decline recording. Supporting its traces also requires a reader for its controls; the shared game API doesn't make the Drift viewer universal. Keep renderers and asset handling game-specific until a shared requirement emerges.
