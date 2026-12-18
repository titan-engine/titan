// libwayland retains pointers to generated interface descriptions for the
// lifetime of the proxy. Keep these in the executable, not a hot engine image.
#include "src/engine/engine.h"
#include <SDL2/SDL_syswm.h>
#include <string.h>

#ifdef SDL_VIDEO_DRIVER_WAYLAND
#include <wayland-client.h>
#include "content-type-v1.h"

static void global(void *data, struct wl_registry *registry, uint32_t name,
                   const char *interface, uint32_t version) {
  struct wp_content_type_manager_v1 **manager = data;
  if (!*manager && version >= 1 && !strcmp(interface, wp_content_type_manager_v1_interface.name))
    *manager = wl_registry_bind(registry, name, &wp_content_type_manager_v1_interface, 1);
}

static void removed(void *data, struct wl_registry *registry, uint32_t name) {
  (void)data;
  (void)registry;
  (void)name;
}

static void *attach(SDL_Window *window) {
  SDL_SysWMinfo info = {0};
  SDL_VERSION(&info.version);
  if (!SDL_GetWindowWMInfo(window, &info) || info.subsystem != SDL_SYSWM_WAYLAND ||
      !info.info.wl.display || !info.info.wl.surface)
    return NULL;

  // Discover the optional global once, before SDL maps the window. SDL owns
  // the display and surface and will commit the hint when it shows the window.
  struct wl_registry *registry = wl_display_get_registry(info.info.wl.display);
  if (!registry)
    return NULL;
  static const struct wl_registry_listener listener = {global, removed};
  struct wp_content_type_manager_v1 *manager = NULL;
  wl_registry_add_listener(registry, &listener, &manager);
  int result = wl_display_roundtrip(info.info.wl.display);
  wl_registry_destroy(registry);
  if (!manager)
    return NULL;
  struct wp_content_type_v1 *content = NULL;
  if (result >= 0)
    content = wp_content_type_manager_v1_get_surface_content_type(manager, info.info.wl.surface);
  wp_content_type_manager_v1_destroy(manager);
  if (content)
    wp_content_type_v1_set_content_type(content, WP_CONTENT_TYPE_V1_TYPE_GAME);
  return content;
}

static void detach(void *content) {
  wp_content_type_v1_destroy(content);
}

const WindowHint game_hint = {attach, detach};
#else
const WindowHint game_hint = {0};
#endif
