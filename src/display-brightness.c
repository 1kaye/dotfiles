#include "desktop_common.h"
#include <sys/file.h>

static bool find_backlight_device(char *dev_out, size_t dev_sz) {
  dev_out[0] = '\0';
  DIR *d = opendir("/sys/class/backlight");
  if (!d) return false;

  char best[256] = "";
  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (ent->d_name[0] == '.') continue;
    if (strcmp(ent->d_name, "appletb_backlight") == 0) continue;
    char max_p[PATH_MAX];
    snprintf(max_p, sizeof(max_p), "/sys/class/backlight/%s/max_brightness",
             ent->d_name);
    long long max_v = 0;
    if (!read_sysfs_ll(max_p, &max_v) || max_v <= 0) continue;
    if (!best[0] || strcmp(ent->d_name, best) < 0) {
      snprintf(best, sizeof(best), "%s", ent->d_name);
    }
  }
  closedir(d);

  if (!best[0]) return false;
  snprintf(dev_out, dev_sz, "%s", best);
  return true;
}

static bool read_backlight_percent(const char *dev, int *pct_out,
                                   long long *max_out) {
  char cur_p[PATH_MAX], max_p[PATH_MAX];
  snprintf(cur_p, sizeof(cur_p), "/sys/class/backlight/%s/brightness", dev);
  snprintf(max_p, sizeof(max_p), "/sys/class/backlight/%s/max_brightness", dev);
  long long cur = 0, max_v = 0;
  if (!read_sysfs_ll(cur_p, &cur) || !read_sysfs_ll(max_p, &max_v) ||
      max_v <= 0) {
    return false;
  }
  int pct = (int)llround((double)cur * 100.0 / (double)max_v);
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  *pct_out = pct;
  if (max_out) *max_out = max_v;
  return true;
}

static bool all_active_dpms_on(void) {
  char *mons = hypr_ipc_query("j/monitors");
  if (!mons) return false;

  int active = 0;
  bool all_on = true;
  const char *p = json_skip_ws(mons);
  if (*p == '[') {
    const char *cur = p + 1;
    const char *es = NULL, *ee = NULL;
    while (json_array_next(&cur, &es, &ee)) {
      bool disabled = false;
      bool dpms = false;
      json_obj_get_bool(es, "disabled", &disabled);
      if (!disabled) {
        active++;
        if (!json_obj_get_bool(es, "dpmsStatus", &dpms) || !dpms) {
          all_on = false;
        }
      }
    }
  }
  free(mons);
  return active > 0 && all_on;
}

static bool try_write_sysfs_percent(const char *dev, long long max_v,
                                    const char *step) {
  /* Only handle pure absolute N% directly via sysfs; relative syntax falls
   * through to brightnessctl. */
  size_t len = strlen(step);
  if (len < 2 || step[len - 1] != '%' || !isdigit((unsigned char)step[0])) {
    return false;
  }
  for (size_t i = 0; i < len - 1; i++) {
    if (!isdigit((unsigned char)step[i])) return false;
  }
  long pct = strtol(step, NULL, 10);
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  long long raw = (long long)llround((double)pct * (double)max_v / 100.0);

  char cur_p[PATH_MAX];
  snprintf(cur_p, sizeof(cur_p), "/sys/class/backlight/%s/brightness", dev);
  int fd = open(cur_p, O_WRONLY | O_CLOEXEC);
  if (fd < 0) return false;
  char buf[32];
  int n = snprintf(buf, sizeof(buf), "%lld\n", raw);
  ssize_t w = (n > 0) ? write(fd, buf, (size_t)n) : -1;
  close(fd);
  return w == n;
}

