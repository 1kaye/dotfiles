#include "desktop_common.h"

/*
 * Query or set monitor resolution (and optional refresh rate) from the monitor's
 * advertised availableModes, keeping clean scale divisors and reflowing
 * multi-monitor layouts via hypr-monitor-layout.
 */

#define MAX_MONITORS 32

typedef struct {
  char name[128];
  int width;
  int height;
  double scale;
  char scale_str[64];
  int transform;
  bool focused;
  const char *obj_start;
} MonitorInfo;

static void usage(FILE *stream) {
  fprintf(stream,
          "Usage: hypr-monitor-resolution [--monitor NAME] "
          "[WIDTHxHEIGHT[@RATE]]\n");
}

static double my_fabs(double x) { return x < 0.0 ? -x : x; }

static bool is_safe_output(const char *s) {
  if (!s || !s[0]) return false;
  for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
    if (!(isalnum(*p) || *p == '.' || *p == '_' || *p == '-')) return false;
  }
  return true;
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

/* Match ^([0-9]+x[0-9]+)(@([0-9]+([.][0-9]+)?))?$ */
static bool parse_res_arg(const char *arg, char *size_out, size_t size_sz,
                          int *w_out, int *h_out, bool *has_rate,
                          double *rate_out) {
  const char *p = arg;
  if (!isdigit((unsigned char)*p)) return false;
  long w = 0;
  while (isdigit((unsigned char)*p)) {
    w = w * 10 + (*p - '0');
    if (w > 1000000) return false;
    p++;
  }
  if (*p != 'x') return false;
  p++;
  if (!isdigit((unsigned char)*p)) return false;
  long h = 0;
  while (isdigit((unsigned char)*p)) {
    h = h * 10 + (*p - '0');
    if (h > 1000000) return false;
    p++;
  }
  size_t slen = (size_t)(p - arg);
  if (slen >= size_sz) return false;
  memcpy(size_out, arg, slen);
  size_out[slen] = '\0';
  *w_out = (int)w;
  *h_out = (int)h;

  *has_rate = false;
  *rate_out = 0.0;
  if (*p == '@') {
    p++;
    const char *rstart = p;
    if (!isdigit((unsigned char)*p)) return false;
    while (isdigit((unsigned char)*p)) p++;
    if (*p == '.') {
      p++;
      if (!isdigit((unsigned char)*p)) return false;
      while (isdigit((unsigned char)*p)) p++;
    }
    if (*p != '\0') return false;
    *has_rate = true;
    *rate_out = strtod(rstart, NULL);
    return true;
  }
  return *p == '\0';
}

/* Match ^([0-9]+x[0-9]+)@([0-9.]+)Hz$ */
static bool parse_avail_mode(const char *s, char *size_out, size_t size_sz,
                             double *rate_out) {
  const char *p = s;
  if (!isdigit((unsigned char)*p)) return false;
  while (isdigit((unsigned char)*p)) p++;
  if (*p != 'x') return false;
  p++;
  if (!isdigit((unsigned char)*p)) return false;
  while (isdigit((unsigned char)*p)) p++;
  size_t slen = (size_t)(p - s);
  if (*p != '@' || slen >= size_sz) return false;
  p++;
  const char *rstart = p;
  if (!isdigit((unsigned char)*p) && *p != '.') return false;
  while (isdigit((unsigned char)*p) || *p == '.') p++;
  if (strcmp(p, "Hz") != 0) return false;

  memcpy(size_out, s, slen);
  size_out[slen] = '\0';
  *rate_out = strtod(rstart, NULL);
  return true;
}

