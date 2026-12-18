#include "flight.h"

#include <inttypes.h>
#include <limits.h>

_Static_assert(ROCKS <= sizeof(unsigned) * CHAR_BIT, "FlightEvents masks too small");

// One JSON line per consumed input, including idle, paused and restart steps.
// Nine significant digits round-trip a float; no raw C layouts go on disk.
void flight_record(GameTrace *trace, const GameInput *input, const Flight *f, FlightEvents events) {
  // TinyCC 0.9.27 on ARM64 misrelocates static string pointers in shared
  // libraries. Store both phase and wall labels inline instead.
  static const char phases[][sizeof("recovered")] = {"ready", "flying", "paused", "lost", "recovered"};
  FILE *out = trace->file;
  fprintf(out, "{\"tick\":%" PRIu64 ",\"input\":{\"turn\":%d,\"thrust\":%d,\"brake\":%d,\"fire\":%d,"
               "\"pause\":%d,\"restart\":%d,\"focus_lost\":%d",
          ++trace->tick, input->turn, input->thrust, input->brake, input->fire,
          input->pause, input->restart, input->focus_lost);
  if (f->seed) {
    fprintf(out, ",\"new_run\":%d,\"advance\":%d},\"seed\":%" PRIu32 ",\"sector\":%d,",
            input->new_run, input->advance, f->seed, f->sector);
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
    fprintf(out, "%s[%.9g,%.9g,%.9g,%d]", i ? "," : "", rock->body.x, rock->body.y,
            rock->body.radius, rock->hp);
  }
  fputs("],\"events\":[", out);
  const char *sep = "";
  if (events.ignited) {
    fputs("{\"kind\":\"ignition\"}", out);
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
    unsigned bit = 1u << i;
    if ((events.hits | events.destroyed) & bit) {
      fprintf(out, "%s{\"kind\":\"%s\",\"rock\":%d}", sep,
              events.destroyed & bit ? "destroyed" : "hit", i);
      sep = ",";
    }
    if ((events.collisions | events.pickups) & bit) {
      fprintf(out, "%s{\"kind\":\"%s\",\"rock\":%d}", sep,
              events.pickups & bit ? "pickup" : "collision", i);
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
  else if (events.docked)
    fprintf(out, "%s{\"kind\":\"docked\",\"speed\":%.9g,\"points\":%d,\"bank\":%d}",
            sep, events.approach_speed, flight_haul(f), flight_score(f));
  fputs("]}\n", out);
}
