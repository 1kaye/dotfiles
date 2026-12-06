#include "desktop_common.h"

#define MAX_MONITORS 32

typedef struct {
  int id;
  char name[128];
  char make[256];
  char model[256];
  bool enabled;
  bool focused;
  double scale;
  char mirror_raw[128];
  char mirror_resolved[128];
  const char *obj_start;
  const char *obj_end;
} MonEntry;

static bool read_internal_backlight_pct(int *pct_out) {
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

  char cur_p[PATH_MAX], max_p[PATH_MAX];
  snprintf(cur_p, sizeof(cur_p), "/sys/class/backlight/%s/brightness", best);
  snprintf(max_p, sizeof(max_p), "/sys/class/backlight/%s/max_brightness", best);
  long long cur = 0, max_v = 0;
  if (!read_sysfs_ll(cur_p, &cur) || !read_sysfs_ll(max_p, &max_v) ||
      max_v <= 0) {
    return false;
  }
  int pct = (int)llround((double)cur * 100.0 / (double)max_v);
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  *pct_out = pct;
  return true;
}

static void sb_append_raw_field(StrBuf *sb, const char *obj, const char *key,
                                const char *fallback) {
  const char *vs = NULL, *ve = NULL;
  if (json_obj_find(obj, key, &vs, &ve) && ve > vs) {
    /* Compact whitespace inside arrays/values when emitting compact JSON */
    bool in_str = false;
    for (const char *p = vs; p < ve; p++) {
      char c = *p;
      if (in_str) {
        sb_append_ch(sb, c);
        if (c == '\\' && p + 1 < ve) {
          p++;
          sb_append_ch(sb, *p);
        } else if (c == '"') {
          in_str = false;
        }
      } else {
        if (c == '"') {
          in_str = true;
          sb_append_ch(sb, c);
        } else if (c != ' ' && c != '\t' && c != '\n' && c != '\r') {
          sb_append_ch(sb, c);
        }
      }
    }
  } else {
    sb_append(sb, fallback);
  }
}

