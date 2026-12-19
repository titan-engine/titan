#define _POSIX_C_SOURCE 200809L
#include "flight.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

// Each column is independent: a fast clear need not beat the high score.
static unsigned merge(RunResult *best, RunResult run) {
  if (!best->ticks) {
    *best = run;
    return BEST_ACCURACY | BEST_DAMAGE | BEST_TIME | BEST_SALVAGE | BEST_SCORE;
  }
  unsigned changed = 0;
  if (run.accuracy > best->accuracy) {
    best->accuracy = run.accuracy;
    changed |= BEST_ACCURACY;
  }
  if (run.damage < best->damage) {
    best->damage = run.damage;
    changed |= BEST_DAMAGE;
  }
  if (run.salvage > best->salvage) {
    best->salvage = run.salvage;
    changed |= BEST_SALVAGE;
  }
  if (run.score > best->score) {
    best->score = run.score;
    changed |= BEST_SCORE;
  }
  if (run.ticks < best->ticks) {
    best->ticks = run.ticks;
    changed |= BEST_TIME;
  }
  return changed;
}

static int records_path(char path[PATH_MAX]) {
  const char *root = getenv("XDG_STATE_HOME");
  const char *suffix = "";
  if (!root || root[0] != '/') {
    root = getenv("HOME");
    if (!root || root[0] != '/')
      return 0;
#ifdef __APPLE__
    suffix = "/Library/Application Support";
#else
    suffix = "/.local/state";
#endif
  }
  int n = snprintf(path, PATH_MAX, "%s%s/titan/drift-v1.txt", root, suffix);
  return n > 0 && n < PATH_MAX;
}

// A missing file is normal. Do not overwrite an unreadable or malformed one.
static int load(const char *path, RunResult *result) {
  int fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
  if (fd < 0)
    return errno == ENOENT;
  char text[80];
  struct stat st;
  int valid = !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0 &&
              st.st_size < (off_t)sizeof(text) && read(fd, text, sizeof(text)) == st.st_size;
  close(fd);
  if (!valid)
    return 0;
  text[st.st_size] = 0;
  char *p = text;
  unsigned *fields[] = {&result->accuracy, &result->damage, &result->ticks, &result->salvage, &result->score};
  for (int i = 0; i < 5; i++) {
    if (*p < '0' || *p > '9')
      return 0;
    errno = 0;
    unsigned long value = strtoul(p, &p, 10);
    if (errno || value > UINT_MAX || *p++ != (i == 4 ? '\n' : ' '))
      return 0;
    *fields[i] = (unsigned)value;
  }
  return p == text + st.st_size && result->ticks && result->accuracy <= 1000 &&
         result->damage <= SECTORS * HULL && result->salvage <= 1000 &&
         result->score <= SECTORS * ROCKS * (EXTRA_POINTS + RICH_BONUS);
}

static int save(const char *path, RunResult r) {
  char temp[PATH_MAX];
  int n = snprintf(temp, sizeof(temp), "%s.XXXXXX", path);
  if (n < 0 || n >= PATH_MAX)
    return 0;
  for (char *p = temp+1; *p; p++) {
    if (*p != '/')
      continue;
    *p = 0;
    if (mkdir(temp, 0700) && errno != EEXIST)
      return 0;
    *p = '/';
  }
  int fd = mkstemp(temp);
  if (fd < 0)
    return 0;
  char text[80];
  n = snprintf(text, sizeof(text), "%u %u %u %u %u\n", r.accuracy, r.damage, r.ticks, r.salvage, r.score);
  int ok = n > 0 && n < (int)sizeof(text) && write(fd, text, n) == n;
  if (close(fd) || !ok || rename(temp, path)) {
    unlink(temp);
    return 0;
  }
  return 1;
}

void flight_records(Records *records, const Flight *f) {
  char path[PATH_MAX];
  RunResult disk = {0};
  int usable = records_path(path) && load(path, &disk);
  if (usable && disk.ticks)
    merge(&records->best, disk);
  records->improved = 0;
  if (f->phase == RECOVERED && f->sector == SECTORS) {
    records->improved = merge(&records->best, flight_result(f));
    if (records->improved || records->unsaved)
      records->unsaved = !usable || !save(path, records->best);
  }
}
