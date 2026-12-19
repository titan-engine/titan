#ifndef TITAN_DISPLAY_H
#define TITAN_DISPLAY_H

// Windowed dimensions in SDL coordinates, never desktop or framebuffer pixels.
typedef struct {
  int width, height;
  int fullscreen, vsync;
} DisplaySettings;

// A missing file is fine. Other read errors supply defaults but disable saving.
int display_load(DisplaySettings *settings, const char *path);
int display_save(const DisplaySettings *settings, const char *path);
int display_size_valid(int width, int height);
void display_fit(DisplaySettings *settings, int max_width, int max_height);
void display_next_size(DisplaySettings *settings, int max_width, int max_height);

#endif
