#include "desktop_common.h"

/* Toggle idle locking via Quickshell idle service (with hypridle fallback). */

static void get_stay_awake_paths(char *dir, size_t dir_sz, char *file,
                                 size_t file_sz) {
  char sh[PATH_MAX];
  get_state_home(sh, sizeof(sh));
  path_join(dir, dir_sz, sh, "desktop/indicators");
  path_join(file, file_sz, dir, "stay-awake");
}

static bool str_contains_ci(const char *hay, const char *needle) {
  if (!hay || !needle || !needle[0]) return false;
  size_t nlen = strlen(needle);
  for (const char *p = hay; *p; p++) {
    size_t i = 0;
    while (i < nlen && p[i] &&
           tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
      i++;
    }
    if (i == nlen) return true;
  }
  return false;
}

static bool qs_query_idle(bool *stay_awake_out, const char *state_file) {
  const char *args[] = {"idle", "status"};
  char raw[512] = "";
  if (qs_ipc_call(1500, raw, sizeof(raw), 2, args) != 0) return false;
  if (stay_awake_out) {
    bool enabled_val = true, inhibited_val = false;
    bool sa = false;
    if (str_contains_ci(raw, "disabled") || str_contains_ci(raw, "stay-awake")) {
      sa = true;
    } else if (json_obj_get_bool(raw, "enabled", &enabled_val) && !enabled_val) {
      sa = true;
    } else if (json_obj_get_bool(raw, "inhibited", &inhibited_val) &&
               inhibited_val) {
      sa = true;
    } else if (file_exists_regular(state_file)) {
      sa = true;
    }
    *stay_awake_out = sa;
  }
  return true;
}

static void touch_file(const char *dir, const char *file) {
  mkdir_p(dir);
  int fd = open(file, O_CREAT | O_WRONLY | O_CLOEXEC, 0644);
  if (fd >= 0) close(fd);
}

static void start_hypridle(void) {
  if (cmd_in_path("uwsm-app")) {
    char *argv[] = {"uwsm-app", "--", "hypridle", NULL};
    spawn_detached(argv);
  } else {
    char *argv[] = {"hypridle", NULL};
    spawn_detached(argv);
  }
}

static void notify_idle(const char *msg) {
  if (!cmd_in_path("notify-send")) return;
  char *argv[] = {"notify-send", "-u", "low", "Idle Lock", (char *)msg, NULL};
  spawn_detached(argv);
}

int main(int argc, char **argv) {
  const char *action = (argc >= 2 && argv[1][0]) ? argv[1] : "toggle";

  char state_dir[PATH_MAX], state_file[PATH_MAX];
  get_stay_awake_paths(state_dir, sizeof(state_dir), state_file,
                       sizeof(state_file));

  if (strcmp(action, "status") == 0 || strcmp(action, "--status") == 0) {
    bool stay_awake = false;
    if (!qs_query_idle(&stay_awake, state_file)) {
      stay_awake = (proc_find_exact("hypridle") == 0);
    }
    if (stay_awake) {
      printf("{\"enabled\":true,\"tooltip\":\"Idle lock disabled (Stay Awake)\"}\n");
    } else {
      printf("{\"enabled\":false,\"tooltip\":\"Idle lock active\"}\n");
    }
    return 0;
  }

  if (strcmp(action, "toggle") == 0) {
    if (qs_query_idle(NULL, state_file)) {
      const char *targs[] = {"idle", "toggle"};
      qs_ipc_call(1500, NULL, 0, 2, targs);
      bool stay_awake = false;
      if (!qs_query_idle(&stay_awake, state_file)) {
        stay_awake = file_exists_regular(state_file);
      }
      if (stay_awake) {
        touch_file(state_dir, state_file);
        notify_idle("Disabled (Stay Awake)");
      } else {
        unlink(state_file);
        notify_idle("Enabled");
      }
    } else {
      if (proc_find_exact("hypridle") == 0) {
        start_hypridle();
        unlink(state_file);
        notify_idle("Enabled");
      } else {
        proc_kill_exact("hypridle", SIGTERM);
        touch_file(state_dir, state_file);
        notify_idle("Disabled (Stay Awake)");
      }
    }
  } else if (strcmp(action, "stay-awake") == 0 ||
             strcmp(action, "awake") == 0 || strcmp(action, "on") == 0 ||
             strcmp(action, "disable") == 0) {
    if (qs_query_idle(NULL, state_file)) {
      const char *dargs[] = {"idle", "disable"};
      qs_ipc_call(1500, NULL, 0, 2, dargs);
    } else {
      proc_kill_exact("hypridle", SIGTERM);
    }
    touch_file(state_dir, state_file);
    notify_idle("Disabled (Stay Awake)");
  } else if (strcmp(action, "allow-idle") == 0 ||
             strcmp(action, "idle") == 0 || strcmp(action, "off") == 0 ||
             strcmp(action, "enable") == 0) {
    if (qs_query_idle(NULL, state_file)) {
      const char *eargs[] = {"idle", "enable"};
      qs_ipc_call(1500, NULL, 0, 2, eargs);
    } else if (proc_find_exact("hypridle") == 0) {
      start_hypridle();
    }
    unlink(state_file);
    notify_idle("Enabled");
  } else {
    fprintf(stderr, "Usage: toggle-idle [toggle|stay-awake|allow-idle|--status]\n");
    return 2;
  }

  const char *rargs[] = {"indicators", "refresh"};
  qs_ipc_call_detached(2, rargs);
  return 0;
}
