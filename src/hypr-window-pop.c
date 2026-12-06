#include "desktop_common.h"

int main(int argc, char **argv) {
  const char *width = (argc >= 2 && argv[1][0]) ? argv[1] : "1300";
  const char *height = (argc >= 3 && argv[2][0]) ? argv[2] : "900";
  const char *pos_x = (argc >= 4 && argv[3][0]) ? argv[3] : "";
  const char *pos_y = (argc >= 5 && argv[4][0]) ? argv[4] : "";

  char *win = hypr_ipc_query("j/activewindow");
  if (!win) return 0;

  bool pinned = false;
  char addr[128] = "";
  json_obj_get_bool(win, "pinned", &pinned);
  json_obj_get_str(win, "address", addr, sizeof(addr));
  free(win);

  if (!addr[0]) return 0;

  char window[160];
  snprintf(window, sizeof(window), "address:%s", addr);

  if (pinned) {
    char batch[1024];
    snprintf(batch, sizeof(batch),
             "dispatch hl.dsp.window.pin({ window = \"%s\" }) ; "
             "dispatch hl.dsp.window.float({ window = \"%s\", action = \"toggle\" }) ; "
             "dispatch hl.dsp.window.tag({ window = \"%s\", tag = \"-pop\" })",
             window, window, window);
    int status = hypr_batch_query(batch, 3);
    if (status == 1) {
      char l1[256], r1[256], l2[256], r2[256], l3[256], r3[256];
      snprintf(l1, sizeof(l1), "hl.dsp.window.pin({ window = \"%s\" })", window);
      snprintf(r1, sizeof(r1), "pin %s", window);
      snprintf(l2, sizeof(l2),
               "hl.dsp.window.float({ window = \"%s\", action = \"toggle\" })",
               window);
      snprintf(r2, sizeof(r2), "togglefloating %s", window);
      snprintf(l3, sizeof(l3),
               "hl.dsp.window.tag({ window = \"%s\", tag = \"-pop\" })",
               window);
      snprintf(r3, sizeof(r3), "tagwindow -pop %s", window);
      hypr_dispatch_try(l1, r1);
      hypr_dispatch_try(l2, r2);
      hypr_dispatch_try(l3, r3);
    } else if (status != 0) {
      return 1;
    }
  } else {
    char move_lua[256], move_raw[256];
    if (pos_x[0] && pos_y[0]) {
      snprintf(move_lua, sizeof(move_lua),
               "hl.dsp.window.move({ window = \"%s\", x = %s, y = %s })",
               window, pos_x, pos_y);
      snprintf(move_raw, sizeof(move_raw), "moveactive %s %s %s", pos_x, pos_y,
               window);
    } else {
      snprintf(move_lua, sizeof(move_lua),
               "hl.dsp.window.center({ window = \"%s\" })", window);
      snprintf(move_raw, sizeof(move_raw), "centerwindow %s", window);
    }

    char batch[2048];
    snprintf(batch, sizeof(batch),
             "dispatch hl.dsp.window.float({ window = \"%s\", action = \"toggle\" }) ; "
             "dispatch hl.dsp.window.resize({ window = \"%s\", x = %s, y = %s }) ; "
             "dispatch %s ; "
             "dispatch hl.dsp.window.pin({ window = \"%s\" }) ; "
             "dispatch hl.dsp.window.alter_zorder({ window = \"%s\", mode = \"top\" }) ; "
             "dispatch hl.dsp.window.tag({ window = \"%s\", tag = \"+pop\" })",
             window, window, width, height, move_lua, window, window, window);
    int status = hypr_batch_query(batch, 6);
    if (status == 1) {
      char l[256], r[256];
      snprintf(l, sizeof(l),
               "hl.dsp.window.float({ window = \"%s\", action = \"toggle\" })",
               window);
      snprintf(r, sizeof(r), "togglefloating %s", window);
      hypr_dispatch_try(l, r);

      snprintf(l, sizeof(l),
               "hl.dsp.window.resize({ window = \"%s\", x = %s, y = %s })",
               window, width, height);
      snprintf(r, sizeof(r), "resizeactive exact %s %s %s", width, height,
               window);
      hypr_dispatch_try(l, r);

      hypr_dispatch_try(move_lua, move_raw);

      snprintf(l, sizeof(l), "hl.dsp.window.pin({ window = \"%s\" })", window);
      snprintf(r, sizeof(r), "pin %s", window);
      hypr_dispatch_try(l, r);

      snprintf(
          l, sizeof(l),
          "hl.dsp.window.alter_zorder({ window = \"%s\", mode = \"top\" })",
          window);
      snprintf(r, sizeof(r), "alterzorder top %s", window);
      hypr_dispatch_try(l, r);

      snprintf(l, sizeof(l),
               "hl.dsp.window.tag({ window = \"%s\", tag = \"+pop\" })",
               window);
      snprintf(r, sizeof(r), "tagwindow +pop %s", window);
      hypr_dispatch_try(l, r);
    } else if (status != 0) {
      return 1;
    }
  }

  return 0;
}