int main(int argc, char **argv) {
  const char *monitor = "";
  int idx = 1;

  while (idx < argc) {
    if (strcmp(argv[idx], "--no-osd") == 0) {
      idx++;
    } else if (strcmp(argv[idx], "--monitor") == 0) {
      if (idx + 1 >= argc) return 1;
      monitor = argv[idx + 1];
      idx += 2;
    } else {
      break;
    }
  }

  const char *action = (idx < argc && argv[idx][0]) ? argv[idx] : "get";

  if (strcmp(action, "off") == 0) {
    hypr_dispatch_try("hl.dsp.dpms({ action = \"disable\" })", "dpms off");
    return 0;
  }
  if (strcmp(action, "on") == 0) {
    if (all_active_dpms_on()) return 0;
    hypr_dispatch_try("hl.dsp.dpms({ action = \"enable\" })", "dpms on");
    return 0;
  }

  if (monitor[0] && !is_internal_connector(monitor)) {
    return 1;
  }

  char dev[256] = "";
  if (!find_backlight_device(dev, sizeof(dev))) return 1;

  if (strcmp(action, "status") == 0 || strcmp(action, "get") == 0) {
    int pct = 0;
    if (!read_backlight_percent(dev, &pct, NULL)) return 1;
    printf("%d\n", pct);
    return 0;
  }

  char rdir[PATH_MAX];
  const char *xdg_r = getenv("XDG_RUNTIME_DIR");
  if (xdg_r && xdg_r[0]) {
    snprintf(rdir, sizeof(rdir), "%s", xdg_r);
  } else {
    snprintf(rdir, sizeof(rdir), "/tmp");
  }
  char lock_path[PATH_MAX];
  path_join(lock_path, sizeof(lock_path), rdir, "desktop-brightness.lock");
  int lock_fd = open(lock_path, O_CREAT | O_RDWR | O_CLOEXEC, 0600);
  if (lock_fd >= 0) {
    if (flock(lock_fd, LOCK_EX | LOCK_NB) < 0) {
      close(lock_fd);
      return 0;
    }
  }

  int current = 0;
  long long max_v = 0;
  if (!read_backlight_percent(dev, &current, &max_v)) {
    if (lock_fd >= 0) close(lock_fd);
    return 1;
  }

  char step[64] = "";
  if (strcmp(action, "up") == 0 || strcmp(action, "+5") == 0 ||
      strcmp(action, "+5%") == 0) {
    int target = (current < 5) ? (current + 1) : (current + 5);
    if (target > 100) target = 100;
    snprintf(step, sizeof(step), "%d%%", target);
  } else if (strcmp(action, "down") == 0 || strcmp(action, "-5") == 0 ||
             strcmp(action, "5%-") == 0) {
    int target = (current <= 5) ? (current - 1) : (current - 5);
    if (target < 1) target = 1;
    snprintf(step, sizeof(step), "%d%%", target);
  } else if (strcmp(action, "up-small") == 0 || strcmp(action, "+1") == 0 ||
             strcmp(action, "+1%") == 0) {
    int target = current + 1;
    if (target > 100) target = 100;
    snprintf(step, sizeof(step), "%d%%", target);
  } else if (strcmp(action, "down-small") == 0 || strcmp(action, "-1") == 0 ||
             strcmp(action, "1%-") == 0) {
    int target = current - 1;
    if (target < 1) target = 1;
    snprintf(step, sizeof(step), "%d%%", target);
  } else if (strcmp(action, "min") == 0) {
    snprintf(step, sizeof(step), "1%%");
  } else if (strcmp(action, "max") == 0) {
    snprintf(step, sizeof(step), "100%%");
  } else if (action[strlen(action) - 1] == '%') {
    snprintf(step, sizeof(step), "%s", action);
  } else if (isdigit((unsigned char)action[0])) {
    snprintf(step, sizeof(step), "%s%%", action);
  } else {
    fprintf(
        stderr,
        "Usage: display-brightness [--no-osd] [--monitor <name>] [get|status|up|down|up-small|down-small|min|max|<N%%>|<+N%%>|<N%%->|off|on]\n");
    if (lock_fd >= 0) close(lock_fd);
    return 2;
  }

  int rc = 0;
  if (!try_write_sysfs_percent(dev, max_v, step)) {
    char *bargv[] = {"brightnessctl", "-c", "backlight", "-m",
                     "set",           step, NULL};
    rc = run_cmd_capture(bargv, 2000, NULL, 0);
  }

  if (lock_fd >= 0) close(lock_fd);
  if (rc != 0) return rc;

  const char *ipc_args[] = {"panel", "refresh", "display"};
  qs_ipc_call_detached(3, ipc_args);
  return 0;
}
