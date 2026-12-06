#include "desktop_common.h"

/*
 * Query or set monitor rotation (0, 90, 180, 270 degrees), persisting settings
 * and reflowing multi-monitor layouts via hypr-monitor-layout.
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

static void usage(FILE *stream) {
  fprintf(stream, "Usage: hypr-monitor-rotate [--monitor NAME] [0|90|180|270]\n");
}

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

  if (!arg[0]) {
    if (target->transform < 4) {
      printf("%d\n", target->transform * 90);
    } else {
      printf("flipped\n");
    }
    return 0;
  }

  int transform = -1;
  if (strcmp(arg, "0") == 0) transform = 0;
  else if (strcmp(arg, "90") == 0) transform = 1;
  else if (strcmp(arg, "180") == 0) transform = 2;
  else if (strcmp(arg, "270") == 0) transform = 3;
  else {
    usage(stderr);
    return 1;
  }

  if (!is_safe_output(target->name)) {
    fprintf(stderr, "Refusing unsafe monitor name\n");
    return 1;
  }

  char rate_str[32];
  format_rate_2dp(target->refresh_rate, rate_str, sizeof(rate_str));
  char mode[64];
  snprintf(mode, sizeof(mode), "%dx%d@%s", target->width, target->height,
           rate_str);
  char transform_str[16];
  snprintf(transform_str, sizeof(transform_str), "%d", transform);

  char *pargv[] = {"hypr-monitor-persist", (char *)target->name,
                   (char *)target->scale_str, mode, "", transform_str, NULL};
  run_cmd_alloc(pargv, 5000, false, NULL);

  int others = 0;
  for (int i = 0; i < mon_count; i++) {
    if (strcmp(mons[i].name, target->name) != 0) others++;
  }

  if (others > 0) {
    char old_size[64];
    char new_size[64];
    snprintf(old_size, sizeof(old_size), "%dx%d", target->width,
             target->height);
    if ((target->transform & 1) != (transform & 1)) {
      snprintf(new_size, sizeof(new_size), "%dx%d", target->height,
               target->width);
    } else {
      snprintf(new_size, sizeof(new_size), "%dx%d", target->width,
               target->height);
    }
    char *largv[] = {"hypr-monitor-layout", "--resized",
                     (char *)target->name,  old_size,
                     (char *)target->scale_str, new_size,
                     (char *)target->scale_str, mode,
                     transform_str,         NULL};
    return run_cmd_alloc(largv, 5000, false, NULL);
  }

  char cmd[384];
  snprintf(cmd, sizeof(cmd),
           "eval hl.monitor({ output = \"%s\", mode = \"%s\", position = "
           "\"auto\", scale = %s, transform = %s })",
           target->name, mode, target->scale_str, transform_str);
  char *resp = hypr_ipc_query(cmd);
  free(resp);
  return 0;
}
