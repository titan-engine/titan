#include "flight.h"
#include "src/random.h"

#include <math.h>

void scavenger_start(Flight *f) {
  // Patrol independently of both the belt shuffle and the particle stream.
  uint32_t rng = f->seed ^ (0x85ebca6bu * f->sector);
  int side = random_below(&rng, 2) ? 1 : -1;
  f->scavenger = (Scavenger){.pos={13, -side*(3 + 3*random_unit(&rng))},
                              .heading=side*2.35f, .hp=2, .side=side, .target=-1, .cargo=-1};
}

// A tractor always wins, even on the last tick of a snare. Stay clear of
// the carrier, ignore fragments and never reserve a core needed for quota.
static int choose_core(const Flight *f) {
  const Scavenger *s = &f->scavenger;
  int available = f->cargo, nearest = -1, committed = -1;
  float best = 0;
  for (int i = 0; i < f->rock_count; i++) {
    const Rock *r = &f->rocks[i];
    if (r->hp < 0 || r->kind == FRAGMENT)
      continue;
    available++;
    Vec2 p = body_pos(&r->body);
    if (r->hp || p.x < CARRIER_FRONT + 1 || tractor_reaches(f, v2_len_sq(v2_sub(p, body_pos(&f->ship)))))
      continue;
    float d2 = v2_len_sq(v2_sub(p, s->pos));
    // Commit once marked, rather than switching as two deposits drift past.
    if (i == s->target)
      committed = i;
    if (nearest < 0 || d2 < best) {
      nearest = i;
      best = d2;
    }
  }
  if (available <= QUOTA)
    return -1;
  return committed >= 0 ? committed : nearest;
}

// The skiff flies over the belt: no ramming, pushing rocks or blocking the bay.
static float fly_to(Scavenger *s, Vec2 goal, float stop, float speed, float dt) {
  Vec2 delta = v2_sub(goal, s->pos);
  float distance = v2_len(delta);
  if (distance > 0) {
    float turn = remainderf(atan2f(delta.y, delta.x) - s->heading, TITAN_TAU);
    s->heading += clampf(turn, -7*dt, 7*dt);
    float move = clampf(distance - stop, 0, speed * dt);
    s->pos = v2_add_scaled(s->pos, delta, move / distance);
    s->pos.x = clampf(s->pos.x, -FIELD_X+1, FIELD_X-1);
    s->pos.y = clampf(s->pos.y, -FIELD_Y+1, FIELD_Y-1);
  }
  return distance;
}

void scavenger_update(Flight *f, FlightEvents *events, float dt) {
  Scavenger *s = &f->scavenger;
  for (int i = 0; i < SHOTS; i++) {
    Particle *p = &f->shots[i];
    if (p->life <= 0 || !v2_in_circle(v2(p->x, p->y), s->pos, 0.8f))
      continue;
    p->life = 0;
    events->scavenger_hit = 1;
    s->hp--;
    s->stun = 3.5f;
    s->target = -1;
    s->lock = 0;
    if (s->cargo >= 0) {
      // Restore the original slot, including mineral grade. No new drops,
      // score or pickups until the player actually tractors this core.
      Rock *r = &f->rocks[s->cargo];
      r->hp = 0;
      float x = s->pos.x + (s->pos.x > f->ship.x ? -1.3f : 1.3f);
      r->body = (Body2D){clampf(x, -FIELD_X+0.26f, FIELD_X-0.26f), s->pos.y, 0, 0, 0.26f};
      events->dropped = UINT64_C(1) << s->cargo;
      s->cargo = -1;
    }
    return;
  }
  if (s->stun > 0) {
    s->stun = fmaxf(0, s->stun - dt);
    return;
  }
  int target = s->cargo < 0 ? choose_core(f) : -1;
  if (target != s->target) {
    s->target = target;
    s->lock = 0;
  }
  if (target < 0) {
    // Flee to the far lane with the prize, but never leave the playable field.
    int loaded = s->cargo >= 0;
    Vec2 goal = v2(loaded ? 12 : 6, s->side*5.8f);
    if (fly_to(s, goal, 0, loaded ? 3.5f : 2, dt) < 0.2f)
      s->side = -s->side;
    return;
  }
  Rock *r = &f->rocks[target];
  if (fly_to(s, body_pos(&r->body), 1.45f, 4.8f, dt) > 2) {
    s->lock = 0;
    return;
  }
  if (!s->lock)
    events->snared = UINT64_C(1) << target;
  s->lock += dt;
  if (s->lock >= SNARE_TIME) {
    events->stolen = UINT64_C(1) << target;
    r->hp = -1;
    s->cargo = target;
    s->target = -1;
    s->lock = 0;
  }
}
