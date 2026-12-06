#include "desktop_common.h"

/* Toggle Do Not Disturb via Quickshell notifications IPC (with dunstctl fallback). */

static void trim_ws_quotes(char *s) {
  char *dst = s;
  for (const char *src = s; *src; src++) {
    if (*src != ' ' && *src != '\t' && *src != '\n' && *src != '\r' &&
        *src != '"') {
      *dst++ = *src;
    }
  }
  *dst = '\0';
}

static bool qs_query_dnd(bool *enabled_out) {
  const char *args[] = {"notifications", "isDnd"};
  char out[128] = "";
  if (qs_ipc_call(1500, out, sizeof(out), 2, args) != 0) return false;
  trim_ws_quotes(out);
  if (enabled_out) {
    *enabled_out = (strcmp(out, "on") == 0 || strcmp(out, "true") == 0);
  }
  return true;
}

static bool dunst_is_paused(void) {
  if (!cmd_in_path("dunstctl")) return false;
  char *argv[] = {"dunstctl", "is-paused", NULL};
  char out[64] = "";
  return run_cmd_capture(argv, 1500, out, sizeof(out)) == 0 &&
         strcmp(out, "true") == 0;
}

static void sync_state(bool enabled) {
  char sh[PATH_MAX], dir[PATH_MAX], file[PATH_MAX];
  get_state_home(sh, sizeof(sh));
  path_join(dir, sizeof(dir), sh, "desktop");
  path_join(file, sizeof(file), dir, "dnd");
  mkdir_p(dir);
  if (enabled) {
    FILE *fp = fopen(file, "w");
    if (fp) {
      fprintf(fp, "on\n");
      fclose(fp);
    }
  } else {
    unlink(file);
  }
  const char *args[] = {"indicators", "refresh"};
  qs_ipc_call_detached(2, args);
}

static void notify_enabled(void) {
  if (!cmd_in_path("notify-send")) return;
  char *argv[] = {"notify-send", "-u", "low", "Notifications", "Enabled", NULL};
  spawn_detached(argv);
}

int main(int argc, char **argv) {
  const char *action = (argc >= 2 && argv[1][0]) ? argv[1] : "toggle";

  if (strcmp(action, "status") == 0 || strcmp(action, "--status") == 0) {
    bool enabled = false;
    if (!qs_query_dnd(&enabled)) enabled = dunst_is_paused();
    if (enabled) {
      printf("{\"enabled\":true,\"tooltip\":\"Do Not Disturb enabled\"}\n");
    } else {
      printf("{\"enabled\":false,\"tooltip\":\"Notifications enabled\"}\n");
    }
    return 0;
  }

  if (strcmp(action, "toggle") == 0) {
    if (qs_query_dnd(NULL)) {
      const char *args[] = {"notifications", "toggleDnd"};
      char res[128] = "";
      qs_ipc_call(1500, res, sizeof(res), 2, args);
      trim_ws_quotes(res);
      sync_state(strcmp(res, "on") == 0 || strcmp(res, "true") == 0);
    } else if (cmd_in_path("dunstctl")) {
      if (dunst_is_paused()) {
        char *dargv[] = {"dunstctl", "set-paused", "false", NULL};
        run_cmd_capture(dargv, 1500, NULL, 0);
        sync_state(false);
        notify_enabled();
      } else {
        char *dargv[] = {"dunstctl", "set-paused", "true", NULL};
        run_cmd_capture(dargv, 1500, NULL, 0);
        sync_state(true);
      }
    }
    return 0;
  }

  if (strcmp(action, "on") == 0) {
    if (qs_query_dnd(NULL)) {
      const char *args[] = {"notifications", "setDnd", "on"};
      qs_ipc_call(1500, NULL, 0, 3, args);
      sync_state(true);
    } else if (cmd_in_path("dunstctl")) {
      char *dargv[] = {"dunstctl", "set-paused", "true", NULL};
      run_cmd_capture(dargv, 1500, NULL, 0);
      sync_state(true);
    }
    return 0;
  }

  if (strcmp(action, "off") == 0) {
    if (qs_query_dnd(NULL)) {
      const char *args[] = {"notifications", "setDnd", "off"};
      qs_ipc_call(1500, NULL, 0, 3, args);
      sync_state(false);
    } else if (cmd_in_path("dunstctl")) {
      char *dargv[] = {"dunstctl", "set-paused", "false", NULL};
      run_cmd_capture(dargv, 1500, NULL, 0);
      sync_state(false);
      notify_enabled();
    }
    return 0;
  }

  fprintf(stderr, "Usage: toggle-dnd [toggle|on|off|--status]\n");
  return 2;
}
