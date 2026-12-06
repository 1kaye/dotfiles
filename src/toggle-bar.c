#include "desktop_common.h"

/* Toggle Quickshell bar visibility via IPC, or start Quickshell if not running. */

int main(void) {
  if (!cmd_in_path("qs")) {
    fprintf(stderr, "qs (quickshell) is not installed.\n");
    return 1;
  }

  const char *args[] = {"bar", "toggle"};
  if (qs_ipc_call(2000, NULL, 0, 2, args) == 0) {
    return 0;
  }

  const char *malloc_conf =
      "MALLOC_CONF=narenas:2,tcache_max:4096,background_thread:true,"
      "dirty_decay_ms:1000,muzzy_decay_ms:0,thp:never";

  if (cmd_in_path("uwsm-app")) {
    char *argv[] = {"uwsm-app", "-a", "qs", "--", "env",
                    "QT_QUICK_BACKEND=software", (char *)malloc_conf, "qs",
                    NULL};
    spawn_detached(argv);
  } else {
    char *argv[] = {"env", "QT_QUICK_BACKEND=software", (char *)malloc_conf,
                    "qs", NULL};
    spawn_detached(argv);
  }
  return 0;
}
