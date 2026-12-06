#include "desktop_common.h"

/* Launch or stop the animated ASCII screensaver across all monitors. */

static bool proc_matches_screensaver(const char *pid_str, const char *needle) {
  char path[PATH_MAX];
  snprintf(path, sizeof(path), "/proc/%s/cmdline", pid_str);
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) return false;
  char buf[4096];
  ssize_t n = read(fd, buf, sizeof(buf) - 1);
  close(fd);
  if (n <= 0) return false;
  for (ssize_t i = 0; i < n; i++) {
    if (buf[i] == '\0') buf[i] = ' ';
  }
  buf[n] = '\0';
  return strstr(buf, needle) != NULL;
}

static bool find_or_kill_screensaver(bool kill_it) {
  const char *needle = "quickshell/screensaver/shell.qml";
  DIR *d = opendir("/proc");
  if (!d) return false;
  pid_t self = getpid();
  bool found = false;
  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (!isdigit((unsigned char)ent->d_name[0])) continue;
    pid_t pid = (pid_t)strtol(ent->d_name, NULL, 10);
    if (pid <= 1 || pid == self) continue;
    if (proc_matches_screensaver(ent->d_name, needle)) {
      found = true;
      if (kill_it) kill(pid, SIGTERM);
    }
  }
  closedir(d);
  return found;
}

int main(int argc, char **argv) {
  const char *effect = "auto";
  bool stop_only = false;

  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--stop") == 0) {
      stop_only = true;
    } else if (strcmp(argv[i], "--effect") == 0) {
      if (i + 1 < argc) {
        effect = argv[++i];
      } else {
        effect = "auto";
      }
    } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
      printf("Usage: screensaver [--effect beams|decrypt|rain|waves|slide|print|auto] [--stop]\n");
      return 0;
    } else {
      fprintf(stderr, "Unknown argument: %s\n", argv[i]);
      return 2;
    }
  }

  if (stop_only) {
    find_or_kill_screensaver(true);
    return 0;
  }

  if (!cmd_in_path("qs")) return 0;

  char ch[PATH_MAX], qml_path[PATH_MAX];
  get_config_home(ch, sizeof(ch));
  if (!path_join(qml_path, sizeof(qml_path), ch, "quickshell/screensaver/shell.qml") ||
      !file_exists_regular(qml_path)) {
    return 0;
  }

  char lock_out[64] = "";
  const char *lock_args[] = {"lock", "isLocked"};
  if (qs_ipc_call(1500, lock_out, sizeof(lock_out), 2, lock_args) == 0) {
    char clean[64];
    size_t o = 0;
    for (size_t i = 0; lock_out[i] && o + 1 < sizeof(clean); i++) {
      if (!isspace((unsigned char)lock_out[i]) && lock_out[i] != '"') {
        clean[o++] = lock_out[i];
      }
    }
    clean[o] = '\0';
    if (strcmp(clean, "true") == 0) return 0;
  }

  if (find_or_kill_screensaver(false)) return 0;

  setenv("QT_QUICK_BACKEND", "software", 1);
  setenv("MALLOC_CONF",
         "narenas:2,tcache_max:4096,background_thread:true,dirty_decay_ms:1000,muzzy_decay_ms:0,thp:never",
         1);
  setenv("DESKTOP_SCREENSAVER_EFFECT", effect, 1);

  char *qargv[] = {"qs", "-p", qml_path, NULL};
  execvp(qargv[0], qargv);
  return 127;
}
