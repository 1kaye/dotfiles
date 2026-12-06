#include "desktop_common.h"

/* Set desktop wallpaper via swaybg and persist per-theme choice. */

static void read_current_slug(char *out, size_t out_sz, const char *cur_dir) {
  char slug_p[PATH_MAX], name_p[PATH_MAX];
  path_join(slug_p, sizeof(slug_p), cur_dir, "theme.slug");
  path_join(name_p, sizeof(name_p), cur_dir, "theme.name");

  if (read_small_file(slug_p, out, out_sz) && out[0]) return;
  if (read_small_file(name_p, out, out_sz) && out[0]) {
    for (char *p = out; *p; p++) {
      if (*p == ' ' || *p == '_') *p = '-';
      else *p = (char)tolower((unsigned char)*p);
    }
    return;
  }
  snprintf(out, out_sz, "tokyo-night");
}

static bool is_image_ext(const char *name) {
  const char *dot = strrchr(name, '.');
  if (!dot) return false;
  return strcasecmp(dot, ".jpg") == 0 || strcasecmp(dot, ".jpeg") == 0 ||
         strcasecmp(dot, ".png") == 0 || strcasecmp(dot, ".webp") == 0 ||
         strcasecmp(dot, ".bmp") == 0;
}

static int cmp_str(const void *a, const void *b) {
  return strcmp(*(const char *const *)a, *(const char *const *)b);
}

static bool first_bg_in_dir(const char *dir, char *out, size_t out_sz) {
  if (!dir_exists(dir)) return false;
  DIR *d = opendir(dir);
  if (!d) return false;

  char **files = NULL;
  size_t count = 0, cap = 0;
  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (ent->d_name[0] == '.' || !is_image_ext(ent->d_name)) continue;
    char full[PATH_MAX];
    if (!path_join(full, sizeof(full), dir, ent->d_name)) continue;
    if (!file_exists_regular(full)) continue;
    if (count == cap) {
      size_t ncap = cap ? cap * 2 : 16;
      char **nf = (char **)realloc(files, ncap * sizeof(char *));
      if (!nf) break;
      files = nf;
      cap = ncap;
    }
    files[count++] = strdup(full);
  }
  closedir(d);

  bool found = false;
  if (count > 0) {
    if (count > 1) qsort(files, count, sizeof(char *), cmp_str);
    snprintf(out, out_sz, "%s", files[0]);
    found = true;
  }
  for (size_t i = 0; i < count; i++) free(files[i]);
  free(files);
  return found;
}

static bool first_bg_for_theme(const char *ch, const char *slug, char *out,
                               size_t out_sz) {
  char dir[PATH_MAX];
  snprintf(dir, sizeof(dir), "%s/desktop/themes/%s/backgrounds", ch, slug);
  if (first_bg_in_dir(dir, out, out_sz)) return true;
  snprintf(dir, sizeof(dir), "%s/desktop/backgrounds/%s", ch, slug);
  return first_bg_in_dir(dir, out, out_sz);
}

static void ensure_wayland_display(void) {
  const char *wd = getenv("WAYLAND_DISPLAY");
  if (wd && wd[0]) return;
  char rdir[PATH_MAX];
  get_runtime_dir(rdir, sizeof(rdir));
  DIR *d = opendir(rdir);
  if (!d) return;
  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (strncmp(ent->d_name, "wayland-", 8) != 0) continue;
    char full[PATH_MAX];
    struct stat st;
    if (path_join(full, sizeof(full), rdir, ent->d_name) &&
        stat(full, &st) == 0 && S_ISSOCK(st.st_mode)) {
      setenv("WAYLAND_DISPLAY", ent->d_name, 1);
      break;
    }
  }
  closedir(d);
}

static int collect_swaybg_pids(pid_t *pids, int max_pids) {
  DIR *d = opendir("/proc");
  if (!d) return 0;
  int n = 0;
  struct dirent *ent;
  while ((ent = readdir(d)) != NULL && n < max_pids) {
    if (!isdigit((unsigned char)ent->d_name[0])) continue;
    char comm_path[PATH_MAX], comm[64];
    snprintf(comm_path, sizeof(comm_path), "/proc/%s/comm", ent->d_name);
    if (read_small_file(comm_path, comm, sizeof(comm)) &&
        strcmp(comm, "swaybg") == 0) {
      pids[n++] = (pid_t)strtol(ent->d_name, NULL, 10);
    }
  }
  closedir(d);
  return n;
}

