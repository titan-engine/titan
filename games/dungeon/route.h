#ifndef TITAN_DUNGEON_ROUTE_H
#define TITAN_DUNGEON_ROUTE_H

#include "room.h"

// A room ends at its north gate. Only the route decides what follows it.
enum Route { ROUTE_CLASSIC, ROUTE_VAULT, ROUTE_FORK, ROUTE_SPRING, ROUTE_TREASURE };
enum RouteChoice { CHOOSE_NONE, CHOOSE_SPRING, CHOOSE_TREASURE };

RoomEvents route_step(enum Route *route, Room *room, const RoomInput *input, enum RouteChoice choice);
int route_reward(enum Route route);

#endif
