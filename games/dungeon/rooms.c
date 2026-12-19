#include "room.h"

// A clear central lane always connects the south spawn and the north gate.
const RoomDefinition vault_rooms[VAULT_ROOMS] = {
  {
    .name = "THE KENNELS",
    .pillars = {{-6, 2}, {6, 2}},
    .enemies = {
      {.pos={-8, -1}, .kind=ROOM_HOUND, .hp=3},
      {.pos={ 8, -1}, .kind=ROOM_HOUND, .hp=3},
      {.pos={ 0,  5}, .kind=ROOM_HOUND, .hp=3},
    },
  },
  {
    .name = "CROSSFIRE",
    .pillars = {{-4, -2}, {4, 3}},
    .enemies = {
      {.pos={ 0, 5}, .kind=ROOM_HOUND, .hp=3},
      {.pos={-9, 4}, .kind=ROOM_SENTRY, .hp=6, .cooldown=120},
      {.pos={ 9, -3}, .kind=ROOM_SENTRY, .hp=6, .cooldown=240},
    },
  },
  // The original encounter. Trace 1001 depends on these exact slots and timings.
  {
    .name = "EMBER VAULT",
    .pillars = {{-4.5f, 0}, {4.5f, 0}},
    .enemies = {
      {.pos={-9, -2}, .kind=ROOM_HOUND, .hp=3},
      {.pos={ 9, -2}, .kind=ROOM_HOUND, .hp=3},
      {.pos={-2,  5}, .kind=ROOM_HOUND, .hp=3},
      {.pos={ 2,  5}, .kind=ROOM_HOUND, .hp=3},
      {.pos={-9,  5}, .kind=ROOM_SENTRY, .hp=6, .cooldown=120},
      {.pos={ 9,  5}, .kind=ROOM_SENTRY, .hp=6, .cooldown=210},
    },
  },
};
