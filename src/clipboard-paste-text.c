#include "desktop_common.h"

/* Copy text (by history index or literal string) to clipboard and paste it. */

static bool is_nonneg_int(const char *s, long *out) {
  if (!s || !s[0]) return false;
  for (const char *p = s; *p; p++) {
    if (!isdigit((unsigned char)*p)) return false;
  }
  char *end = NULL;
  errno = 0;
  long v = strtol(s, &end, 10);
  if (errno != 0 || end == s || *end != '\0' || v < 0) return false;
  *out = v;
  return true;
}

static bool copy_history_entry(const char *history_path, long idx) {
  size_t flen = 0;
  char *json = read_file_alloc(history_path, &flen);
  if (!json) return false;

  bool ok = false;
  const char *p = json_skip_ws(json);
  if (*p == '[') {
    const char *cur = p + 1;
    const char *es = NULL, *ee = NULL;
    long i = 0;
    while (json_array_next(&cur, &es, &ee)) {
      if (i == idx) {
        char type[32] = "";
        const char *tvs = NULL;
        if (json_obj_get_str(es, "type", type, sizeof(type)) &&
            strcmp(type, "text") == 0 &&
            json_obj_find(es, "text", &tvs, NULL) && *json_skip_ws(tvs) == '"') {
          size_t tlen = 0;
          char *decoded = json_decode_string_alloc(tvs, &tlen);
          if (decoded) {
            char *wargv[] = {"wl-copy", NULL};
            ok = (run_cmd_stdin_alloc(wargv, decoded, tlen, 3000, true, NULL) ==
                  0);
            free(decoded);
          }
        }
        break;
      }
      i++;
    }
  }
  free(json);
  return ok;
}

static void paste_shift_insert(void) {
  if (cmd_in_path("wtype")) {
    char *argv[] = {"wtype", "-M", "shift", "-k", "Insert", "-m", "shift", NULL};
    run_cmd_capture(argv, 1500, NULL, 0);
  } else {
    hypr_dispatch_try("desktop.universal_paste", NULL);
  }
}

int main(int argc, char **argv) {
  bool use_shift_insert = false;
  bool use_universal = false;
  bool copy_only = false;
  const char *history_index = NULL;
  int idx = 1;

  while (idx < argc) {
    if (strcmp(argv[idx], "--shift-insert") == 0) {
      use_shift_insert = true;
      idx++;
    } else if (strcmp(argv[idx], "--universal") == 0) {
      use_universal = true;
      idx++;
    } else if (strcmp(argv[idx], "--copy-only") == 0) {
      copy_only = true;
      idx++;
    } else if (strcmp(argv[idx], "--history-index") == 0) {
      if (idx + 1 >= argc) {
        fprintf(
            stderr,
            "Usage: clipboard-paste-text [--shift-insert|--universal] [--copy-only] [--history-index <index>|<index|text>]\n");
        return 1;
      }
      history_index = argv[idx + 1];
      idx += 2;
    } else {
      break;
    }
  }

  char sh[PATH_MAX], history_path[PATH_MAX];
  get_state_home(sh, sizeof(sh));
  path_join(history_path, sizeof(history_path), sh,
            "desktop/clipboard-history.json");

  const char *text = NULL;
  if (history_index) {
    long hidx = 0;
    if (!is_nonneg_int(history_index, &hidx) ||
        !copy_history_entry(history_path, hidx)) {
      return 0;
    }
    if (!copy_only) use_shift_insert = true;
  } else {
    long hidx = 0;
    if (argc - idx == 1 && is_nonneg_int(argv[idx], &hidx) &&
        access(history_path, R_OK) == 0 &&
        copy_history_entry(history_path, hidx)) {
      if (!copy_only) use_shift_insert = true;
    } else {
      text = (idx < argc) ? argv[idx] : "";
      if (!text[0]) return 0;
      char *wargv[] = {"wl-copy", NULL};
      run_cmd_stdin_alloc(wargv, text, strlen(text), 3000, true, NULL);
    }
  }

  if (copy_only) return 0;

  sleep_ms(150);

  if (use_universal) {
    if (!hypr_dispatch_try("desktop.universal_paste", NULL)) {
      paste_shift_insert();
    }
  } else if (use_shift_insert) {
    paste_shift_insert();
  } else if (cmd_in_path("wtype") && text) {
    char *wargv[] = {"wtype", "--", (char *)text, NULL};
    run_cmd_capture(wargv, 1500, NULL, 0);
  } else {
    hypr_dispatch_try("desktop.universal_paste", NULL);
  }

  return 0;
}
