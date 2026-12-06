#include "desktop_common.h"

/* Toggle nightlight color temperature via hyprsunset (4000K vs 6500K/identity). */

#define ON_TEMP 4000
#define OFF_TEMP 6500
#define IDENTITY_TEMP 6000

static bool read_current_temp(int *temp_out) {
  char *argv[] = {"hyprctl", "hyprsunset", "temperature", NULL};
  char out[128] = "";
  if (run_cmd_capture(argv, 1500, out, sizeof(out)) != 0 || !out[0]) {
    return false;
  }
  const char *p = out;
  while (*p && !isdigit((unsigned char)*p)) p++;
  if (!*p) return false;
  *temp_out = (int)strtol(p, NULL, 10);
  return true;
}

static bool state_file_is_on(const char *path) {
  char buf[32] = "";
  return read_small_file(path, buf, sizeof(buf)) && strcmp(buf, "on") == 0;
}

static long proc_elapsed_seconds(pid_t pid) {
  char up_buf[64] = "";
  if (!read_small_file("/proc/uptime", up_buf, sizeof(up_buf))) return 999;
  double uptime = strtod(up_buf, NULL);

  char spath[64], sbuf[1024];
  snprintf(spath, sizeof(spath), "/proc/%ld/stat", (long)pid);
  if (!read_small_file(spath, sbuf, sizeof(sbuf))) return 999;
  const char *rparen = strrchr(sbuf, ')');
  if (!rparen || rparen[1] != ' ') return 999;

  /* starttime is field 22 overall, which is the 20th field after ") ". */
  const char *p = rparen + 2;
  unsigned long long starttime = 0;
  for (int field = 1; field <= 20; field++) {
    while (*p == ' ') p++;
    if (!*p) return 999;
    if (field == 20) {
      starttime = strtoull(p, NULL, 10);
      break;
    }
    while (*p && *p != ' ') p++;
  }

  long clk_tck = sysconf(_SC_CLK_TCK);
  if (clk_tck <= 0) clk_tck = 100;
  double elapsed = uptime - ((double)starttime / (double)clk_tck);
  return (elapsed < 0.0) ? 0 : (long)elapsed;
}

int main(int argc, char **argv) {
  const char *action = (argc >= 2 && argv[1][0]) ? argv[1] : "toggle";

  char sh[PATH_MAX], state_dir[PATH_MAX], state_file[PATH_MAX];
  get_state_home(sh, sizeof(sh));
  path_join(state_dir, sizeof(state_dir), sh, "desktop");
  path_join(state_file, sizeof(state_file), state_dir, "nightlight");

  if (strcmp(action, "--status") == 0 || strcmp(action, "status") == 0) {
    int temp = 0;
    bool has_temp = read_current_temp(&temp);
    bool enabled = false;
    if (has_temp) {
      enabled = (temp < IDENTITY_TEMP);
      printf("{\"enabled\":%s,\"temperature\":%d}\n",
             enabled ? "true" : "false", temp);
    } else {
      enabled = state_file_is_on(state_file);
      printf("{\"enabled\":%s,\"temperature\":null}\n",
             enabled ? "true" : "false");
    }
    return 0;
  }

  if (strcmp(action, "on") != 0 && strcmp(action, "off") != 0 &&
      strcmp(action, "toggle") != 0) {
    fprintf(stderr, "Usage: toggle-nightlight [toggle|on|off|--status]\n");
    return 2;
  }

  bool starting = false;
  pid_t pid = proc_find_exact("hyprsunset");
  if (pid == 0) {
    if (cmd_in_path("uwsm-app")) {
      char *sargv[] = {"uwsm-app", "--", "hyprsunset", NULL};
      spawn_detached(sargv);
    } else {
      char *sargv[] = {"hyprsunset", NULL};
      spawn_detached(sargv);
    }
    starting = true;
  } else if (proc_elapsed_seconds(pid) < 3) {
    starting = true;
  }

  int cur_temp = 0;
  bool has_cur = read_current_temp(&cur_temp);
  int target = ON_TEMP;
  if (strcmp(action, "on") == 0) {
    target = ON_TEMP;
  } else if (strcmp(action, "off") == 0) {
    target = OFF_TEMP;
  } else {
    if (has_cur && cur_temp < IDENTITY_TEMP) {
      target = OFF_TEMP;
    } else if (!has_cur && state_file_is_on(state_file)) {
      target = OFF_TEMP;
    } else {
      target = ON_TEMP;
    }
  }

  char target_str[16];
  snprintf(target_str, sizeof(target_str), "%d", target);
  char *set_argv[] = {"hyprctl", "hyprsunset", "temperature", target_str, NULL};

  for (int i = 0; i < 10; i++) {
    run_cmd_capture(set_argv, 1500, NULL, 0);
    int now = 0;
    if (!starting && read_current_temp(&now) && now == target) break;
    sleep_ms(200);
    if (read_current_temp(&now) && now == target) break;
  }

  mkdir_p(state_dir);
  if (target == OFF_TEMP) {
    char *id_argv[] = {"hyprctl", "hyprsunset", "identity", NULL};
    run_cmd_capture(id_argv, 1500, NULL, 0);
    FILE *fp = fopen(state_file, "w");
    if (fp) {
      fprintf(fp, "off\n");
      fclose(fp);
    }
    if (cmd_in_path("notify-send")) {
      char *nargv[] = {"notify-send", "-u", "low", "Nightlight",
                       "Disabled (6500K)", NULL};
      spawn_detached(nargv);
    }
  } else {
    FILE *fp = fopen(state_file, "w");
    if (fp) {
      fprintf(fp, "on\n");
      fclose(fp);
    }
    if (cmd_in_path("notify-send")) {
      char msg[64];
      snprintf(msg, sizeof(msg), "Enabled (%dK)", ON_TEMP);
      char *nargv[] = {"notify-send", "-u", "low", "Nightlight", msg, NULL};
      spawn_detached(nargv);
    }
  }

  const char *rargs[] = {"indicators", "refresh"};
  qs_ipc_call_detached(2, rargs);
  return 0;
}
