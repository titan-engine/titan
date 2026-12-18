# Linux window smoke test

From the repository root, run `python3 -m misc.check_window` with GCC or Clang (`CC`, default `cc`). This is separate from `ninja check`. It configures and builds in a temporary directory, never in the checkout's `build/hot`. Set `TMPDIR` to an executable filesystem if `/tmp` is mounted `noexec`.

The private hot game runs `--play --record run.jsonl --seed 42` with SDL offscreen video and dummy audio. A process-local `LD_PRELOAD` probe supplies a frame clock and keyboard input, checks GL errors and non-silent queued samples, and waits at frame boundaries for publication. The test replaces all four libraries, publishes incompatible audio, then replaces it with good audio. It checks recorded inputs and live build changes, one continuous GL context and audio device, and normal shutdown via `SDL_QUIT`. The rejection in the log is expected.

Suggested Ubuntu 24.04 CI step (no display or speakers):

```sh
sudo apt-get update -qq
sudo apt-get install -y --no-install-recommends gcc libc6-dev python3 ninja-build libsdl2-dev libgl-dev libegl-mesa0 libgl1-mesa-dri
python3 -m misc.check_window
```

If SDL lacks offscreen support or EGL cannot create a desktop GL context, the test fails rather than skipping. Use a virtual X display instead:

```sh
sudo apt-get install -y --no-install-recommends xvfb xauth
xvfb-run -a -s '-screen 0 1280x800x24' python3 -m misc.check_window --video x11
```
