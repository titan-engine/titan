// Real SDL virtual devices, only in misc.check_window's private hot games.
#define _GNU_SOURCE
#include <SDL2/SDL.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>

static int frame;
static SDL_Joystick *first, *second;

static void check(int ok) {
  if (!ok) {
    fprintf(stderr, "Gamepad frame %d: %s\n", frame, SDL_GetError());
    exit(1);
  }
}

static void axis(SDL_Joystick *pad, int id, Sint16 value) {
  check(SDL_JoystickSetVirtualAxis(pad, id, value) == 0);
}

static void button(SDL_Joystick *pad, int id, int down) {
  check(SDL_JoystickSetVirtualButton(pad, id, down) == 0);
}

static SDL_Joystick *attach(void) {
  int index = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, SDL_CONTROLLER_AXIS_MAX,
                                        SDL_CONTROLLER_BUTTON_MAX, 0);
  check(index >= 0 && SDL_IsGameController(index));
  SDL_Joystick *pad = SDL_JoystickOpen(index);
  check(pad != NULL);
  axis(pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT, SDL_JOYSTICK_AXIS_MIN);
  axis(pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT, SDL_JOYSTICK_AXIS_MIN);
  return pad;
}

// Two steps per frame, except frame 3 (none) and frame 4 (four). Offset by
// half a step so a rounded clock frequency can't change the step count.
Uint64 SDL_GetPerformanceCounter(void) {
  return frame ? (4 * (frame == 3 ? 2 : frame) + 1) * SDL_GetPerformanceFrequency() / 240 : 0;
}

void SDL_GL_SwapWindow(SDL_Window *window) {
  ((void (*)(SDL_Window *))dlsym(RTLD_NEXT, "SDL_GL_SwapWindow"))(window);
  switch (++frame) {
  case 1:
    first = attach();
    axis(first, SDL_CONTROLLER_AXIS_LEFTX, 3000);
    axis(first, SDL_CONTROLLER_AXIS_LEFTY, -3000);
    break;
  case 2:
    second = attach();
    button(second, SDL_CONTROLLER_BUTTON_X, 1);
    axis(first, SDL_CONTROLLER_AXIS_LEFTX, 16384);
    axis(first, SDL_CONTROLLER_AXIS_LEFTY, -12000);
    axis(first, SDL_CONTROLLER_AXIS_RIGHTX, -32768);
    axis(first, SDL_CONTROLLER_AXIS_RIGHTY, -32768);
    break;
  case 3:
    button(first, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, 1);
    axis(first, SDL_CONTROLLER_AXIS_TRIGGERRIGHT, 16000);
    break;
  case 4:
    // Change all images with both presses pending and the sticks held.
    putchar('>');
    fflush(stdout);
    check(getchar() == 'r');
    button(first, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, 0);
    axis(first, SDL_CONTROLLER_AXIS_TRIGGERRIGHT, SDL_JOYSTICK_AXIS_MIN);
    break;
  case 5:
    axis(first, SDL_CONTROLLER_AXIS_TRIGGERRIGHT, 16000);
    break;
  case 6:
    check(SDL_PushEvent(&(SDL_Event){.window={.type=SDL_WINDOWEVENT, .event=SDL_WINDOWEVENT_FOCUS_LOST}}) == 1);
    break;
  case 7:
    check(SDL_PushEvent(&(SDL_Event){.window={.type=SDL_WINDOWEVENT, .event=SDL_WINDOWEVENT_FOCUS_GAINED}}) == 1);
    button(first, SDL_CONTROLLER_BUTTON_START, 1);
    break;
  case 8:
    button(first, SDL_CONTROLLER_BUTTON_START, 0);
    for (int i = 0; i < 4; i++)
      axis(first, i, 0);
    axis(first, SDL_CONTROLLER_AXIS_TRIGGERRIGHT, SDL_JOYSTICK_AXIS_MIN);
    break;
  case 9:
    button(first, SDL_CONTROLLER_BUTTON_START, 1);
    break;
  case 10:
    button(first, SDL_CONTROLLER_BUTTON_START, 0);
    axis(first, SDL_CONTROLLER_AXIS_TRIGGERLEFT, 12000);
    axis(first, SDL_CONTROLLER_AXIS_LEFTX, -32768);
    break;
  case 11:
    SDL_JoystickClose(first);
    check(SDL_JoystickDetachVirtual(0) == 0);
    break;
  case 12:
    button(second, SDL_CONTROLLER_BUTTON_X, 0);
    break;
  case 13:
    button(second, SDL_CONTROLLER_BUTTON_X, 1);
    break;
  case 14:
    SDL_JoystickClose(second);
    check(SDL_PushEvent(&(SDL_Event){.type=SDL_QUIT}) == 1);
    break;
  }
}
