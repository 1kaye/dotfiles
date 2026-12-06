#include "desktop_common.h"

/*
 * Query or adjust monitor scaling (up, down, or explicit scale in [1, 4]),
 * snapping to clean 1/120 divisors of gcd(w*120, h*120), persisting settings,
 * reflowing multi-monitor layouts via hypr-monitor-layout, and appending an
 * audit record to $XDG_STATE_HOME/desktop/monitors/scaling.
 */

#define MAX_MONITORS 32

typedef struct {
  char name[128];
  int width;
  int height;
  double refresh_rate;
  double scale;
  char scale_str[64];
  int transform;
  bool focused;
} MonitorInfo;

static const double PRESET_VALS[] = {1.0, 1.25, 1.6, 2.0, 3.0, 4.0};
static const char *const PRESET_STRS[] = {"1", "1.25", "1.6", "2", "3", "4"};
#define PRESET_COUNT 6

static void usage(FILE *stream) {
  fprintf(stream, "Usage: hypr-monitor-scaling [--monitor NAME] [up|down|SCALE]\n");
}

static double my_fabs(double x) { return x < 0.0 ? -x : x; }

static bool is_safe_output(const char *s) {
  if (!s || !s[0]) return false;
  for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
    if (!(isalnum(*p) || *p == '.' || *p == '_' || *p == '-')) return false;
  }
  return true;
}

static bool is_valid_scale_str(const char *s) {
  if (!s || !isdigit((unsigned char)s[0])) return false;
  const char *p = s;
  while (isdigit((unsigned char)*p)) p++;
  if (*p == '.') {
    p++;
    if (!isdigit((unsigned char)*p)) return false;
    while (isdigit((unsigned char)*p)) p++;
  }
  return *p == '\0';
}

static void format_rate_2dp(double rate, char *out, size_t out_sz) {
  long long c = (long long)(rate * 100.0 + (rate >= 0.0 ? 0.5 : -0.5));
  if (c < 0) c = 0;
  long long whole = c / 100;
  long long frac = c % 100;
  if (frac == 0) {
    snprintf(out, out_sz, "%lld", whole);
  } else if (frac % 10 == 0) {
    snprintf(out, out_sz, "%lld.%lld", whole, frac / 10);
  } else {
    snprintf(out, out_sz, "%lld.%02lld", whole, frac);
  }
}

static void format_scale_trim(double v, char *out, size_t out_sz) {
  snprintf(out, out_sz, "%.6f", v);
  size_t len = strlen(out);
  if (strchr(out, '.')) {
    while (len > 0 && out[len - 1] == '0') out[--len] = '\0';
    if (len > 0 && out[len - 1] == '.') out[--len] = '\0';
  }
}

static long long gcd_ll(long long a, long long b) {
  if (a < 0) a = -a;
  if (b < 0) b = -b;
  while (b != 0) {
    long long t = a % b;
    a = b;
    b = t;
  }
  return a;
}

static double clean_scale_val(double scale, int width, int height) {
  long long g = gcd_ll((long long)width * 120LL, (long long)height * 120LL);
  if (g <= 0) return scale;
  long long k = (long long)(scale * 120.0 + 0.5);
  if (k < 1) k = 1;
  if (k > g) k = g;
  while (g % k != 0) k++;
  return (double)k / 120.0;
}

static const char *scale_from_current(const char *direction, double cur_scale,
                                      int width, int height) {
  double eff_scales[PRESET_COUNT];
  const char *labels[PRESET_COUNT];
  double distances[PRESET_COUNT];
  char keys[PRESET_COUNT][32];
  int n = 0;

  for (int i = 0; i < PRESET_COUNT; i++) {
    double eff = clean_scale_val(PRESET_VALS[i], width, height);
    char key[32];
    snprintf(key, sizeof(key), "%.8f", eff);
    double dist = my_fabs(PRESET_VALS[i] - eff);

    int existing = -1;
    for (int j = 0; j < n; j++) {
      if (strcmp(keys[j], key) == 0) {
        existing = j;
        break;
      }
    }
    if (existing < 0) {
      snprintf(keys[n], sizeof(keys[n]), "%s", key);
      eff_scales[n] = eff;
      labels[n] = PRESET_STRS[i];
      distances[n] = dist;
      n++;
    } else if (dist < distances[existing]) {
      labels[existing] = PRESET_STRS[i];
      distances[existing] = dist;
    }
  }

  int best = 0;
  double best_diff = 1e9;
  for (int i = 0; i < n; i++) {
    double diff = my_fabs(cur_scale - eff_scales[i]);
    if (diff < best_diff) {
      best_diff = diff;
      best = i;
    }
  }

  if (strcmp(direction, "next") == 0) {
    return labels[(best + 1 < n) ? best + 1 : n - 1];
  }
  if (strcmp(direction, "previous") == 0) {
    return labels[(best > 0) ? best - 1 : 0];
  }
  return labels[best];
}

