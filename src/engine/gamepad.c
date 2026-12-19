#include "gamepad.h"
#include "input_state.h"

#include <math.h>

static const SDL_GameControllerButton buttons[] = {
  SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_X, SDL_CONTROLLER_BUTTON_Y,
  SDL_CONTROLLER_BUTTON_START, SDL_CONTROLLER_BUTTON_BACK,
  SDL_CONTROLLER_BUTTON_LEFTSHOULDER, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER,
  SDL_CONTROLLER_BUTTON_DPAD_UP, SDL_CONTROLLER_BUTTON_DPAD_DOWN,
  SDL_CONTROLLER_BUTTON_DPAD_LEFT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT,
};
_Static_assert(sizeof(buttons)/sizeof(buttons[0]) == PAD_LT, "Update the gamepad button map");

void gamepad_close(Gamepad *device) {
  if (device->handle)
    SDL_GameControllerClose(device->handle);
  *device = (Gamepad){0};
}

static void disconnect(Gamepad *device, TitanInput *input) {
  if (input->pad.active)
    input->focus_lost = 1; // Pause rather than leave the player defenseless.
  input_cancel_pad(&input->pad);
  input->pad.connected = input->pad.active = 0;
  gamepad_close(device);
  device->scan = 1;
}

static void trigger(TitanGamepad *pad, int right, Sint16 value) {
  float pressure = fmaxf(0, (value / 32767.f - 0.05f) / 0.95f);
  if (right)
    pad->rt = pressure;
  else
    pad->lt = pressure;
  TitanButton *button = &pad->buttons[right ? PAD_RT : PAD_LT];
  input_button(button, pressure >= (button->held ? 0.25f : 0.45f));
}

void gamepad_event(Gamepad *device, TitanInput *input, const SDL_Event *event) {
  // Added events carry transient device indices. Once open, match only the
  // instance ID; another controller must never inject a release or a tap.
  if (event->type == SDL_CONTROLLERDEVICEADDED && !device->handle)
    device->scan = 1;
  if (!device->handle)
    return;
  if (event->type == SDL_CONTROLLERDEVICEREMOVED && event->cdevice.which == device->id) {
    disconnect(device, input);
    return;
  }
  if ((event->type == SDL_WINDOWEVENT && event->window.event == SDL_WINDOWEVENT_FOCUS_LOST) ||
      (event->type == SDL_CONTROLLERDEVICEREMAPPED && event->cdevice.which == device->id)) {
    input_cancel_pad(&input->pad);
    device->armed = 0;
  }
  if (!device->armed)
    return;
  // Preserve even a down/up pair between two polls, including trigger taps.
  if ((event->type == SDL_CONTROLLERBUTTONDOWN || event->type == SDL_CONTROLLERBUTTONUP) &&
      event->cbutton.which == device->id) {
    for (int i = 0; i < PAD_LT; i++)
      if (event->cbutton.button == buttons[i])
        input_button(&input->pad.buttons[i], event->type == SDL_CONTROLLERBUTTONDOWN);
  } else if (event->type == SDL_CONTROLLERAXISMOTION && event->caxis.which == device->id) {
    int axis = event->caxis.axis;
    if (axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT || axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT)
      trigger(&input->pad, axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT, event->caxis.value);
  }
}

static void stick(SDL_GameController *handle, SDL_GameControllerAxis axis, float *x, float *y) {
  float dx = SDL_GameControllerGetAxis(handle, axis) / 32767.f;
  float dy = -SDL_GameControllerGetAxis(handle, axis + 1) / 32767.f;
  float length = sqrtf(dx*dx + dy*dy);
  // Rescale the circle outside the dead zone, including square-gate corners.
  if (length <= 0.18f) {
    *x = *y = 0;
    return;
  }
  float magnitude = fminf(1, (length - 0.18f) / 0.82f);
  *x = dx / length * magnitude;
  *y = dy / length * magnitude;
}

void gamepad_sample(Gamepad *device, TitanInput *input, int focused) {
  TitanGamepad *pad = &input->pad;
  if (device->handle && !SDL_GameControllerGetAttached(device->handle))
    disconnect(device, input);
  if (device->scan) {
    device->scan = 0;
    int count = SDL_NumJoysticks();
    for (int i = 0; i < count; i++) {
      if (SDL_IsGameController(i) && (device->handle = SDL_GameControllerOpen(i))) {
        device->id = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(device->handle));
        pad->connected = 1;
        break;
      }
    }
  }
  SDL_GameController *handle = device->handle;
  if (!handle || !focused || input->focus_lost)
    return;

  // Poll after draining events to catch dropped releases. On attach, remap
  // or refocus, require a neutral sample before accepting *any* actions.
  TitanGamepad neutral = {0};
  if (!device->armed)
    pad = &neutral;
  stick(handle, SDL_CONTROLLER_AXIS_LEFTX, &pad->left_x, &pad->left_y);
  stick(handle, SDL_CONTROLLER_AXIS_RIGHTX, &pad->right_x, &pad->right_y);
  trigger(pad, 0, SDL_GameControllerGetAxis(handle, SDL_CONTROLLER_AXIS_TRIGGERLEFT));
  trigger(pad, 1, SDL_GameControllerGetAxis(handle, SDL_CONTROLLER_AXIS_TRIGGERRIGHT));
  for (int i = 0; i < PAD_LT; i++)
    input_button(&pad->buttons[i], SDL_GameControllerGetButton(handle, buttons[i]));
  int used = pad->left_x || pad->left_y || pad->right_x || pad->right_y || pad->lt || pad->rt;
  for (int i = 0; i < PAD_COUNT; i++)
    used |= pad->buttons[i].held || pad->buttons[i].pressed;
  if (!device->armed)
    device->armed = !used;
  else if (used)
    pad->active = 1;
}
