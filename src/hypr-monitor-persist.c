#include "desktop_common.h"

/*
 * Persist per-monitor settings keyed by physical monitor identity in:
 *   $XDG_STATE_HOME/desktop/monitors/settings
 * Columns (tab-separated): mode, position, scale, transform, identity.
 * Empty mode, position, or transform preserves any previously saved value.
 */

static bool is_safe_output(const char *s) {
  if (!s || !s[0]) return false;
  for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
    if (!(isalnum(*p) || *p == '.' || *p == '_' || *p == '-')) return false;
  }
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
  if (!s || !s[0]) return true;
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

static void resolve_identity(const char *output, char *out, size_t out_sz) {
  out[0] = '\0';

  char state_home[PATH_MAX];
  char ws_path[PATH_MAX];
  get_state_home(state_home, sizeof(state_home));
  if (path_join(ws_path, sizeof(ws_path), state_home,
                "desktop/monitors/workspaces")) {
    FILE *fp = fopen(ws_path, "r");
    if (fp) {
      char line[4096];
      while (fgets(line, sizeof(line), fp) != NULL) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
          line[--len] = '\0';
        }
        char *t1 = strchr(line, '\t');
        if (!t1) continue;
        char *f2 = t1 + 1;
        char *t2 = strchr(f2, '\t');
        size_t f2_len = t2 ? (size_t)(t2 - f2) : strlen(f2);
        if (f2_len == strlen(output) && memcmp(f2, output, f2_len) == 0) {
          if (t2) {
            char *f3 = t2 + 1;
            char *t3 = strchr(f3, '\t');
            size_t f3_len = t3 ? (size_t)(t3 - f3) : strlen(f3);
            if (f3_len > 0) {
              if (f3_len >= out_sz) f3_len = out_sz - 1;
              memcpy(out, f3, f3_len);
              out[f3_len] = '\0';
            }
          }
          break;
        }
      }
      fclose(fp);
    }
  }

  if (!out[0]) {
    char *raw = hypr_ipc_query("j/monitors all");
    if (raw) {
      const char *p = json_skip_ws(raw);
      if (*p == '[') {
        const char *cur = p + 1;
        const char *es = NULL, *ee = NULL;
        while (json_array_next(&cur, &es, &ee)) {
          char name[128] = "";
          if (json_obj_get_str(es, "name", name, sizeof(name)) &&
              strcmp(name, output) == 0) {
            json_obj_get_str(es, "description", out, out_sz);
            break;
          }
        }
      }
      free(raw);
    }
  }

  if (!out[0]) snprintf(out, out_sz, "%s", output);

  for (char *p = out; *p; p++) {
    if (*p == '\t' || *p == '\n') *p = ' ';
  }
}

int main(int argc, char **argv) {
  const char *output = (argc >= 2) ? argv[1] : "";
  const char *scale = (argc >= 3) ? argv[2] : "";
  const char *mode_arg = (argc >= 4) ? argv[3] : "";
  const char *pos_arg = (argc >= 5) ? argv[4] : "";
  const char *transform_arg = (argc >= 6) ? argv[5] : "";

  if (!output[0] || !scale[0]) {
    fprintf(
        stderr,
        "Usage: hypr-monitor-persist OUTPUT SCALE [MODE] [POSITION] [TRANSFORM]\n");
    return 1;
  }

  if (!is_safe_output(output) || !is_valid_scale(scale) ||
      !is_valid_mode(mode_arg) || !is_valid_position(pos_arg) ||
      !is_valid_transform(transform_arg)) {
    fprintf(stderr, "Refusing to save an unsafe monitor setting:");
    for (int i = 1; i < argc; i++) {
      fprintf(stderr, " %s", argv[i]);
    }
    fprintf(stderr, "\n");
    return 1;
  }

  char identity[512];
  resolve_identity(output, identity, sizeof(identity));

  char mode[128];
  char position[128];
  char transform[16];
  snprintf(mode, sizeof(mode), "%s", mode_arg);
  snprintf(position, sizeof(position), "%s", pos_arg);
  snprintf(transform, sizeof(transform), "%s", transform_arg);

  char state_home[PATH_MAX];
  char mon_dir[PATH_MAX];
  char settings_path[PATH_MAX];
  char tmp_path[PATH_MAX];
  get_state_home(state_home, sizeof(state_home));
  if (!path_join(mon_dir, sizeof(mon_dir), state_home, "desktop/monitors") ||
      !path_join(settings_path, sizeof(settings_path), mon_dir, "settings")) {
    return 1;
  }

  if (mkdir_p(mon_dir) != 0) return 1;

  int n = snprintf(tmp_path, sizeof(tmp_path), "%s.XXXXXX", settings_path);
  if (n < 0 || (size_t)n >= sizeof(tmp_path)) return 1;

  int tmp_fd = mkstemp(tmp_path);
  if (tmp_fd < 0) return 1;
  FILE *out_fp = fdopen(tmp_fd, "w");
  if (!out_fp) {
    close(tmp_fd);
    unlink(tmp_path);
    return 1;
  }

  FILE *in_fp = fopen(settings_path, "r");
  if (in_fp) {
    char line[4096];
    while (fgets(line, sizeof(line), in_fp) != NULL) {
      size_t len = strlen(line);
      bool had_nl = (len > 0 && line[len - 1] == '\n');
      if (had_nl) line[--len] = '\0';

      /* Split tab-separated fields without modifying the original copy */
      char copy[4096];
      memcpy(copy, line, len + 1);

      char *fields[16];
      int nf = 0;
      char *p = copy;
      fields[nf++] = p;
      while (nf < 16) {
        char *tab = strchr(p, '\t');
        if (!tab) break;
        *tab = '\0';
        p = tab + 1;
        fields[nf++] = p;
      }

      if (len > 0 && strcmp(fields[nf - 1], identity) == 0) {
        if (!mode[0] && nf >= 1) snprintf(mode, sizeof(mode), "%s", fields[0]);
        if (!position[0] && nf >= 2) {
          snprintf(position, sizeof(position), "%s", fields[1]);
        }
        if (!transform[0] && nf > 4) {
          snprintf(transform, sizeof(transform), "%s", fields[3]);
        }
        continue;
      }

      fprintf(out_fp, "%s\n", line);
    }
    fclose(in_fp);
  }

  fprintf(out_fp, "%s\t%s\t%s\t%s\t%s\n", mode, position, scale, transform,
          identity);

  if (fflush(out_fp) != 0 || ferror(out_fp)) {
    fclose(out_fp);
    unlink(tmp_path);
    return 1;
  }
  fclose(out_fp);

  if (rename(tmp_path, settings_path) != 0) {
    unlink(tmp_path);
    return 1;
  }

  /* Update GDK_SCALE for future apps without moving any monitor. */
  char *resp = hypr_ipc_query(
      "eval if desktop and desktop.monitor_settings and "
      "desktop.monitor_settings.update_gdk_scale then "
      "desktop.monitor_settings.update_gdk_scale() end");
  free(resp);

  return 0;
}
