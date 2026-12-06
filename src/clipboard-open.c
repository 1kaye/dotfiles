#include "desktop_common.h"
#include <regex.h>

/* Open a clipboard history entry (--history-index <n>) or direct URL/path/text. */

static void open_image(const char *path) {
  if (!path || !path[0] || access(path, R_OK) != 0) exit(1);
  if (cmd_in_path("satty")) {
    char *argv[] = {"satty", "--filename", (char *)path, "--copy-command",
                    "wl-copy", NULL};
    spawn_detached(argv);
  } else {
    char *argv[] = {"xdg-open", (char *)path, NULL};
    spawn_detached(argv);
  }
  exit(0);
}

static bool extract_url(const char *text, char *out, size_t out_sz) {
  out[0] = '\0';
  if (!text || !text[0]) return false;

  regex_t re;
  regmatch_t m[3];
  if (regcomp(&re, "https?://[^[:space:]\"'<>]+", REG_EXTENDED) == 0) {
    if (regexec(&re, text, 1, m, 0) == 0 && m[0].rm_so >= 0) {
      size_t len = (size_t)(m[0].rm_eo - m[0].rm_so);
      if (len >= out_sz) len = out_sz - 1;
      memcpy(out, text + m[0].rm_so, len);
      out[len] = '\0';
      regfree(&re);
      return true;
    }
    regfree(&re);
  }

  if (regcomp(&re,
              "^[[:space:]]*([[:alnum:]][[:alnum:].-]+\\.[[:alpha:]]{2,})(/[^[:space:]]*)?[[:space:]]*$",
              REG_EXTENDED) == 0) {
    if (regexec(&re, text, 3, m, 0) == 0 && m[1].rm_so >= 0) {
      int host_len = (int)(m[1].rm_eo - m[1].rm_so);
      int path_len = (m[2].rm_so >= 0) ? (int)(m[2].rm_eo - m[2].rm_so) : 0;
      snprintf(out, out_sz, "https://%.*s%.*s", host_len, text + m[1].rm_so,
               path_len, path_len > 0 ? text + m[2].rm_so : "");
      regfree(&re);
      return true;
    }
    regfree(&re);
  }
  return false;
}

static void open_text(const char *text, size_t text_len) {
  struct stat st;
  if (text && text[0] && access(text, R_OK) == 0 && stat(text, &st) == 0) {
    char *argv[] = {"xdg-open", (char *)text, NULL};
    spawn_detached(argv);
    exit(0);
  }

  char url[2048];
  if (extract_url(text, url, sizeof(url))) {
    if (cmd_in_path("brave-origin")) {
      if (cmd_in_path("uwsm-app")) {
        char *argv[] = {"uwsm-app", "--", "brave-origin", url, NULL};
        spawn_detached(argv);
      } else {
        char *argv[] = {"brave-origin", url, NULL};
        spawn_detached(argv);
      }
    } else {
      char *argv[] = {"xdg-open", url, NULL};
      spawn_detached(argv);
    }
    exit(0);
  }

  char sh[PATH_MAX], open_dir[PATH_MAX], tmpl[PATH_MAX];
  get_state_home(sh, sizeof(sh));
  path_join(open_dir, sizeof(open_dir), sh, "desktop/clipboard-open");
  mkdir_p(open_dir);
  if (!path_join(tmpl, sizeof(tmpl), open_dir, "clipboard.XXXXXX.txt")) exit(1);

  int fd = mkstemps(tmpl, 4);
  if (fd < 0) exit(1);
  size_t off = 0;
  while (off < text_len) {
    ssize_t w = write(fd, text + off, text_len - off);
    if (w < 0) {
      if (errno == EINTR) continue;
      break;
    }
    off += (size_t)w;
  }
  close(fd);

  const char *editor = getenv("EDITOR");
  if (editor && editor[0] && cmd_in_path("hypr-launch-tui")) {
    char *argv[] = {"hypr-launch-tui", (char *)editor, tmpl, NULL};
    execvp(argv[0], argv);
    _exit(127);
  } else {
    char *argv[] = {"xdg-open", tmpl, NULL};
    spawn_detached(argv);
    exit(0);
  }
}

int main(int argc, char **argv) {
  const char *history_index = NULL;
  const char *direct_value = NULL;

  if (argc >= 2 && strcmp(argv[1], "--history-index") == 0) {
    history_index = (argc >= 3) ? argv[2] : "";
  } else if (argc >= 2) {
    direct_value = argv[1];
  } else {
    fprintf(stderr, "Usage: clipboard-open --history-index <index> | <value>\n");
    return 1;
  }

  if (direct_value && direct_value[0]) {
    if (access(direct_value, R_OK) == 0) {
      char *fargv[] = {"file", "--brief", "--mime-type", (char *)direct_value,
                       NULL};
      char mime[128] = "";
      if (run_cmd_capture(fargv, 1500, mime, sizeof(mime)) == 0 &&
          strncmp(mime, "image/", 6) == 0) {
        open_image(direct_value);
      }
    }
    open_text(direct_value, strlen(direct_value));
    return 0;
  }

  if (!history_index || !history_index[0]) return 1;
  for (const char *p = history_index; *p; p++) {
    if (!isdigit((unsigned char)*p)) return 1;
  }
  long target_idx = strtol(history_index, NULL, 10);

  char sh[PATH_MAX], history_path[PATH_MAX];
  get_state_home(sh, sizeof(sh));
  path_join(history_path, sizeof(history_path), sh,
            "desktop/clipboard-history.json");

  size_t flen = 0;
  char *json = read_file_alloc(history_path, &flen);
  if (!json) return 1;

  const char *p = json_skip_ws(json);
  if (*p == '[') {
    const char *cur = p + 1;
    const char *es = NULL, *ee = NULL;
    long i = 0;
    while (json_array_next(&cur, &es, &ee)) {
      if (i == target_idx) {
        char type[32] = "";
        json_obj_get_str(es, "type", type, sizeof(type));
        if (strcmp(type, "image") == 0) {
          const char *pvs = NULL;
          if (json_obj_find(es, "path", &pvs, NULL) &&
              *json_skip_ws(pvs) == '"') {
            char *img = json_decode_string_alloc(pvs, NULL);
            free(json);
            if (img) open_image(img);
            return 1;
          }
        } else if (strcmp(type, "text") == 0) {
          const char *tvs = NULL;
          if (json_obj_find(es, "text", &tvs, NULL) &&
              *json_skip_ws(tvs) == '"') {
            size_t tlen = 0;
            char *txt = json_decode_string_alloc(tvs, &tlen);
            free(json);
            if (txt) open_text(txt, tlen);
            return 1;
          }
        }
        break;
      }
      i++;
    }
  }

  free(json);
  return 1;
}
