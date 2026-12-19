#include "route.h"

int route_reward(enum Route route) {
  return route == ROUTE_SPRING ? 1 : route == ROUTE_TREASURE ? 3 : 0;
}

RoomEvents route_step(enum Route *route, Room *room, const RoomInput *input, enum RouteChoice choice) {
  if (input->restart) {
    if (*route != ROUTE_CLASSIC)
      *route = ROUTE_VAULT;
    return room_step(room, input);
  }
  if (*route == ROUTE_FORK) {
    // Freeze the completed room. No combat input leaks into the new encounter.
    if (choice == CHOOSE_SPRING) {
      *route = ROUTE_SPRING;
      room_enter(room, WELLSPRING, ROOM_HEALTH);
    } else if (choice == CHOOSE_TREASURE) {
      *route = ROUTE_TREASURE;
      room_enter(room, TREASURY, room->hp);
    }
    return (RoomEvents){0};
  }
  RoomEvents events = room_step(room, input);
  if (events.won && *route == ROUTE_VAULT) {
    *route = ROUTE_FORK;
    events.won = 0;
  }
  return events;
}
