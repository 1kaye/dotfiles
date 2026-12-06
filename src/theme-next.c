#include "desktop_common.h"
#include <locale.h>

/* Switch to the next available theme alphabetically. */

static int cmp_strcoll(const void *a, const void *b) {
  const char *sa = *(const char *const *)a;
  const char *sb = *(const char *const *)b;
  return strcoll(sa, sb);
}

static void read_current_slug(char *out, size_t out_sz) {
  char sh[PATH_MAX], cur_dir[PATH_MAX], slug_p[PATH_MAX], name_p[PATH_MAX];
  get_state_home(sh, sizeof(sh));
  path_join(cur_dir, sizeof(cur_dir), sh, "desktop/current");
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

int main(void) {
  setlocale(LC_COLLATE, "");

  char ch[PATH_MAX], themes_dir[PATH_MAX];
  get_config_home(ch, sizeof(ch));
  path_join(themes_dir, sizeof(themes_dir), ch, "desktop/themes");

  DIR *d = opendir(themes_dir);
  if (!d) return 0;

  char **themes = NULL;
  size_t count = 0, cap = 0;
  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (ent->d_name[0] == '.') continue;
    char full[PATH_MAX];
    if (!path_join(full, sizeof(full), themes_dir, ent->d_name)) continue;
    if (!dir_exists(full)) continue;
    if (count == cap) {
      size_t ncap = cap ? cap * 2 : 32;
      char **nt = (char **)realloc(themes, ncap * sizeof(char *));
      if (!nt) break;
      themes = nt;
      cap = ncap;
    }
    themes[count++] = strdup(ent->d_name);
  }
  closedir(d);

  if (count == 0) {
    free(themes);
    return 0;
  }
  if (count > 1) qsort(themes, count, sizeof(char *), cmp_strcoll);

  char current[256] = "";
  read_current_slug(current, sizeof(current));

  size_t next_idx = 0;
  for (size_t i = 0; i < count; i++) {
    if (themes[i] && strcmp(themes[i], current) == 0) {
      next_idx = (i + 1) % count;
      break;
    }
  }

  char target[256];
  snprintf(target, sizeof(target), "%s", themes[next_idx] ? themes[next_idx] : "");
  for (size_t i = 0; i < count; i++) free(themes[i]);
  free(themes);

  if (!target[0]) return 0;
  char *argv[] = {"theme-set", target, NULL};
  execvp(argv[0], argv);
  perror("theme-set");
  return 127;
}