int main(void) {
  char *raw = hypr_ipc_query("j/monitors all");
  MonEntry mons[MAX_MONITORS];
  int count = 0;

  if (raw) {
    const char *p = json_skip_ws(raw);
    if (*p == '[') {
      const char *cur = p + 1;
      const char *es = NULL, *ee = NULL;
      while (count < MAX_MONITORS && json_array_next(&cur, &es, &ee)) {
        MonEntry *m = &mons[count];
        memset(m, 0, sizeof(*m));
        m->obj_start = es;
        m->obj_end = ee;
        m->id = -1;
        m->scale = 1.0;

        json_obj_get_int(es, "id", &m->id);
        json_obj_get_str(es, "name", m->name, sizeof(m->name));
        json_obj_get_str(es, "make", m->make, sizeof(m->make));
        json_obj_get_str(es, "model", m->model, sizeof(m->model));
        bool disabled = false;
        json_obj_get_bool(es, "disabled", &disabled);
        m->enabled = !disabled;
        bool focused = false;
        json_obj_get_bool(es, "focused", &focused);
        m->focused = focused;
        json_obj_get_double(es, "scale", &m->scale);

        const char *mvs = NULL, *mve = NULL;
        if (json_obj_find(es, "mirrorOf", &mvs, &mve)) {
          if (*mvs == '"') {
            json_decode_string(mvs, m->mirror_raw, sizeof(m->mirror_raw));
          } else if (strncmp(mvs, "null", 4) == 0) {
            snprintf(m->mirror_raw, sizeof(m->mirror_raw), "none");
          } else {
            size_t len = (size_t)(mve - mvs);
            if (len >= sizeof(m->mirror_raw)) len = sizeof(m->mirror_raw) - 1;
            memcpy(m->mirror_raw, mvs, len);
            m->mirror_raw[len] = '\0';
          }
        } else {
          snprintf(m->mirror_raw, sizeof(m->mirror_raw), "none");
        }
        if (!m->mirror_raw[0]) {
          snprintf(m->mirror_raw, sizeof(m->mirror_raw), "none");
        }
        count++;
      }
    }
  }

  /* Resolve mirrorOf monitor IDs to names */
  for (int i = 0; i < count; i++) {
    if (strcmp(mons[i].mirror_raw, "none") == 0) {
      snprintf(mons[i].mirror_resolved, sizeof(mons[i].mirror_resolved),
               "none");
    } else {
      bool matched = false;
      for (int j = 0; j < count; j++) {
        char id_str[32];
        snprintf(id_str, sizeof(id_str), "%d", mons[j].id);
        if (strcmp(mons[i].mirror_raw, id_str) == 0) {
          snprintf(mons[i].mirror_resolved, sizeof(mons[i].mirror_resolved),
                   "%s", mons[j].name);
          matched = true;
          break;
        }
      }
      if (!matched) {
        snprintf(mons[i].mirror_resolved, sizeof(mons[i].mirror_resolved), "%s",
                 mons[i].mirror_raw);
      }
    }
  }

  int internal_bl = 0;
  bool has_internal_bl = read_internal_backlight_pct(&internal_bl);

  const MonEntry *focused_mon = NULL;
  const char *first_internal = "";
  const char *first_external = "";
  const char *first_internal_enabled = "";
  const char *first_mirrored = "";

  for (int i = 0; i < count; i++) {
    bool is_int = is_internal_connector(mons[i].name);
    if (!focused_mon && mons[i].focused) focused_mon = &mons[i];
    if (is_int && !first_internal[0]) first_internal = mons[i].name;
    if (!is_int && !first_external[0]) first_external = mons[i].name;
    if (is_int && mons[i].enabled && !first_internal_enabled[0]) {
      first_internal_enabled = mons[i].name;
    }
    if (!first_mirrored[0] && strcmp(mons[i].mirror_resolved, "none") != 0) {
      first_mirrored = is_int ? mons[i].mirror_resolved : mons[i].name;
    }
  }

  /* Line 0: focused monitor brightness */
  if (focused_mon && focused_mon->enabled &&
      is_internal_connector(focused_mon->name) && has_internal_bl) {
    printf("%d\n", internal_bl);
  } else {
    printf("\n");
  }

  /* Lines 1..4: internal, external, enabled internal, mirrored */
  printf("%s\n", first_internal);
  printf("%s\n", first_external);
  printf("%s\n", first_internal_enabled);
  printf("%s\n", first_mirrored);

  /* Line 5: focused monitor name */
  printf("%s\n", focused_mon ? focused_mon->name : "");

  /* Line 6: focused monitor normalized scale */
  if (focused_mon && focused_mon->enabled) {
    printf("%g\n", focused_mon->scale);
  } else {
    printf("\n");
  }

  /* Line 7: compact JSON array of monitors */
  StrBuf sb;
  sb_init(&sb);
  sb_append_ch(&sb, '[');
  for (int i = 0; i < count; i++) {
    if (i > 0) sb_append_ch(&sb, ',');
    const MonEntry *m = &mons[i];
    sb_append(&sb, "{\"name\":");
    sb_append_json_str(&sb, m->name);
    sb_append(&sb, ",\"make\":");
    sb_append_json_str(&sb, m->make);
    sb_append(&sb, ",\"model\":");
    sb_append_json_str(&sb, m->model);
    sb_append(&sb, ",\"enabled\":");
    sb_append(&sb, m->enabled ? "true" : "false");
    sb_append(&sb, ",\"focused\":");
    sb_append(&sb, m->focused ? "true" : "false");
    sb_append(&sb, ",\"width\":");
    sb_append_raw_field(&sb, m->obj_start, "width", "0");
    sb_append(&sb, ",\"height\":");
    sb_append_raw_field(&sb, m->obj_start, "height", "0");
    sb_append(&sb, ",\"physicalWidth\":");
    sb_append_raw_field(&sb, m->obj_start, "physicalWidth", "0");
    sb_append(&sb, ",\"physicalHeight\":");
    sb_append_raw_field(&sb, m->obj_start, "physicalHeight", "0");
    sb_append(&sb, ",\"refreshRate\":");
    sb_append_raw_field(&sb, m->obj_start, "refreshRate", "0");
    sb_append(&sb, ",\"scale\":");
    sb_append_raw_field(&sb, m->obj_start, "scale", "1");
    sb_append(&sb, ",\"x\":");
    sb_append_raw_field(&sb, m->obj_start, "x", "0");
    sb_append(&sb, ",\"y\":");
    sb_append_raw_field(&sb, m->obj_start, "y", "0");
    sb_append(&sb, ",\"transform\":");
    sb_append_raw_field(&sb, m->obj_start, "transform", "0");
    sb_append(&sb, ",\"mirrorOf\":");
    sb_append_json_str(&sb, m->mirror_resolved);
    sb_append(&sb, ",\"availableModes\":");
    sb_append_raw_field(&sb, m->obj_start, "availableModes", "[]");
    sb_append(&sb, ",\"brightness\":");
    if (m->enabled && is_internal_connector(m->name) && has_internal_bl) {
      char bstr[16];
      snprintf(bstr, sizeof(bstr), "%d", internal_bl);
      sb_append(&sb, bstr);
    } else {
      sb_append(&sb, "null");
    }
    sb_append_ch(&sb, '}');
  }
  sb_append_ch(&sb, ']');
  printf("%s\n", sb.data ? sb.data : "[]");
  sb_free(&sb);

  /* Line 8: mirror managed flag */
  char state_home[PATH_MAX], mirror_flag[PATH_MAX];
  get_state_home(state_home, sizeof(state_home));
  path_join(mirror_flag, sizeof(mirror_flag), state_home,
            "desktop/toggles/internal-monitor-mirror");
  if (file_exists_regular(mirror_flag)) {
    printf("on\n");
  } else {
    printf("\n");
  }

  free(raw);
  return 0;
}