static bool find_best_mode(const char *mon_obj, const char *req_size,
                           bool has_rate, double req_rate, char *mode_out,
                           size_t mode_sz) {
  const char *vs = NULL, *ve = NULL;
  if (!json_obj_find(mon_obj, "availableModes", &vs, &ve)) return false;
  vs = json_skip_ws(vs);
  if (*vs != '[') return false;

  const char *cur = vs + 1;
  const char *es = NULL, *ee = NULL;
  bool found = false;
  double best_rate = -1.0;

  while (json_array_next(&cur, &es, &ee)) {
    char entry[128];
    if (!json_decode_string(es, entry, sizeof(entry))) continue;
    char esize[64];
    double erate = 0.0;
    if (!parse_avail_mode(entry, esize, sizeof(esize), &erate)) continue;
    if (strcmp(esize, req_size) != 0) continue;
    if (has_rate && my_fabs(erate - req_rate) >= 0.01) continue;
    if (!found || erate > best_rate) {
      found = true;
      best_rate = erate;
    }
  }

  if (!found) return false;
  char rate_str[32];
  format_rate_2dp(best_rate, rate_str, sizeof(rate_str));
  snprintf(mode_out, mode_sz, "%s@%s", req_size, rate_str);
  return true;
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
    m->obj_start = es;

    json_obj_get_str(es, "name", m->name, sizeof(m->name));
    json_obj_get_int(es, "width", &m->width);
    json_obj_get_int(es, "height", &m->height);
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

  const char *arg = (argi < argc) ? argv[argi] : "";
  if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
    usage(stdout);
    return 0;
  }

  char *monitors_json = hypr_ipc_query("j/monitors");
  MonitorInfo mons[MAX_MONITORS];
  int mon_count = parse_monitors(monitors_json, mons, MAX_MONITORS);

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
    free(monitors_json);
    fprintf(stderr, "No such monitor: %s\n",
            monitor_name ? monitor_name : "focused");
    return 1;
  }

  if (!arg[0]) {
    printf("%dx%d\n", target->width, target->height);
    free(monitors_json);
    return 0;
  }

  char size[64];
  int new_w = 0, new_h = 0;
  bool has_rate = false;
  double req_rate = 0.0;
  if (!parse_res_arg(arg, size, sizeof(size), &new_w, &new_h, &has_rate,
                     &req_rate)) {
    free(monitors_json);
    usage(stderr);
    return 1;
  }

  if (!is_safe_output(target->name)) {
    free(monitors_json);
    fprintf(stderr, "Refusing unsafe monitor name\n");
    return 1;
  }

  char mode[64];
  if (!find_best_mode(target->obj_start, size, has_rate, req_rate, mode,
                      sizeof(mode))) {
    fprintf(stderr, "%s does not support %s\n", target->name, arg);
    free(monitors_json);
    return 1;
  }

  int others = 0;
  for (int i = 0; i < mon_count; i++) {
    if (strcmp(mons[i].name, target->name) != 0) others++;
  }

  double clean_s = clean_scale_val(target->scale, new_w, new_h);
  char scale_str[64];
  snprintf(scale_str, sizeof(scale_str), "%g", clean_s);

  char old_size[64];
  snprintf(old_size, sizeof(old_size), "%dx%d", target->width, target->height);
  char transform_str[16];
  snprintf(transform_str, sizeof(transform_str), "%d", target->transform);

  char active_monitor[128];
  snprintf(active_monitor, sizeof(active_monitor), "%s", target->name);
  char old_scale_str[64];
  snprintf(old_scale_str, sizeof(old_scale_str), "%s", target->scale_str);
  free(monitors_json);

  char *pargv[] = {"hypr-monitor-persist", active_monitor, scale_str, mode, "",
                   transform_str, NULL};
  run_cmd_alloc(pargv, 5000, false, NULL);

  if (others > 0) {
    char *largv[] = {"hypr-monitor-layout", "--resized",   active_monitor,
                     old_size,              old_scale_str, size,
                     scale_str,             mode,          transform_str,
                     NULL};
    return run_cmd_alloc(largv, 5000, false, NULL);
  }

  char cmd[384];
  snprintf(cmd, sizeof(cmd),
           "eval hl.monitor({ output = \"%s\", mode = \"%s\", position = "
           "\"auto\", scale = %s, transform = %s })",
           active_monitor, mode, scale_str, transform_str);
  char *resp = hypr_ipc_query(cmd);
  free(resp);
  return 0;
}
