#include "desktop_common.h"

static bool is_exact_one(const char *s) {
  if (!s) return false;
  while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r') s++;
  if (*s != '1') return false;
  s++;
  if (*s == '.') {
    s++;
    if (*s != '0') return false;
    while (*s == '0') s++;
  }
  while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r') s++;
  return *s == '\0';
}

int main(void) {
  char *win = hypr_ipc_query("j/activewindow");
  if (!win) return 0;

  char addr[128] = "";
  json_obj_get_str(win, "address", addr, sizeof(addr));
  free(win);
  if (!addr[0]) return 0;

  char window[160], q1[256], q2[256];
  snprintf(window, sizeof(window), "address:%s", addr);
  snprintf(q1, sizeof(q1), "getprop %s opacity", window);
  snprintf(q2, sizeof(q2), "getprop %s opacity_inactive", window);

  char *op = hypr_ipc_query(q1);
  char *inact = hypr_ipc_query(q2);
  bool both_one = is_exact_one(op) && is_exact_one(inact);
  free(op);
  free(inact);

  char lua[256], raw[256];
  if (both_one) {
    snprintf(lua, sizeof(lua),
             "hl.dsp.window.tag({ window = \"%s\", tag = \"+transparent\" })",
             window);
    snprintf(raw, sizeof(raw), "tagwindow +transparent %s", window);
    hypr_dispatch_try(lua, raw);

    snprintf(lua, sizeof(lua),
             "hl.dsp.window.set_prop({ window = \"%s\", prop = \"opaque\", value = \"false\" })",
             window);
    snprintf(raw, sizeof(raw), "setprop %s opaque false", window);
    hypr_dispatch_try(lua, raw);
  } else {
    snprintf(lua, sizeof(lua),
             "hl.dsp.window.set_prop({ window = \"%s\", prop = \"opaque\", value = \"toggle\" })",
             window);
    snprintf(raw, sizeof(raw), "setprop %s opaque toggle", window);
    hypr_dispatch_try(lua, raw);
  }

  return 0;
}
