# Titan: one C API, three ways to link it

**Goal:** A module calls `physics_step(world, step)` regardless of how Titan was built. Changing a physics implementation should not require editing, rebuilding, or reloading gameplay in hot mode. Static builds should expose ordinary C calls to the optimizer, not rely on LTO to eliminate function pointers.

## First playable: Drift Salvage

Use a small salvage game to drive development. The engine owns the SDL window, OpenGL context, input and fixed-step clock. The game owns flight rules, meshes, rendering and persistent run state. Physics provides planar motion and circle contacts. Only the renderer adds a third dimension. Avoid generalizing the prototype renderer or building an asset pipeline until the game needs it.

`./watch.py --play` runs the game; `./watch.py --run` keeps the deterministic headless counter for reload testing. SDL is an external process-lifetime dependency, not a Titan module. No SDL callbacks point into unloadable code.

## Seeded sectors

Live runs pick a nonzero 32-bit seed once, or take it from `--seed`. `Flight` retains the seed, sector and generated rocks through compatible reloads. Generation shuffles bounded cells with a local random stream independent of particles. A retry regenerates the current sector; new-run and advance controls are deterministic simulation inputs. Traces from v2 onward carry the initial seed and those controls. V1 replays reserve seed zero for the original field.

Large rocks split into two fragments and rich ones into three. Each original slot becomes a core. Append fragments in stable slots; a fragment never splits or yields salvage. A 64-bit event mask covers the worst case (14 originals plus 42 fragments). Debris starts moving on the next step and has a short grace period for ship contacts only. Rich cores add a bonus to the current haul, not to the quota count.

## Extraction

The game reserves the carrier footprint on the left, deflects solid rocks there, and lets the ship fly above the deck. Six cores open the landing pad. Speed and position, not heading or a special button, determine docking. Points from earlier sectors survive a retry; the current haul only counts after docking. The HUD, audio cues and replay consume the same simulation result. V1 traces retain their original win-at-quota behavior.

## Shipyard

Between sectors one through four, selecting a part only previews its cost. Advancing commits at most one purchase from the bank, then initializes the next sector with that remaining balance and the run's installed parts. A retry restores those sector-entry values; a new run resets both. The flight model stays unchanged without upgrades. Trace v3 adds the consumed upgrade key (zero or 1–4), installed bitmask, selection and purchase events. Replaying v2 inputs means no purchases.

## Endless salvage

Sector five still ends the campaign. Only a fresh E press on its results screen advances to six. Higher sectors reuse the shipyard and normal launch path. Trace v9 appends `endless` to seeded input; older formats default it to zero. Drift schema 16 prevents a hot swap from changing the row format under an existing recording header.

The full sector number feeds layout randomness. Density caps at 14 originals and initial speed at tier nine (2.87 units/s), so the existing cell, fragment and event-mask budgets still hold. Bank and sector saturate at `INT_MAX` rather than wrapping. At that sector the same field can be relaunched.

## Audio across reloads

The engine opens the SDL output device only for windowed play. It owns an opaque `AudioMixer *` created by the independently reloadable audio module. Gameplay translates per-step flight events into sounds, borrowing the mixer for that update. Tone parameters are copied; oscillators, envelopes and noise state survive swaps without pointing into any image.

Mix on the main thread and queue 48 kHz float stereo to SDL. The playback thread only sees copied samples, never a Titan callback. Compatible reloads don't reopen the device or restart voices. A 2048-frame queue covers about 43 ms; longer stalls can still underrun. A missing audio device isn't fatal.

## Development profiler

Measure main-thread work at the existing module boundaries. The debug engine root holds a bounded frame history, audio queue observations and live image generations. F1 draws the overlay after game rendering, without touching simulation input or traces. Time the entire reload across the return to the bootstrap and re-entry into the engine; only advance a module's generation when its pinned descriptor changes. No profiler callbacks, label pointers or GL resources survive a swap. Release builds omit the profiler and have a different root size.

## What the call resolves to

| Mode | `physics_step` is defined by | Compiler default |
| --- | --- | --- |
| `static` | Physics objects or archive linked into the executable | GCC/Clang, optional `-O3 -flto` at compile and link |
| `dynamic` | `libtitan_physics.so`, linked as a dependency of gameplay | TinyCC where supported, otherwise system C compiler |
| `hot` | A wrapper compiled into the consumer that calls the current physics implementation through a stable API slot | Same as `dynamic` |

Static here means Titan modules, not necessarily libc or platform libraries. Keep linkage, optimization and compiler independently selectable: a debug static build is useful too. Start with Linux ELF; keep platform-specific loader and artifact naming code separate.

## The permanent boundary