static void read_cmdline_for_pid(pid_t pid, char *out, size_t out_sz) {
  out[0] = '\0';
  if (pid <= 0) return;

  char path[64];
  snprintf(path, sizeof(path), "/proc/%d/cmdline", (int)pid);
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) return;

  char raw[1024];
  ssize_t n = read(fd, raw, sizeof(raw) - 1);
  close(fd);
  if (n <= 0) return;

  size_t w = 0;
  bool prev_space = false;
  for (ssize_t i = 0; i < n && w + 1 < out_sz; i++) {
    unsigned char c = (unsigned char)raw[i];
    bool is_sp = (c == '\0' || c == '\t' || c == '\n' || isspace(c));
    if (is_sp) {
      if (!prev_space) {
        out[w++] = ' ';
        prev_space = true;
      }
    } else {
      out[w++] = (char)c;
      prev_space = false;
    }
  }
  while (w > 0 && out[w - 1] == ' ') w--;
  out[w] = '\0';
}

static pid_t read_ppid_of(pid_t pid) {
  if (pid <= 0) return 0;
  char path[64];
  snprintf(path, sizeof(path), "/proc/%d/stat", (int)pid);
  char buf[512];
  if (!read_small_file(path, buf, sizeof(buf))) return 0;
  char *rparen = strrchr(buf, ')');
  if (!rparen) return 0;
  const char *p = rparen + 1;
  while (*p == ' ') p++;
  if (!*p) return 0;
  p++; /* skip state char */
  while (*p == ' ') p++;
  return (pid_t)strtol(p, NULL, 10);
}

static void format_iso8601_now(char *out, size_t out_sz) {
  time_t now = time(NULL);
  struct tm lt;
  if (!localtime_r(&now, &lt)) {
    snprintf(out, out_sz, "1970-01-01T00:00:00+00:00");
    return;
  }
  char tmp[64];
  strftime(tmp, sizeof(tmp), "%Y-%m-%dT%H:%M:%S%z", &lt);
  size_t len = strlen(tmp);
  if (len >= 5 && (tmp[len - 5] == '+' || tmp[len - 5] == '-')) {
    /* Insert ':' between timezone hours and minutes */
    snprintf(out, out_sz, "%.*s:%s", (int)(len - 2), tmp, tmp + len - 2);
  } else {
    snprintf(out, out_sz, "%s", tmp);
  }
}

static void audit_scale_change(const char *requested, const char *monitor,
                               const char *current_scale,
                               const char *new_scale) {
  char state_home[PATH_MAX];
  char mon_dir[PATH_MAX];
  char log_path[PATH_MAX];
  get_state_home(state_home, sizeof(state_home));
  if (!path_join(mon_dir, sizeof(mon_dir), state_home, "desktop/monitors") ||
      !path_join(log_path, sizeof(log_path), mon_dir, "scaling")) {
    return;
  }
  if (mkdir_p(mon_dir) != 0) return;

  pid_t parent_pid = getppid();
  pid_t grandparent_pid = read_ppid_of(parent_pid);
  char parent_cmd[512];
  char grandparent_cmd[512];
  read_cmdline_for_pid(parent_pid, parent_cmd, sizeof(parent_cmd));
  read_cmdline_for_pid(grandparent_pid, grandparent_cmd,
                       sizeof(grandparent_cmd));

  char ts[64];
  format_iso8601_now(ts, sizeof(ts));

  char gppid_str[32] = "";
  if (grandparent_pid > 0) {
    snprintf(gppid_str, sizeof(gppid_str), "%d", (int)grandparent_pid);
  }

  FILE *fp = fopen(log_path, "a");
  if (!fp) return;
  fprintf(fp,
          "at=%s\trequested=%s\tcurrent=%s\tnew=%s\tmonitor=%s\tpid=%d\t"
          "ppid=%d\tparent=%s\tgppid=%s\tgrandparent=%s\n",
          ts, requested, current_scale, new_scale, monitor, (int)getpid(),
          (int)parent_pid, parent_cmd, gppid_str, grandparent_cmd);
  fclose(fp);
}

