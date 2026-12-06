#include "desktop_common.h"

static void find_workspace_layout(const char *target_id, char *out,
                                  size_t out_sz) {
  out[0] = '\0';
  if (target_id && target_id[0]) {
    char *end = NULL;
    errno = 0;
    long want = strtol(target_id, &end, 10);
    if (errno == 0 && end != target_id && *end == '\0') {
      char *ws_json = hypr_ipc_query("j/workspaces");
      if (ws_json) {
        const char *p = json_skip_ws(ws_json);
        if (*p == '[') {
          const char *cur = p + 1;
          const char *es = NULL, *ee = NULL;
          while (json_array_next(&cur, &es, &ee)) {
            int id = 0;
            if (json_obj_get_int(es, "id", &id) && id == (int)want) {
              json_obj_get_str(es, "tiledLayout", out, out_sz);
              break;
            }
          }
        }
        free(ws_json);
      }
    }
  } else {
    char *aw_json = hypr_ipc_query("j/activeworkspace");
    if (aw_json) {
      json_obj_get_str(aw_json, "tiledLayout", out, out_sz);
      free(aw_json);
    }
  }

  if (!out[0]) {
    char *opt_json = hypr_ipc_query("j/getoption general:layout");
    if (opt_json) {
      json_obj_get_str(opt_json, "str", out, out_sz);
      free(opt_json);
    }
  }
}

int main(int argc, char **argv) {
  char mode[64] = "";
  const char *ws_arg = (argc >= 2 && argv[1][0]) ? argv[1] : NULL;
  find_workspace_layout(ws_arg, mode, sizeof(mode));

  if (strcmp(mode, "scrolling") == 0 || strcmp(mode, "dwindle") == 0) {
    printf("%s\n", mode);
  } else {
    printf("scrolling\n");
  }
  return 0;
}
