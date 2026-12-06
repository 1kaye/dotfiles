#include "desktop_common.h"
#include <locale.h>

/* Cycle to the next wallpaper for the current theme. */

static int cmp_strcoll(const void *a, const void *b) {
  const char *sa = *(const char *const *)a;
  const char *sb = *(const char *const *)b;
  return strcoll(sa, sb);
}

static bool has_image_ext(const char *name) {
  const char *dot = strrchr(name, '.');
  if (!dot) return false;
  return strcasecmp(dot, ".jpg") == 0 || strcasecmp(dot, ".jpeg") == 0 ||
         strcasecmp(dot, ".png") == 0 || strcasecmp(dot, ".webp") == 0 ||
         strcasecmp(dot, ".bmp") == 0;
}

static void collect_dir_bgs(const char *dir, char ***list, size_t *count,
                            size_t *cap) {
  DIR *d = opendir(dir);
  if (!d) return;
  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (ent->d_name[0] == '.') continue;
    if (!has_image_ext(ent->d_name)) continue;
    char full[PATH_MAX];
    if (!path_join(full, sizeof(full), dir, ent->d_name)) continue;
    if (!file_exists_regular(full)) continue;
    if (*count == *cap) {
      size_t ncap = *cap ? (*cap * 2) : 32;
      char **nl = (char **)realloc(*list, ncap * sizeof(char *));
      if (!nl) break;
      *list = nl;
      *cap = ncap;
    }
    (*list)[(*count)++] = strdup(full);
  }
  closedir(d);
}

int main(void) {
  setlocale(LC_COLLATE, "");

  char sh[PATH_MAX], ch[PATH_MAX];
  get_state_home(sh, sizeof(sh));
  get_config_home(ch, sizeof(ch));

  char cur_dir[PATH_MAX], cur_bg[PATH_MAX], slug_p[PATH_MAX], name_p[PATH_MAX];
  path_join(cur_dir, sizeof(cur_dir), sh, "desktop/current");
  path_join(cur_bg, sizeof(cur_bg), cur_dir, "background");
  path_join(slug_p, sizeof(slug_p), cur_dir, "theme.slug");
  path_join(name_p, sizeof(name_p), cur_dir, "theme.name");

  char slug[256] = "tokyo-night";
  char tmp[256] = "";
  if (read_small_file(slug_p, tmp, sizeof(tmp)) && tmp[0]) {
    snprintf(slug, sizeof(slug), "%s", tmp);
  } else if (read_small_file(name_p, tmp, sizeof(tmp)) && tmp[0]) {
    for (char *p = tmp; *p; p++) {
      if (*p == ' ' || *p == '_') *p = '-';
      else *p = (char)tolower((unsigned char)*p);
    }
    snprintf(slug, sizeof(slug), "%s", tmp);
  }

  char theme_bg_dir[PATH_MAX], user_bg_dir[PATH_MAX], rel[512];
  snprintf(rel, sizeof(rel), "desktop/themes/%s/backgrounds", slug);
  path_join(theme_bg_dir, sizeof(theme_bg_dir), ch, rel);
  snprintf(rel, sizeof(rel), "desktop/backgrounds/%s", slug);
  path_join(user_bg_dir, sizeof(user_bg_dir), ch, rel);

  char **bgs = NULL;
  size_t count = 0, cap = 0;
  collect_dir_bgs(theme_bg_dir, &bgs, &count, &cap);
  collect_dir_bgs(user_bg_dir, &bgs, &count, &cap);

  if (count == 0) {
    if (cmd_in_path("notify-send")) {
      char msg[320];
      snprintf(msg, sizeof(msg), "No backgrounds found for theme %s", slug);
      char *nargv[] = {"notify-send", "-u", "low", "Background", msg, NULL};
      spawn_detached(nargv);
    }
    free(bgs);
    return 0;
  }

  if (count > 1) {
    qsort(bgs, count, sizeof(char *), cmp_strcoll);
    /* Deduplicate sorted paths */
    size_t out_n = 0;
    for (size_t i = 0; i < count; i++) {
      if (out_n > 0 && strcmp(bgs[out_n - 1], bgs[i]) == 0) {
        free(bgs[i]);
      } else {
        bgs[out_n++] = bgs[i];
      }
    }
    count = out_n;
  }

  char cur_real[PATH_MAX] = "";
  struct stat lst;
  if (lstat(cur_bg, &lst) == 0 && S_ISLNK(lst.st_mode)) {
    if (!realpath(cur_bg, cur_real)) cur_real[0] = '\0';
  }

  size_t next_idx = 0;
  if (cur_real[0]) {
    for (size_t i = 0; i < count; i++) {
      char cand_real[PATH_MAX];
      const char *cmp = realpath(bgs[i], cand_real) ? cand_real : bgs[i];
      if (strcmp(cmp, cur_real) == 0) {
        next_idx = (i + 1) % count;
        break;
      }
    }
  }

  char target[PATH_MAX];
  snprintf(target, sizeof(target), "%s", bgs[next_idx]);
  for (size_t i = 0; i < count; i++) free(bgs[i]);
  free(bgs);

  char *argv[] = {"theme-bg-set", target, NULL};
  execvp(argv[0], argv);
  perror("theme-bg-set");
  return 127;
}
