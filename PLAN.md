# Titan: one C API, three ways to link it

**Goal:** A module calls `physics_step(world, dt)` regardless of how Titan was built. Changing a physics implementation should not require editing, rebuilding, or reloading gameplay in hot mode. Static builds should expose ordinary C calls to the optimizer, not rely on LTO to eliminate function pointers.

## What the call resolves to

| Mode | `physics_step` is defined by | Compiler default |
| --- | --- | --- |
| `static` | Physics objects or archive linked into the executable | GCC/Clang, optional `-O3 -flto` at compile and link |
| `dynamic` | `libphysics.so`, linked as a dependency of gameplay | TinyCC where supported, otherwise system C compiler |
| `hot` | A wrapper compiled into the consumer that calls the current physics implementation through a stable API slot | Same as `dynamic` |

Static here means Titan modules, not necessarily libc or platform libraries. Keep linkage, optimization and compiler independently selectable: a debug static build is useful too. Start with Linux ELF; keep platform-specific loader and artifact naming code separate.

## The permanent boundary

**Only the bootstrap is permanent Titan code in hot mode.** Aim for roughly 100–300 lines of C. Nothing belongs there merely because it's convenient. The bootstrap has four responsibilities:

1. Load the first engine generation and check its entry points.
2. Retain one opaque `void *` root across engine generations. Never inspect, allocate or free the engine's state.
3. Transfer control to the engine and wait for it to return `EXIT` or `RELOAD`.
4. On `RELOAD`, validate and replace the engine, or resume the previous generation if the candidate fails.

The bootstrap knows only the small, versioned engine entry contract and the OS calls needed to load an image. It doesn't know the module graph, registry layout, allocator, platform resources or frame loop. Static and regular dynamic builds call the linked engine entry point directly and omit the replacement machinery.

**The engine is itself a reloadable module.** It runs the main loop, detects new builds and manages all other modules, including memory, platform, jobs, audio, graphics, physics and gameplay. It creates the state root on first entry, resumes it on subsequent entries and tears it down on exit. Module handles, API slots and state live in persistent storage reachable from the root, never in the engine image. Replacing the engine need not reload its children.

There are two reload paths:

- **Ordinary module:** the running engine swaps just that module between frames. The bootstrap never regains control.
- **Engine itself:** the engine stops work at a safe point and returns to the bootstrap with the root and a reload request identifying the candidate. The bootstrap opens the candidate alongside the old engine, checks the entry ABI and asks the candidate to validate the opaque state without modifying it. On failure it closes the candidate and re-enters the old engine. On success it retires the old image and enters the new engine with the same root. Neither path reruns startup. The engine never unloads itself from its own call stack.

## Cross-module calls in hot mode

The engine allocates a stable `PhysicsApi` slot in the persistent registry. Gameplay receives a pointer to that slot when bound. Its forwarding code is part of gameplay itself, **not** a permanent dispatch library. Gameplay doesn't link against any generation of physics. The engine opens `physics.<generation>.so` with `RTLD_NOW | RTLD_LOCAL` and resolves one query symbol with `dlsym`.

```c
// Public physics.h — unchanged for all consumers.
typedef struct PhysicsWorld PhysicsWorld;
void physics_step(PhysicsWorld *world, float dt);

// Private reload interface shared by the engine, consumer and provider.
typedef struct PhysicsApi {
    void (*step)(PhysicsWorld *world, float dt);
} PhysicsApi;

// Hot-only binding compiled into each consumer, with module-local visibility.
static const PhysicsApi *physics;
void bind_physics(const PhysicsApi *slot) { physics = slot; }
void physics_step(PhysicsWorld *world, float dt) {
    physics->step(world, dt);
}
```

In physics, implement `static void step(...)` once. Normal builds expose `physics_step(...)` calling `step`. Hot builds instead export `physics_get_api(...)`, filling a caller-provided table with `step`. Don't export another `physics_step` from the hot provider: same-named ELF symbols can bind to the wrong generation. Keep the query side-effect-free, including library constructors. No global symbol lookup or `-rdynamic` required.