**Only the bootstrap is permanent Titan code in hot mode.** Aim for roughly 100–300 lines of C. Nothing belongs there merely because it's convenient. The bootstrap has four responsibilities:

1. Load the first engine generation and check its entry points.
2. Retain one opaque `void *` root across engine generations. Never inspect, allocate or free the engine's state.
3. Transfer control to the engine and wait for it to return `EXIT` or `RELOAD`.
4. On `RELOAD`, validate and replace the engine, or resume the previous generation if the candidate fails.

The bootstrap knows only the small, versioned engine entry contract and the OS calls needed to load an image. It doesn't know the module graph, registry layout, allocator, platform resources or frame loop. Static and regular dynamic builds call the linked engine entry point directly and omit the replacement machinery.

**The engine is itself a reloadable module.** It runs the main loop. It manages game, physics and audio today. In hot mode it polls a completion manifest between ticks and while waiting for input. It creates the state root on first entry, resumes it on subsequent entries and tears it down on exit. Module handles, API slots and state live in persistent storage reachable from the root, never in the engine image. Replacing the engine need not reload its children.

There are two reload paths:

- **Ordinary modules:** if the engine image is unchanged, the running engine stages the changed children together and swaps them between frames. The bootstrap never regains control.
- **Engine itself:** the engine returns `ENGINE_RELOAD` with the opaque root and a borrowed descriptor for the published manifest. The bootstrap opens the matching `libtitan_engine.so` alongside the old engine and checks the entry ABI. The candidate's `engine_resume` checks state and registry compatibility, binds its imports, then stages and commits any changed children from the same publication. This is the last fallible step before the bootstrap switches engines. On rejection the old engine resumes with untouched slots. Neither path reruns startup. The engine never unloads itself from its own call stack.

Manual commands pass no manifest and target one module only. The input buffer and last observed manifest descriptor live in the engine root, so a swap does not discard a partially typed command or retry a rejected build.

## Cross-module calls in hot mode

The engine allocates a stable `titan_physics_api` slot in the persistent registry. Gameplay receives a pointer to that slot when bound. Its forwarding code is part of gameplay itself, **not** a permanent dispatch library. Gameplay doesn't link against any generation of physics. The engine opens the published `libtitan_physics.so` through a pinned descriptor with `RTLD_NOW | RTLD_LOCAL`. `misc/registry.py` generates typed slots, dependency-first loading, import binding and reverse-order unloading from `configure.py`. Symbol lookup happens at load time, never per tick.

```c
// Public physics.h — unchanged for all consumers.
#include "titan.h"
#include <stdint.h>
typedef struct PhysicsWorld PhysicsWorld;
TITAN_API uint64_t physics_step(PhysicsWorld *world, uint64_t step);
```

Implement `physics_step` once as an ordinary C function. In hot builds `misc/bindings.py` scans only `TITAN_API` prototypes and generates a table, a `titan_physics_get_api` query and a wrapper compiled into each consumer. The generated names header gives implementations and wrappers distinct module-specific symbols even on TinyCC. Static and dynamic builds skip generation entirely.

The query checks the signature and dependency fingerprint and table size before filling caller-provided storage. Each new consumer checks its expected imports against live slot ABIs. The replacement engine checks a registry fingerprint before using retained slots. Keep queries side-effect-free, including library constructors. No global symbol lookup or `-rdynamic` required.

**On reload, replace the contents of the slot, not its address.** Slots must never move when the registry grows. A consumer can keep the slot pointer across provider or engine swaps, but must bind its own imports again when the consumer itself reloads. Don't cache individual function pointers across swaps. Even a forwarding wrapper becomes invalid when its consumer unloads.

The cost is an extra call through dispatch in hot builds, plus one forwarding definition per public function. Keep tight loops inside modules and expose operations on batches. The marked prototypes are the single source of truth. Keep the supported declaration syntax small rather than building a general C parser.

## Ownership and reload rules

- **Explicit instance ownership.** The engine owns a `Game *`, and each game owns a `PhysicsWorld *`. Each library defines and manages its private object layout. Callers pass a borrowed allocator to create and destroy; no callback is retained. The registry tracks code and interfaces, not instances. No per-module state roots or lifecycle hooks until there's a concrete need.
- **Instance compatibility.** `TITAN_<MODULE>_STATE_VERSION` identifies the private instance schema (default `0` for stateless modules). Each game sets its own version in `configure.py`; other modules use their public headers. Bump it for incompatible changes. A swap must match the active generation's version, so validation doesn't require enumerating objects. The bootstrap's opaque engine root still has its own version and size check.
- **No stale references.** Outside the managed API slots, persistent data must not depend on globals, strings, callbacks, destructors or other addresses inside an unloadable image. Use owned copies and stable handles. Before unloading any image, including the engine, drain jobs, stop or park affected threads outside that image, and detach callbacks and thread-local cleanup hooks. Rebind on resume, including after a rejected reload. Refuse a swap if the module can't safely detach.
- **Compatibility:** start with a fixed, versioned query signature. Check API version and output capacity before writing the candidate table. Check required entries and persistent state schema before commit. Same `sizeof` does not mean compatible. For v1, public contract or state-layout changes require a rebuild and restart; no migration or mixed-version graph. Compiler depfiles track included headers for rebuilds. Fingerprints cannot see through typedefs or inspect private layouts; version those changes explicitly.

