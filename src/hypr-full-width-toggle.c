#include "desktop_common.h"

/*
 * Toggle full-width window without locking focus navigation in scrolling mode:
 * - On "scrolling" workspaces (tiled windows): toggle column width between
 *   configured scrolling:column_width and 1.0 via colresize.
 * - On "dwindle" workspaces or floating windows: toggle maximized state.
 */

static void resolve_active_layout(char *out, size_t out_sz) {
  out[0] = '\0';
  char *aw = hypr_ipc_query("j/activeworkspace");
  if (aw) {
    json_obj_get_str(aw, "tiledLayout", out, out_sz);
    free(aw);
  }
  if (!out[0]) {
    char *opt = hypr_ipc_query("j/getoption general:layout");
    if (opt) {
      json_obj_get_str(opt, "str", out, out_sz);
      free(opt);
    }
  }
  if (!out[0]) snprintf(out, out_sz, "scrolling");
}

static double get_default_column_width(void) {
  double width = 0.5;
  char *opt = hypr_ipc_query("j/getoption scrolling:column_width");
  if (opt) {
    double v = 0.0;
    if (json_obj_get_double(opt, "float", &v) && v > 0.0 && v <= 1.0) {
      width = v;
    }
    free(opt);
  }
  return width;
}

static double get_monitor_logical_width(int monitor_id) {
  char *mons = hypr_ipc_query("j/monitors");
  if (!mons) return 0.0;

  double result = 0.0;
  const char *p = json_skip_ws(mons);
  if (*p == '[') {
    const char *cur = p + 1;
    const char *es = NULL, *ee = NULL;
    while (json_array_next(&cur, &es, &ee)) {
      int id = -1;
      if (json_obj_get_int(es, "id", &id) && id == monitor_id) {
        int w = 0, h = 0, transform = 0;
        double scale = 1.0;
        json_obj_get_int(es, "width", &w);
        json_obj_get_int(es, "height", &h);
        json_obj_get_int(es, "transform", &transform);
        json_obj_get_double(es, "scale", &scale);
        if (scale <= 0.0) scale = 1.0;
        bool rotated = (transform == 1 || transform == 3 ||
                        transform == 5 || transform == 7);
        result = (double)(rotated ? h : w) / scale;
        break;
      }
    }
  }
  free(mons);
  return result;
}

int main(void) {
  char *win = hypr_ipc_query("j/activewindow");
  if (!win) return 0;

  char addr[128] = "";
  bool floating = false;
  int win_mon = -1;
  int win_w = 0;

  json_obj_get_str(win, "address", addr, sizeof(addr));
  json_obj_get_bool(win, "floating", &floating);
  json_obj_get_int(win, "monitor", &win_mon);

  const char *sz_start = NULL;
  if (json_obj_find(win, "size", &sz_start, NULL)) {
    const char *p = json_skip_ws(sz_start);
    if (*p == '[') {
      const char *cur = p + 1;
      const char *es = NULL, *ee = NULL;
      if (json_array_next(&cur, &es, &ee)) {
        win_w = (int)strtol(es, NULL, 10);
      }
    }
  }
  free(win);

  if (!addr[0]) return 0;

  char layout[64] = "";
  resolve_active_layout(layout, sizeof(layout));

  if (floating || strcmp(layout, "scrolling") != 0) {
    hypr_dispatch_try("hl.dsp.window.fullscreen({ mode = \"maximized\" })",
                      "fullscreen 1");
    return 0;
  }

  double mon_w = get_monitor_logical_width(win_mon);
  bool is_full = (mon_w > 0.0 && win_w > 0 && (double)win_w >= mon_w * 0.85);

  if (is_full) {
    double def_w = get_default_column_width();
    if (def_w >= 0.85 || def_w <= 0.0) def_w = 0.5;
    char lua_cmd[128], raw_cmd[128];
    snprintf(lua_cmd, sizeof(lua_cmd), "hl.dsp.layout('colresize %.4g')",
             def_w);
    snprintf(raw_cmd, sizeof(raw_cmd), "layoutmsg colresize %.4g", def_w);
    hypr_dispatch_try(lua_cmd, raw_cmd);
  } else {
    hypr_dispatch_try("hl.dsp.layout('colresize 1.0')",
                      "layoutmsg colresize 1.0");
  }

  return 0;
}
