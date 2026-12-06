#include "desktop_common.h"

/* Insert an emoji into the active window without polluting clipboard history. */

int main(int argc, char **argv) {
  if (argc < 2 || !argv[1][0]) return 0;
  const char *emoji = argv[1];

  int pfd[2];
  if (pipe2(pfd, O_CLOEXEC) < 0) return 1;

  pid_t copy_pid = fork();
  if (copy_pid < 0) {
    close(pfd[0]);
    close(pfd[1]);
    return 1;
  }

  if (copy_pid == 0) {
    dup2(pfd[0], STDIN_FILENO);
    close(pfd[0]);
    close(pfd[1]);
    int devnull = open("/dev/null", O_RDWR);
    if (devnull >= 0) {
      dup2(devnull, STDOUT_FILENO);
      dup2(devnull, STDERR_FILENO);
      if (devnull > STDERR_FILENO) close(devnull);
    }
    char *wargv[] = {"wl-copy", "--type", "text/plain", "--sensitive",
                     "--foreground", NULL};
    execvp(wargv[0], wargv);
    _exit(127);
  }

  close(pfd[0]);
  size_t len = strlen(emoji);
  size_t off = 0;
  while (off < len) {
    ssize_t w = write(pfd[1], emoji + off, len - off);
    if (w < 0) {
      if (errno == EINTR) continue;
      break;
    }
    off += (size_t)w;
  }
  close(pfd[1]);

  sleep_ms(150);

  if (cmd_in_path("wtype")) {
    char *targv[] = {"wtype", "-M", "shift", "-k", "Insert", "-m", "shift",
                     NULL};
    run_cmd_capture(targv, 1500, NULL, 0);
  } else {
    hypr_dispatch_try("desktop.universal_paste()", NULL);
  }

  sleep_ms(200);
  kill(copy_pid, SIGTERM);
  while (waitpid(copy_pid, NULL, 0) < 0 && errno == EINTR) {
  }
  return 0;
}
