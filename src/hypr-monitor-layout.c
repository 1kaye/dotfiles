#include "desktop_common.h"

/*
 * Apply Hyprland monitor positions (and optionally a resized monitor's new
 * mode, scale, and transform) in a single atomic `eval hl.monitor(...)`,
 * preserving every monitor's active mode (@Hz), scale, and transform, then
 * persisting all updated monitor settings.
 */

#define MAX_MONITORS 32

typedef struct {
  char name[128];
  int width;
  int height;
  double refresh_rate;
  double scale;
  char scale_str[64];
  int x;
  int y;
  int transform;
  char mirror_of[128];
} MonitorInfo;

typedef struct {
  char name[128];
  int ox, oy;
  int x, y;
  int w, h;
  int orig_idx;
} RectItem;

typedef struct {
  char name[128];
  char position[64];
  char mode[64];
  char scale[64];
  char transform[16];
} ApplyItem;

static void usage(void) {
  fprintf(stderr, "Usage: hypr-monitor-layout NAME=XxY [NAME=XxY...]\n");
  fprintf(stderr,
          "       hypr-monitor-layout --resized NAME OLD_SIZE OLD_SCALE "
          "NEW_SIZE NEW_SCALE [MODE [TRANSFORM]]\n");
}

static bool is_safe_output(const char *s) {
  if (!s || !s[0]) return false;
  for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
    if (!(isalnum(*p) || *p == '.' || *p == '_' || *p == '-')) return false;
  }
  return true;
}

static bool parse_wh(const char *s, int *w_out, int *h_out) {
  if (!s || !isdigit((unsigned char)s[0])) return false;
  const char *p = s;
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
  if (*p != '\0') return false;
  *w_out = (int)w;
  *h_out = (int)h;
  return true;
}

static bool is_valid_scale(const char *s) {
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

static bool is_valid_mode(const char *s) {
  if (!s || !s[0]) return true;
  const char *p = s;
  if (!isdigit((unsigned char)*p)) return false;
  while (isdigit((unsigned char)*p)) p++;
  if (*p != 'x') return false;
  p++;
  if (!isdigit((unsigned char)*p)) return false;
  while (isdigit((unsigned char)*p)) p++;
  if (*p == '@') {
    p++;
    if (!*p) return false;
    while (*p) {
      if (!isdigit((unsigned char)*p) && *p != '.') return false;
      p++;
    }
  }
  return *p == '\0';
}

static bool is_valid_position(const char *s) {
  if (!s || !s[0]) return false;
  const char *p = s;
  if (*p == '-') p++;
  if (!isdigit((unsigned char)*p)) return false;
  while (isdigit((unsigned char)*p)) p++;
  if (*p != 'x') return false;
  p++;
  if (*p == '-') p++;
  if (!isdigit((unsigned char)*p)) return false;
  while (isdigit((unsigned char)*p)) p++;
  return *p == '\0';
}

static bool is_valid_transform(const char *s) {
  if (!s || !s[0]) return true;
  return s[0] >= '0' && s[0] <= '7' && s[1] == '\0';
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
    snprintf(m->mirror_of, sizeof(m->mirror_of), "none");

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
    json_obj_get_int(es, "x", &m->x);
    json_obj_get_int(es, "y", &m->y);
    json_obj_get_int(es, "transform", &m->transform);

    const char *mvs = NULL, *mve = NULL;
    if (json_obj_find(es, "mirrorOf", &mvs, &mve)) {
      if (*mvs == '"') {
        json_decode_string(mvs, m->mirror_of, sizeof(m->mirror_of));
      } else if (strncmp(mvs, "null", 4) == 0) {
        snprintf(m->mirror_of, sizeof(m->mirror_of), "none");
      } else {
        size_t len = (size_t)(mve - mvs);
        if (len >= sizeof(m->mirror_of)) len = sizeof(m->mirror_of) - 1;
        memcpy(m->mirror_of, mvs, len);
        m->mirror_of[len] = '\0';
      }
      if (!m->mirror_of[0]) {
        snprintf(m->mirror_of, sizeof(m->mirror_of), "none");
      }
    }
    count++;
  }
  return count;
}

static void logical_size(int w, int h, double s, int transform, int *lw,
                         int *lh) {
  if (s <= 0.0) s = 1.0;
  int a = (int)((double)w / s + 0.5);
  int b = (int)((double)h / s + 0.5);
  if ((transform & 1) != 0) {
    *lw = b;
    *lh = a;
  } else {
    *lw = a;
    *lh = b;
  }
}

static bool rects_overlap(const RectItem *a, const RectItem *b) {
  return a->x < b->x + b->w && b->x < a->x + a->w && a->y < b->y + b->h &&
         b->y < a->y + a->h;
}

static bool is_piled(const RectItem *r, int n) {
  for (int i = 0; i < n; i++) {
    for (int j = i + 1; j < n; j++) {
      if (rects_overlap(&r[i], &r[j])) return true;
    }
  }
  return false;
}

