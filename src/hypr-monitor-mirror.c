#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define MAX_MONITORS 16

typedef struct {
  char name[64];
  bool disabled;
  char mirrorOf[64];
} HyprMonitor;

static long long mono_ms(void) {
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) {
    return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
  }
  return (long long)time(NULL) * 1000LL;
}

static const char *get_home_dir(void) {
  const char *h = getenv("HOME");
  return (h && h[0]) ? h : "/root";
}

static const char *get_runtime_dir(char *fb, size_t fb_sz) {
  const char *r = getenv("XDG_RUNTIME_DIR");
  if (r && r[0]) return r;
  snprintf(fb, fb_sz, "/run/user/%u", (unsigned)getuid());
  return fb;
}

static bool path_exists(const char *p) {
  struct stat st;
  return stat(p, &st) == 0;
}

static bool file_exists(const char *p) {
  struct stat st;
  return stat(p, &st) == 0 && S_ISREG(st.st_mode);
}

static bool file_nonempty(const char *p) {
  struct stat st;
  return stat(p, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0;
}

static void mkdir_p(const char *dir) {
  char tmp[PATH_MAX];
  snprintf(tmp, sizeof(tmp), "%s", dir);
  size_t len = strlen(tmp);
  if (len == 0) return;
  if (tmp[len - 1] == '/') tmp[len - 1] = '\0';
  for (char *p = tmp + 1; *p; p++) {
    if (*p == '/') {
      *p = '\0';
      mkdir(tmp, 0755);
      *p = '/';
    }
  }
  mkdir(tmp, 0755);
}

static bool valid_connector(const char *s) {
  if (!s || !*s) return false;
  for (; *s; s++) {
    unsigned char c = (unsigned char)*s;
    if (!isalnum(c) && c != '.' && c != '_' && c != '-') return false;
  }
  return true;
}

static bool is_internal_prefix(const char *name) {
  return strncmp(name, "eDP-", 4) == 0 || strncmp(name, "LVDS-", 5) == 0 ||
         strncmp(name, "DSI-", 4) == 0;
}

static int run_cmd_timeout(char *const argv[], int timeout_ms) {
  pid_t pid = fork();
  if (pid < 0) return 127;
  if (pid == 0) {
    int devnull = open("/dev/null", O_RDWR);
    if (devnull >= 0) {
      dup2(devnull, STDIN_FILENO);
      dup2(devnull, STDOUT_FILENO);
      dup2(devnull, STDERR_FILENO);
      if (devnull > STDERR_FILENO) close(devnull);
    }
    execvp(argv[0], argv);
    _exit(127);
  }

  int status = 0;
  long long deadline = (timeout_ms > 0) ? (mono_ms() + timeout_ms) : 0;
  bool reaped = false;
  while (true) {
    pid_t wr = waitpid(pid, &status, WNOHANG);
    if (wr == pid) {
      reaped = true;
      break;
    }
    if (wr < 0) {
      if (errno == EINTR) continue;
      reaped = true;
      status = 0;
      break;
    }
    if (deadline > 0 && mono_ms() >= deadline) break;
    poll(NULL, 0, 10);
  }

  if (!reaped) {
    kill(pid, SIGTERM);
    long long kill_at = mono_ms() + 150;
    while (waitpid(pid, &status, WNOHANG) == 0) {
      if (mono_ms() >= kill_at) {
        kill(pid, SIGKILL);
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
        }
        break;
      }
      poll(NULL, 0, 10);
    }
    return 124;
  }
  return WIFEXITED(status) ? WEXITSTATUS(status) : 127;
}

static void notify_low(const char *body) {
  char *argv[] = {"notify-send", "-u", "low", "Monitor Mirror", (char *)body,
                  NULL};
  run_cmd_timeout(argv, 1500);
}

static bool find_hypr_socket(char *out_path, size_t out_sz) {
  char rdir_fb[128];
  const char *rdir = get_runtime_dir(rdir_fb, sizeof(rdir_fb));
  const char *sig = getenv("HYPRLAND_INSTANCE_SIGNATURE");
  if (sig && sig[0]) {
    snprintf(out_path, out_sz, "%.120s/hypr/%.120s/.socket.sock", rdir, sig);
    return path_exists(out_path);
  }

  char hypr_dir[160];
  snprintf(hypr_dir, sizeof(hypr_dir), "%.140s/hypr", rdir);
  DIR *d = opendir(hypr_dir);
  if (!d) return false;
  struct dirent *ent;
  bool found = false;
  while ((ent = readdir(d)) != NULL) {
    if (ent->d_name[0] == '.') continue;
    snprintf(out_path, out_sz, "%.160s/%.120s/.socket.sock", hypr_dir,
             ent->d_name);
    if (path_exists(out_path)) {
      found = true;
      break;
    }
  }
  closedir(d);
  return found;
}

