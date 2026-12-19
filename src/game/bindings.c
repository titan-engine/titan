#include "bindings.h"

#include <stdio.h>
#include <string.h>

// The file format and HUD use exactly the same alphabet and key names.
static const char names[TB_COUNT][10] = {
  [TK_A] = "A","B","C","D","E","F","G","H","I","J","K","L","M",
           "N","O","P","Q","R","S","T","U","V","W","X","Y","Z",
  [TK_0] = "0","1","2","3","4","5","6","7","8","9",
  [TK_KP_0] = "KP0","KP1","KP2","KP3","KP4","KP5","KP6","KP7","KP8","KP9",
  [TK_LEFT] = "LEFT","RIGHT","UP","DOWN","SPACE","ESC","ENTER","KPENTER","TAB",
  [TK_BACKSPACE] = "BACKSPACE","LSHIFT","RSHIFT","LCTRL","RCTRL","LALT","RALT",
  [TB_LEFT] = "LMB","MMB","RMB"
};

const char *binding_label(const Binding *binding) {
  return names[binding->primary];
}

static int code(const char *token) {
  for (int i = 1; i < TB_COUNT; i++)
    if (!strcmp(token, names[i]))
      return i;
  return TK_NONE;
}

static const char space[] = " \t\r";

static char *word(char **cursor) {
  char *start = *cursor + strspn(*cursor, space);
  char *end = start + strcspn(start, space);
  *cursor = end;
  if (*end) {
    *end = 0;
    (*cursor)++;
  }
  return start;
}

static int parse_line(Binding *map, int count, int *lines, char *line, const char *path, int number) {
  line[strcspn(line, "#")] = 0;
  line += strspn(line, space);
  if (!*line)
    return 1;
  char *value = strchr(line, '=');
  if (!value)
    goto syntax;
  *value++ = 0;
  char *action = word(&line);
  if (*word(&line))
    goto syntax;
  int i = 0;
  while (i < count && strcmp(map[i].action, action))
    i++;
  if (i == count || lines[i]) {
    fprintf(stderr, "%s:%d: %s action '%s'\n", path, number, i == count ? "unknown" : "duplicate", action);
    return 0;
  }
  lines[i] = number;
  for (int slot = 0; slot < 2; slot++) {
    char *token = word(&value);
    int key = code(token);
    if (!*token && !slot)
      goto syntax;
    if (*token && (!key || key == TK_Q || key == TK_M)) {
      fprintf(stderr, "%s:%d: unknown or reserved button '%s'\n", path, number, token);
      return 0;
    }
    if (slot)
      map[i].alternate = key;
    else
      map[i].primary = key;
  }
  if (!*word(&value))
    return 1;
syntax:
  fprintf(stderr, "%s:%d: expected action = BUTTON [ALTERNATE]\n", path, number);
  return 0;
}

int bindings_load(Binding *out, const Binding *defaults, int count, const char *path) {
  // At least one unique button per action. Validate the final map, not
  // intermediate overrides: swapping two defaults must work in either order.
  Binding map[TB_COUNT];
  int lines[TB_COUNT] = {0}, owner[TB_COUNT] = {0};
  if (count <= 0 || count > TB_COUNT)
    return 0;
  memcpy(map, defaults, count * sizeof(*map));
  FILE *file = fopen(path, "rb");
  if (!file) {
    perror(path);
    return 0;
  }
  char line[256];
  int length = 0, number = 1;
  for (;;) {
    int c = fgetc(file);
    if (!c || (length == (int)sizeof(line) - 1 && c != '\n' && c != EOF)) {
      fprintf(stderr, "%s:%d: NUL or line longer than 255 bytes\n", path, number);
      fclose(file);
      return 0;
    }
    if (c != '\n' && c != EOF) {
      line[length++] = (char)c;
      continue;
    }
    line[length] = 0;
    if (!parse_line(map, count, lines, line, path, number++)) {
      fclose(file);
      return 0;
    }
    if (c == EOF)
      break;
    length = 0;
  }
  int failed = ferror(file);
  if (fclose(file) || failed) {
    fprintf(stderr, "%s: cannot read bindings\n", path);
    return 0;
  }
  for (int i = 0; i < count; i++) {
    for (int slot = 0; slot < 2; slot++) {
      int key = slot ? map[i].alternate : map[i].primary;
      if (!key)
        continue;
      if (owner[key]) {
        int other = owner[key] - 1;
        fprintf(stderr, "%s:%d: %s bound to both %s and %s\n", path, lines[i] ? lines[i] : lines[other],
                names[key], map[other].action, map[i].action);
        return 0;
      }
      owner[key] = i + 1;
    }
  }
  memcpy(out, map, count * sizeof(*map));
  return 1;
}
