# Linux window smoke test

From the repository root, run `python3 -m misc.check_window` with GCC or Clang (`CC`, default `cc`). This is separate from `ninja check`. It configures and builds in a temporary directory, never in the checkout's `build/hot`. Set `TMPDIR` to an executable filesystem if `/tmp` is mounted `noexec`.

The private hot game runs `--play --record run.jsonl --seed 42` with SDL offscreen video and dummy audio. A process-local `LD_PRELOAD` probe supplies a frame clock and keyboard input, checks GL errors and non-silent queued samples, and waits at frame boundaries for publication. It sends a Space tap and two upgrade presses during a frame without a simulation step. The recording must show fire and the last upgrade exactly once during catch-up, while held thrust persists across reloads. The test replaces all four libraries, publishes incompatible audio, then replaces it with good audio. It toggles the F1 profiler, samples its status stripe across reload, rejection and recovery, and checks recorded inputs and live build changes, one continuous GL context and audio device, and normal shutdown via `SDL_QUIT`. The rejection in the log is expected.

A second private hot process runs Ember Vault. `tests/dungeon_cursor.c` moves a simulated pointer while W is held, including on a frame without a simulation step. It checks the crosshair pixels and verifies that pause, pointer leave and focus loss restore the system cursor.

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
