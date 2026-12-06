#include "desktop_common.h"

/* Lock the screen via Quickshell lock service (falling back to hyprlock/loginctl). */

static void kill_screensaver_procs(void) {
  DIR *d = opendir("/proc");
  if (!d) return;
  pid_t self = getpid();
  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (!isdigit((unsigned char)ent->d_name[0])) continue;
    pid_t pid = (pid_t)strtol(ent->d_name, NULL, 10);
    if (pid <= 0 || pid == self) continue;
    char p[64];
    snprintf(p, sizeof(p), "/proc/%ld/cmdline", (long)pid);
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    if (fd < 0) continue;
    char buf[512];
    ssize_t n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n <= 0) continue;
    for (ssize_t i = 0; i < n; i++) {
      if (buf[i] == '\0') buf[i] = ' ';
    }
    buf[n] = '\0';
    if (strstr(buf, "quickshell/screensaver/shell.qml")) {
      kill(pid, SIGTERM);
    }
  }
  closedir(d);
}

int main(void) {
  kill_screensaver_procs();

  if (cmd_in_path("qs")) {
    const char *largs[] = {"lock", "lock"};
    char reply[256] = "";
    qs_ipc_call(2000, reply, sizeof(reply), 2, largs);
    if (reply[0] && !strstr(reply, "missing-pam") &&
        !strstr(reply, "not found")) {
      return 0;
    }

    const char *iargs[] = {"lock", "isLocked"};
    char locked[64] = "";
    if (qs_ipc_call(1500, locked, sizeof(locked), 2, iargs) == 0 &&
        (strcasecmp(locked, "true") == 0 || strcmp(locked, "1") == 0)) {
      return 0;
    }
  }

  if (cmd_in_path("hyprlock")) {
    if (proc_find_exact("hyprlock") > 0) return 0;
    char *argv[] = {"hyprlock", NULL};
    execvp(argv[0], argv);
    perror("hyprlock");
    return 127;
  }

  char *argv[] = {"loginctl", "lock-session", NULL};
  execvp(argv[0], argv);
  perror("loginctl");
  return 127;
}
