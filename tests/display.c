// Run in a private temporary directory, without SDL or a display.
#define _POSIX_C_SOURCE 200809L
#include "src/engine/display.h"
#include "src/engine/input_state.h"

#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(condition) do { if (!(condition)) { \
  fprintf(stderr, "display:%d: %s\n", __LINE__, #condition); return 1; \
} } while (0)

static int defaults(DisplaySettings s) {
  return s.width == 1280 && s.height == 800 && !s.fullscreen && s.vsync;
}

int main(void) {
  CHECK(mkdir("display-test", 0700) == 0 && chdir("display-test") == 0);
  DisplaySettings s;
  CHECK(display_load(&s, "drift") && defaults(s));
  s.fullscreen = 1;
  s.vsync = 0;
  display_next_size(&s, 1440, 900);
  CHECK(s.width == 1440 && s.height == 900);
  CHECK(display_save(&s, "drift"));
  CHECK(display_load(&s, "dungeon") && defaults(s));
  CHECK(display_load(&s, "drift"));
  CHECK(s.width == 1440 && s.height == 900 && s.fullscreen && !s.vsync);

  // Wrap at the last usable preset. A replacement must not truncate
  // the previous generation even if another process still has it open.
  CHECK(link("drift", "previous") == 0);
  display_next_size(&s, 1440, 900);
  CHECK(s.width == 800 && s.height == 500 && s.fullscreen && !s.vsync);
  CHECK(display_save(&s, "drift"));
  CHECK(display_load(&s, "previous") && s.width == 1440);
  CHECK(display_load(&s, "drift") && s.width == 800);
  struct stat st;
  CHECK(stat("drift", &st) == 0 && !(st.st_mode & 077));
  display_fit(&s, 640, 480);
  CHECK(s.width == 640 && s.height == 480);
  CHECK(!display_save(&s, "missing/directory"));
  CHECK(symlink("drift", "alias") == 0 && !display_load(&s, "alias") && defaults(s));
  CHECK(mkfifo("pipe", 0600) == 0 && !display_load(&s, "pipe"));
  CHECK(!display_load(&s, ".") && defaults(s));

  const char *invalid[] = {
    "", "window=960x600\n", "window=0x600\nfullscreen=1\nvsync=0\n",
    "window=960x199\nfullscreen=1\nvsync=0\n",
    "window=8193x600\nfullscreen=1\nvsync=0\n",
    "window=999999999999999999x600\nfullscreen=1\nvsync=0\n",
    "window=960x600\nfullscreen=2\nvsync=0\n",
    "window=960x600\nfullscreen=1\nvsync=2\n",
    "window=960x600\nfullscreen=1\nvsync=0\nextra",
    "window=960x600\nfullscreen=1\nvsync=0\nabcdefghijklmnopqrstuvwxyz0123456789",
  };
  for (size_t i = 0; i < sizeof(invalid)/sizeof(invalid[0]); i++) {
    FILE *file = fopen("invalid", "w");
    CHECK(file && fputs(invalid[i], file) >= 0 && !fclose(file));
    CHECK(!display_load(&s, "invalid") && defaults(s));
  }

  // The same logical position at three scales, including a fullscreen
  // transition with a different aspect ratio. Never use the saved size.
  TitanInput input = {0};
  input_pointer(&input, 200, 125, 800, 500, 1600, 1000, 1);
  CHECK(input.mouse_inside && input.mouse_x == 400 && input.mouse_y == 250);
  input_pointer(&input, 480, 270, 1920, 1080, 2880, 1620, 1);
  CHECK(input.mouse_inside && input.mouse_x == 720 && input.mouse_y == 405);
  input_pointer(&input, 200, 125, 800, 500, 800, 500, 1);
  CHECK(input.mouse_inside && input.mouse_x == 200 && input.mouse_y == 125);
  return 0;
}