static bool apply_swaybg(const char *img, const char *cur_dir) {
  if (!file_exists_regular(img)) return false;
  mkdir_p(cur_dir);

  char cur_bg[PATH_MAX], old_img[PATH_MAX] = "";
  if (path_join(cur_bg, sizeof(cur_bg), cur_dir, "background")) {
    if (realpath(cur_bg, old_img) == NULL) old_img[0] = '\0';
    unlink(cur_bg);
    symlink(img, cur_bg);
  }

  if (!cmd_in_path("swaybg")) return true;
  ensure_wayland_display();
  const char *wd = getenv("WAYLAND_DISPLAY");
  if (!wd || !wd[0]) return true;

  pid_t old_pids[32];
  int old_n = collect_swaybg_pids(old_pids, 32);

  if (cmd_in_path("qs")) {
    const char *qargs[] = {"shell", "transitionBackground", img, old_img};
    if (qs_ipc_call(500, NULL, 0, 4, qargs) == 0) {
      sleep_ms(120);
    }
  }

  char *sargv[] = {"swaybg", "-i", (char *)img, "-m", "fill", NULL};
  spawn_detached(sargv);
  sleep_ms(150);

  for (int i = 0; i < old_n; i++) {
    if (old_pids[i] > 1) kill(old_pids[i], SIGTERM);
  }
  return true;
}

int main(int argc, char **argv) {
  if (argc < 2 || !argv[1][0]) {
    fprintf(stderr, "Usage: theme-bg-set <path|--restore|--for-theme <slug>>\n");
    return 2;
  }

  char sh[PATH_MAX], ch[PATH_MAX], state_dir[PATH_MAX], cur_dir[PATH_MAX],
      remember_dir[PATH_MAX];
  get_state_home(sh, sizeof(sh));
  get_config_home(ch, sizeof(ch));
  path_join(state_dir, sizeof(state_dir), sh, "desktop");
  path_join(cur_dir, sizeof(cur_dir), state_dir, "current");
  path_join(remember_dir, sizeof(remember_dir), state_dir, "theme-backgrounds");

  if (strcmp(argv[1], "--restore") == 0) {
    char cur_bg[PATH_MAX], resolved[PATH_MAX];
    if (path_join(cur_bg, sizeof(cur_bg), cur_dir, "background") &&
        realpath(cur_bg, resolved) != NULL && file_exists_regular(resolved)) {
      apply_swaybg(resolved, cur_dir);
    } else {
      char slug[256], img[PATH_MAX];
      read_current_slug(slug, sizeof(slug), cur_dir);
      if (first_bg_for_theme(ch, slug, img, sizeof(img))) {
        apply_swaybg(img, cur_dir);
      }
    }
    return 0;
  }

  if (strcmp(argv[1], "--for-theme") == 0) {
    if (argc < 3 || !argv[2][0]) {
      fprintf(stderr, "Usage: theme-bg-set --for-theme <slug>\n");
      return 2;
    }
    const char *slug = argv[2];
    char rem_file[PATH_MAX], img[PATH_MAX] = "";
    if (path_join(rem_file, sizeof(rem_file), remember_dir, slug) &&
        read_small_file(rem_file, img, sizeof(img)) &&
        !file_exists_regular(img)) {
      img[0] = '\0';
    }
    if (!img[0]) first_bg_for_theme(ch, slug, img, sizeof(img));
    if (img[0]) apply_swaybg(img, cur_dir);
    return 0;
  }

  char img[PATH_MAX];
  if (realpath(argv[1], img) == NULL) {
    snprintf(img, sizeof(img), "%s", argv[1]);
  }
  if (!file_exists_regular(img)) {
    fprintf(stderr, "Background image not found: %s\n", argv[1]);
    return 1;
  }

  char slug[256], rem_file[PATH_MAX];
  read_current_slug(slug, sizeof(slug), cur_dir);
  mkdir_p(remember_dir);
  if (path_join(rem_file, sizeof(rem_file), remember_dir, slug)) {
    int fd = open(rem_file, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd >= 0) {
      size_t len = strlen(img);
      write(fd, img, len);
      write(fd, "\n", 1);
      close(fd);
    }
  }

  apply_swaybg(img, cur_dir);
  return 0;
}
