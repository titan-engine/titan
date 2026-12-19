#include "game.h"

#ifndef NDEBUG
#include "presentation.h"
#include "src/viewport.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#define ROOM_FILE "ember-vault.room"

const char *editor_name(int slot) {
  static const char *const names[] = {
    "SPAWN", "HOUND 1", "HOUND 2", "HOUND 3", "HOUND 4", "SENTRY 1", "SENTRY 2", "PILLAR 1", "PILLAR 2",
  };
  _Static_assert(sizeof(names)/sizeof(*names) == EDIT_SLOTS, "name each layout slot");
  return names[slot];
}

Vec2 editor_position(const RoomLayout *layout, int slot) {
  if (!slot) return layout->player;
  if (slot < EDIT_PILLAR) return layout->enemies[slot-1];
  return layout->pillars[slot-EDIT_PILLAR];
}

static float radius(int slot) {
  if (!slot) return ROOM_PLAYER_RADIUS;
  return slot < EDIT_PILLAR ? ROOM_ENEMY_RADIUS : ROOM_PILLAR_RADIUS;
}

// Keep a hound-width lane around cover. The simulation resolves one contact
// at a time; a narrower gap could push actors through a wall or another pillar.
const char *editor_validate(const RoomLayout *layout, unsigned *invalid) {
  const float lane = 2 * ROOM_ENEMY_RADIUS;
  for (int i = 0; i < EDIT_SLOTS; i++) {
    Vec2 p = editor_position(layout, i);
    float inset = radius(i) + (i >= EDIT_PILLAR ? lane : 0);
    *invalid = 1u << i;
    if (!(fabsf(p.x) <= ROOM_X - inset && fabsf(p.y) <= ROOM_Y - inset))
      return i >= EDIT_PILLAR ? "KEEP CLEAR OF WALL" : "OUTSIDE ROOM";
    if (i >= EDIT_PILLAR && fabsf(p.x) < ROOM_DOOR_X + inset && p.y > ROOM_Y - inset - 1)
      return "KEEP GATE CLEAR";
    for (int j = 0; j < i; j++) {
      float gap = j >= EDIT_PILLAR ? lane : 0;
      if (v2_in_circle(p, editor_position(layout, j), radius(i) + radius(j) + gap)) {
        *invalid |= 1u << j;
        return gap ? "SEPARATE PILLARS" : "OVERLAP";
      }
    }
  }
  *invalid = 0;
  return NULL;
}

static int save(const RoomLayout *layout) {
  FILE *out = fopen(ROOM_FILE ".tmp", "wx");
  if (!out) return 0;
  fputs("EMBER VAULT 1\n", out);
  for (int i = 0; i < EDIT_SLOTS; i++) {
    Vec2 p = editor_position(layout, i);
    fprintf(out, "%s %.9g %.9g\n", editor_name(i), p.x, p.y);
  }
  int failed = ferror(out);
  if (fclose(out) || failed || rename(ROOM_FILE ".tmp", ROOM_FILE)) {
    remove(ROOM_FILE ".tmp");
    return 0;
  }
  return 1;
}

static void place(RoomLayout *layout, int slot, Vec2 p) {
  if (!slot) layout->player = p;
  else if (slot < EDIT_PILLAR) layout->enemies[slot-1] = p;
  else layout->pillars[slot-EDIT_PILLAR] = p;
}

static int load(RoomLayout *draft) {
  FILE *in = fopen(ROOM_FILE, "r");
  if (!in) return 0;
  char text[1024];
  size_t n = fread(text, 1, sizeof(text), in);
  int complete = feof(in) && !ferror(in);
  fclose(in);
  if (!complete || n == sizeof(text) || memchr(text, 0, n)) return 0;
  text[n] = 0;
  const char header[] = "EMBER VAULT 1\n";
  if (strncmp(text, header, sizeof(header)-1)) return 0;
  char *s = text + sizeof(header)-1;
  RoomLayout candidate = {0};
  for (int i = 0; i < EDIT_SLOTS; i++) {
    const char *name = editor_name(i);
    size_t len = strlen(name);
    if (strncmp(s, name, len) || s[len] != ' ') return 0;
    s += len+1;
    errno = 0;
    char *end;
    float x = strtof(s, &end);
    if (end == s || *end != ' ' || errno) return 0;
    s = end+1;
    float y = strtof(s, &end);
    if (end == s || *end != '\n' || errno) return 0;
    s = end+1;
    place(&candidate, i, v2(x, y));
  }
  unsigned invalid;
  if (*s || editor_validate(&candidate, &invalid)) return 0;
  *draft = candidate;
  return 1;
}