static char *hypr_ipc_query(const char *cmd) {
  char sock_path[320];
  if (!find_hypr_socket(sock_path, sizeof(sock_path))) return NULL;

  int sock = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (sock < 0) return NULL;

  struct timeval tv = {.tv_sec = 2, .tv_usec = 0};
  setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
  setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

  struct sockaddr_un addr;
  memset(&addr, 0, sizeof(addr));
  addr.sun_family = AF_UNIX;
  snprintf(addr.sun_path, sizeof(addr.sun_path), "%.107s", sock_path);
  if (connect(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
    close(sock);
    return NULL;
  }

  long long deadline = mono_ms() + 2000LL;
  size_t clen = strlen(cmd), sent = 0;
  while (sent < clen) {
    ssize_t w = write(sock, cmd + sent, clen - sent);
    if (w <= 0) {
      if (w < 0 && errno == EINTR && mono_ms() < deadline) continue;
      close(sock);
      return NULL;
    }
    sent += (size_t)w;
  }

  size_t cap = 4096, len = 0;
  char *buf = malloc(cap);
  if (!buf) {
    close(sock);
    return NULL;
  }
  while (true) {
    if (len + 2048 >= cap) {
      if (cap >= 1024 * 1024) break;
      size_t ncap = cap * 2;
      char *nb = realloc(buf, ncap);
      if (!nb) break;
      buf = nb;
      cap = ncap;
    }
    ssize_t n = read(sock, buf + len, cap - 1 - len);
    if (n <= 0) {
      if (n < 0 && errno == EINTR && mono_ms() < deadline) continue;
      if (n < 0) {
        free(buf);
        close(sock);
        return NULL;
      }
      break;
    }
    len += (size_t)n;
  }
  close(sock);
  buf[len] = '\0';
  return buf;
}

static const char *parse_json_str(const char *p, char *out, size_t out_sz) {
  if (*p != '"') return p;
  p++;
  size_t i = 0;
  while (*p && *p != '"') {
    if (*p == '\\' && p[1]) {
      p++;
      char c = *p;
      if (c == 'n') c = '\n';
      else if (c == 't') c = '\t';
      else if (c == 'r') c = '\r';
      if (i + 1 < out_sz) out[i++] = c;
      p++;
    } else {
      if (i + 1 < out_sz) out[i++] = *p;
      p++;
    }
  }
  out[i] = '\0';
  return *p == '"' ? p : p - 1;
}

static int hypr_get_monitors(HyprMonitor *out, int max_out) {
  char *json = hypr_ipc_query("j/monitors all");
  if (!json) return -1;

  const char *p = json;
  while (*p && isspace((unsigned char)*p)) p++;
  if (*p != '[') {
    free(json);
    return -1;
  }

  int count = 0, depth = 0;
  bool in_str = false, esc = false;
  HyprMonitor cur;
  memset(&cur, 0, sizeof(cur));
  snprintf(cur.mirrorOf, sizeof(cur.mirrorOf), "none");

  for (; *p; p++) {
    char c = *p;
    if (in_str) {
      if (esc) esc = false;
      else if (c == '\\') esc = true;
      else if (c == '"') in_str = false;
      continue;
    }
    if (c == '"') {
      if (depth == 1) {
        const char *ks = p + 1;
        const char *ke = ks;
        while (*ke && *ke != '"') {
          if (*ke == '\\' && ke[1]) ke++;
          ke++;
        }
        size_t kl = (size_t)(ke - ks);
        const char *a = *ke ? ke + 1 : ke;
        while (*a && isspace((unsigned char)*a)) a++;
        if (*a == ':') {
          a++;
          while (*a && isspace((unsigned char)*a)) a++;
          if (kl == 4 && strncmp(ks, "name", 4) == 0 && *a == '"') {
            p = parse_json_str(a, cur.name, sizeof(cur.name));
            continue;
          } else if (kl == 8 && strncmp(ks, "disabled", 8) == 0) {
            cur.disabled = (strncmp(a, "true", 4) == 0);
          } else if (kl == 8 && strncmp(ks, "mirrorOf", 8) == 0) {
            if (*a == '"') {
              p = parse_json_str(a, cur.mirrorOf, sizeof(cur.mirrorOf));
              continue;
            } else if (isdigit((unsigned char)*a) || *a == '-') {
              size_t i = 0;
              while (*a && (isdigit((unsigned char)*a) || *a == '-') &&
                     i + 1 < sizeof(cur.mirrorOf)) {
                cur.mirrorOf[i++] = *a++;
              }
              cur.mirrorOf[i] = '\0';
              p = a - 1;
              continue;
            }
          }
        }
      }
      in_str = true;
    } else if (c == '{') {
      depth++;
      if (depth == 1) {
        memset(&cur, 0, sizeof(cur));
        snprintf(cur.mirrorOf, sizeof(cur.mirrorOf), "none");
      }
    } else if (c == '}') {
      if (depth == 1 && cur.name[0] && count < max_out) {
        out[count++] = cur;
      }
      if (depth > 0) depth--;
    }
  }
  free(json);
  return count;
}

static bool has_open_panel_layers(void) {
  char *layers = hypr_ipc_query("j/layers");
  if (!layers) return false;
  bool open =
      (strstr(layers, "\"desktop-keyboard-panel\"") != NULL ||
       strstr(layers, "\"desktop-keyboard-panel-dismiss\"") != NULL);
  free(layers);
  return open;
}

/* Dismiss mapped Quickshell popups (on whichever monitor they are open on) and
 * wait until Hyprland confirms the panel layer surfaces have unmapped before
 * triggering a config reload, preventing QtWayland setGeometry segfaults. */
static void dismiss_popups_before_reload(void) {
  char *c1[] = {"qs", "ipc", "call", "desktop.monitor", "close", NULL};
  char *c2[] = {"qs", "ipc", "call", "menu", "close", NULL};
  char *c3[] = {"qs", "ipc", "call", "panel", "close", NULL};
  run_cmd_timeout(c1, 1000);
  run_cmd_timeout(c2, 1000);
  run_cmd_timeout(c3, 1000);

  long long deadline = mono_ms() + 600;
  bool saw_layer = false;
  while (mono_ms() < deadline) {
    if (!has_open_panel_layers()) break;
    saw_layer = true;
    usleep(25000);
  }
  /* Allow a few Wayland frames for QtWayland to finish surface destruction. */
  usleep(saw_layer ? 80000 : 60000);
}

static void hypr_reload(void) {
  for (int attempt = 0; attempt < 10; attempt++) {
    char *resp = hypr_ipc_query("reload");
    bool ok = (resp && strncmp(resp, "ok", 2) == 0);
    free(resp);
    if (ok) return;
    usleep(100000);
  }
}

static bool any_external_active(const HyprMonitor *mons, int nm) {
  for (int i = 0; i < nm; i++) {
    if (!is_internal_prefix(mons[i].name) &&
        strcmp(mons[i].name, "FALLBACK") != 0 && !mons[i].disabled) {
      return true;
    }
  }
  return false;
}

static bool any_mirrored(const HyprMonitor *mons, int nm) {
  for (int i = 0; i < nm; i++) {
    if (mons[i].mirrorOf[0] && strcmp(mons[i].mirrorOf, "none") != 0) {
      return true;
    }
  }
  return false;
}

static int do_on(const char *state_dir, const char *mirror_flag,
                 const char *clamshell_flag) {
  HyprMonitor mons[MAX_MONITORS];
  int nm = hypr_get_monitors(mons, MAX_MONITORS);
  if (nm < 0) return 1;

  char internal[64] = "";
  char externals[MAX_MONITORS][64];
  int ext_count = 0;

  for (int i = 0; i < nm; i++) {
    if (is_internal_prefix(mons[i].name)) {
      if (!internal[0]) snprintf(internal, sizeof(internal), "%.63s", mons[i].name);
    } else if (strcmp(mons[i].name, "FALLBACK") != 0 && !mons[i].disabled) {
      snprintf(externals[ext_count++], sizeof(externals[0]), "%.63s", mons[i].name);
    }
  }

  if (ext_count == 0) {
    notify_low("No external monitor connected to mirror");
    return 1;
  }
  if (!internal[0]) {
    notify_low("No internal laptop display found to mirror");
    return 1;
  }
  if (!valid_connector(internal)) {
    notify_low("Unsafe internal monitor output name");
    return 1;
  }
  for (int i = 0; i < ext_count; i++) {
    if (!valid_connector(externals[i])) {
      notify_low("Unsafe external monitor output name");
      return 1;
    }
  }

  mkdir_p(state_dir);
  unlink(clamshell_flag);

  char tmp[PATH_MAX];
  snprintf(tmp, sizeof(tmp), "%.500s/.internal-monitor-mirror.tmp.XXXXXX",
           state_dir);
  int fd = mkstemp(tmp);
  if (fd < 0) return 1;
  FILE *fp = fdopen(fd, "w");
  if (!fp) {
    close(fd);
    unlink(tmp);
    return 1;
  }
  for (int i = 0; i < ext_count; i++) {
    fprintf(fp, "%s\t%s\n", externals[i], internal);
  }
  fflush(fp);
  fsync(fileno(fp));
  fclose(fp);
  chmod(tmp, 0644);
  if (rename(tmp, mirror_flag) != 0) {
    unlink(tmp);
    return 1;
  }

  dismiss_popups_before_reload();
  hypr_reload();
  return 0;
}

static int do_off(const char *mirror_flag) {
  HyprMonitor mons[MAX_MONITORS];
  int nm = hypr_get_monitors(mons, MAX_MONITORS);

  char mirrored[MAX_MONITORS][64];
  int mcount = 0;
  for (int i = 0; i < nm; i++) {
    if (mons[i].mirrorOf[0] && strcmp(mons[i].mirrorOf, "none") != 0 &&
        valid_connector(mons[i].name)) {
      snprintf(mirrored[mcount++], sizeof(mirrored[0]), "%.63s", mons[i].name);
    }
  }

  if (!file_exists(mirror_flag) && mcount == 0) return 0;

  dismiss_popups_before_reload();

  /* Work around a Hyprland bug where un-mirroring via config reload restores
   * the monitor without re-advertising its wl_output global (black screen / no
   * layer surfaces). Briefly disabling mirrored outputs forces a clean
   * onConnect and fresh wl_output on reload. */
  if (mcount > 0) {
    char cmd[2048];
    size_t pos = (size_t)snprintf(cmd, sizeof(cmd), "eval ");
    for (int i = 0; i < mcount && pos + 96 < sizeof(cmd); i++) {
      pos += (size_t)snprintf(
          cmd + pos, sizeof(cmd) - pos,
          "hl.monitor({ output = \"%s\", disabled = true }) ", mirrored[i]);
    }
    char *resp = hypr_ipc_query(cmd);
    free(resp);
    usleep(150000);
  }

  unlink(mirror_flag);
  hypr_reload();

  /* Verify every previously mirrored output re-enabled cleanly; retry reload
   * once if Hyprland/DRM was still finishing the disable transition. */
  if (mcount > 0) {
    usleep(150000);
    HyprMonitor check[MAX_MONITORS];
    int cn = hypr_get_monitors(check, MAX_MONITORS);
    bool still_disabled = false;
    for (int i = 0; i < cn && !still_disabled; i++) {
      if (!check[i].disabled) continue;
      for (int j = 0; j < mcount; j++) {
        if (strcmp(check[i].name, mirrored[j]) == 0) {
          still_disabled = true;
          break;
        }
      }
    }
    if (still_disabled) {
      usleep(150000);
      hypr_reload();
    }
  }
  return 0;
}

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "Usage: hypr-monitor-mirror {on|off|toggle|recover}\n");
    return 1;
  }

  /* Complete atomic reload cleanly even if launched from a panel whose output
   * tears down during the switch. */
  signal(SIGHUP, SIG_IGN);
  signal(SIGPIPE, SIG_IGN);

  const char *state_home = getenv("XDG_STATE_HOME");
  char state_dir[512], mirror_flag[600], clamshell_flag[512];
  if (state_home && state_home[0]) {
    snprintf(state_dir, sizeof(state_dir), "%.440s/desktop/toggles", state_home);
  } else {
    snprintf(state_dir, sizeof(state_dir), "%.400s/.local/state/desktop/toggles",
             get_home_dir());
  }
  snprintf(mirror_flag, sizeof(mirror_flag), "%s/internal-monitor-mirror",
           state_dir);

  char rdir_fb[128];
  const char *rdir = get_runtime_dir(rdir_fb, sizeof(rdir_fb));
  snprintf(clamshell_flag, sizeof(clamshell_flag),
           "%.440s/desktop-internal-monitor-clamshell", rdir);

  const char *sub = argv[1];
  if (strcmp(sub, "on") == 0) {
    return do_on(state_dir, mirror_flag, clamshell_flag);
  }
  if (strcmp(sub, "off") == 0) {
    return do_off(mirror_flag);
  }
  if (strcmp(sub, "toggle") == 0) {
    HyprMonitor mons[MAX_MONITORS];
    int nm = hypr_get_monitors(mons, MAX_MONITORS);
    if (file_nonempty(mirror_flag) || (nm > 0 && any_mirrored(mons, nm))) {
      return do_off(mirror_flag);
    }
    return do_on(state_dir, mirror_flag, clamshell_flag);
  }
  if (strcmp(sub, "recover") == 0) {
    if (!file_exists(mirror_flag)) return 0;
    HyprMonitor mons[MAX_MONITORS];
    int nm = hypr_get_monitors(mons, MAX_MONITORS);
    if (nm >= 0 && !any_external_active(mons, nm)) {
      unlink(mirror_flag);
      hypr_reload();
    }
    return 0;
  }

  fprintf(stderr, "Usage: hypr-monitor-mirror {on|off|toggle|recover}\n");
  return 1;
}
