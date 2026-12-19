// Shared by the two offscreen SDL probes. Read before swapping; injected
// events apply to the next frame, including frames with zero game steps.
static void check_geometry(SDL_Window *window, int frame, int show, int hide,
                           float width, float height, float world_x, unsigned rgb) {
  if (frame == show || frame == show + 1 || frame == hide) {
    SDL_Event event = {.key = {.type = SDL_KEYDOWN, .state = SDL_PRESSED, .repeat = frame == show + 1,
                               .keysym = {.scancode = SDL_SCANCODE_F2, .sym = SDLK_F2}}};
    if (SDL_PushEvent(&event) != 1)
      exit(1);
  }
  int w, h;
  SDL_GL_GetDrawableSize(window, &w, &h);
  float scale = fminf(w / width, h / height);
  // Don't pin the game's GL library in the Drift probe.
  void (*read_pixels)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *) =
      SDL_GL_GetProcAddress("glReadPixels");
  if (!read_pixels)
    exit(1);
  unsigned char pixels[7][4];
  read_pixels(w/2 + world_x*scale - 3, h/2, 7, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
  int found = 0;
  for (int i = 0; i < 7; i++) {
    unsigned char *p = pixels[i];
    found |= (unsigned)(p[0] << 16 | p[1] << 8 | p[2]) == rgb;
  }
  if (found != (frame > show && frame <= hide)) {
    fprintf(stderr, "F2 geometry mismatch at frame %d, x=%g\n", frame, world_x);
    exit(1);
  }
}
