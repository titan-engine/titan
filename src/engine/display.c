#define _POSIX_C_SOURCE 200809L
#include "display.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

int display_size_valid(int width, int height) {
  return width >= 320 && height >= 200 && width <= 8192 && height <= 8192;
}

void display_fit(DisplaySettings *s, int max_width, int max_height) {
  if (max_width >= 320 && s->width > max_width)
    s->width = max_width;
  if (max_height >= 200 && s->height > max_height)
    s->height = max_height;
}

void display_next_size(DisplaySettings *s, int max_width, int max_height) {
  static const int sizes[][2] = {
    {800, 500}, {960, 600}, {1280, 720}, {1280, 800},
    {1440, 900}, {1600, 900}, {1920, 1080}, {2560, 1440},
  };
  int next = 0;
  for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
    int w = sizes[i][0], h = sizes[i][1];
    if ((w > s->width || (w == s->width && h > s->height)) &&
        w <= max_width && h <= max_height) {
      next = i;
      break;
    }
  }
  s->width = sizes[next][0];
  s->height = sizes[next][1];
  display_fit(s, max_width, max_height);
}

enum { CAPACITY = 64 };

static int encode(char *text, const DisplaySettings *s) {
  return snprintf(text, CAPACITY, "window=%dx%d\nfullscreen=%d\nvsync=%d\n",
                  s->width, s->height, s->fullscreen, s->vsync);
}

int display_load(DisplaySettings *s, const char *path) {
  *s = (DisplaySettings){1280, 800, 0, 1};
  if (!path || !*path)
    return 0;
  int fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
  if (fd < 0)
    return errno == ENOENT;
  struct stat st;
  char text[CAPACITY], canonical[CAPACITY];
  ssize_t n = -1;
  if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size < CAPACITY)
    n = read(fd, text, sizeof(text));
  close(fd);
  if (n <= 0 || n >= CAPACITY || n != st.st_size)
    return 0;
  text[n] = '\0';
  // Bounded conversions, then require a complete, exact round trip. No
  // partial settings, trailing junk, embedded NULs or unknown fields.
  DisplaySettings parsed;
  if (sscanf(text, "window=%4dx%4d\nfullscreen=%1d\nvsync=%1d",
             &parsed.width, &parsed.height, &parsed.fullscreen, &parsed.vsync) != 4 ||
      !display_size_valid(parsed.width, parsed.height) ||
      parsed.fullscreen > 1 || parsed.vsync > 1 ||
      encode(canonical, &parsed) != n || memcmp(text, canonical, n))
    return 0;
  *s = parsed;
  return 1;
}

int display_save(const DisplaySettings *s, const char *path) {
  char temp[PATH_MAX], text[CAPACITY];
  int length = snprintf(temp, sizeof(temp), "%s.XXXXXX", path);
  if (length < 0 || (size_t)length >= sizeof(temp))
    return 0;
  int fd = mkstemp(temp);
  if (fd < 0)
    return 0;
  int n = encode(text, s);
  int ok = n > 0 && n < CAPACITY && write(fd, text, n) == n && !fsync(fd);
  if (close(fd) || !ok || rename(temp, path)) {
    unlink(temp);
    return 0;
  }
  return 1;
}
