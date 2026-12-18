# Linux window smoke test

From the repository root, run `python3 -m misc.check_window` with GCC or Clang (`CC`, default `cc`). This is separate from `ninja check`. It configures and builds in a temporary directory, never in the checkout's `build/hot`. Set `TMPDIR` to an executable filesystem if `/tmp` is mounted `noexec`.

The private hot game runs `--play --record run.jsonl --seed 42` with SDL offscreen video and dummy audio. A process-local `LD_PRELOAD` probe supplies a frame clock and keyboard input, checks GL errors and non-silent queued samples, and waits at frame boundaries for publication. It sends a Space tap and two upgrade presses during a frame without a simulation step. The recording must show fire and the last upgrade exactly once during catch-up, while held thrust persists across reloads. The test replaces all four libraries, publishes incompatible audio, then replaces it with good audio. It toggles the F1 profiler, samples its status stripe across reload, rejection and recovery, and checks recorded inputs and live build changes, one continuous GL context and audio device, and normal shutdown via `SDL_QUIT`. The rejection in the log is expected.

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
