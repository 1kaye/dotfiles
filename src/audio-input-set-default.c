#include "desktop_common.h"

/*
 * Set the default audio input node (PipeWire + PulseAudio compat) and move
 * active application source-outputs (excluding filter chains / loopbacks
 * carrying node.link-group) to the new source.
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

int main(int argc, char **argv) {
  if (argc < 3 || !argv[1][0] || !argv[2][0]) {
    fprintf(stderr, "Usage: audio-input-set-default <node-id> <source-name>\n");
    return 1;
  }

  const char *node_id = argv[1];
  const char *source_name = argv[2];

  setenv("LC_ALL", "C", 1);

  char *wp_argv[] = {"wpctl", "set-default", (char *)node_id, NULL};
  run_cmd_capture(wp_argv, 2000, NULL, 0);

  char *pa_argv[] = {"pactl", "set-default-source", (char *)source_name, NULL};
  run_cmd_capture(pa_argv, 2000, NULL, 0);

  char *list_argv[] = {"pactl", "list", "source-outputs", NULL};
  char *out = NULL;
  run_cmd_alloc(list_argv, 2000, true, &out);
  if (!out) return 0;

  char move_ids[MAX_STREAMS][64];
  int move_count = 0;

  char cur_id[64] = "";
  bool is_filter = false;

  char *p = out;
  while (*p) {
    char *nl = strchr(p, '\n');
    if (nl) *nl = '\0';
    size_t len = strlen(p);
    if (len > 0 && p[len - 1] == '\r') p[--len] = '\0';

    if (strncmp(p, "Source Output #", 15) == 0) {
      if (cur_id[0] && !is_filter && move_count < MAX_STREAMS) {
        snprintf(move_ids[move_count++], sizeof(move_ids[0]), "%s", cur_id);
      }
      extract_token(p + 15, cur_id, sizeof(cur_id));
      is_filter = false;
    } else {
      const char *q = p;
      while (*q == ' ' || *q == '\t') q++;
      if (strncmp(q, "node.link-group = ", 18) == 0) {
        is_filter = true;
      }
    }

    if (!nl) break;
    p = nl + 1;
  }

  if (cur_id[0] && !is_filter && move_count < MAX_STREAMS) {
    snprintf(move_ids[move_count++], sizeof(move_ids[0]), "%s", cur_id);
  }
  free(out);

  for (int i = 0; i < move_count; i++) {
    char *mv_argv[] = {"pactl", "move-source-output", move_ids[i],
                       (char *)source_name, NULL};
    run_cmd_capture(mv_argv, 2000, NULL, 0);
  }

  return 0;
}