static int parse_monitors(const char *json, MonitorInfo *mons, int max_mons) {
  if (!json) return 0;
  const char *p = json_skip_ws(json);
  if (*p != '[') return 0;

  int count = 0;
  const char *cur = p + 1;
  const char *es = NULL, *ee = NULL;
  while (count < max_mons && json_array_next(&cur, &es, &ee)) {
    MonitorInfo *m = &mons[count];
    memset(m, 0, sizeof(*m));
    m->scale = 1.0;

    json_obj_get_str(es, "name", m->name, sizeof(m->name));
    json_obj_get_int(es, "width", &m->width);
    json_obj_get_int(es, "height", &m->height);
    json_obj_get_double(es, "refreshRate", &m->refresh_rate);
    json_obj_get_double(es, "scale", &m->scale);
    const char *svs = NULL, *sve = NULL;
    if (json_obj_find(es, "scale", &svs, &sve) && sve > svs) {
      size_t slen = (size_t)(sve - svs);
      if (slen >= sizeof(m->scale_str)) slen = sizeof(m->scale_str) - 1;
      memcpy(m->scale_str, svs, slen);
      m->scale_str[slen] = '\0';
    } else {
      format_scale_trim(m->scale, m->scale_str, sizeof(m->scale_str));
    }
    json_obj_get_int(es, "transform", &m->transform);
    json_obj_get_bool(es, "focused", &m->focused);
    count++;
  }
  return count;
}

static int apply_scale(const MonitorInfo *target, int others,
                       const char *requested_scale_str,
                       const char *requested_label) {
  if (!is_safe_output(target->name)) {
    fprintf(stderr, "Refusing unsafe monitor name\n");
    return 1;
  }

  double req_val = strtod(requested_scale_str, NULL);
  double clean_val = clean_scale_val(req_val, target->width, target->height);
  char new_scale[64];
  snprintf(new_scale, sizeof(new_scale), "%g", clean_val);

  char rate_str[32];
  format_rate_2dp(target->refresh_rate, rate_str, sizeof(rate_str));
  char mode[64];
  snprintf(mode, sizeof(mode), "%dx%d@%s", target->width, target->height,
           rate_str);
  char transform_str[16];
  snprintf(transform_str, sizeof(transform_str), "%d", target->transform);

  char *pargv[] = {"hypr-monitor-persist", (char *)target->name, new_scale,
                   mode, "", transform_str, NULL};
  run_cmd_alloc(pargv, 5000, false, NULL);

  if (others > 0) {
    char wh[64];
    snprintf(wh, sizeof(wh), "%dx%d", target->width, target->height);
    char *largv[] = {"hypr-monitor-layout", "--resized",
                     (char *)target->name,  wh,
                     (char *)target->scale_str, wh,
                     new_scale,             mode,
                     transform_str,         NULL};
    run_cmd_alloc(largv, 5000, false, NULL);
  } else {
    char cmd[384];
    snprintf(cmd, sizeof(cmd),
             "eval hl.monitor({ output = \"%s\", disabled = false, mode = \"%s\", position = "
             "\"auto\", scale = %s, transform = %s })",
             target->name, mode, new_scale, transform_str);
    char *resp = hypr_ipc_query(cmd);
    free(resp);
  }

  audit_scale_change(requested_label, target->name, target->scale_str,
                     new_scale);
  return 0;
}

int main(int argc, char **argv) {
  const char *monitor_name = NULL;
  int argi = 1;

  if (argi < argc && strcmp(argv[argi], "--monitor") == 0) {
    if (argi + 1 >= argc || !argv[argi + 1][0]) {
      usage(stderr);
      return 1;
    }
    monitor_name = argv[argi + 1];
    argi += 2;
  }

  const char *action = (argi < argc) ? argv[argi] : "";

  if (strcmp(action, "-h") == 0 || strcmp(action, "--help") == 0) {
    usage(stdout);
    return 0;
  }

  char *monitors_json = hypr_ipc_query("j/monitors");
  MonitorInfo mons[MAX_MONITORS];
  int mon_count = parse_monitors(monitors_json, mons, MAX_MONITORS);
  free(monitors_json);

  const MonitorInfo *target = NULL;
  for (int i = 0; i < mon_count; i++) {
    if (monitor_name) {
      if (strcmp(mons[i].name, monitor_name) == 0) {
        target = &mons[i];
        break;
      }
    } else if (mons[i].focused) {
      target = &mons[i];
      break;
    }
  }

  if (!target) {
    fprintf(stderr, "No such monitor: %s\n",
            monitor_name ? monitor_name : "focused");
    return 1;
  }

  int others = 0;
  for (int i = 0; i < mon_count; i++) {
    if (strcmp(mons[i].name, target->name) != 0) others++;
  }

  if (!action[0]) {
    printf("%g\n", target->scale);
    return 0;
  }

  if (strcmp(action, "up") == 0) {
    const char *next =
        scale_from_current("next", target->scale, target->width, target->height);
    return apply_scale(target, others, next, "up");
  }

  if (strcmp(action, "down") == 0) {
    const char *prev = scale_from_current("previous", target->scale,
                                          target->width, target->height);
    return apply_scale(target, others, prev, "down");
  }

  if (is_valid_scale_str(action)) {
    double v = strtod(action, NULL);
    if (v >= 1.0 && v <= 4.0) {
      return apply_scale(target, others, action, action);
    }
  }

  usage(stderr);
  return 1;
}
