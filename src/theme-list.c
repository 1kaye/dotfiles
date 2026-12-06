#include "desktop_common.h"
#include <locale.h>

/* List available desktop themes (--folders for raw directory slugs). */

static int cmp_strcoll(const void *a, const void *b) {
  const char *sa = *(const char *const *)a;
  const char *sb = *(const char *const *)b;
  return strcoll(sa, sb);
}

static void title_case_slug(const char *slug, char *out, size_t out_sz) {
  size_t w = 0;
  bool word_start = true;
  for (const unsigned char *p = (const unsigned char *)slug;
       *p && w + 1 < out_sz; p++) {
    unsigned char c = *p;
    if (c == '-') {
      out[w++] = ' ';
      word_start = true;
    } else if (isalnum(c) || c == '_') {
      out[w++] = word_start ? (char)toupper(c) : (char)c;
      word_start = false;
    } else {
      out[w++] = (char)c;
      word_start = true;
    }
  }
  out[w] = '\0';
}

int main(int argc, char **argv) {
  setlocale(LC_COLLATE, "");
  bool folders_only = (argc >= 2 && strcmp(argv[1], "--folders") == 0);

  char ch[PATH_MAX], themes_dir[PATH_MAX];
  get_config_home(ch, sizeof(ch));
  path_join(themes_dir, sizeof(themes_dir), ch, "desktop/themes");

  DIR *d = opendir(themes_dir);
  if (!d) return 0;

  char **items = NULL;
  size_t count = 0, cap = 0;

  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (ent->d_name[0] == '.') continue;
    char full[PATH_MAX];
    if (!path_join(full, sizeof(full), themes_dir, ent->d_name)) continue;
    if (!dir_exists(full)) continue;

    char formatted[256];
    if (folders_only) {
      snprintf(formatted, sizeof(formatted), "%s", ent->d_name);
    } else {
      title_case_slug(ent->d_name, formatted, sizeof(formatted));
    }

    if (count == cap) {
      size_t ncap = cap ? cap * 2 : 32;
      char **ni = (char **)realloc(items, ncap * sizeof(char *));
      if (!ni) break;
      items = ni;
      cap = ncap;
    }
    items[count++] = strdup(formatted);
  }
  closedir(d);

  if (count > 1) qsort(items, count, sizeof(char *), cmp_strcoll);
  for (size_t i = 0; i < count; i++) {
    if (items[i]) {
      printf("%s\n", items[i]);
      free(items[i]);
    }
  }
  free(items);
  return 0;
}
