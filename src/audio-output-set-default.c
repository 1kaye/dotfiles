#include "desktop_common.h"

/*
 * Set the default audio output node (PipeWire + PulseAudio compat) and move
 * real application sink-inputs (those with application.name != "EasyEffects")
 * to the new sink.
 */

#define MAX_STREAMS 256

static void extract_token(const char *s, char *out, size_t out_sz) {
  while (*s == ' ' || *s == '\t') s++;
  size_t i = 0;
  while (s[i] && s[i] != ' ' && s[i] != '\t' && s[i] != '\r' && s[i] != '\n' &&
         i + 1 < out_sz) {
    out[i] = s[i];
    i++;
  }
  out[i] = '\0';
}

/* Match awk's sub(/.*application\.name = "/, "", app); sub(/"$/, "", app) */
static void extract_prop_value(const char *line, const char *key_eq, char *out,
                               size_t out_sz) {
  char pattern[128];
  snprintf(pattern, sizeof(pattern), "%s\"", key_eq);
  size_t plen = strlen(pattern);
  const char *last = NULL;
  const char *cur = line;
  while ((cur = strstr(cur, pattern)) != NULL) {
    last = cur;
    cur += 1;
  }
  const char *val = last ? (last + plen) : line;
  snprintf(out, out_sz, "%s", val);
  size_t len = strlen(out);
  if (len > 0 && out[len - 1] == '"') out[len - 1] = '\0';
}

int main(int argc, char **argv) {
  if (argc < 3 || !argv[1][0] || !argv[2][0]) {
    fprintf(stderr, "Usage: audio-output-set-default <node-id> <sink-name>\n");
    return 1;
  }

  const char *node_id = argv[1];
  const char *sink_name = argv[2];

  setenv("LC_ALL", "C", 1);

  char *wp_argv[] = {"wpctl", "set-default", (char *)node_id, NULL};
  run_cmd_capture(wp_argv, 2000, NULL, 0);

  char *pa_argv[] = {"pactl", "set-default-sink", (char *)sink_name, NULL};
  run_cmd_capture(pa_argv, 2000, NULL, 0);

  char *list_argv[] = {"pactl", "list", "sink-inputs", NULL};
  char *out = NULL;
  run_cmd_alloc(list_argv, 2000, true, &out);
  if (!out) return 0;

  char move_ids[MAX_STREAMS][64];
  int move_count = 0;

  char cur_id[64] = "";

  char *p = out;
  while (*p) {
    char *nl = strchr(p, '\n');
    if (nl) *nl = '\0';
    size_t len = strlen(p);
    if (len > 0 && p[len - 1] == '\r') p[--len] = '\0';

    if (strncmp(p, "Sink Input #", 12) == 0) {
      extract_token(p + 12, cur_id, sizeof(cur_id));
    } else if (strstr(p, "application.name = ") != NULL) {
      char app[256];
      extract_prop_value(p, "application.name = ", app, sizeof(app));
      if (strcmp(app, "EasyEffects") != 0 && cur_id[0] &&
          move_count < MAX_STREAMS) {
        snprintf(move_ids[move_count++], sizeof(move_ids[0]), "%s", cur_id);
      }
    }

    if (!nl) break;
    p = nl + 1;
  }
  free(out);

  for (int i = 0; i < move_count; i++) {
    char *mv_argv[] = {"pactl", "move-sink-input", move_ids[i],
                       (char *)sink_name, NULL};
    run_cmd_capture(mv_argv, 2000, NULL, 0);
  }

  return 0;
}
