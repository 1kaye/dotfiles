#include "desktop_common.h"

/* Live-retint running foot terminals via OSC sequences. */

static bool seen_tty(char seen[][64], int *count, const char *tty) {
  if (strncmp(tty, "/dev/pts/", 9) != 0) return true;
  for (int i = 0; i < *count; i++) {
    if (strcmp(seen[i], tty) == 0) return true;
  }
  if (*count < 128) {
    snprintf(seen[(*count)++], 64, "%s", tty);
  }
  return false;
}

static void write_tty(const char *tty, const char *osc, size_t osc_len,
                      char seen[][64], int *seen_count) {
  if (seen_tty(seen, seen_count, tty)) return;
  int fd = open(tty, O_WRONLY | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
  if (fd < 0) return;
  size_t off = 0;
  while (off < osc_len) {
    ssize_t w = write(fd, osc + off, osc_len - off);
    if (w < 0) {
      if (errno == EINTR) continue;
      break;
    }
    off += (size_t)w;
  }
  close(fd);
}

static void read_last_ini_alpha(const char *path, double *out_alpha) {
  size_t len = 0;
  char *data = read_file_alloc(path, &len);
  if (!data) return;
  const char *p = data;
  while (*p) {
    while (*p == ' ' || *p == '\t') p++;
    if (strncmp(p, "alpha", 5) == 0) {
      const char *q = p + 5;
      while (*q == ' ' || *q == '\t') q++;
      if (*q == '=') {
        q++;
        while (*q == ' ' || *q == '\t') q++;
        char *end = NULL;
        double v = strtod(q, &end);
        if (end != q && v >= 0.0 && v <= 1.0) *out_alpha = v;
      }
    }
    while (*p && *p != '\n') p++;
    if (*p == '\n') p++;
  }
  free(data);
}

static bool read_toml_background(const char *path, char *out, size_t out_sz) {
  size_t len = 0;
  char *data = read_file_alloc(path, &len);
  if (!data) return false;
  bool found = false;
  const char *p = data;
  while (*p) {
    while (*p == ' ' || *p == '\t') p++;
    if (strncmp(p, "background", 10) == 0) {
      const char *q = p + 10;
      while (*q == ' ' || *q == '\t') q++;
      if (*q == '=') {
        q++;
        while (*q == ' ' || *q == '\t' || *q == '"' || *q == '\'') q++;
        size_t o = 0;
        while (*q && *q != '"' && *q != '\'' && *q != '\n' && *q != '#' &&
               !isspace((unsigned char)*q) && o + 1 < out_sz) {
          out[o++] = *q++;
        }
        out[o] = '\0';
        found = (o > 0);
        break;
      }
    }
    while (*p && *p != '\n') p++;
    if (*p == '\n') p++;
  }
  free(data);
  return found;
}

int main(void) {
  char sh[PATH_MAX], colors_toml[PATH_MAX], foot_ini[PATH_MAX];
  get_state_home(sh, sizeof(sh));
  if (!path_join(colors_toml, sizeof(colors_toml), sh,
                 "desktop/current/theme/colors.toml") ||
      !file_exists_regular(colors_toml)) {
    return 0;
  }
  path_join(foot_ini, sizeof(foot_ini), sh, "desktop/current/theme/foot.ini");

  DIR *pd = opendir("/proc");
  if (!pd) return 0;
  pid_t foot_pids[64];
  int foot_n = 0;
  struct dirent *ent;
  while ((ent = readdir(pd)) != NULL && foot_n < 64) {
    if (!isdigit((unsigned char)ent->d_name[0])) continue;
    char comm_p[PATH_MAX], comm[64];
    snprintf(comm_p, sizeof(comm_p), "/proc/%s/comm", ent->d_name);
    if (read_small_file(comm_p, comm, sizeof(comm)) &&
        strcmp(comm, "foot") == 0) {
      foot_pids[foot_n++] = (pid_t)strtol(ent->d_name, NULL, 10);
    }
  }
  closedir(pd);

  if (foot_n == 0) return 0;

  char *osc_base = NULL;
  char *oargv[] = {"theme-osc", colors_toml, NULL};
  if (run_cmd_alloc(oargv, 2000, true, &osc_base) != 0 || !osc_base ||
      !osc_base[0]) {
    free(osc_base);
    return 0;
  }

  StrBuf sb;
  sb_init(&sb);
  sb_append(&sb, osc_base);
  free(osc_base);

  double alpha = 1.0;
  read_last_ini_alpha(foot_ini, &alpha);
  char bg[64] = "";
  if (read_toml_background(colors_toml, bg, sizeof(bg))) {
    int percent = (int)(alpha * 100.0 + 0.5);
    char seq[128];
    snprintf(seq, sizeof(seq), "\033]11;[%d]%s\007", percent, bg);
    sb_append(&sb, seq);
  }

  char seen[128][64];
  int seen_count = 0;

  for (int i = 0; i < foot_n; i++) {
    pid_t fp = foot_pids[i];
    bool found = false;
    char fdinfo_dir[PATH_MAX];
    snprintf(fdinfo_dir, sizeof(fdinfo_dir), "/proc/%ld/fdinfo", (long)fp);
    DIR *fd = opendir(fdinfo_dir);
    if (fd) {
      struct dirent *fe;
      while ((fe = readdir(fd)) != NULL) {
        if (!isdigit((unsigned char)fe->d_name[0])) continue;
        char fpath[PATH_MAX];
        if (!path_join(fpath, sizeof(fpath), fdinfo_dir, fe->d_name)) continue;
        size_t flen = 0;
        char *fdata = read_file_alloc(fpath, &flen);
        if (!fdata) continue;
        const char *p = fdata;
        while (*p) {
          if (strncmp(p, "tty-index:", 10) == 0) {
            const char *q = p + 10;
            while (*q == ' ' || *q == '\t') q++;
            if (isdigit((unsigned char)*q)) {
              long idx = strtol(q, NULL, 10);
              char tty[64];
              snprintf(tty, sizeof(tty), "/dev/pts/%ld", idx);
              write_tty(tty, sb.data, sb.len, seen, &seen_count);
              found = true;
            }
          }
          while (*p && *p != '\n') p++;
          if (*p == '\n') p++;
        }
        free(fdata);
      }
      closedir(fd);
    }

    if (found) continue;

    char children_p[PATH_MAX], children_buf[1024];
    snprintf(children_p, sizeof(children_p), "/proc/%ld/task/%ld/children",
             (long)fp, (long)fp);
    if (read_small_file(children_p, children_buf, sizeof(children_buf))) {
      char *tok = children_buf;
      while (*tok) {
        while (*tok && isspace((unsigned char)*tok)) tok++;
        if (!*tok) break;
        long cpid = strtol(tok, &tok, 10);
        if (cpid <= 0) continue;
        static const int fds[] = {1, 0, 2};
        for (int k = 0; k < 3; k++) {
          char lpath[PATH_MAX], tty[PATH_MAX];
          snprintf(lpath, sizeof(lpath), "/proc/%ld/fd/%d", cpid, fds[k]);
          ssize_t n = readlink(lpath, tty, sizeof(tty) - 1);
          if (n > 0) {
            tty[n] = '\0';
            if (strncmp(tty, "/dev/pts/", 9) == 0) {
              write_tty(tty, sb.data, sb.len, seen, &seen_count);
              break;
            }
          }
        }
      }
    }
  }

  sb_free(&sb);
  return 0;
}