static void unpile_rects(RectItem *r, int n) {
  while (is_piled(r, n)) {
    int first_overlapping = -1;
    int first_non_overlapping = -1;

    for (int i = 0; i < n; i++) {
      if (r[i].x == r[i].ox && r[i].y == r[i].oy) continue;

      RectItem back = r[i];
      back.x = r[i].ox;
      back.y = r[i].oy;

      bool back_clear = true;
      for (int j = 0; j < n; j++) {
        if (strcmp(r[j].name, r[i].name) == 0) continue;
        if (rects_overlap(&back, &r[j])) {
          back_clear = false;
          break;
        }
      }
      if (!back_clear) continue;

      bool cur_overlaps = false;
      for (int j = 0; j < n; j++) {
        if (strcmp(r[j].name, r[i].name) == 0) continue;
        if (rects_overlap(&r[i], &r[j])) {
          cur_overlaps = true;
          break;
        }
      }

      if (cur_overlaps) {
        if (first_overlapping < 0) first_overlapping = i;
      } else {
        if (first_non_overlapping < 0) first_non_overlapping = i;
      }
    }

    int chosen = (first_overlapping >= 0) ? first_overlapping
                                          : first_non_overlapping;
    if (chosen < 0) break;
    r[chosen].x = r[chosen].ox;
    r[chosen].y = r[chosen].oy;
  }
}

static const char *g_sort_resized_name = "";

static void sort_key(const RectItem *a, int *k0, int *k1) {
  if (strcmp(a->name, g_sort_resized_name) == 0) {
    *k0 = 1;
    *k1 = 0;
  } else if (a->x > a->ox || a->y > a->oy) {
    *k0 = 0;
    *k1 = -(a->ox + a->oy);
  } else {
    *k0 = 2;
    *k1 = a->ox + a->oy;
  }
}

static int cmp_rect_order(const void *pa, const void *pb) {
  const RectItem *a = (const RectItem *)pa;
  const RectItem *b = (const RectItem *)pb;
  int ak0, ak1, bk0, bk1;
  sort_key(a, &ak0, &ak1);
  sort_key(b, &bk0, &bk1);
  if (ak0 != bk0) return (ak0 < bk0) ? -1 : 1;
  if (ak1 != bk1) return (ak1 < bk1) ? -1 : 1;
  return (a->orig_idx < b->orig_idx) ? -1 : 1;
}