**On reload, replace the contents of the slot, not its address.** Slots must never move when the registry grows. A consumer can keep the slot pointer across provider or engine swaps, but must bind its own imports again when the consumer itself reloads. Don't cache individual function pointers across swaps. Even a forwarding wrapper becomes invalid when its consumer unloads.

The cost is an extra call through dispatch in hot builds, plus one forwarding definition per public function. Keep tight loops inside modules and expose operations on batches. Handwrite the first API. Once a second module repeats the boilerplate, use one signature list per module to emit declarations, wrappers and table entries, rather than maintaining parallel signatures or parsing arbitrary C headers.

## Ownership and reload rules

- **Code is transient; state is persistent.** Each module defines its state and owns its resources. Allocator code can change while its arenas and backing allocations survive. Likewise, platform and graphics modules can retain OS and GPU handles. Separate init/shutdown from detach/resume.
- **No stale references.** Outside the managed API slots, persistent data must not depend on globals, strings, callbacks, destructors or other addresses inside an unloadable image. Use owned copies and stable handles. Before unloading any image, including the engine, drain jobs, stop or park affected threads outside that image, and detach callbacks and thread-local cleanup hooks. Rebind on resume, including after a rejected reload. Refuse a swap if the module can't safely detach.
- **Compatibility:** start with a fixed, versioned query signature. Check API version and output capacity before writing the candidate table. Check required entries and persistent state schema before commit. Same `sizeof` does not mean compatible. For v1, public contract or state-layout changes require a rebuild and restart; no migration or mixed-version graph. Track shared headers with compiler depfiles and make changes to them invalidate the hot session.

Reload only between frames, initially on one thread:

1. Link to a temporary file and publish a complete artifact by atomic rename on the same filesystem. Load an immutable, uniquely named generation. Never truncate a mapped library. A failed link publishes nothing.
2. Open the candidate alongside the current generation. Query into a temporary table. If loading or validation fails, discard the candidate, log why, and continue with the old code and untouched state.
3. Ensure no calls or queued work can run old code. Replace the live table and handle, then close the old handle. Resume with the same state. A struct copy is **not** thread synchronization; introduce a job barrier before adding workers or asynchronous callbacks.

This protects against failed builds, loads and compatibility checks, not crashes or arbitrary bugs in newly executed native code.

## Implementation order

1. **Build graph.** Extend `configure.py` and keep Ninja. Describe each module by name, sources, direct dependencies and whether it's reloadable. Generate separate `build/{static,dynamic,hot}/` paths and Ninja aliases. Keep self-regeneration, add header depfiles, separate compile/link flags, and support compiler overrides. Probe TinyCC by building and running a small shared-library test on native targets; don't pass it the release flags.
2. **Static and dynamic baseline.** Replace hello-world with a headless engine, gameplay and physics counter. Gameplay calls the same public function in both builds. Verify equal results and inspect the dynamic dependencies. No graphics, ECS or watcher yet.
3. **Bootstrap and engine swap.** Implement the opaque root and versioned entry contract. Manually replace the running engine, then reject an incompatible engine and resume the previous one. Verify the counter survives both transitions and startup runs only once.
4. **Independent module swaps.** Add the persistent registry, consumer bindings and versioned module queries. Swap physics without reloading gameplay. Verify gameplay has no link-time dependency on physics or a permanent dispatch library. Swap the engine again with both modules live, then reload gameplay and verify its imports are rebound.
5. **Iteration loop.** Publish generations after successful Ninja links; have the engine poll a completion marker before adding a filesystem watcher. Repeat swaps, test missing exports and broken builds, clean up old artifacts and automate repetitive bindings.

## Acceptance tests

- **Baseline:** without swaps, all three modes produce `1, 2, 3`. Run with TinyCC and the system compiler where available.
- **Physics:** start at zero. Tick with `+1`, swap to `+10`, tick, reject a `+100` build with a different state schema, tick again. Expect `1, 11, 21` in one process with one gameplay load.
- **Engine:** continue from `21`. Replace the engine and tick, then reject an incompatible engine and tick. Expect `31, 41` with the same root, physics and gameplay generations, and no repeated initialization. Verify the new engine can still reload physics afterward.
