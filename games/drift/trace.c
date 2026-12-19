#include "flight.h"

#include <inttypes.h>
#include <limits.h>

_Static_assert(ROCK_SLOTS <= sizeof(uint64_t) * CHAR_BIT, "FlightEvents masks too small");

// One JSON line per consumed input, including idle, paused and restart steps.
// Nine significant digits round-trip a float; no raw C layouts go on disk.
void flight_record(GameTrace *trace, const GameInput *input, const Flight *f, FlightEvents events) {
  // TinyCC 0.9.27 on ARM64 misrelocates static string pointers in shared
  // libraries. Store both phase and wall labels inline instead.
  static const char phases[][sizeof("recovered")] = {"ready", "flying", "paused", "lost", "recovered"};
  static const char kinds[][sizeof("fragment")] = {"stone", "large", "rich", "fragment"};
  static const char contracts[][sizeof("every_core")] = {"none", "express", "intact", "every_core"};
  FILE *out = trace->file;
  fprintf(out, "{\"tick\":%" PRIu64 ",\"input\":{\"turn\":%d,\"thrust\":%d,\"brake\":%d,\"fire\":%d,"
               "\"pause\":%d,\"restart\":%d,\"focus_lost\":%d",
          trace->tick, input->turn, input->thrust, input->brake, input->fire,
          input->pause, input->restart, input->focus_lost);
  if (f->seed) {
    fprintf(out, ",\"new_run\":%d,\"advance\":%d,\"upgrade\":%d,\"contract\":%d},\"seed\":%" PRIu32 ",\"sector\":%d,"
                 "\"upgrades\":%u,\"selected\":%d,",
            input->new_run, input->advance, input->upgrade, input->contract,
            f->seed, f->sector, f->upgrades, f->selected);
    fprintf(out, "\"contract\":{\"kind\":\"%s\",\"accepted\":%s,\"bonus\":%d,\"target\":%d,\"progress\":%d},",
            contracts[f->contract], f->accepted ? "true" : "false", contract_bonus(f),
            f->contract == EXPRESS ? EXPRESS_LIMIT : f->contract == INTACT ? hull_capacity(f) : f->core_count,
            f->contract == EXPRESS ? f->express_ticks : f->contract == INTACT ? f->hull : f->cargo);
    fprintf(out, "\"dock\":{\"x\":%.9g,\"radius\":%.9g,\"speed_limit\":%.9g,\"open\":%s},"
                 "\"haul\":%d,\"bank\":%d,", DOCK_X, DOCK_RADIUS, DOCK_SPEED,
            f->cargo >= QUOTA ? "true" : "false", flight_haul(f), flight_score(f));
  } else
    fputs("},", out);
  fprintf(out, "\"phase\":\"%s\",\"x\":%.9g,\"y\":%.9g,\"vx\":%.9g,\"vy\":%.9g,\"heading\":%.9g,"
               "\"yaw_rate\":%.9g,\"thrust\":%.9g,\"shield\":%.9g,\"hull\":%d,\"cargo\":%d,"
               "\"field\":[%.9g,%.9g],\"radius\":%.9g,\"rocks\":[",
          phases[f->phase], f->ship.x, f->ship.y, f->ship.vx, f->ship.vy, f->heading,
          f->yaw_rate, f->thrust, f->shield, f->hull, f->cargo, FIELD_X, FIELD_Y, f->ship.radius);
  for (int i = 0; i < f->rock_count; i++) {
    const Rock *rock = &f->rocks[i];
    fprintf(out, "%s[%.9g,%.9g,%.9g,%d", i ? "," : "", rock->body.x, rock->body.y,
            rock->body.radius, rock->hp);
    if (rock->kind != STONE)
      fprintf(out, ",\"%s\"", kinds[rock->kind]);
    if (rock->kind == FRAGMENT && rock->grace > 0)
      fprintf(out, ",%.9g", rock->grace);
    fputc(']', out);
  }
  fputs("],\"events\":[", out);
  const char *sep = "";
  if (events.purchased) {
    fprintf(out, "{\"kind\":\"upgrade\",\"id\":%d,\"cost\":%d,\"bank\":%d}",
            events.purchased, upgrade_price(events.purchased), flight_score(f));
    sep = ",";
  }
  if (events.ignited) {
    fprintf(out, "%s{\"kind\":\"ignition\"}", sep);
    sep = ",";
  }
  if (events.fired) {
    fprintf(out, "%s{\"kind\":\"fire\"}", sep);
    sep = ",";
  }
  static const struct { int bit; char name[sizeof("bottom")]; } walls[] = {
    {WALL_LEFT, "left"}, {WALL_RIGHT, "right"}, {WALL_BOTTOM, "bottom"}, {WALL_TOP, "top"}
  };
  for (int i = 0; i < 4; i++) {
    if (events.walls & walls[i].bit) {
      fprintf(out, "%s{\"kind\":\"bounce\",\"wall\":\"%s\"}", sep, walls[i].name);
      sep = ",";
    }
  }
  for (int i = 0; i < f->rock_count; i++) {
    uint64_t bit = UINT64_C(1) << i;
    enum RockKind kind = f->rocks[i].kind;
    if ((events.hits | events.destroyed) & bit) {
      fprintf(out, "%s{\"kind\":\"%s\",\"rock\":%d}", sep,
              events.destroyed & bit ? "destroyed" : "hit", i);
      if ((events.destroyed & bit) && fragment_count(kind))
        fprintf(out, ",{\"kind\":\"fracture\",\"rock\":%d,\"pieces\":%d}", i, fragment_count(kind));
      sep = ",";
    }
    if ((events.collisions | events.pickups) & bit) {
      fprintf(out, "%s{\"kind\":\"%s\",\"rock\":%d}", sep,
              events.pickups & bit ? "pickup" : "collision", i);
      if ((events.pickups & bit) && kind == RICH)
        fprintf(out, ",{\"kind\":\"mineral_bonus\",\"rock\":%d,\"points\":%d}", i, RICH_BONUS);
      sep = ",";
    }
    if (events.damage & bit)
      fprintf(out, ",{\"kind\":\"hull_loss\",\"rock\":%d,\"from\":%d,\"to\":%d}", i, f->hull + 1, f->hull);
  }
  if (events.bay_opened) {
    fprintf(out, "%s{\"kind\":\"bay_opened\"}", sep);
    sep = ",";
  }
  if (events.too_fast)
    fprintf(out, "%s{\"kind\":\"too_fast\",\"speed\":%.9g}", sep, events.approach_speed);
  else if (events.docked) {
    int bonus = contract_bonus(f);
    if (bonus) {
      fprintf(out, "%s{\"kind\":\"contract_bonus\",\"contract\":\"%s\",\"points\":%d}",
              sep, contracts[f->contract], bonus);
      sep = ",";
    }
    fprintf(out, "%s{\"kind\":\"docked\",\"speed\":%.9g,\"points\":%d,\"bank\":%d}",
            sep, events.approach_speed, flight_haul(f) + bonus, flight_score(f));
  }
  fputs("]}\n", out);
}
