#include "desktop_common.h"
#include <sys/file.h>

/* Switch active desktop theme and notify running apps. */

static int rm_rf(const char *path) {
  struct stat st;
  if (lstat(path, &st) != 0) return 0;
  if (!S_ISDIR(st.st_mode)) return unlink(path);

  DIR *d = opendir(path);
  if (!d) return -1;
  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
    char child[PATH_MAX];
    if (path_join(child, sizeof(child), path, ent->d_name)) rm_rf(child);
  }
  closedir(d);
  return rmdir(path);
}

static bool copy_file_deref(const char *src, const char *dst) {
  struct stat st;
  if (stat(src, &st) != 0 || !S_ISREG(st.st_mode)) return false;

  int in_fd = open(src, O_RDONLY | O_CLOEXEC);
  if (in_fd < 0) return false;

  int out_fd = open(dst, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
  if (out_fd < 0) {
    close(in_fd);
    return false;
  }

  char buf[16384];
  ssize_t r;
  bool ok = true;
  while ((r = read(in_fd, buf, sizeof(buf))) > 0) {
    ssize_t off = 0;
    while (off < r) {
      ssize_t w = write(out_fd, buf + off, (size_t)(r - off));
      if (w < 0) {
        if (errno == EINTR) continue;
        ok = false;
        break;
      }
      off += w;
    }
    if (!ok) break;
  }
  if (r < 0) ok = false;

  close(in_fd);
  close(out_fd);
  return ok;
}

static bool write_text_file(const char *path, const char *text) {
  int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
  if (fd < 0) return false;
  size_t len = strlen(text), off = 0;
  bool ok = true;
  while (off < len) {
    ssize_t w = write(fd, text + off, len - off);
    if (w < 0) {
      if (errno == EINTR) continue;
      ok = false;
      break;
    }
    off += (size_t)w;
  }
  close(fd);
  return ok;
}

static void normalize_slug(const char *in, char *out, size_t out_sz) {
  size_t o = 0;
  bool prev_dash = true;
  for (size_t i = 0; in[i] && o + 1 < out_sz; i++) {
    unsigned char c = (unsigned char)in[i];
    if (c == ' ' || c == '_' || c == '-') {
      if (!prev_dash) {
        out[o++] = '-';
        prev_dash = true;
      }
    } else if (isalnum(c)) {
      out[o++] = (char)tolower(c);
      prev_dash = false;
    }
  }
  while (o > 0 && out[o - 1] == '-') o--;
  out[o] = '\0';
}

static void make_display_name(const char *slug, char *out, size_t out_sz) {
  size_t o = 0;
  bool cap_next = true;
  for (size_t i = 0; slug[i] && o + 1 < out_sz; i++) {
    char c = slug[i];
    if (c == '-') {
      out[o++] = ' ';
      cap_next = true;
    } else if (cap_next) {
      out[o++] = (char)toupper((unsigned char)c);
      cap_next = false;
    } else {
      out[o++] = c;
    }
  }
  out[o] = '\0';
}

static char *base64_encode_alloc(const unsigned char *data, size_t len) {
  static const char tbl[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  size_t out_len = ((len + 2) / 3) * 4;
  char *out = (char *)malloc(out_len + 1);
  if (!out) return NULL;

  size_t o = 0;
  for (size_t i = 0; i < len; i += 3) {
    unsigned int b0 = data[i];
    unsigned int b1 = (i + 1 < len) ? data[i + 1] : 0;
    unsigned int b2 = (i + 2 < len) ? data[i + 2] : 0;
    unsigned int triple = (b0 << 16) | (b1 << 8) | b2;
    out[o++] = tbl[(triple >> 18) & 0x3F];
    out[o++] = tbl[(triple >> 12) & 0x3F];
    out[o++] = (i + 1 < len) ? tbl[(triple >> 6) & 0x3F] : '=';
    out[o++] = (i + 2 < len) ? tbl[triple & 0x3F] : '=';
  }
  out[o] = '\0';
  return out;
}

static bool colors_toml_is_light(const char *path) {
  size_t len = 0;
  char *data = read_file_alloc(path, &len);
  if (!data) return false;
  bool light = false;
  const char *p = data;
  while (*p) {
    while (*p == ' ' || *p == '\t') p++;
    if (strncmp(p, "mode", 4) == 0) {
      const char *q = p + 4;
      while (*q == ' ' || *q == '\t') q++;
      if (*q == '=') {
        q++;
        while (*q == ' ' || *q == '\t' || *q == '"' || *q == '\'') q++;
        if (strncmp(q, "light", 5) == 0) light = true;
        break;
      }
    }
    while (*p && *p != '\n') p++;
    if (*p == '\n') p++;
  }
  free(data);
  return light;
}

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "Usage: theme-set <theme-name>\n");
    return 2;
  }

  char raw_name[512] = "";
  size_t rpos = 0;
  for (int i = 1; i < argc && rpos + 1 < sizeof(raw_name); i++) {
    if (i > 1) raw_name[rpos++] = ' ';
    size_t alen = strlen(argv[i]);
    if (rpos + alen >= sizeof(raw_name)) alen = sizeof(raw_name) - rpos - 1;
    memcpy(raw_name + rpos, argv[i], alen);
    rpos += alen;
  }
  raw_name[rpos] = '\0';

  char slug[512];
  normalize_slug(raw_name, slug, sizeof(slug));

  char ch[PATH_MAX], sh[PATH_MAX], themes_dir[PATH_MAX];
  get_config_home(ch, sizeof(ch));
  get_state_home(sh, sizeof(sh));
  path_join(themes_dir, sizeof(themes_dir), ch, "desktop/themes");

  char theme_src[PATH_MAX] = "";
  char candidate[PATH_MAX];
  if (path_join(candidate, sizeof(candidate), themes_dir, raw_name) &&
      dir_exists(candidate)) {
    snprintf(theme_src, sizeof(theme_src), "%s", candidate);
    snprintf(slug, sizeof(slug), "%s", raw_name);
  } else if (slug[0] &&
             path_join(candidate, sizeof(candidate), themes_dir, slug) &&
             dir_exists(candidate)) {
    snprintf(theme_src, sizeof(theme_src), "%s", candidate);
  } else {
    DIR *d = opendir(themes_dir);
    if (d) {
      struct dirent *ent;
      while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        if (!path_join(candidate, sizeof(candidate), themes_dir, ent->d_name))
          continue;
        if (!dir_exists(candidate)) continue;
        char cslug[512];
        normalize_slug(ent->d_name, cslug, sizeof(cslug));
        if (strcmp(cslug, slug) == 0) {
          snprintf(theme_src, sizeof(theme_src), "%s", candidate);
          snprintf(slug, sizeof(slug), "%s", ent->d_name);
          break;
        }
      }
      closedir(d);
    }
  }

  if (!theme_src[0] || !dir_exists(theme_src)) {
    fprintf(stderr, "Theme not found: %s (checked %s)\n", raw_name, themes_dir);
    return 1;
  }

  char display_name[512];
  make_display_name(slug, display_name, sizeof(display_name));

  char current_dir[PATH_MAX], next_dir[PATH_MAX], active_dir[PATH_MAX];
  path_join(current_dir, sizeof(current_dir), sh, "desktop/current");
  path_join(next_dir, sizeof(next_dir), current_dir, "next-theme");
  path_join(active_dir, sizeof(active_dir), current_dir, "theme");
  mkdir_p(current_dir);

  char rdir[PATH_MAX], lock_path[PATH_MAX];
  get_runtime_dir(rdir, sizeof(rdir));
  path_join(lock_path, sizeof(lock_path), rdir, "desktop-theme-set.lock");
  int lock_fd = open(lock_path, O_WRONLY | O_CREAT | O_CLOEXEC, 0644);
  if (lock_fd >= 0) flock(lock_fd, LOCK_EX);

  rm_rf(next_dir);
  mkdir_p(next_dir);

  static const char *const items[] = {
      "colors.toml", "light.mode", "preview.png", "shell.toml",
      "hyprland.lua", "foot.ini", "btop.theme", "satty.toml",
  };
  for (size_t i = 0; i < sizeof(items) / sizeof(items[0]); i++) {
    char src[PATH_MAX], dst[PATH_MAX];
    if (path_join(src, sizeof(src), theme_src, items[i]) &&
        path_join(dst, sizeof(dst), next_dir, items[i])) {
      copy_file_deref(src, dst);
    }
  }

  DIR *td = opendir(theme_src);
  if (td) {
    struct dirent *ent;
    while ((ent = readdir(td)) != NULL) {
      size_t nlen = strlen(ent->d_name);
      if (strncmp(ent->d_name, "shell.", 6) == 0 && nlen > 5 &&
          strcmp(ent->d_name + nlen - 5, ".toml") == 0) {
        char src[PATH_MAX], dst[PATH_MAX];
        if (path_join(src, sizeof(src), theme_src, ent->d_name) &&
            path_join(dst, sizeof(dst), next_dir, ent->d_name)) {
          copy_file_deref(src, dst);
        }
      }
    }
    closedir(td);
  }

  char bg_src[PATH_MAX], bg_dst[PATH_MAX];
  if (path_join(bg_src, sizeof(bg_src), theme_src, "backgrounds") &&
      dir_exists(bg_src) &&
      path_join(bg_dst, sizeof(bg_dst), next_dir, "backgrounds")) {
    symlink(bg_src, bg_dst);
  }

  char *tpl_argv[] = {"theme-set-templates", next_dir, NULL};
  run_cmd_capture(tpl_argv, 10000, NULL, 0);

  char old_tmp[PATH_MAX];
  snprintf(old_tmp, sizeof(old_tmp), "%s/.old-theme.%ld", current_dir,
           (long)getpid());
  rm_rf(old_tmp);
  struct stat st;
  if (lstat(active_dir, &st) == 0) rename(active_dir, old_tmp);
  rename(next_dir, active_dir);
  rm_rf(old_tmp);

  char name_file[PATH_MAX], slug_file[PATH_MAX];
  if (path_join(name_file, sizeof(name_file), current_dir, "theme.name")) {
    char line[520];
    snprintf(line, sizeof(line), "%s\n", display_name);
    write_text_file(name_file, line);
  }
  if (path_join(slug_file, sizeof(slug_file), current_dir, "theme.slug")) {
    char line[520];
    snprintf(line, sizeof(line), "%s\n", slug);
    write_text_file(slug_file, line);
  }

  if (lock_fd >= 0) close(lock_fd);

  char btop_src[PATH_MAX], btop_dir[PATH_MAX], btop_dst[PATH_MAX];
  if (path_join(btop_src, sizeof(btop_src), active_dir, "btop.theme") &&
      file_exists_regular(btop_src)) {
    path_join(btop_dir, sizeof(btop_dir), ch, "btop/themes");
    mkdir_p(btop_dir);
    if (path_join(btop_dst, sizeof(btop_dst), btop_dir, "current.theme")) {
      unlink(btop_dst);
      symlink(btop_src, btop_dst);
    }
  }

  char colors_p[PATH_MAX], shell_p[PATH_MAX];
  if (cmd_in_path("qs") &&
      path_join(colors_p, sizeof(colors_p), active_dir, "colors.toml") &&
      path_join(shell_p, sizeof(shell_p), active_dir, "shell.toml") &&
      file_exists_regular(colors_p) && file_exists_regular(shell_p)) {
    size_t clen = 0, slen = 0;
    char *cdata = read_file_alloc(colors_p, &clen);
    char *sdata = read_file_alloc(shell_p, &slen);
    if (cdata && sdata) {
      char *cb64 = base64_encode_alloc((const unsigned char *)cdata, clen);
      char *sb64 = base64_encode_alloc((const unsigned char *)sdata, slen);
      if (cb64 && sb64) {
        const char *qargs[] = {"shell", "applyTheme", cb64, sb64};
        qs_ipc_call_detached(4, qargs);
      }
      free(cb64);
      free(sb64);
    }
    free(cdata);
    free(sdata);
  }

  char *brave_argv[] = {"theme-set-brave", NULL};
  run_cmd_capture(brave_argv, 1500, NULL, 0);

  char *bg_argv[] = {"theme-bg-set", "--for-theme", slug, NULL};
  spawn_detached(bg_argv);

  char *foot_argv[] = {"theme-set-foot", NULL};
  spawn_detached(foot_argv);

  const char *dbus = getenv("DBUS_SESSION_BUS_ADDRESS");
  if (dbus && dbus[0] && cmd_in_path("gsettings") &&
      path_join(colors_p, sizeof(colors_p), active_dir, "colors.toml") &&
      file_exists_regular(colors_p)) {
    bool light = colors_toml_is_light(colors_p);
    char *g1[] = {"gsettings", "set", "org.gnome.desktop.interface",
                  "color-scheme", light ? "prefer-light" : "prefer-dark", NULL};
    char *g2[] = {"gsettings", "set", "org.gnome.desktop.interface",
                  "gtk-theme", light ? "Adwaita" : "Adwaita-dark", NULL};
    spawn_detached(g1);
    spawn_detached(g2);
  }

  proc_kill_exact("btop", SIGUSR2);

  const char *his = getenv("HYPRLAND_INSTANCE_SIGNATURE");
  if (his && his[0]) free(hypr_ipc_query("reload"));

  return 0;
}
