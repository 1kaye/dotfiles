#include "desktop_common.h"

static const char *base_name_of(const char *path) {
  const char *slash = strrchr(path, '/');
  return slash ? slash + 1 : path;
}

int main(int argc, char **argv) {
  const char *app_id = "";
  const char *title = "";
  bool focus_existing = true;
  int idx = 1;

  while (idx < argc) {
    if (strncmp(argv[idx], "--app-id=", 9) == 0) {
      app_id = argv[idx] + 9;
      idx++;
    } else if (strncmp(argv[idx], "--title=", 8) == 0) {
      title = argv[idx] + 8;
      idx++;
    } else if (strcmp(argv[idx], "--float") == 0) {
      app_id = "TUI.float";
      idx++;
    } else if (strcmp(argv[idx], "--no-focus") == 0) {
      focus_existing = false;
      idx++;
    } else if (strcmp(argv[idx], "--") == 0) {
      idx++;
      break;
    } else {
      break;
    }
  }

  if (idx >= argc) {
    fprintf(
        stderr,
        "Usage: hypr-launch-tui [--app-id=<id>] [--title=<title>] [--float] [--no-focus] <command> [args...]\n");
    return 2;
  }

  const char *cmd_name = argv[idx];
  if (strcmp(cmd_name, "env") == 0) {
    bool skip = false;
    for (int i = idx + 1; i < argc; i++) {
      if (skip) {
        skip = false;
        continue;
      }
      if (strcmp(argv[i], "-u") == 0) {
        skip = true;
        continue;
      }
      if (argv[i][0] != '-' && strchr(argv[i], '=') == NULL) {
        cmd_name = argv[i];
        break;
      }
    }
  }

  const char *base = base_name_of(cmd_name);
  char app_id_buf[256];
  if (app_id[0]) {
    snprintf(app_id_buf, sizeof(app_id_buf), "%s", app_id);
  } else {
    snprintf(app_id_buf, sizeof(app_id_buf), "TUI.%s", base);
  }
  const char *eff_title = title[0] ? title : base;

  if (focus_existing) {
    char *clients = hypr_ipc_query("j/clients");
    if (clients) {
      char found_addr[128] = "";
      bool match_title = (strcmp(app_id_buf, "TUI.float") == 0);
      const char *p = json_skip_ws(clients);
      if (*p == '[') {
        const char *cur = p + 1;
        const char *es = NULL, *ee = NULL;
        while (json_array_next(&cur, &es, &ee)) {
          char cls[256] = "", t[256] = "", addr[128] = "";
          json_obj_get_str(es, "class", cls, sizeof(cls));
          if (strcmp(cls, app_id_buf) != 0) continue;
          if (match_title) {
            json_obj_get_str(es, "title", t, sizeof(t));
            if (strcmp(t, eff_title) != 0) continue;
          }
          if (json_obj_get_str(es, "address", addr, sizeof(addr)) && addr[0]) {
            snprintf(found_addr, sizeof(found_addr), "%s", addr);
            break;
          }
        }
      }
      free(clients);

      if (found_addr[0]) {
        char lua[256], raw[256];
        snprintf(lua, sizeof(lua),
                 "hl.dsp.focus({ window = \"address:%s\" })", found_addr);
        snprintf(raw, sizeof(raw), "focuswindow address:%s", found_addr);
        hypr_dispatch_try(lua, raw);
        return 0;
      }
    }
  }

  const char *no_color = getenv("NO_COLOR");
  const char *pager = getenv("PAGER");
  if (no_color && strcmp(no_color, "1") == 0 && pager &&
      strcmp(pager, "cat") == 0) {
    unsetenv("NO_COLOR");
    unsetenv("PAGER");
    const char *gp = getenv("GIT_PAGER");
    if (gp && strcmp(gp, "cat") == 0) unsetenv("GIT_PAGER");
  }

  char launcher[PATH_MAX] = "hypr-launch-terminal";
  char self_exe[PATH_MAX];
  if (realpath("/proc/self/exe", self_exe)) {
    char *slash = strrchr(self_exe, '/');
    if (slash) {
      *slash = '\0';
      char cand[PATH_MAX];
      if (path_join(cand, sizeof(cand), self_exe, "hypr-launch-terminal") &&
          access(cand, X_OK) == 0) {
        snprintf(launcher, sizeof(launcher), "%s", cand);
      }
    }
  }

  char cwd[PATH_MAX];
  if (!getcwd(cwd, sizeof(cwd))) snprintf(cwd, sizeof(cwd), "%s", get_home());

  char dir_arg[PATH_MAX + 16];
  snprintf(dir_arg, sizeof(dir_arg), "--dir=%s", cwd);
  char app_arg[300];
  snprintf(app_arg, sizeof(app_arg), "--app-id=%s", app_id_buf);

  int cmd_count = argc - idx;
  char **exec_argv = (char **)calloc((size_t)(cmd_count + 16), sizeof(char *));
  if (!exec_argv) return 1;

  int k = 0;
  exec_argv[k++] = launcher;
  exec_argv[k++] = dir_arg;
  exec_argv[k++] = app_arg;
  exec_argv[k++] = "--";
  exec_argv[k++] = "sh";
  exec_argv[k++] = "-c";
  exec_argv[k++] = "printf \"\\033]2;%s\\007\" \"$1\"; shift; exec \"$@\"";
  exec_argv[k++] = "_";
  exec_argv[k++] = (char *)eff_title;
  for (int i = idx; i < argc; i++) exec_argv[k++] = argv[i];
  exec_argv[k] = NULL;

  execvp(exec_argv[0], exec_argv);
  perror(exec_argv[0]);
  free(exec_argv);
  return 127;
}
