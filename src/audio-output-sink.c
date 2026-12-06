#include "desktop_common.h"

/*
 * Resolve a DSP/virtual audio sink (e.g. filter-chain or easyeffects_sink)
 * through to the underlying physical sink where hardware volume lives.
 */

static void extract_token(const char *s, char *out, size_t out_sz) {
  while (*s == ' ' || *s == '\t') s++;
  size_t i = 0;
  while (s[i] && s[i] != ' ' && s[i] != '\t' && s[i] != '\r' && s[i] != '\n' &&
         i + 1 < out_sz) {
    out[i] = s[i];
    i++;
  }
  out[i] = '\0';
}

static void extract_prop_value(const char *line, const char *key_eq, char *out,
                               size_t out_sz) {
  char pattern[128];
  snprintf(pattern, sizeof(pattern), "%s\"", key_eq);
  size_t plen = strlen(pattern);
  const char *last = NULL;
  const char *cur = line;
  while ((cur = strstr(cur, pattern)) != NULL) {
    last = cur;
    cur += 1;
  }
  const char *val = last ? (last + plen) : line;
  snprintf(out, out_sz, "%s", val);
  size_t len = strlen(out);
  if (len > 0 && out[len - 1] == '"') out[len - 1] = '\0';
}

static bool lookup_sink_name_by_id(const char *sinks_short, const char *id,
                                   char *out, size_t out_sz) {
  if (!sinks_short || !id || !id[0]) return false;
  const char *p = sinks_short;
  while (*p) {
    const char *nl = strchr(p, '\n');
    size_t len = nl ? (size_t)(nl - p) : strlen(p);
    if (len > 0 && p[len - 1] == '\r') len--;

    char line[1024];
    if (len >= sizeof(line)) len = sizeof(line) - 1;
    memcpy(line, p, len);
    line[len] = '\0';

    char f1[64] = "", f2[512] = "";
    const char *q = line;
    while (*q == ' ' || *q == '\t') q++;
    size_t i = 0;
    while (*q && *q != ' ' && *q != '\t' && i + 1 < sizeof(f1)) f1[i++] = *q++;
    f1[i] = '\0';
    while (*q == ' ' || *q == '\t') q++;
    i = 0;
    while (*q && *q != ' ' && *q != '\t' && i + 1 < sizeof(f2)) f2[i++] = *q++;
    f2[i] = '\0';

    if (strcmp(f1, id) == 0 && f2[0]) {
      snprintf(out, out_sz, "%s", f2);
      return true;
    }

    if (!nl) break;
    p = nl + 1;
  }
  return false;
}

static bool sink_exists_in_short(const char *sinks_short,
                                 const char *sink_name) {
  if (!sinks_short || !sink_name || !sink_name[0]) return false;
  const char *p = sinks_short;
  while (*p) {
    const char *nl = strchr(p, '\n');
    size_t len = nl ? (size_t)(nl - p) : strlen(p);
    if (len > 0 && p[len - 1] == '\r') len--;

    char line[1024];
    if (len >= sizeof(line)) len = sizeof(line) - 1;
    memcpy(line, p, len);
    line[len] = '\0';

    const char *q = line;
    while (*q == ' ' || *q == '\t') q++;
    while (*q && *q != ' ' && *q != '\t') q++;
    while (*q == ' ' || *q == '\t') q++;
    char f2[512] = "";
    size_t i = 0;
    while (*q && *q != ' ' && *q != '\t' && i + 1 < sizeof(f2)) f2[i++] = *q++;
    f2[i] = '\0';

    if (strcmp(f2, sink_name) == 0) return true;

    if (!nl) break;
    p = nl + 1;
  }
  return false;
}