Reload only between frames, initially on one thread:

1. Link to a temporary file and publish a complete artifact by atomic rename on the same filesystem. On Linux, pin the published inode with an open descriptor until `dlclose`, and load through `/proc/self/fd/<fd>` so the live and candidate paths differ. Compare device and inode before `dlopen` to skip unchanged builds. Never truncate a mapped library. After the whole hot target succeeds, atomically publish `titan.ready` with each library's device, inode and nanosecond modification time. A failed build leaves the previous marker intact even if some libraries already linked.
2. Check the pinned files against the observed manifest so that a later build cannot silently replace a sibling mid-swap. Stage changed candidates in dependency order, query into temporary tables and bind consumers to the permanent slot addresses. If loading or validation fails, discard all candidates, log why and continue with the old code and untouched state.
3. Ensure no calls or queued work can run old code. Replace the live table and handle, then close the old handle. Resume with the same state. A struct copy is **not** thread synchronization; introduce a job barrier before adding workers or asynchronous callbacks.

This protects against failed builds, loads and compatibility checks, not crashes or arbitrary bugs in newly executed native code.

## Implementation order

1. **Build graph.** Extend `configure.py` and keep Ninja. Describe each module by name, sources, direct dependencies and whether it's reloadable. Generate separate `build/{static,dynamic,hot}/` paths and Ninja aliases. Keep self-regeneration, add header depfiles, separate compile/link flags, and support compiler overrides. Probe TinyCC by building and running a small shared-library test on native targets; don't pass it the release flags.
2. **Static and dynamic baseline.** Run the same headless engine counter through the linked entry point in both builds. Verify equal results and inspect the dynamic dependencies.
3. **Bootstrap and engine swap.** Implement the opaque root and versioned entry contract. Manually replace the running engine, then reject an incompatible engine and resume the previous one. Verify the counter survives both transitions and startup runs only once.
4. **Independent module swaps.** Split gameplay and physics out of the headless counter. Add a persistent registry that uses the generated consumer bindings and versioned module queries. Swap physics without reloading gameplay. Verify gameplay has no link-time dependency on physics or a permanent dispatch library. Swap the engine again with both modules live, then reload gameplay and verify its imports are rebound.
5. **Iteration loop.** `ninja hot` publishes a manifest and the engine reloads automatically. The optional `./watch.py` runs that target on save. `./watch.py --run` also starts Titan after the first successful build. Source watching stays outside the engine and bootstrap.

## Acceptance tests

- **Audio:** verify silence, copied cue parameters, delay, panning, bounded output, continuous phase across buffer boundaries, pause and restart. Reject an incompatible mixer and recover on the next compatible publication.
- **Sectors:** verify spawn clearance, bounds, non-overlap, identical retries, simultaneous fractures, fragment damage and removal, locked and high-speed approaches, extraction, bonus scoring, optional purchases, equipment effects, retry accounting, progression and seeded replay across linking modes. Preserve old traces.
- **Flight:** shoot and collect the first core, brake, turn, pause on focus loss, restart, take hull damage, lose and win. Check planar collision response without opening a window.
- **Baseline:** without swaps, all three modes produce `1, 2, 3`. Run with TinyCC and the system compiler where available.
- **Automatic:** a completed build is detected without input. No publication means no automatic swap. Reject an incompatible game in a batch with new engine and physics images, then recover with a valid build. Preserve partial input across engine replacement and reject a marker overtaken by a newer link.
- **Instances:** run two games independently, destroy one and keep ticking the other. Fail the world allocation and verify that the game allocation is released.
- **Physics:** start at zero. Tick with `+1`, swap to `+10`, tick, reject a different state schema, tick again. Expect `1, 11, 21` in one process with one game load.
- **Engine with live children:** replace the engine, then reject an incompatible engine. Expect `31, 41` even when the child libraries on disk differ from those in use.
- **Game:** swap to double speed, reject an incompatible game, then revert only physics. Expect `61, 81, 83`. Finish with another engine swap and recovery after missing-symbol and missing-file failures.
