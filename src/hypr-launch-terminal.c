#include "desktop_common.h"

static bool is_valid_shell(const char *exe_path) {
  if (!exe_path || !exe_path[0]) return false;
  FILE *fp = fopen("/etc/shells", "r");
  if (!fp) return false;
  char line[PATH_MAX];
  bool found = false;
  while (fgets(line, sizeof(line), fp)) {
    size_t len = strlen(line);
    while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
      line[--len] = '\0';
    }
    if (strcmp(line, exe_path) == 0) {
      found = true;
      break;
    }
  }
  fclose(fp);
  return found;
}

static void resolve_terminal_cwd(long terminal_pid, char *out, size_t out_sz) {
  out[0] = '\0';

  if (terminal_pid <= 0) {
    char *aw = hypr_ipc_query("j/activewindow");
    if (aw) {
      int pid = 0;
      if (json_obj_get_int(aw, "pid", &pid) && pid > 0) terminal_pid = pid;
      free(aw);
    }
  }

  if (terminal_pid > 0) {
    char task_dir[128];
    snprintf(task_dir, sizeof(task_dir), "/proc/%ld/task", terminal_pid);
    DIR *d = opendir(task_dir);
    long shell_pid = 0;
    if (d) {
      struct dirent *ent;
      while ((ent = readdir(d)) != NULL) {
        if (!isdigit((unsigned char)ent->d_name[0])) continue;
        char cpath[512];
        snprintf(cpath, sizeof(cpath), "%s/%s/children", task_dir, ent->d_name);
        FILE *fp = fopen(cpath, "r");
        if (!fp) continue;
        long child = 0;
        while (fscanf(fp, "%ld", &child) == 1) {
          if (child > shell_pid) shell_pid = child;
        }
        fclose(fp);
      }
      closedir(d);
    }

    if (shell_pid > 0) {
      char spath[128], stat_buf[1024];
      snprintf(spath, sizeof(spath), "/proc/%ld/stat", shell_pid);
      if (read_small_file(spath, stat_buf, sizeof(stat_buf))) {
        const char *rparen = strrchr(stat_buf, ')');
        if (rparen && rparen[1] == ' ') {
          char state = 0;
          long ppid = 0, pgrp = 0, session = 0, tty_nr = 0;
          if (sscanf(rparen + 2, "%c %ld %ld %ld %ld", &state, &ppid, &pgrp,
                     &session, &tty_nr) == 5) {
            if (session == shell_pid && tty_nr != 0) {
              char exe_link[128], exe_real[PATH_MAX];
              snprintf(exe_link, sizeof(exe_link), "/proc/%ld/exe", shell_pid);
              if (realpath(exe_link, exe_real) && is_valid_shell(exe_real)) {
                char cwd_link[128], cwd_real[PATH_MAX];
                snprintf(cwd_link, sizeof(cwd_link), "/proc/%ld/cwd",
                         shell_pid);
                if (realpath(cwd_link, cwd_real) && dir_exists(cwd_real)) {
                  snprintf(out, out_sz, "%s", cwd_real);
                }
              }
            }
          }
        }
      }
    }
  }

  if (!out[0] || !dir_exists(out)) {
    snprintf(out, out_sz, "%s", get_home());
  }
}

int main(int argc, char **argv) {
  long pid = 0;
  const char *dir_override = NULL;
  const char *app_id = NULL;
  const char *title = NULL;
  int cmd_idx = argc;

  for (int i = 1; i < argc; i++) {
    if (strncmp(argv[i], "--pid=", 6) == 0) {
      char *end = NULL;
      long v = strtol(argv[i] + 6, &end, 10);
      if (end != argv[i] + 6 && *end == '\0' && v > 0) pid = v;
    } else if (strncmp(argv[i], "--dir=", 6) == 0) {
      dir_override = argv[i] + 6;
    } else if (strncmp(argv[i], "--app-id=", 9) == 0 && argv[i][9] != '\0') {
      app_id = argv[i] + 9;
    } else if (strncmp(argv[i], "--title=", 8) == 0 && argv[i][8] != '\0') {
      title = argv[i] + 8;
    } else if (strcmp(argv[i], "-e") == 0 || strcmp(argv[i], "--") == 0) {
      cmd_idx = i + 1;
      break;
    } else {
      cmd_idx = i;
      break;
    }
  }

  char cwd[PATH_MAX];
  if (dir_override && dir_override[0] && dir_exists(dir_override)) {
    snprintf(cwd, sizeof(cwd), "%s", dir_override);
  } else {
    resolve_terminal_cwd(pid, cwd, sizeof(cwd));
  }

  char wd_arg[PATH_MAX + 32];
  snprintf(wd_arg, sizeof(wd_arg), "--working-directory=%s", cwd);

  char app_arg[512] = "";
  if (app_id) snprintf(app_arg, sizeof(app_arg), "--app-id=%s", app_id);

  char title_arg[512] = "";
  if (title) snprintf(title_arg, sizeof(title_arg), "--title=%s", title);

  int cmd_count = (cmd_idx < argc) ? (argc - cmd_idx) : 0;
  char **exec_argv = (char **)calloc((size_t)(cmd_count + 16), sizeof(char *));
  if (!exec_argv) return 1;

  int k = 0;
  if (cmd_in_path("uwsm-app")) {
    exec_argv[k++] = "uwsm-app";
    exec_argv[k++] = "-p";
    exec_argv[k++] = "OOMPolicy=continue";
    exec_argv[k++] = "--";
  }
  exec_argv[k++] = "foot";
  exec_argv[k++] = wd_arg;
  if (app_arg[0]) exec_argv[k++] = app_arg;
  if (title_arg[0]) exec_argv[k++] = title_arg;
  if (cmd_count > 0) {
    exec_argv[k++] = "--";
    for (int i = cmd_idx; i < argc; i++) exec_argv[k++] = argv[i];
  }
  exec_argv[k] = NULL;

  setsid();
  execvp(exec_argv[0], exec_argv);
  perror(exec_argv[0]);
  free(exec_argv);
  return 127;
}
