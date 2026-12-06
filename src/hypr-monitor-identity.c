#include "desktop_common.h"

/*
 * Print the physical monitor identity behind a connector name:
 * 1. Field 3 of the first matching line ($2 == output) in
 *    $XDG_STATE_HOME/desktop/monitors/workspaces
 * 2. Else .description from Hyprland `j/monitors all`
 * 3. Else the connector name itself
 * Tabs and newlines in the identity are replaced with spaces.
 */

static void sanitize_identity(char *s) {
  for (char *p = s; *p; p++) {
    if (*p == '\t' || *p == '\n') *p = ' ';
  }
}

static bool lookup_from_workspaces(const char *output, char *out,
                                   size_t out_sz) {
  char state_home[PATH_MAX];
  char ws_path[PATH_MAX];
  get_state_home(state_home, sizeof(state_home));
  if (!path_join(ws_path, sizeof(ws_path), state_home,
                 "desktop/monitors/workspaces")) {
    return false;
  }

  FILE *fp = fopen(ws_path, "r");
  if (!fp) return false;

  char line[4096];
  bool found = false;
  while (fgets(line, sizeof(line), fp) != NULL) {
    size_t len = strlen(line);
    while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
      line[--len] = '\0';
    }
    char *t1 = strchr(line, '\t');
    if (!t1) continue;
    char *f2 = t1 + 1;
    char *t2 = strchr(f2, '\t');
    size_t f2_len = t2 ? (size_t)(t2 - f2) : strlen(f2);
    if (f2_len == strlen(output) && memcmp(f2, output, f2_len) == 0) {
      if (t2) {
        char *f3 = t2 + 1;
        char *t3 = strchr(f3, '\t');
        size_t f3_len = t3 ? (size_t)(t3 - f3) : strlen(f3);
        if (f3_len > 0) {
          if (f3_len >= out_sz) f3_len = out_sz - 1;
          memcpy(out, f3, f3_len);
          out[f3_len] = '\0';
          found = true;
        }
      }
      break;
    }
  }

  fclose(fp);
  return found;
}

static bool lookup_from_hyprland(const char *output, char *out, size_t out_sz) {
  char *raw = hypr_ipc_query("j/monitors all");
  if (!raw) return false;

  bool found = false;
  const char *p = json_skip_ws(raw);
  if (*p == '[') {
    const char *cur = p + 1;
    const char *es = NULL, *ee = NULL;
    while (json_array_next(&cur, &es, &ee)) {
      char name[128] = "";
      if (json_obj_get_str(es, "name", name, sizeof(name)) &&
          strcmp(name, output) == 0) {
        if (json_obj_get_str(es, "description", out, out_sz) && out[0]) {
          found = true;
        }
        break;
      }
    }
  }

  free(raw);
  return found;
}

int main(int argc, char **argv) {
  if (argc < 2 || !argv[1][0]) {
    fprintf(stderr, "Usage: hypr-monitor-identity OUTPUT\n");
    return 1;
  }

  const char *output = argv[1];
  char identity[512] = "";

  if (!lookup_from_workspaces(output, identity, sizeof(identity)) ||
      !identity[0]) {
    if (!lookup_from_hyprland(output, identity, sizeof(identity)) ||
        !identity[0]) {
      snprintf(identity, sizeof(identity), "%s", output);
    }
  }

  sanitize_identity(identity);
  printf("%s\n", identity);
  return 0;
}
