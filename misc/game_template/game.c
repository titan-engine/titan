#include "game.h"
#include "src/draw.h"

static const Vec2 sparks[SPARKS] = {
  {120, 0}, {-220, 80}, {210, 100}, {-140, -90}, {60, -100},
};

const char *game_title(void) {
  return "@TITLE@";
}

Game *game_create(const TitanAllocator *allocator, uint32_t seed) {
  (void)seed;
  Game *game = allocator->allocate(sizeof(*game));
  if (game)
    *game = (Game){0};
  return game;
}

void game_destroy(Game *game, const TitanAllocator *allocator) {
  allocator->release(game);
}

// The headless counter is independent of play.
uint64_t game_tick(Game *game, uint64_t step) {
  game->ticks += step;
  return game->ticks;
}

void game_update_live(Game *game, const TitanInput *input, float dt, AudioMixer *audio, GameTrace *trace) {
  (void)trace;
  const TitanButton *keys = input->keys;
  if (keys[TK_R].pressed)
    *game = (Game){.ticks = game->ticks};
  if (game->score == SPARKS)
    return;

  Vec2 move = v2(keys[TK_RIGHT].held - keys[TK_LEFT].held, keys[TK_UP].held - keys[TK_DOWN].held);
  Vec2 p = v2_add_scaled(game->player, move, 180 * dt / fmaxf(1, v2_len(move)));
  game->player = v2(clampf(p.x, -280, 280), clampf(p.y, -130, 130));
  for (int i = 0; i < SPARKS; i++) {
    if (!game->collected[i] && v2_in_circle(game->player, sparks[i], 20)) {
      game->collected[i] = 1;
      game->score++;
      if (audio)
        audio_play(audio, &(AudioTone){440, 660 + 110*game->score, 0.18f, .gain=0.15f});
    }
  }
}

static void draw_spark(float x, float y) {
  draw_glow(x, y, 42, 0xff8833, 0.45f);
  glBegin(GL_QUADS);
  draw_tint(0xffb536, 1);
  draw_diamond_quad(x, y, 13, 5);
  draw_diamond_quad(x, y, 5, 15);
  draw_tint(0xfff9ad, 1);
  draw_diamond_quad(x, y, 5, 7);
  glEnd();
}

GameCursor game_draw(const Game *game, int width, int height, const Vec2 *pointer) {
  (void)pointer;
  if (!draw_ortho(width, height, 640, 400, -1, 1))
    return CURSOR_SYSTEM;
  glClearColor(0.04f, 0.05f, 0.12f, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

  draw_tint(0x47457e, 1);
  draw_rect(-298, -148, 596, 296);
  draw_tint(0x181838, 1);
  draw_rect(-296, -146, 592, 292);
  draw_tint(0x393563, 1);
  glBegin(GL_QUADS);
  for (int x = -270; x <= 270; x += 30)
    for (int y = -120; y <= 120; y += 30)
      draw_quad(x-1, y-1, 2, 2);
  glEnd();

  for (int i = 0; i < SPARKS; i++)
    if (!game->collected[i])
      draw_spark(sparks[i].x, sparks[i].y);

  Vec2 p = game->player;
  draw_glow(p.x, p.y, 48, 0x26dfdb, 0.45f);
  draw_tint(0x66ffde, 1);
  draw_rect(p.x-12, p.y-10, 24, 20);
  draw_rect(p.x-8, p.y+10, 16, 3);
  draw_tint(0x101329, 1);
  draw_rect(p.x-7, p.y-3, 4, 8);
  draw_rect(p.x+3, p.y-3, 4, 8);

  char score[32];
  snprintf(score, sizeof(score), "SPARKS %d/%d", game->score, SPARKS);
  float size = fminf(3, 430 / draw_text_width(1, game_title()));
  draw_text(-296, 184, size, 0x66ffde, game_title());
  draw_text(158, 181, 2, 0xffd06a, score);
  draw_text_centered(0, -166, 2, 0xdad7ff, game->score == SPARKS ?
                     "ALL SPARKS FOUND   R TO REPLAY" : "ARROWS MOVE   R RESET   Q QUIT");
  return CURSOR_SYSTEM;
}

// Recording and replay are opt-in.
int game_trace_format(const Game *game, uint32_t *seed) {
  (void)game;
  (void)seed;
  return 0;
}

int game_replay_step(Game *game, const char *line, float dt, GameTrace *trace) {
  (void)game;
  (void)line;
  (void)dt;
  (void)trace;
  return 0;
}
