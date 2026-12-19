# Linux window smoke test

From the repository root, run `python3 -m misc.check_window` with GCC or Clang (`CC`, default `cc`). This is separate from `ninja check`. It configures and builds in a temporary directory, never in the checkout's `build/hot`. Set `TMPDIR` to an executable filesystem if `/tmp` is mounted `noexec`.

Both hot games run with SDL offscreen video and dummy audio. Process-local `LD_PRELOAD` probes supply a frame clock and input, check GL errors and non-silent queued samples, and wait at frame boundaries while the parent publishes replacements. At each checkpoint the parent checks the live library inodes in `/proc/<pid>/maps` against the last accepted publication. Each game must reject incompatible audio exactly once, recover, and keep the same GL context and audio device until `SDL_QUIT`.

Drift Salvage runs `--play --record run.jsonl --seed 42`. Its probe sends a Space tap and two upgrade presses during a frame without a simulation step. The recording must show fire and the last upgrade exactly once during catch-up, while held thrust persists across reloads. The test replaces all four libraries, publishes incompatible audio, then replaces it with good audio. It toggles the F1 profiler, samples its status stripe across reload, rejection and recovery, and checks recorded inputs and live build changes.

In Ember Vault, `tests/dungeon_cursor.c` moves the pointer while W is held, including on a frame without a simulation step. It checks the crosshair pixels and verifies that pause, pointer leave and focus loss restore the system cursor. With W and left fire held, the probe tracks the player's blue halo moving north and requires non-silent audio at every stage: startup, game-only swap, engine-only swap, rejected engine plus incompatible audio, and recovery. Repairing only the audio file must let the pending engine go live too.

## Buffered text

With the default `offscreen` driver, the same command repeats both games' hot swaps with `TITAN_BUFFERED_TEXT=1`, requiring a single successful initialization per context. A final Drift run hides `glCreateShader` from the engine and requires immediate-mode fallback. [tests/text.c](text.c) also draws each game's initial scene twice without stepping, checks that the buffered pass actually wrote vertices, and compares every RGBA byte with the immediate pass on the same driver. It checks for leaked program, array buffer and vertex attribute state. The second viewport forces mid-glyph flushes with space for only 17 pixels.

For optional timing after configuring a release static build:

```sh
ninja build/static/test/text build/dungeon/static/test/text
SDL_VIDEODRIVER=offscreen build/static/test/text --bench
SDL_VIDEODRIVER=offscreen build/dungeon/static/test/text --bench
```

Each sample measures 100 whole 1280×800 game draws after 10 warmups, with `glFinish` at the boundaries. Six pairs alternate order. Use the printed renderer to identify the driver and compare medians on the same machine. This measures a stationary scene, not isolated text cost, gameplay FPS, swaps or shader startup. Reusing the same buffer for each label can stall on some drivers; there's no timing threshold in CI.

## Other displays and CI

For native Wayland, use `python3 -m misc.check_window --video wayland` on a test compositor with a 1280×800 drawable and `wp_content_type_manager_v1`. With `WAYLAND_DEBUG=client` on that isolated display, check that each window sends one `wp_content_type_v1.set_content_type(3)` before its first map, keeps that object through reloads and destroys it at shutdown. On Hyprland, `hyprctl -j clients` should report `contentType: game` for a new Titan window. With Omarchy's game rules, check `hyprctl getoption input:touchpad:disable_while_typing` while focused and after switching away.

The `window` job in `.github/workflows/ci.yml` runs separately from the eight `ninja check` builds. To reproduce it on Ubuntu 24.04 with Mesa software rendering (no display, GPU or speakers required):

```sh
sudo apt-get update -qq
sudo apt-get install -y --no-install-recommends gcc libc6-dev python3 ninja-build libsdl2-dev libgl-dev libegl-mesa0 libgl1-mesa-dri
LIBGL_ALWAYS_SOFTWARE=1 python3 -m misc.check_window
```

If SDL lacks offscreen support or EGL cannot create a desktop GL context, the test fails rather than skipping. To use a virtual X display locally instead:

```sh
sudo apt-get install -y --no-install-recommends xvfb xauth
xvfb-run -a -s '-screen 0 1280x800x24' python3 -m misc.check_window --video x11
```