int main(int argc, char **argv) {
  char sink[512] = "";
  if (argc >= 2 && argv[1][0]) {
    snprintf(sink, sizeof(sink), "%s", argv[1]);
  } else {
    char *gd_argv[] = {"pactl", "get-default-sink", NULL};
    run_cmd_capture(gd_argv, 2000, sink, sizeof(sink));
  }

  if (!sink[0] || strncmp(sink, "alsa_output.", 12) == 0 ||
      strncmp(sink, "bluez_output.", 13) == 0) {
    printf("%s\n", sink);
    return 0;
  }

  setenv("LC_ALL", "C", 1);

  char output[512];
  if (strncmp(sink, "effect_input.", 13) == 0) {
    snprintf(output, sizeof(output), "effect_output.%s", sink + 13);
  } else {
    snprintf(output, sizeof(output), "%s", sink);
  }
  size_t sink_len = strlen(sink);
  bool output_same_as_sink = (strcmp(output, sink) == 0);

  char *si_argv[] = {"pactl", "list", "sink-inputs", NULL};
  char *si_out = NULL;
  run_cmd_alloc(si_argv, 2000, true, &si_out);

  char selected[64] = "";
  char fallback[64] = "";
  if (si_out) {
    char target[64] = "";
    char *p = si_out;
    while (*p) {
      char *nl = strchr(p, '\n');
      if (nl) *nl = '\0';
      size_t len = strlen(p);
      if (len > 0 && p[len - 1] == '\r') p[--len] = '\0';

      if (strncmp(p, "Sink Input #", 12) == 0) {
        target[0] = '\0';
      } else {
        const char *q = p;
        while (*q == ' ' || *q == '\t') q++;
        if (strncmp(q, "Sink:", 5) == 0) {
          extract_token(q + 5, target, sizeof(target));
        }
      }

      if (strstr(p, "node.name = ") != NULL) {
        char name[512];
        extract_prop_value(p, "node.name = ", name, sizeof(name));
        if (target[0] &&
            (strcmp(name, output) == 0 ||
             (output_same_as_sink && strncmp(name, sink, sink_len) == 0))) {
          snprintf(selected, sizeof(selected), "%s", target);
          break;
        }
        if (target[0] && !fallback[0] && strncmp(name, sink, sink_len) == 0) {
          snprintf(fallback, sizeof(fallback), "%s", target);
        }
      }

      if (strstr(p, "application.name = \"EasyEffects\"") != NULL) {
        if (strcmp(sink, "easyeffects_sink") == 0 && target[0]) {
          snprintf(selected, sizeof(selected), "%s", target);
          break;
        }
      }

      if (!nl) break;
      p = nl + 1;
    }
    free(si_out);
  }

  const char *downstream = selected[0] ? selected : fallback;
  char *sinks_short = NULL;

  if (downstream[0]) {
    char *ss_argv[] = {"pactl", "list", "sinks", "short", NULL};
    run_cmd_alloc(ss_argv, 2000, true, &sinks_short);
    char resolved[512] = "";
    if (lookup_sink_name_by_id(sinks_short, downstream, resolved,
                               sizeof(resolved))) {
      printf("%s\n", resolved);
      free(sinks_short);
      return 0;
    }
  }

  if (strcmp(sink, "easyeffects_sink") == 0) {
    char linked[512] = "";

    char *pw_argv[] = {"pw-link", "-l", NULL};
    char *pw_out = NULL;
    run_cmd_alloc(pw_argv, 2000, true, &pw_out);
    if (pw_out) {
      char src[512] = "";
      char *p = pw_out;
      while (*p) {
        char *nl = strchr(p, '\n');
        if (nl) *nl = '\0';
        size_t len = strlen(p);
        if (len > 0 && p[len - 1] == '\r') p[--len] = '\0';

        if (p[0] && p[0] != ' ') {
          snprintf(src, sizeof(src), "%s", p);
        } else {
          const char *q = p;
          while (*q == ' ' || *q == '\t') q++;
          if (strncmp(q, "|->", 3) == 0) {
            char dst[512];
            extract_token(q + 3, dst, sizeof(dst));
            if (strncmp(src, "ee_", 3) == 0 &&
                (strncmp(dst, "alsa_output.", 12) == 0 ||
                 strncmp(dst, "bluez_output.", 13) == 0)) {
              char *pb = strstr(dst, ":playback_");
              if (pb) {
                *pb = '\0';
                snprintf(linked, sizeof(linked), "%s", dst);
                break;
              }
            }
          }
        }

        if (!nl) break;
        p = nl + 1;
      }
      free(pw_out);
    }

    if (!linked[0]) {
      const char *cfg_home = getenv("XDG_CONFIG_HOME");
      char cfg_base[PATH_MAX];
      if (cfg_home && cfg_home[0]) {
        snprintf(cfg_base, sizeof(cfg_base), "%s", cfg_home);
      } else {
        snprintf(cfg_base, sizeof(cfg_base), "%s/.config", get_home());
      }
      char rc_path[PATH_MAX];
      if (path_join(rc_path, sizeof(rc_path), cfg_base,
                    "easyeffects/db/easyeffectsrc")) {
        FILE *fp = fopen(rc_path, "r");
        if (fp) {
          char configured[512] = "";
          char line[1024];
          while (fgets(line, sizeof(line), fp) != NULL) {
            size_t len = strlen(line);
            while (len > 0 &&
                   (line[len - 1] == '\n' || line[len - 1] == '\r')) {
              line[--len] = '\0';
            }
            if (strncmp(line, "outputDevice=", 13) == 0 && line[13]) {
              snprintf(configured, sizeof(configured), "%s", line + 13);
            }
          }
          fclose(fp);

          if (configured[0]) {
            if (!sinks_short) {
              char *ss_argv[] = {"pactl", "list", "sinks", "short", NULL};
              run_cmd_alloc(ss_argv, 2000, true, &sinks_short);
            }
            if (sink_exists_in_short(sinks_short, configured)) {
              snprintf(linked, sizeof(linked), "%s", configured);
            }
          }
        }
      }
    }

    if (linked[0]) {
      printf("%s\n", linked);
      free(sinks_short);
      return 0;
    }
  }

  free(sinks_short);
  printf("%s\n", sink);
  return 0;
}
