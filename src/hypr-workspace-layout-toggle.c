#include "desktop_common.h"

static void notify_layout(const char *message) {
  if (!cmd_in_path("notify-send")) return;

  char state_home[PATH_MAX];
  get_state_home(state_home, sizeof(state_home));

  char dir_path[PATH_MAX];
  char state_path[PATH_MAX];
  path_join(dir_path, sizeof(dir_path), state_home, "desktop");
  path_join(state_path, sizeof(state_path), dir_path,
            "workspace-layout-notification");

  char last[32] = "0";
  char tmp[32] = "";
  if (read_small_file(state_path, tmp, sizeof(tmp)) && tmp[0]) {
    bool all_digits = true;
    for (const char *p = tmp; *p; p++) {
      if (!isdigit((unsigned char)*p)) {
        all_digits = false;
        break;
      }
    }
    if (all_digits) snprintf(last, sizeof(last), "%s", tmp);
  }

  char *argv[] = {"notify-send", "-u",  "low", "-p",
                  "-r",          last,  "Workspace Layout", (char *)message,
                  NULL};
  char id_out[64] = "";
  if (run_cmd_capture(argv, 1500, id_out, sizeof(id_out)) == 0 && id_out[0]) {
    bool all_digits = true;
    for (const char *p = id_out; *p; p++) {
      if (!isdigit((unsigned char)*p)) {
        all_digits = false;
        break;
      }
    }
    if (all_digits) {
      mkdir_p(dir_path);
      FILE *fp = fopen(state_path, "w");
      if (fp) {
        fprintf(fp, "%s\n", id_out);
        fclose(fp);
      }
    }
  }
}

int main(int argc, char **argv) {
  const char *target = (argc >= 2 && argv[1][0]) ? argv[1] : "toggle";

  bool is_toggle = (strcmp(target, "toggle") == 0 ||
                    strcmp(target, "next") == 0 ||
                    strcmp(target, "back") == 0);
  bool is_explicit = (strcmp(target, "scrolling") == 0 ||
                      strcmp(target, "dwindle") == 0);

  if (!is_toggle && !is_explicit) {
    fprintf(
        stderr,
        "Usage: hypr-workspace-layout-toggle [toggle|next|back|scrolling|dwindle]\n");
    return 1;
  }

  char *aw_json = hypr_ipc_query("j/activeworkspace");
  if (!aw_json) return 1;

  int ws_id = -1;
  char current_mode[64] = "";
  bool has_id = json_obj_get_int(aw_json, "id", &ws_id);
  json_obj_get_str(aw_json, "tiledLayout", current_mode, sizeof(current_mode));
  free(aw_json);

  if (!has_id || ws_id < 0) return 1;

  if (!current_mode[0]) {
    char *opt_json = hypr_ipc_query("j/getoption general:layout");
    if (opt_json) {
      json_obj_get_str(opt_json, "str", current_mode, sizeof(current_mode));
      free(opt_json);
    }
  }

  if (strcmp(current_mode, "scrolling") != 0 &&
      strcmp(current_mode, "dwindle") != 0) {
    snprintf(current_mode, sizeof(current_mode), "scrolling");
  }

  const char *new_mode = target;
  if (is_toggle) {
    new_mode = (strcmp(current_mode, "dwindle") == 0) ? "scrolling" : "dwindle";
  }

  if (strcmp(new_mode, current_mode) == 0) return 0;

  char cmd[192];
  snprintf(cmd, sizeof(cmd),
           "eval hl.workspace_rule({ workspace = \"%d\", layout = \"%s\" })",
           ws_id, new_mode);
  char *resp = hypr_ipc_query(cmd);
  bool ok = (resp && strncmp(resp, "ok", 2) == 0);
  free(resp);

  if (!ok) {
    snprintf(cmd, sizeof(cmd), "keyword workspace %d, layout:%s", ws_id,
             new_mode);
    resp = hypr_ipc_query(cmd);
    ok = (resp && strncmp(resp, "ok", 2) == 0);
    free(resp);
  }

  if (ok) {
    const char *msg = (strcmp(new_mode, "dwindle") == 0)
                          ? "Workspace switched to tiling (dwindle)"
                          : "Workspace switched to scrolling";
    notify_layout(msg);
    const char *ipc_args[] = {"desktop.workspaces", "refresh"};
    qs_ipc_call_detached(2, ipc_args);
  }

  return 0;
}
