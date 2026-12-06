#include "desktop_common.h"

/* Clean desktop power actions (reboot, firmware, shutdown/poweroff, logout). */

#define MAX_EXT_MONITORS 16

static char g_ext_monitors[MAX_EXT_MONITORS][64];
static int g_ext_count = 0;

static void dpms_external_off(void) {
  char *json = hypr_ipc_query("j/monitors");
  if (!json) return;

  const char *p = json_skip_ws(json);
  if (*p == '[') {
    const char *cur = p + 1;
    const char *es = NULL, *ee = NULL;
    while (json_array_next(&cur, &es, &ee) && g_ext_count < MAX_EXT_MONITORS) {
      char name[64] = "";
      if (json_obj_get_str(es, "name", name, sizeof(name)) && name[0] &&
          !is_internal_connector(name)) {
        snprintf(g_ext_monitors[g_ext_count++], 64, "%s", name);
      }
    }
  }
  free(json);

  for (int i = 0; i < g_ext_count; i++) {
    char lua_cmd[192], raw_cmd[128];
    snprintf(lua_cmd, sizeof(lua_cmd),
             "hl.dsp.dpms({ action = \"off\", monitor = \"%s\" })",
             g_ext_monitors[i]);
    snprintf(raw_cmd, sizeof(raw_cmd), "dpms off %s", g_ext_monitors[i]);
    hypr_dispatch_try(lua_cmd, raw_cmd);
  }
}

static void dpms_external_on(void) {
  for (int i = 0; i < g_ext_count; i++) {
    char lua_cmd[192], raw_cmd[128];
    snprintf(lua_cmd, sizeof(lua_cmd),
             "hl.dsp.dpms({ action = \"on\", monitor = \"%s\" })",
             g_ext_monitors[i]);
    snprintf(raw_cmd, sizeof(raw_cmd), "dpms on %s", g_ext_monitors[i]);
    hypr_dispatch_try(lua_cmd, raw_cmd);
  }
}

static int show_cover(void) {
  char out[64] = "";
  const char *args[] = {"shell", "showShutdownCover"};
  if (qs_ipc_call(1500, out, sizeof(out), 2, args) == 0) {
    char digits[32];
    size_t o = 0;
    for (size_t i = 0; out[i] && o + 1 < sizeof(digits); i++) {
      if (isdigit((unsigned char)out[i])) digits[o++] = out[i];
    }
    digits[o] = '\0';
    if (digits[0]) {
      long v = strtol(digits, NULL, 10);
      if (v >= 400 && v <= 6000) return (int)v;
    }
  }
  return 2350;
}

static void hide_cover(void) {
  const char *args[] = {"shell", "hideShutdownCover"};
  qs_ipc_call(1000, NULL, 0, 2, args);
}

static void spawn_detached_self(const char *self, const char *action) {
  pid_t pid = fork();
  if (pid < 0) return;
  if (pid == 0) {
    setsid();
    int devnull = open("/dev/null", O_RDWR);
    if (devnull >= 0) {
      dup2(devnull, STDIN_FILENO);
      dup2(devnull, STDOUT_FILENO);
      dup2(devnull, STDERR_FILENO);
      if (devnull > STDERR_FILENO) close(devnull);
    }
    setenv("SYSTEM_POWER_DETACHED", "1", 1);
    char *argv[] = {(char *)self, (char *)action, NULL};
    execv(self, argv);
    _exit(127);
  }
}

int main(int argc, char **argv) {
  const char *action = (argc >= 2) ? argv[1] : "";
  if (strcmp(action, "reboot") != 0 && strcmp(action, "firmware") != 0 &&
      strcmp(action, "shutdown") != 0 && strcmp(action, "poweroff") != 0 &&
      strcmp(action, "logout") != 0) {
    fprintf(stderr, "Usage: system-power <reboot|firmware|shutdown|poweroff|logout>\n");
    return 2;
  }

  if (strcmp(action, "logout") == 0) {
    if (cmd_in_path("uwsm")) {
      char *uargv[] = {"uwsm", "stop", NULL};
      execvp(uargv[0], uargv);
      return 127;
    }
    free(hypr_ipc_query("dispatch exit"));
    return 0;
  }

  const char *detached = getenv("SYSTEM_POWER_DETACHED");
  if (!detached || strcmp(detached, "1") != 0) {
    char self[PATH_MAX];
    ssize_t slen = readlink("/proc/self/exe", self, sizeof(self) - 1);
    if (slen <= 0) snprintf(self, sizeof(self), "%s", argv[0]);
    else self[slen] = '\0';

    if (cmd_in_path("systemd-run")) {
      const char *env_vars[] = {"WAYLAND_DISPLAY", "HYPRLAND_INSTANCE_SIGNATURE",
                                "XDG_RUNTIME_DIR", "DBUS_SESSION_BUS_ADDRESS",
                                "PATH"};
      char env_args[5][PATH_MAX + 40];
      char *sargv[16];
      int si = 0;
      sargv[si++] = "systemd-run";
      sargv[si++] = "--user";
      sargv[si++] = "--quiet";
      sargv[si++] = "--collect";
      sargv[si++] = "--setenv=SYSTEM_POWER_DETACHED=1";
      for (int i = 0; i < 5; i++) {
        const char *val = getenv(env_vars[i]);
        if (val && val[0]) {
          snprintf(env_args[i], sizeof(env_args[i]), "--setenv=%s=%s",
                   env_vars[i], val);
          sargv[si++] = env_args[i];
        }
      }
      sargv[si++] = "--";
      sargv[si++] = self;
      sargv[si++] = (char *)action;
      sargv[si] = NULL;
      if (run_cmd_capture(sargv, 3000, NULL, 0) == 0) return 0;
    }

    spawn_detached_self(self, action);
    return 0;
  }

  dpms_external_off();
  int anim_ms = show_cover();
  sleep_ms(anim_ms + 250);

  if (cmd_in_path("hypr-window-close-all")) {
    char *cargv[] = {"hypr-window-close-all", "--wait", NULL};
    run_cmd_capture(cargv, 4000, NULL, 0);
  }

  int rc;
  if (strcmp(action, "reboot") == 0) {
    char *sargv[] = {"systemctl", "reboot", "--no-wall", NULL};
    rc = run_cmd_capture(sargv, 15000, NULL, 0);
  } else if (strcmp(action, "firmware") == 0) {
    char *sargv[] = {"systemctl", "reboot", "--firmware-setup", "--no-wall", NULL};
    rc = run_cmd_capture(sargv, 15000, NULL, 0);
  } else {
    char *sargv[] = {"systemctl", "poweroff", "--no-wall", NULL};
    rc = run_cmd_capture(sargv, 15000, NULL, 0);
  }

  if (rc != 0) {
    hide_cover();
    dpms_external_on();
    return 1;
  }
  return 0;
}
