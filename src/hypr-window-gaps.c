#include "desktop_common.h"

/* Toggle Hyprland window gaps and borders between default (5/10/2) and 0/0/0. */

static int get_current_gaps_out(void) {
  char *opt = hypr_ipc_query("j/getoption general:gaps_out");
  if (!opt) return -1;

  int val = -1;
  char str[128] = "";
  if ((json_obj_get_str(opt, "css", str, sizeof(str)) ||
       json_obj_get_str(opt, "custom", str, sizeof(str))) &&
      str[0]) {
    char *end = NULL;
    long v = strtol(str, &end, 10);
    if (end != str) val = (int)v;
  } else {
    int iv = 0;
    if (json_obj_get_int(opt, "int", &iv)) val = iv;
  }
  free(opt);
  return val;
}

int main(void) {
  int current = get_current_gaps_out();
  bool restore = (current == 0);

  const char *lua_cmd =
      restore
          ? "eval hl.config({ general = { gaps_in = 5, gaps_out = 10, border_size = 2 } })"
          : "eval hl.config({ general = { gaps_in = 0, gaps_out = 0, border_size = 0 } })";

  char *resp = hypr_ipc_query(lua_cmd);
  bool ok = (resp && strncmp(resp, "ok", 2) == 0);
  free(resp);

  if (!ok) {
    const char *batch =
        restore
            ? "keyword general:gaps_in 5 ; keyword general:gaps_out 10 ; keyword general:border_size 2"
            : "keyword general:gaps_in 0 ; keyword general:gaps_out 0 ; keyword general:border_size 0";
    hypr_batch_query(batch, 3);
  }

  return 0;
}
