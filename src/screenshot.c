#include "desktop_common.h"

/* Native Wayland screenshot wrapper (desktop-snap with grim+slurp fallback). */

int main(int argc, char **argv) {
  char dir[PATH_MAX];
  const char *env_dir = getenv("DESKTOP_SCREENSHOT_DIR");
  if (env_dir && env_dir[0]) {
    snprintf(dir, sizeof(dir), "%s", env_dir);
  } else {
    path_join(dir, sizeof(dir), get_home(), "Pictures/Screenshots");
  }
  mkdir_p(dir);
  setenv("DESKTOP_SNAP_SCREENSHOT_DIR", dir, 1);

  if (cmd_in_path("desktop-snap")) {
    char **exec_argv = (char **)calloc((size_t)(argc + 4), sizeof(char *));
    if (!exec_argv) return 1;
    int k = 0;
    exec_argv[k++] = "desktop-snap";
    exec_argv[k++] = "--notify";
    for (int i = 1; i < argc; i++) {
      if (strcmp(argv[i], "copy") == 0) {
        exec_argv[k++] = "--copy";
      } else if (strcmp(argv[i], "save") == 0) {
        exec_argv[k++] = "--save";
      } else {
        exec_argv[k++] = argv[i];
      }
    }
    exec_argv[k] = NULL;
    execvp(exec_argv[0], exec_argv);
    perror("desktop-snap");
    free(exec_argv);
    return 127;
  }

  time_t now = time(NULL);
  struct tm tm_now;
  localtime_r(&now, &tm_now);
  char fname[64], out_path[PATH_MAX];
  strftime(fname, sizeof(fname), "screenshot-%Y-%m-%d_%H-%M-%S.png", &tm_now);
  if (!path_join(out_path, sizeof(out_path), dir, fname)) return 1;

  char *sargv[] = {"slurp", NULL};
  char geom[128] = "";
  if (run_cmd_capture(sargv, 0, geom, sizeof(geom)) != 0 || !geom[0]) {
    return 0;
  }

  char *gargv[] = {"grim", "-g", geom, out_path, NULL};
  if (run_cmd_capture(gargv, 5000, NULL, 0) != 0) return 1;

  int fd = open(out_path, O_RDONLY | O_CLOEXEC);
  if (fd >= 0) {
    pid_t pid = fork();
    if (pid == 0) {
      dup2(fd, STDIN_FILENO);
      close(fd);
      char *wargv[] = {"wl-copy", NULL};
      execvp(wargv[0], wargv);
      _exit(127);
    }
    close(fd);
    if (pid > 0) {
      while (waitpid(pid, NULL, 0) < 0 && errno == EINTR) {
      }
    }
  }

  if (cmd_in_path("notify-send")) {
    char *nargv[] = {"notify-send", "-a", "Screenshot", "-i", out_path,
                     "Screenshot saved", out_path, NULL};
    spawn_detached(nargv);
  }
  return 0;
}
