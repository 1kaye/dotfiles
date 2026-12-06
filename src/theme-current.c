#include "desktop_common.h"

/* Print the currently active desktop theme name (or slug with --slug). */

int main(int argc, char **argv) {
  char sh[PATH_MAX], state_dir[PATH_MAX], slug_p[PATH_MAX], name_p[PATH_MAX];
  get_state_home(sh, sizeof(sh));
  path_join(state_dir, sizeof(state_dir), sh, "desktop/current");
  path_join(slug_p, sizeof(slug_p), state_dir, "theme.slug");
  path_join(name_p, sizeof(name_p), state_dir, "theme.name");

  char buf[256] = "";
  if (argc >= 2 && strcmp(argv[1], "--slug") == 0) {
    if (read_small_file(slug_p, buf, sizeof(buf)) && buf[0]) {
      printf("%s\n", buf);
    } else if (read_small_file(name_p, buf, sizeof(buf)) && buf[0]) {
      for (char *p = buf; *p; p++) {
        if (*p == ' ' || *p == '_') *p = '-';
        else *p = (char)tolower((unsigned char)*p);
      }
      printf("%s\n", buf);
    } else {
      printf("tokyo-night\n");
    }
  } else {
    if (read_small_file(name_p, buf, sizeof(buf)) && buf[0]) {
      printf("%s\n", buf);
    } else {
      printf("Tokyo Night\n");
    }
  }
  return 0;
}
