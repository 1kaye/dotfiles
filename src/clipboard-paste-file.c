#include "desktop_common.h"

/* Copy a file/image to clipboard and paste it. */

int main(int argc, char **argv) {
  bool copy_only = false;
  int idx = 1;
  if (idx < argc && strcmp(argv[idx], "--copy-only") == 0) {
    copy_only = true;
    idx++;
  }

  const char *arg1 = (idx < argc) ? argv[idx] : "";
  const char *arg2 = (idx + 1 < argc) ? argv[idx + 1] : "";

  if (!arg1[0]) {
    fprintf(
        stderr,
        "Usage: clipboard-paste-file [--copy-only] <mime-type> <path> | <path> [mime-type]\n");
    return 1;
  }

  const char *path = "";
  const char *mime = "";
  char mime_buf[256] = "";

  struct stat st;
  if (access(arg1, R_OK) == 0 && stat(arg1, &st) == 0 && !S_ISDIR(st.st_mode)) {
    path = arg1;
    if (arg2[0]) {
      mime = arg2;
    } else {
      char *fargv[] = {"file", "--brief", "--mime-type", (char *)path, NULL};
      if (run_cmd_capture(fargv, 1500, mime_buf, sizeof(mime_buf)) == 0 &&
          mime_buf[0]) {
        mime = mime_buf;
      } else {
        mime = "image/png";
      }
    }
  } else {
    mime = arg1;
    path = arg2;
  }

  if (!mime[0] || !path[0] || access(path, R_OK) != 0) {
    fprintf(stderr,
            "Usage: clipboard-paste-file [--copy-only] <mime-type> <path>\n");
    return 1;
  }

  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) return 1;

  pid_t pid = fork();
  if (pid < 0) {
    close(fd);
    return 1;
  }
  if (pid == 0) {
    dup2(fd, STDIN_FILENO);
    close(fd);
    int devnull = open("/dev/null", O_RDWR);
    if (devnull >= 0) {
      dup2(devnull, STDOUT_FILENO);
      dup2(devnull, STDERR_FILENO);
      if (devnull > STDERR_FILENO) close(devnull);
    }
    char *wargv[] = {"wl-copy", "--type", (char *)mime, NULL};
    execvp(wargv[0], wargv);
    _exit(127);
  }
  close(fd);
  int status = 0;
  while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
  }
  if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) return 1;

  if (copy_only) return 0;

  sleep_ms(150);
  if (cmd_in_path("wtype")) {
    char *wargv[] = {"wtype", "-M", "shift", "-k", "Insert", "-m", "shift",
                     NULL};
    run_cmd_capture(wargv, 1500, NULL, 0);
  } else {
    hypr_dispatch_try("desktop.universal_paste", NULL);
  }
  return 0;
}