int main(int argc, char **argv) {
  char *monitors_json = hypr_ipc_query("j/monitors");
  MonitorInfo mons[MAX_MONITORS];
  int mon_count = parse_monitors(monitors_json, mons, MAX_MONITORS);
  free(monitors_json);

  const char *resized_name = "";
  const char *resized_scale = "";
  const char *resized_mode = "";
  const char *resized_transform = "";

  char generated_specs[MAX_MONITORS][192];
  const char *spec_args[MAX_MONITORS];
  int spec_count = 0;

  if (argc >= 2 && strcmp(argv[1], "--resized") == 0) {
    int ow = 0, oh = 0, nw = 0, nh = 0;
    if (argc < 7 || argc > 9 || !parse_wh(argv[3], &ow, &oh) ||
        !is_valid_scale(argv[4]) || !parse_wh(argv[5], &nw, &nh) ||
        !is_valid_scale(argv[6]) ||
        (argc >= 8 && argv[7][0] && !is_valid_mode(argv[7])) ||
        (argc >= 9 && argv[8][0] && !is_valid_transform(argv[8]))) {
      usage();
      return 1;
    }

    double os = strtod(argv[4], NULL);
    double ns = strtod(argv[6], NULL);
    if (os <= 0.0 || ns <= 0.0) {
      usage();
      return 1;
    }

    resized_name = argv[2];
    resized_scale = argv[6];
    resized_mode = (argc >= 8) ? argv[7] : "";
    resized_transform = (argc >= 9) ? argv[8] : "";

    const MonitorInfo *target = NULL;
    for (int i = 0; i < mon_count; i++) {
      if (strcmp(mons[i].name, resized_name) == 0) {
        target = &mons[i];
        break;
      }
    }

    if (target) {
      int old_w = 0, old_h = 0, new_w = 0, new_h = 0;
      logical_size(ow, oh, os, target->transform, &old_w, &old_h);
      logical_size(nw, nh, ns, target->transform, &new_w, &new_h);

      RectItem rects[MAX_MONITORS];
      int rcount = 0;
      for (int i = 0; i < mon_count; i++) {
        if (strcmp(mons[i].mirror_of, "none") != 0) continue;
        RectItem *r = &rects[rcount];
        snprintf(r->name, sizeof(r->name), "%s", mons[i].name);
        r->ox = mons[i].x;
        r->oy = mons[i].y;
        r->orig_idx = rcount;

        bool is_resized = (strcmp(mons[i].name, resized_name) == 0);
        if (is_resized) {
          r->w = new_w;
          r->h = new_h;
        } else {
          logical_size(mons[i].width, mons[i].height, mons[i].scale,
                       mons[i].transform, &r->w, &r->h);
        }

        r->x = (!is_resized && mons[i].x >= target->x + old_w)
                   ? (mons[i].x + new_w - old_w)
                   : mons[i].x;
        r->y = (!is_resized && mons[i].y >= target->y + old_h)
                   ? (mons[i].y + new_h - old_h)
                   : mons[i].y;

        if (!is_resized &&
            (r->x == target->x + new_w || r->x + r->w == target->x) &&
            r->oy < target->y + old_h && r->oy + r->h > target->y &&
            r->y >= target->y + new_h) {
          r->y = target->y + new_h - r->h;
        } else if (!is_resized &&
                   (r->y == target->y + new_h || r->y + r->h == target->y) &&
                   r->ox < target->x + old_w && r->ox + r->w > target->x &&
                   r->x >= target->x + new_w) {
          r->x = target->x + new_w - r->w;
        }

        rcount++;
      }

      unpile_rects(rects, rcount);

      if (is_piled(rects, rcount)) {
        RectItem old_rects[MAX_MONITORS];
        for (int i = 0; i < rcount; i++) {
          old_rects[i] = rects[i];
          old_rects[i].x = old_rects[i].ox;
          old_rects[i].y = old_rects[i].oy;
        }
        if (!is_piled(old_rects, rcount)) {
          for (int i = 0; i < rcount; i++) {
            rects[i].x = rects[i].ox;
            rects[i].y = rects[i].oy;
          }
        }
      }

      g_sort_resized_name = resized_name;
      qsort(rects, (size_t)rcount, sizeof(RectItem), cmp_rect_order);

      for (int i = 0; i < rcount; i++) {
        snprintf(generated_specs[i], sizeof(generated_specs[i]), "%s=%dx%d",
                 rects[i].name, rects[i].x, rects[i].y);
        spec_args[i] = generated_specs[i];
      }
      spec_count = rcount;
    }
  } else {
    if (argc < 2) {
      usage();
      return 1;
    }
    for (int i = 1; i < argc && spec_count < MAX_MONITORS; i++) {
      spec_args[spec_count++] = argv[i];
    }
  }

  if (spec_count == 0) {
    usage();
    return 1;
  }

  ApplyItem items[MAX_MONITORS];
  StrBuf expr;
  sb_init(&expr);
  sb_append(&expr, "eval ");

  for (int i = 0; i < spec_count; i++) {
    const char *eq = strchr(spec_args[i], '=');
    if (!eq) {
      sb_free(&expr);
      usage();
      return 1;
    }

    size_t nlen = (size_t)(eq - spec_args[i]);
    if (nlen == 0 || nlen >= sizeof(items[i].name)) {
      sb_free(&expr);
      usage();
      return 1;
    }
    memcpy(items[i].name, spec_args[i], nlen);
    items[i].name[nlen] = '\0';
    snprintf(items[i].position, sizeof(items[i].position), "%s", eq + 1);

    if (!is_safe_output(items[i].name) ||
        !is_valid_position(items[i].position)) {
      sb_free(&expr);
      usage();
      return 1;
    }

    const MonitorInfo *mon = NULL;
    for (int j = 0; j < mon_count; j++) {
      if (strcmp(mons[j].name, items[i].name) == 0) {
        mon = &mons[j];
        break;
      }
    }
    if (!mon) {
      sb_free(&expr);
      fprintf(stderr, "No such monitor: %s\n", items[i].name);
      return 1;
    }

    char rate_str[32];
    format_rate_2dp(mon->refresh_rate, rate_str, sizeof(rate_str));
    snprintf(items[i].mode, sizeof(items[i].mode), "%dx%d@%s", mon->width,
             mon->height, rate_str);
    snprintf(items[i].scale, sizeof(items[i].scale), "%s", mon->scale_str);
    snprintf(items[i].transform, sizeof(items[i].transform), "%d",
             mon->transform);

    if (resized_name[0] && strcmp(items[i].name, resized_name) == 0) {
      if (resized_mode[0]) {
        snprintf(items[i].mode, sizeof(items[i].mode), "%s", resized_mode);
      }
      if (resized_scale[0]) {
        snprintf(items[i].scale, sizeof(items[i].scale), "%s", resized_scale);
      }
      if (resized_transform[0]) {
        snprintf(items[i].transform, sizeof(items[i].transform), "%s",
                 resized_transform);
      }
    }

    char stmt[384];
    snprintf(stmt, sizeof(stmt),
             "hl.monitor({ output = \"%s\", disabled = false, mode = \"%s\", "
             "position = \"%s\", scale = %s, transform = %s }) ",
             items[i].name, items[i].mode, items[i].position, items[i].scale,
             items[i].transform);
    sb_append(&expr, stmt);
  }

  char *resp = hypr_ipc_query(expr.data);
  free(resp);
  sb_free(&expr);

  for (int i = 0; i < spec_count; i++) {
    char *pargv[] = {"hypr-monitor-persist", items[i].name, items[i].scale,
                     items[i].mode, items[i].position, items[i].transform,
                     NULL};
    run_cmd_alloc(pargv, 5000, false, NULL);
  }

  return 0;
}
