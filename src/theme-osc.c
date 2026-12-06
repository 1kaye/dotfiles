#include "desktop_common.h"

/* Emit terminal OSC palette escape sequences for the given theme colors.toml. */

typedef struct {
  char key[64];
  char val[64];
} ColorKV;

static const char *lookup_color(const ColorKV *kvs, int count,
                                const char *key) {
  for (int i = 0; i < count; i++) {
    if (strcmp(kvs[i].key, key) == 0) return kvs[i].val;
  }
  return NULL;
}

static void emit_osc(const ColorKV *kvs, int count, int code, const char *key) {
  const char *v = lookup_color(kvs, count, key);
  if (v && v[0]) printf("\033]%d;%s\007", code, v);
}

int main(int argc, char **argv) {
  char default_path[PATH_MAX];
  path_join(default_path, sizeof(default_path), get_home(),
            ".local/state/desktop/current/theme/colors.toml");
  const char *theme = (argc >= 2 && argv[1][0]) ? argv[1] : default_path;

  if (!file_exists_regular(theme)) return 0;

  char *cargv[] = {"theme-color", "--file", (char *)theme, "--all", NULL};
  char *out = NULL;
  if (run_cmd_alloc(cargv, 3000, true, &out) != 0 || !out) {
    free(out);
    return 0;
  }

  ColorKV kvs[64];
  int count = 0;
  char *sp = NULL;
  for (char *line = strtok_r(out, "\n", &sp); line && count < 64;
       line = strtok_r(NULL, "\n", &sp)) {
    char *tab = strchr(line, '\t');
    if (!tab) continue;
    *tab = '\0';
    snprintf(kvs[count].key, sizeof(kvs[count].key), "%s", line);
    snprintf(kvs[count].val, sizeof(kvs[count].val), "%s", tab + 1);
    count++;
  }
  free(out);

  emit_osc(kvs, count, 10, "foreground");
  emit_osc(kvs, count, 11, "background");
  emit_osc(kvs, count, 12, "cursor");
  emit_osc(kvs, count, 17, "selection_background");
  emit_osc(kvs, count, 19, "selection_foreground");

  for (int i = 0; i <= 15; i++) {
    char k[16];
    snprintf(k, sizeof(k), "color%d", i);
    const char *v = lookup_color(kvs, count, k);
    if (v && v[0]) printf("\033]4;%d;%s\007", i, v);
  }
  return 0;
}