static int pressed(const TitanInput *input, int key) {
  for (int i = 0; i < input->symbol_count; i++)
    if (input->symbols[i] == key) return 1;
  return 0;
}

static void edit(RoomEditor *e, const TitanInput *input) {
  if (pressed(input, TK_R) || pressed(input, TK_S) || pressed(input, TK_L)) {
    e->dragging = 0;
    unsigned invalid;
    if (pressed(input, TK_R)) {
      e->draft = room_default;
      e->status = EDIT_RESET;
    } else if (pressed(input, TK_L)) {
      e->status = load(&e->draft) ? EDIT_LOADED : EDIT_LOAD_FAILED;
    } else if (!editor_validate(&e->draft, &invalid)) {
      e->status = save(&e->draft) ? EDIT_SAVED : EDIT_SAVE_FAILED;
    }
    return;
  }
  if (pressed(input, TK_TAB)) {
    e->selected = (e->selected + 1) % EDIT_SLOTS;
    e->dragging = 0;
  }
  const TitanButton *left = &input->mouse[MOUSE_LEFT];
  Vec2 cursor = viewport_world(input->width, input->height, DUNGEON_VIEW_WIDTH, DUNGEON_VIEW_HEIGHT,
                               v2(input->mouse_x, input->mouse_y));
  if (input->mouse_inside && left->pressed) {
    // Prefer the selection on ties so a stacked object can be dragged back out.
    float best = ROOM_X;
    int selected = e->selected;
    for (int i = 0; i < EDIT_SLOTS; i++) {
      Vec2 delta = v2_sub(editor_position(&e->draft, i), cursor);
      float dist = v2_len(delta);
      if ((dist < best || (dist == best && i == selected)) && dist <= radius(i) + 0.25f) {
        e->selected = i;
        e->dragging = 1;
        e->offset = delta;
        best = dist;
      }
    }
  }
  Vec2 old = editor_position(&e->draft, e->selected), pos = old;
  int dx = pressed(input, TK_RIGHT) - pressed(input, TK_LEFT);
  int dy = pressed(input, TK_UP) - pressed(input, TK_DOWN);
  if (input->mouse_inside && e->dragging) {
    Vec2 target = v2_add_scaled(cursor, e->offset, 1);
    pos = v2(floorf(target.x*2+0.5f)/2, floorf(target.y*2+0.5f)/2);
  } else if (dx || dy) {
    pos = v2_add_scaled(pos, v2(dx, dy), 0.5f);
  }
  if (!left->held || !input->mouse_inside) e->dragging = 0;
  if (old.x != pos.x || old.y != pos.y) {
    place(&e->draft, e->selected, v2(clampf(pos.x, -ROOM_X, ROOM_X), clampf(pos.y, -ROOM_Y, ROOM_Y)));
    e->status = EDIT_VALID;
  }
}

// Consume editor ticks before mapping gameplay controls. Only the draft and
// the suspended room survive a test; combat never writes back into the draft.
int editor_update(Game *game, const TitanInput *input, AudioMixer *audio) {
  RoomEditor *e = &game->editor;
  if (input->focus_lost) {
    e->dragging = 0;
    return e->mode == EDIT_LAYOUT;
  }
  int toggle = pressed(input, TK_SYMBOL_F3);
  unsigned invalid;
  if (e->mode == EDIT_LAYOUT) {
    if (toggle || pressed(input, TK_ESCAPE)) {
      game->room = e->suspended;
      game->paused = e->was_paused;
      e->mode = EDIT_OFF;
    } else {
      edit(e, input);
      room_start_layout(&game->room, e->draft);
      if (!(pressed(input, TK_ENTER) || pressed(input, TK_KP_ENTER)) || editor_validate(&e->draft, &invalid))
        return 1;
      e->mode = EDIT_TEST;
    }
  } else if (toggle) {
    if (e->mode == EDIT_OFF) {
      e->suspended = game->room;
      e->was_paused = game->paused;
    }
    game->paused = 0;
    e->mode = EDIT_LAYOUT;
    e->status = EDIT_VALID;
    room_start_layout(&game->room, e->draft);
  } else {
    return 0;
  }
  e->dragging = 0;
  game->wait_for_release = input->mouse[MOUSE_LEFT].held;
  if (audio) audio_reset(audio);
  return 1;
}
#endif
