#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif

#define MAX_MONITORS 16

typedef struct {
  int id;
  char name[64];
  int width;
  int height;
  bool disabled;
  bool focused;
  bool dpmsStatus;
  char mirrorOf[64];
} HyprMonitor;

static char lock_path[512];
static char lock_wait_path[520];
static char modeless_lock_path[512];
static char clamshell_flag_path[512];
static char mirror_flag_path[512];
static int backstop_seconds = 60;

static volatile sig_atomic_t running = 1;
static volatile sig_atomic_t child_exited = 0;

/* Daemon-owned FDs closed in every forked short-lived worker. */
static int g_hypr_sock = -1;
static int g_uevent_fd = -1;
static int g_dbus_fd = -1;

static bool logind_watch_recheck = false;
static long long logind_recheck_at_ms = 0;

static void on_main_signal(int sig) {
  (void)sig;
  running = 0;
}

static void on_sigchld(int sig) {
  (void)sig;
  child_exited = 1;
}

static long long mono_ms(void) {
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) {
    return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
  }
  return (long long)time(NULL) * 1000LL;
}

static long long boottime_ms(void) {
  struct timespec ts;
#ifdef CLOCK_BOOTTIME
  if (clock_gettime(CLOCK_BOOTTIME, &ts) == 0) {
    return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
  }
#endif
  return mono_ms();
}

static const char *get_home_dir(void) {
  const char *h = getenv("HOME");
  return (h && h[0]) ? h : "/root";
}

static const char *get_runtime_dir(char *fallback, size_t fallback_sz) {
  const char *r = getenv("XDG_RUNTIME_DIR");
  if (r && r[0]) return r;
  snprintf(fallback, fallback_sz, "/run/user/%u", (unsigned)getuid());
  return fallback;
}

static bool file_exists(const char *path) {
  struct stat st;
  return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static bool path_exists(const char *path) {
  struct stat st;
  return stat(path, &st) == 0;
}

static bool dir_has_any_entry(const char *dir) {
  DIR *d = opendir(dir);
  if (!d) return false;
  struct dirent *ent;
  bool any = false;
  while ((ent = readdir(d)) != NULL) {
    if (strcmp(ent->d_name, ".") != 0 && strcmp(ent->d_name, "..") != 0) {
      any = true;
      break;
    }
  }
  closedir(d);
  return any;
}

static bool read_small_file(const char *path, char *buf, size_t sz) {
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) return false;
  size_t off = 0;
  while (off + 1 < sz) {
    ssize_t n = read(fd, buf + off, sz - 1 - off);
    if (n <= 0) {
      if (n < 0 && errno == EINTR) continue;
      break;
    }
    off += (size_t)n;
  }
  close(fd);
  buf[off] = '\0';
  while (off > 0 && (buf[off - 1] == '\n' || buf[off - 1] == '\r')) {
    buf[--off] = '\0';
  }
  return true;
}

static bool write_file_atomic(const char *path, const char *data, size_t len,
                              mode_t mode) {
  char tmp[576];
  snprintf(tmp, sizeof(tmp), "%s.tmp.%ld", path, (long)getpid());
  int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, mode);
  if (fd < 0) return false;
  size_t off = 0;
  bool ok = true;
  while (off < len) {
    ssize_t w = write(fd, data + off, len - off);
    if (w <= 0) {
      if (w < 0 && errno == EINTR) continue;
      ok = false;
      break;
    }
    off += (size_t)w;
  }
  close(fd);
  if (!ok || rename(tmp, path) != 0) {
    unlink(tmp);
    return false;
  }
  return true;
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

static bool is_numeric(const char *s) {
  if (!s || !*s) return false;
  for (; *s; s++) {
    if (!isdigit((unsigned char)*s)) return false;
  }
  return true;
}

static bool ends_with(const char *s, const char *suffix) {
  size_t sl = strlen(s), su = strlen(suffix);
  return sl >= su && strcmp(s + sl - su, suffix) == 0;
}

static void close_daemon_fds(void) {
  if (g_hypr_sock >= 0) {
    close(g_hypr_sock);
    g_hypr_sock = -1;
  }
  if (g_uevent_fd >= 0) {
    close(g_uevent_fd);
    g_uevent_fd = -1;
  }
  if (g_dbus_fd >= 0) {
    close(g_dbus_fd);
    g_dbus_fd = -1;
  }
}

static void reap_children(void) {
  child_exited = 0;
  int status;
  while (waitpid(-1, &status, WNOHANG) > 0) {
  }
}

/* Bound synchronous helper invocations with a CLOCK_MONOTONIC deadline using
 * pidfd_open() (with poll fallback) so a stalled helper can never freeze the
 * main event loop or block SIGTERM shutdown indefinitely. */
static int run_cmd_timeout_capture(char *const argv[], int timeout_ms,
                                   char *out, size_t out_sz) {
  int pfd_out[2] = {-1, -1};
  if (out && out_sz > 0) {
    out[0] = '\0';
    if (pipe2(pfd_out, O_CLOEXEC) < 0) return 127;
  }

  pid_t pid = fork();
  if (pid < 0) {
    if (pfd_out[0] >= 0) {
      close(pfd_out[0]);
      close(pfd_out[1]);
    }
    return 127;
  }
  if (pid == 0) {
    signal(SIGTERM, SIG_DFL);
    signal(SIGINT, SIG_DFL);
    signal(SIGCHLD, SIG_DFL);
    close_daemon_fds();
    int devnull = open("/dev/null", O_RDWR);
    if (devnull >= 0) {
      dup2(devnull, STDIN_FILENO);
      dup2(devnull, STDERR_FILENO);
      if (pfd_out[1] < 0) dup2(devnull, STDOUT_FILENO);
      if (devnull > STDERR_FILENO) close(devnull);
    }
    if (pfd_out[1] >= 0) {
      close(pfd_out[0]);
      dup2(pfd_out[1], STDOUT_FILENO);
      close(pfd_out[1]);
    }
    execvp(argv[0], argv);
    _exit(127);
  }

  if (pfd_out[1] >= 0) {
    close(pfd_out[1]);
    int fl = fcntl(pfd_out[0], F_GETFL, 0);
    if (fl >= 0) fcntl(pfd_out[0], F_SETFL, fl | O_NONBLOCK);
  }

  int pidfd = -1;
#ifdef SYS_pidfd_open
  pidfd = (int)syscall(SYS_pidfd_open, pid, 0);
#endif

  int status = 0;
  long long deadline = (timeout_ms > 0) ? (mono_ms() + timeout_ms) : 0;
  bool reaped = false;
  bool timed_out = false;
  size_t cap_len = 0;

  while (running) {
    if (pfd_out[0] >= 0 && out && cap_len + 1 < out_sz) {
      ssize_t rn = read(pfd_out[0], out + cap_len, out_sz - 1 - cap_len);
      if (rn > 0) {
        cap_len += (size_t)rn;
        out[cap_len] = '\0';
      } else if (rn == 0) {
        close(pfd_out[0]);
        pfd_out[0] = -1;
      }
    }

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

    int wait_ms = (pidfd >= 0) ? -1 : 20;
    if (deadline > 0) {
      long long rem = deadline - mono_ms();
      if (rem <= 0) {
        timed_out = true;
        break;
      }
      if (wait_ms < 0 || rem < wait_ms) wait_ms = (int)rem;
    }

    struct pollfd pfds[2];
    nfds_t nf = 0;
    if (pidfd >= 0) {
      pfds[nf].fd = pidfd;
      pfds[nf].events = POLLIN;
      pfds[nf].revents = 0;
      nf++;
    }
    if (pfd_out[0] >= 0) {
      pfds[nf].fd = pfd_out[0];
      pfds[nf].events = POLLIN;
      pfds[nf].revents = 0;
      nf++;
    }
    if (nf > 0) {
      int pr = poll(pfds, nf, wait_ms);
      if (pr < 0 && errno != EINTR) break;
    } else {
      poll(NULL, 0, wait_ms);
    }
  }

  if (pidfd >= 0) close(pidfd);

  if (!reaped) {
    kill(pid, SIGTERM);
    long long kill_at = mono_ms() + 200;
    while (true) {
      pid_t wr = waitpid(pid, &status, WNOHANG);
      if (wr == pid || (wr < 0 && errno != EINTR)) {
        reaped = true;
        break;
      }
      if (mono_ms() >= kill_at) {
        kill(pid, SIGKILL);
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
        }
        reaped = true;
        break;
      }
      poll(NULL, 0, 15);
    }
  }

  if (pfd_out[0] >= 0) {
    if (out && cap_len + 1 < out_sz) {
      for (;;) {
        ssize_t rn = read(pfd_out[0], out + cap_len, out_sz - 1 - cap_len);
        if (rn <= 0) break;
        cap_len += (size_t)rn;
        if (cap_len + 1 >= out_sz) break;
      }
      out[cap_len] = '\0';
    }
    close(pfd_out[0]);
  }
  if (out) {
    while (cap_len > 0 &&
           (out[cap_len - 1] == '\n' || out[cap_len - 1] == '\r')) {
      out[--cap_len] = '\0';
    }
  }

  if (timed_out || !running) return 124;
  if (reaped && WIFEXITED(status)) return WEXITSTATUS(status);
  return 127;
}

static int run_cmd_timeout(char *const argv[], int timeout_ms) {
  return run_cmd_timeout_capture(argv, timeout_ms, NULL, 0);
}

/* =========================================================================
 * Hyprland UNIX socket IPC helpers (bounded 2s timeouts)
 * ========================================================================= */

static bool find_hypr_socket_name(const char *sock_file, char *out_path,
                                  size_t out_sz) {
  char rdir_fb[128];
  const char *rdir = get_runtime_dir(rdir_fb, sizeof(rdir_fb));

  const char *sig = getenv("HYPRLAND_INSTANCE_SIGNATURE");
  if (sig && sig[0]) {
    snprintf(out_path, out_sz, "%.120s/hypr/%.120s/%s", rdir, sig, sock_file);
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
    snprintf(out_path, out_sz, "%.160s/%.120s/%s", hypr_dir, ent->d_name,
             sock_file);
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
  if (!find_hypr_socket_name(".socket.sock", sock_path, sizeof(sock_path))) {
    return NULL;
  }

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
    if (len + 4096 >= cap) {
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

static int hypr_get_monitors(bool include_all, HyprMonitor *out, int max_out) {
  char *json = hypr_ipc_query(include_all ? "j/monitors all" : "j/monitors");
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
          if (kl == 2 && strncmp(ks, "id", 2) == 0) {
            cur.id = atoi(a);
          } else if (kl == 4 && strncmp(ks, "name", 4) == 0 && *a == '"') {
            p = parse_json_str(a, cur.name, sizeof(cur.name));
            continue;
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
          } else if (kl == 5 && strncmp(ks, "width", 5) == 0) {
            cur.width = atoi(a);
          } else if (kl == 6 && strncmp(ks, "height", 6) == 0) {
            cur.height = atoi(a);
          } else if (kl == 8 && strncmp(ks, "disabled", 8) == 0) {
            cur.disabled = (strncmp(a, "true", 4) == 0);
          } else if (kl == 7 && strncmp(ks, "focused", 7) == 0) {
            cur.focused = (strncmp(a, "true", 4) == 0);
          } else if (kl == 10 && strncmp(ks, "dpmsStatus", 10) == 0) {
            cur.dpmsStatus = (strncmp(a, "true", 4) == 0);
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

static void hypr_eval_direct(const char *expr) {
  char cmd[1024];
  snprintf(cmd, sizeof(cmd), "eval %s", expr);
  char *resp = hypr_ipc_query(cmd);
  free(resp);
}

static void hypr_reload_direct(void) {
  for (int attempt = 0; attempt < 5; attempt++) {
    char *resp = hypr_ipc_query("reload");
    bool ok = (resp && strncmp(resp, "ok", 2) == 0);
    free(resp);
    if (ok) return;
    usleep(100000);
  }
}

static void evacuate_monitor_workspaces(const char *mon_name,
                                        bool also_disable) {
  char expr[896];
  snprintf(expr, sizeof(expr),
           "do local g=\"%s\" local tgt=nil "
           "for _,m in ipairs(hl.get_monitors()) do "
           "if not m.is_mirror and m.name~=g then tgt=m.name break end end "
           "if tgt then for _,w in ipairs(hl.get_workspaces()) do "
           "if w.monitor and w.monitor.name==g and (w.windows or 0)>0 then "
           "hl.dispatch(hl.dsp.workspace.move({workspace=tostring(w.id),"
           "monitor=tgt})) end end end "
           "%s end",
           mon_name,
           also_disable ? "hl.monitor({output=g,disabled=true})" : "");
  hypr_eval_direct(expr);
}

static bool reload_guard_is_paused(void) {
  const char *state_dir = getenv("DESKTOP_HYPRLAND_RELOAD_GUARD_STATE_DIR");
  if (!state_dir || !state_dir[0]) {
    state_dir = "/run/desktop/hyprland-reload-guard";
  }
  return dir_has_any_entry(state_dir);
}

/* =========================================================================
 * Inline hardware & compositor checks (zero external wrapper scripts)
 * ========================================================================= */

static bool has_sw_lid_switch(void) {
  const char *ic = "/sys/class/input";
  DIR *d = opendir(ic);
  if (!d) return false;
  struct dirent *ent;
  bool found = false;
  while ((ent = readdir(d)) != NULL) {
    if (ent->d_name[0] == '.') continue;
    char path[512];
    snprintf(path, sizeof(path), "%s/%s/capabilities/sw", ic, ent->d_name);
    char buf[256];
    if (!read_small_file(path, buf, sizeof(buf))) continue;
    char *last = NULL, *sp = NULL;
    for (char *tok = strtok_r(buf, " \t", &sp); tok;
         tok = strtok_r(NULL, " \t", &sp)) {
      last = tok;
    }
    if (!last || !*last) continue;
    bool hex_ok = true;
    for (char *q = last; *q; q++) {
      if (!isxdigit((unsigned char)*q)) {
        hex_ok = false;
        break;
      }
    }
    if (!hex_ok) continue;
    if (strtoul(last, NULL, 16) & 1UL) {
      found = true;
      break;
    }
  }
  closedir(d);
  return found;
}

static bool hw_is_laptop(void) {
  const char *acpi = "/proc/acpi/button/lid";
  DIR *d = opendir(acpi);
  if (d) {
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
      if (ent->d_name[0] == '.') continue;
      char p[512];
      snprintf(p, sizeof(p), "%s/%s/state", acpi, ent->d_name);
      if (path_exists(p)) {
        closedir(d);
        return true;
      }
    }
    closedir(d);
  }

  if (has_sw_lid_switch()) return true;

  char buf[64];
  if (read_small_file("/sys/class/dmi/id/chassis_type", buf, sizeof(buf))) {
    int ct = atoi(buf);
    if (ct == 8 || ct == 9 || ct == 10 || ct == 14 || ct == 30 || ct == 31 ||
        ct == 32) {
      return true;
    }
  }
  return false;
}

static bool hw_lid_closed(void) {
  const char *acpi = "/proc/acpi/button/lid";
  bool any_acpi = false;
  DIR *d = opendir(acpi);
  if (d) {
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
      if (ent->d_name[0] == '.') continue;
      char p[512];
      snprintf(p, sizeof(p), "%s/%s/state", acpi, ent->d_name);
      if (!path_exists(p)) continue;
      any_acpi = true;
      char buf[256];
      if (read_small_file(p, buf, sizeof(buf)) &&
          strstr(buf, "closed") != NULL) {
        closedir(d);
        return true;
      }
    }
    closedir(d);
  }

  if (any_acpi) return false;

  if (has_sw_lid_switch()) {
    char out[64];
    char *argv[] = {"busctl",
                    "--timeout=2",
                    "get-property",
                    "org.freedesktop.login1",
                    "/org/freedesktop/login1",
                    "org.freedesktop.login1.Manager",
                    "LidClosed",
                    NULL};
    if (run_cmd_timeout_capture(argv, 3000, out, sizeof(out)) == 0 &&
        strcmp(out, "b true") == 0) {
      return true;
    }
  }
  return false;
}

static bool hw_external_drm_connected(void) {
  DIR *d = opendir("/sys/class/drm");
  if (!d) return false;
  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (strncmp(ent->d_name, "card", 4) != 0) continue;
    const char *dash = strchr(ent->d_name, '-');
    if (!dash) continue;
    if (is_internal_prefix(dash + 1)) continue;
    char p[512], buf[64];
    snprintf(p, sizeof(p), "/sys/class/drm/%s/status", ent->d_name);
    if (read_small_file(p, buf, sizeof(buf)) &&
        strcmp(buf, "connected") == 0) {
      closedir(d);
      return true;
    }
  }
  closedir(d);
  return false;
}

/* Returns 0 if an external monitor is active, 1 if none, 2 if IPC failed. */
static int hypr_external_active(void) {
  HyprMonitor mons[MAX_MONITORS];
  int n = hypr_get_monitors(true, mons, MAX_MONITORS);
  if (n < 0) return 2;
  for (int i = 0; i < n; i++) {
    if (!is_internal_prefix(mons[i].name) &&
        strcmp(mons[i].name, "FALLBACK") != 0 && !mons[i].disabled) {
      return 0;
    }
  }
  return 1;
}

/* Returns 0 if any active monitor has 0x0 mode, 1 if healthy, 2 if IPC failed. */
static int hypr_has_modeless_monitor(void) {
  HyprMonitor mons[MAX_MONITORS];
  int n = hypr_get_monitors(true, mons, MAX_MONITORS);
  if (n < 0) return 2;
  for (int i = 0; i < n; i++) {
    if (!mons[i].disabled && (mons[i].width == 0 || mons[i].height == 0)) {
      return 0;
    }
  }
  return 1;
}

/* Manage transient systemd-inhibit for USB/DisplayLink external outputs that
 * logind does not count as docked displays when HandleLidSwitchDocked=ignore. */
static void sync_lid_inhibit(void) {
  const char *unit = "desktop-lid-inhibit.service";
  char uncounted[16][64];
  int ucount = 0;

  DIR *d = opendir("/sys/class/drm");
  if (d) {
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL && ucount < 16) {
      if (strncmp(ent->d_name, "card", 4) != 0) continue;
      const char *dash = strchr(ent->d_name, '-');
      if (!dash) continue;
      const char *conn = dash + 1;
      if (strncmp(conn, "USB-", 4) != 0 && strncmp(conn, "Unknown-", 8) != 0 &&
          strncmp(conn, "DVI-A-", 6) != 0 &&
          strncmp(conn, "Composite-", 10) != 0) {
        continue;
      }
      char sp[512], sbuf[64];
      snprintf(sp, sizeof(sp), "/sys/class/drm/%s/status", ent->d_name);
      if (read_small_file(sp, sbuf, sizeof(sbuf)) &&
          strcmp(sbuf, "connected") == 0) {
        snprintf(uncounted[ucount++], sizeof(uncounted[0]), "%.63s", conn);
      }
    }
    closedir(d);
  }

  bool in_use = false;
  if (ucount > 0) {
    HyprMonitor mons[MAX_MONITORS];
    int nm = hypr_get_monitors(true, mons, MAX_MONITORS);
    if (nm < 0) return;
    for (int i = 0; i < nm && !in_use; i++) {
      if (mons[i].disabled) continue;
      for (int j = 0; j < ucount; j++) {
        if (strcmp(mons[i].name, uncounted[j]) == 0) {
          in_use = true;
          break;
        }
      }
    }
  }

  bool wanted = false;
  if (in_use && hw_is_laptop()) {
    char da[128];
    char *argv[] = {"busctl",
                    "--timeout=2",
                    "get-property",
                    "org.freedesktop.login1",
                    "/org/freedesktop/login1",
                    "org.freedesktop.login1.Manager",
                    "HandleLidSwitchDocked",
                    NULL};
    if (run_cmd_timeout_capture(argv, 3000, da, sizeof(da)) != 0 || !da[0]) {
      return;
    }
    if (strcmp(da, "s \"ignore\"") == 0) wanted = true;
  }

  /* Fast exit when no uncounted USB/DisplayLink connector exists and nothing to
   * start: avoid spawning systemctl unless we might actually need to stop it. */
  static bool inhibit_maybe_held = true;
  if (!wanted && !inhibit_maybe_held) return;

  char *check_argv[] = {"systemctl", "--user", "is-active", "--quiet",
                        (char *)unit, NULL};
  bool held = (run_cmd_timeout(check_argv, 3000) == 0);
  inhibit_maybe_held = held;

  if (wanted && !held) {
    char cg[512] = "";
    char prop_binds[320] = "", prop_after[320] = "";
    bool has_bind = false;
    if (read_small_file("/proc/self/cgroup", cg, sizeof(cg)) &&
        strstr(cg, "/user@") && strstr(cg, ".service/")) {
      const char *slash = strrchr(cg, '/');
      const char *u = slash ? slash + 1 : cg;
      if (ends_with(u, ".scope") || ends_with(u, ".service")) {
        char escaped[256];
        size_t j = 0;
        for (const char *q = u; *q && j + 2 < sizeof(escaped); q++) {
          if (*q == '\\') escaped[j++] = '\\';
          escaped[j++] = *q;
        }
        escaped[j] = '\0';
        snprintf(prop_binds, sizeof(prop_binds), "--property=BindsTo=%s",
                 escaped);
        snprintf(prop_after, sizeof(prop_after), "--property=After=%s",
                 escaped);
        has_bind = true;
      }
    }

    char *sargv[24];
    int k = 0;
    sargv[k++] = "systemd-run";
    sargv[k++] = "--user";
    sargv[k++] = "--quiet";
    sargv[k++] = "--collect";
    sargv[k++] = "--unit=desktop-lid-inhibit.service";
    sargv[k++] = "--description=Desktop clamshell lid inhibitor";
    sargv[k++] = "--property=PartOf=graphical-session.target";
    if (has_bind) {
      sargv[k++] = prop_binds;
      sargv[k++] = prop_after;
    }
    sargv[k++] = "systemd-inhibit";
    sargv[k++] = "--no-ask-password";
    sargv[k++] = "--what=handle-lid-switch";
    sargv[k++] = "--mode=block";
    sargv[k++] = "--who=Desktop";
    sargv[k++] = "--why=External display in use";
    sargv[k++] = "sleep";
    sargv[k++] = "infinity";
    sargv[k] = NULL;
    if (run_cmd_timeout(sargv, 5000) == 0) {
      inhibit_maybe_held = true;
    }
  } else if (!wanted && held) {
    char *stop_argv[] = {"systemctl", "--user", "stop", (char *)unit, NULL};
    run_cmd_timeout(stop_argv, 5000);
    inhibit_maybe_held = false;
  }
}

/* Synchronize clamshell state, recover stale mirror flags, and keep lid
 * inhibition aligned with monitors.lua. */
static void run_clamshell_sync(void) {
  HyprMonitor mons[MAX_MONITORS];
  int nm = hypr_get_monitors(true, mons, MAX_MONITORS);
  if (nm < 0) return;

  char internal_name[128] = "";
  bool internal_disabled = false;
  bool ext_active = false;
  bool any_mirrored = false;

  for (int i = 0; i < nm; i++) {
    if (is_internal_prefix(mons[i].name)) {
      if (!internal_name[0] && valid_connector(mons[i].name)) {
        snprintf(internal_name, sizeof(internal_name), "%.127s", mons[i].name);
        internal_disabled = mons[i].disabled;
      }
    } else if (strcmp(mons[i].name, "FALLBACK") != 0 && !mons[i].disabled) {
      ext_active = true;
    }
    if (mons[i].mirrorOf[0] && strcmp(mons[i].mirrorOf, "none") != 0) {
      any_mirrored = true;
    }
  }

  /* Recover stale mirror flag when all external monitors are gone. */
  if (!ext_active && file_exists(mirror_flag_path)) {
    char *margv[] = {"hypr-monitor-mirror", "recover", NULL};
    run_cmd_timeout(margv, 5000);
  }

  if (!internal_name[0]) return;

  bool want_clamshell =
      ext_active && hw_lid_closed() && hw_external_drm_connected();

  if (want_clamshell) {
    bool mirror_cleared = false;
    if (file_exists(mirror_flag_path)) {
      unlink(mirror_flag_path);
      mirror_cleared = true;
    }

    char existing[128] = "";
    bool flag_matches =
        read_small_file(clamshell_flag_path, existing, sizeof(existing)) &&
        strcmp(existing, internal_name) == 0;

    if (!flag_matches) {
      char line[136];
      int llen = snprintf(line, sizeof(line), "%s\n", internal_name);
      if (llen > 0) {
        write_file_atomic(clamshell_flag_path, line, (size_t)llen, 0644);
      }
    }

    if (mirror_cleared || any_mirrored) {
      /* External display was mirroring internal: reload so external returns to
       * standalone mode while monitors.lua disables the closed lid panel. */
      if (!reload_guard_is_paused()) {
        hypr_reload_direct();
      }
    } else if (!internal_disabled) {
      evacuate_monitor_workspaces(internal_name, true);
    }
  } else {
    bool had_flag = file_exists(clamshell_flag_path);
    if (had_flag) {
      unlink(clamshell_flag_path);
    }

    /* Restore internal display if clamshell disabled it, or if no external
     * monitor is active (safety guard so the user is never stranded dark). */
    if (had_flag || (!ext_active && internal_disabled)) {
      if (!reload_guard_is_paused()) {
        hypr_reload_direct();
      }
      char dpms_expr[256];
      snprintf(dpms_expr, sizeof(dpms_expr),
               "hl.dispatch(hl.dsp.dpms({ action = \"enable\", monitor = \"%s\" }))",
               internal_name);
      hypr_eval_direct(dpms_expr);
    }
  }
}

static int sync_clamshell(void) {
  int fd = open(lock_path, O_CREAT | O_RDWR | O_CLOEXEC, 0600);
  if (fd < 0) return -1;
  if (flock(fd, LOCK_EX | LOCK_NB) < 0) {
    close(fd);
    return -1;
  }
  run_clamshell_sync();
  sync_lid_inhibit();
  close(fd);
  return 0;
}

static void spawn_sync_clamshell_once(void) {
  pid_t pid = fork();
  if (pid == 0) {
    signal(SIGTERM, SIG_DFL);
    signal(SIGINT, SIG_DFL);
    signal(SIGCHLD, SIG_DFL);
    close_daemon_fds();
    sync_clamshell();
    _exit(0);
  }
}

static void retry_clamshell_sync(bool immediate) {
  pid_t pid = fork();
  if (pid != 0) return;

  signal(SIGTERM, SIG_DFL);
  signal(SIGINT, SIG_DFL);
  signal(SIGCHLD, SIG_DFL);
  close_daemon_fds();

  bool ran = false;
  if (immediate && sync_clamshell() == 0) ran = true;

  static const unsigned int delays[] = {1, 3, 7};
  for (size_t i = 0; i < sizeof(delays) / sizeof(delays[0]); i++) {
    sleep(delays[i]);
    if (sync_clamshell() == 0) ran = true;
  }

  if (immediate && !ran) {
    int wfd = open(lock_wait_path, O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (wfd >= 0) {
      if (flock(wfd, LOCK_EX | LOCK_NB) == 0) {
        int lfd = open(lock_path, O_CREAT | O_RDWR | O_CLOEXEC, 0600);
        if (lfd >= 0) {
          if (flock(lfd, LOCK_EX) == 0) {
            close(wfd);
            wfd = -1;
            run_clamshell_sync();
            sync_lid_inhibit();
          }
          close(lfd);
        }
      }
      if (wfd >= 0) close(wfd);
    }
  }
  _exit(0);
}

static void recover_modeless(void) {
  pid_t pid = fork();
  if (pid != 0) return;

  signal(SIGTERM, SIG_DFL);
  signal(SIGINT, SIG_DFL);
  signal(SIGCHLD, SIG_DFL);
  close_daemon_fds();

  int fd = open(modeless_lock_path, O_CREAT | O_RDWR | O_CLOEXEC, 0600);
  if (fd < 0) _exit(0);

  bool locked = false;
  for (int i = 0; i < 10; i++) {
    if (flock(fd, LOCK_EX | LOCK_NB) == 0) {
      locked = true;
      break;
    }
    usleep(100000);
  }
  if (!locked) {
    close(fd);
    _exit(0);
  }

  unsigned int delay = 3;
  int unanswered = 0;
  while (true) {
    int state = hypr_has_modeless_monitor();
    if (state == 1) break;
    if (state == 2) {
      if (++unanswered > 20) break;
    } else if (state == 0) {
      unanswered = 0;
    }

    bool reloaded = false;
    if (state == 0 && !reload_guard_is_paused()) {
      hypr_reload_direct();
      reloaded = true;
    }

    sleep(delay);
    if (reloaded) {
      delay = delay * 2 > 60 ? 60 : delay * 2;
    }
  }

  close(fd);
  _exit(0);
}

/* Forward declaration so D-Bus PrepareForSleep(false) can trigger settle grace. */
static void on_system_resume(long long now_ms);

/* =========================================================================
 * Raw single-process System D-Bus watcher for systemd-logind
 * ========================================================================= */

typedef struct {
  bool active;
  int fd;
  bool reconnecting;
  int backoff_sec;
  long long retry_at_ms;
  long long next_sync_ms;
  uint32_t gno_serial;
  char owner[128];
  uint8_t *rbuf;
  size_t rcap;
  size_t rlen;
} LogindWatch;

static LogindWatch g_logind = {
    .active = false,
    .fd = -1,
    .reconnecting = false,
    .backoff_sec = 1,
    .retry_at_ms = 0,
    .next_sync_ms = 0,
    .gno_serial = 0,
    .owner = "",
    .rbuf = NULL,
    .rcap = 0,
    .rlen = 0,
};

static void db_pad(uint8_t *b, size_t *pos, size_t align) {
  while ((*pos % align) != 0) b[(*pos)++] = 0;
}

static void db_u32(uint8_t *b, size_t *pos, uint32_t v) {
  db_pad(b, pos, 4);
  memcpy(b + *pos, &v, 4);
  *pos += 4;
}

static void db_str(uint8_t *b, size_t *pos, const char *s) {
  uint32_t len = (uint32_t)strlen(s);
  db_u32(b, pos, len);
  memcpy(b + *pos, s, len + 1);
  *pos += len + 1;
}

static void db_hdr_str(uint8_t *b, size_t *pos, uint8_t code, char sig_char,
                       const char *val) {
  db_pad(b, pos, 8);
  b[(*pos)++] = code;
  b[(*pos)++] = 1;
  b[(*pos)++] = (uint8_t)sig_char;
  b[(*pos)++] = 0;
  if (sig_char == 'g') {
    uint8_t len = (uint8_t)strlen(val);
    b[(*pos)++] = len;
    memcpy(b + *pos, val, len + 1);
    *pos += len + 1;
  } else {
    db_str(b, pos, val);
  }
}

static bool db_write_all(int fd, const void *data, size_t len) {
  const uint8_t *p = data;
  while (len > 0) {
    if (!running) return false;
    ssize_t n = write(fd, p, len);
    if (n <= 0) {
      if (n < 0 && errno == EINTR) continue;
      return false;
    }
    p += n;
    len -= (size_t)n;
  }
  return true;
}

static bool db_read_crlf(int fd, char *out, size_t out_sz) {
  size_t pos = 0;
  while (pos + 1 < out_sz) {
    if (!running) return false;
    char c;
    ssize_t n = read(fd, &c, 1);
    if (n <= 0) {
      if (n < 0 && errno == EINTR) continue;
      return false;
    }
    out[pos++] = c;
    if (pos >= 2 && out[pos - 2] == '\r' && out[pos - 1] == '\n') {
      out[pos] = '\0';
      return true;
    }
  }
  return false;
}

static int hex_val(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

static void resolve_system_bus_path(char *out, size_t out_sz) {
  const char *addr = getenv("DBUS_SYSTEM_BUS_ADDRESS");
  if (addr && strncmp(addr, "unix:", 5) == 0) {
    const char *p = strstr(addr + 5, "path=");
    if (p) {
      p += 5;
      size_t di = 0;
      while (*p && *p != ',' && *p != ';' && di + 1 < out_sz) {
        if (*p == '%' && p[1] && p[2]) {
          int hi = hex_val(p[1]);
          int lo = hex_val(p[2]);
          if (hi >= 0 && lo >= 0) {
            out[di++] = (char)((hi << 4) | lo);
            p += 3;
            continue;
          }
        }
        out[di++] = *p++;
      }
      out[di] = '\0';
      if (out[0]) return;
    }
  }
  snprintf(out, out_sz, "/run/dbus/system_bus_socket");
}

static int db_connect_system(void) {
  int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return -1;

  struct timeval tv = {.tv_sec = 2, .tv_usec = 0};
  setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

  char bus_path[256];
  resolve_system_bus_path(bus_path, sizeof(bus_path));

  struct sockaddr_un sa;
  memset(&sa, 0, sizeof(sa));
  sa.sun_family = AF_UNIX;
  snprintf(sa.sun_path, sizeof(sa.sun_path), "%.107s", bus_path);
  if (connect(fd, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
    close(fd);
    return -1;
  }

  char uid_dec[32], uid_hex[64];
  snprintf(uid_dec, sizeof(uid_dec), "%u", (unsigned)getuid());
  size_t hi = 0;
  for (size_t i = 0; uid_dec[i]; i++) {
    hi += (size_t)snprintf(uid_hex + hi, sizeof(uid_hex) - hi, "%02x",
                           (unsigned char)uid_dec[i]);
  }
  char auth[128], resp[256];
  auth[0] = '\0';
  int alen =
      snprintf(auth + 1, sizeof(auth) - 1, "AUTH EXTERNAL %s\r\n", uid_hex);
  if (!db_write_all(fd, auth, (size_t)(alen + 1)) ||
      !db_read_crlf(fd, resp, sizeof(resp)) || strncmp(resp, "OK ", 3) != 0 ||
      !db_write_all(fd, "BEGIN\r\n", 7)) {
    close(fd);
    return -1;
  }
  return fd;
}

static uint32_t db_send_call(int fd, uint32_t *serial_ctr, const char *dest,
                             const char *path, const char *iface,
                             const char *member, const char *sig,
                             const uint8_t *body, size_t body_len) {
  uint8_t hdr[1024];
  uint32_t serial = (*serial_ctr)++;
  size_t pos = 16;

  db_hdr_str(hdr, &pos, 1, 'o', path);
  db_hdr_str(hdr, &pos, 2, 's', iface);
  db_hdr_str(hdr, &pos, 3, 's', member);
  db_hdr_str(hdr, &pos, 6, 's', dest);
  if (sig && sig[0]) db_hdr_str(hdr, &pos, 8, 'g', sig);

  uint32_t flen = (uint32_t)(pos - 16);
  db_pad(hdr, &pos, 8);

  hdr[0] = 'l';
  hdr[1] = 1;
  hdr[2] = 0;
  hdr[3] = 1;
  uint32_t blen = (uint32_t)body_len;
  memcpy(hdr + 4, &blen, 4);
  memcpy(hdr + 8, &serial, 4);
  memcpy(hdr + 12, &flen, 4);

  if (!db_write_all(fd, hdr, pos)) return 0;
  if (body_len > 0 && !db_write_all(fd, body, body_len)) return 0;
  return serial;
}

static bool db_add_match(int fd, uint32_t *serial_ctr, const char *rule) {
  uint8_t body[512];
  size_t pos = 0;
  db_str(body, &pos, rule);
  return db_send_call(fd, serial_ctr, "org.freedesktop.DBus",
                      "/org/freedesktop/DBus", "org.freedesktop.DBus",
                      "AddMatch", "s", body, pos) != 0;
}

static bool db_read_str(const uint8_t *body, size_t blen, size_t *pos,
                        const char **out_s, uint32_t *out_len) {
  *pos = (*pos + 3u) & ~(size_t)3u;
  if (*pos + 4 > blen) return false;
  uint32_t len = 0;
  memcpy(&len, body + *pos, 4);
  *pos += 4;
  if (*pos + len + 1 > blen) return false;
  if (body[*pos + len] != '\0') return false;
  *out_s = (const char *)(body + *pos);
  if (out_len) *out_len = len;
  *pos += len + 1;
  return true;
}

static bool bytes_contain(const uint8_t *hay, size_t hlen, const char *needle) {
  size_t nlen = strlen(needle);
  if (nlen == 0 || nlen > hlen) return false;
  for (size_t i = 0; i + nlen <= hlen; i++) {
    if (memcmp(hay + i, needle, nlen) == 0) return true;
  }
  return false;
}

static void logind_disconnect_and_backoff(void) {
  if (g_logind.fd >= 0) {
    close(g_logind.fd);
    g_logind.fd = -1;
    g_dbus_fd = -1;
  }
  g_logind.rlen = 0;
  g_logind.owner[0] = '\0';
  g_logind.gno_serial = 0;
  g_logind.reconnecting = true;
  g_logind.retry_at_ms = mono_ms() + (long long)g_logind.backoff_sec * 1000LL;
  g_logind.backoff_sec =
      g_logind.backoff_sec * 2 > 60 ? 60 : g_logind.backoff_sec * 2;
}

static void logind_try_connect(void) {
  if (!g_logind.active || g_logind.fd >= 0) return;

  int dfd = db_connect_system();
  if (dfd < 0) {
    logind_disconnect_and_backoff();
    return;
  }

  uint32_t serial_ctr = 1;
  bool ok = db_send_call(dfd, &serial_ctr, "org.freedesktop.DBus",
                         "/org/freedesktop/DBus", "org.freedesktop.DBus",
                         "Hello", NULL, NULL, 0) != 0;
  ok = ok && db_add_match(dfd, &serial_ctr,
                          "type='signal',sender='org.freedesktop.login1',"
                          "path='/org/freedesktop/login1',"
                          "interface='org.freedesktop.DBus.Properties',"
                          "member='PropertiesChanged'");
  ok = ok && db_add_match(dfd, &serial_ctr,
                          "type='signal',sender='org.freedesktop.login1',"
                          "path='/org/freedesktop/login1',"
                          "interface='org.freedesktop.login1.Manager',"
                          "member='PrepareForSleep'");
  ok = ok && db_add_match(dfd, &serial_ctr,
                          "type='signal',sender='org.freedesktop.DBus',"
                          "path='/org/freedesktop/DBus',"
                          "interface='org.freedesktop.DBus',"
                          "member='NameOwnerChanged',arg0='org.freedesktop.login1'");

  uint8_t gno_body[64];
  size_t gno_pos = 0;
  db_str(gno_body, &gno_pos, "org.freedesktop.login1");
  uint32_t gno_serial =
      ok ? db_send_call(dfd, &serial_ctr, "org.freedesktop.DBus",
                        "/org/freedesktop/DBus", "org.freedesktop.DBus",
                        "GetNameOwner", "s", gno_body, gno_pos)
         : 0;

  if (!ok || !gno_serial) {
    close(dfd);
    logind_disconnect_and_backoff();
    return;
  }

  int fl = fcntl(dfd, F_GETFL, 0);
  if (fl >= 0) fcntl(dfd, F_SETFL, fl | O_NONBLOCK);

  if (!g_logind.rbuf) {
    g_logind.rcap = 4096;
    g_logind.rbuf = malloc(g_logind.rcap);
    if (!g_logind.rbuf) {
      g_logind.rcap = 0;
      close(dfd);
      logind_disconnect_and_backoff();
      return;
    }
  }

  g_logind.fd = dfd;
  g_dbus_fd = dfd;
  g_logind.gno_serial = gno_serial;
  g_logind.owner[0] = '\0';
  g_logind.rlen = 0;
  g_logind.retry_at_ms = 0;

  if (g_logind.reconnecting) {
    spawn_sync_clamshell_once();
    g_logind.next_sync_ms = mono_ms() + (long long)backstop_seconds * 1000LL;
  }
}

static void logind_on_readable(void) {
  if (!g_logind.active || g_logind.fd < 0) return;

  while (true) {
    if (g_logind.rlen + 4096 > g_logind.rcap) {
      if (g_logind.rcap >= 262144) {
        logind_disconnect_and_backoff();
        return;
      }
      size_t ncap = g_logind.rcap * 2;
      uint8_t *nb = realloc(g_logind.rbuf, ncap);
      if (!nb) {
        logind_disconnect_and_backoff();
        return;
      }
      g_logind.rbuf = nb;
      g_logind.rcap = ncap;
    }

    ssize_t n = read(g_logind.fd, g_logind.rbuf + g_logind.rlen,
                     g_logind.rcap - g_logind.rlen);
    if (n < 0) {
      if (errno == EINTR) continue;
      if (errno == EAGAIN || errno == EWOULDBLOCK) break;
      logind_disconnect_and_backoff();
      return;
    }
    if (n == 0) {
      logind_disconnect_and_backoff();
      return;
    }
    g_logind.rlen += (size_t)n;

    size_t off = 0;
    while (g_logind.rlen - off >= 16) {
      const uint8_t *m = g_logind.rbuf + off;
      if (m[0] != 'l') {
        logind_disconnect_and_backoff();
        return;
      }
      uint8_t mtype = m[1];
      uint32_t blen = 0, flen = 0;
      memcpy(&blen, m + 4, 4);
      memcpy(&flen, m + 12, 4);
      size_t padded_f = ((size_t)flen + 7u) & ~(size_t)7u;
      size_t mlen = 16u + padded_f + (size_t)blen;
      if (mlen > 262144) {
        logind_disconnect_and_backoff();
        return;
      }
      if (g_logind.rlen - off < mlen) break;

      char iface[128] = "", member[128] = "";
      uint32_t reply_serial = 0;
      const uint8_t *fbuf = m + 16;
      size_t fpos = 0;
      while (fpos + 4 <= flen) {
        fpos = (fpos + 7u) & ~(size_t)7u;
        if (fpos + 4 > flen) break;
        uint8_t code = fbuf[fpos++];
        uint8_t slen = fbuf[fpos++];
        if (fpos + slen + 1 > flen) break;
        char sig = (char)fbuf[fpos];
        fpos += slen + 1;
        if (sig == 's' || sig == 'o') {
          fpos = (fpos + 3u) & ~(size_t)3u;
          if (fpos + 4 > flen) break;
          uint32_t vlen = 0;
          memcpy(&vlen, fbuf + fpos, 4);
          fpos += 4;
          if (fpos + vlen + 1 > flen) break;
          if (code == 2) {
            snprintf(iface, sizeof(iface), "%.*s", (int)vlen,
                     (const char *)(fbuf + fpos));
          } else if (code == 3) {
            snprintf(member, sizeof(member), "%.*s", (int)vlen,
                     (const char *)(fbuf + fpos));
          }
          fpos += vlen + 1;
        } else if (sig == 'u') {
          fpos = (fpos + 3u) & ~(size_t)3u;
          if (fpos + 4 > flen) break;
          uint32_t v = 0;
          memcpy(&v, fbuf + fpos, 4);
          if (code == 5) reply_serial = v;
          fpos += 4;
        } else if (sig == 'g') {
          if (fpos + 1 > flen) break;
          uint8_t vlen = fbuf[fpos++];
          if (fpos + vlen + 1 > flen) break;
          fpos += vlen + 1;
        } else {
          break;
        }
      }

      const uint8_t *body = m + 16 + padded_f;
      size_t bpos = 0;
      long long now = mono_ms();

      if (mtype == 2 && reply_serial == g_logind.gno_serial) {
        const char *ow = NULL;
        uint32_t owlen = 0;
        if (db_read_str(body, blen, &bpos, &ow, &owlen)) {
          g_logind.backoff_sec = 1;
          if (g_logind.reconnecting) {
            g_logind.reconnecting = false;
            g_logind.next_sync_ms = now + (long long)backstop_seconds * 1000LL;
            retry_clamshell_sync(false);
          }
          snprintf(g_logind.owner, sizeof(g_logind.owner), "%.*s", (int)owlen,
                   ow);
        }
      } else if (mtype == 4) {
        if (strcmp(iface, "org.freedesktop.DBus.Properties") == 0 &&
            strcmp(member, "PropertiesChanged") == 0 &&
            bytes_contain(body, blen, "LidClosed")) {
          g_logind.backoff_sec = 1;
          g_logind.next_sync_ms = now + (long long)backstop_seconds * 1000LL;
          retry_clamshell_sync(false);
        } else if (strcmp(iface, "org.freedesktop.login1.Manager") == 0 &&
                   strcmp(member, "PrepareForSleep") == 0 && blen >= 4) {
          uint32_t sleeping = 1;
          memcpy(&sleeping, body, 4);
          if (sleeping == 0) {
            g_logind.backoff_sec = 1;
            g_logind.next_sync_ms = now + (long long)backstop_seconds * 1000LL;
            on_system_resume(now);
            retry_clamshell_sync(false);
          }
        } else if (strcmp(iface, "org.freedesktop.DBus") == 0 &&
                   strcmp(member, "NameOwnerChanged") == 0) {
          const char *nm = NULL, *oo = NULL, *no = NULL;
          uint32_t nmlen = 0, nolen = 0;
          if (db_read_str(body, blen, &bpos, &nm, &nmlen) &&
              db_read_str(body, blen, &bpos, &oo, NULL) &&
              db_read_str(body, blen, &bpos, &no, &nolen) &&
              strcmp(nm, "org.freedesktop.login1") == 0 && nolen > 0) {
            g_logind.backoff_sec = 1;
            if (g_logind.reconnecting ||
                (g_logind.owner[0] != '\0' && strcmp(no, g_logind.owner) != 0)) {
              g_logind.reconnecting = false;
              g_logind.next_sync_ms =
                  now + (long long)backstop_seconds * 1000LL;
              retry_clamshell_sync(false);
            }
            snprintf(g_logind.owner, sizeof(g_logind.owner), "%.*s", (int)nolen,
                     no);
          }
        }
      }

      off += mlen;
    }

    if (off > 0) {
      g_logind.rlen -= off;
      if (g_logind.rlen > 0) {
        memmove(g_logind.rbuf, g_logind.rbuf + off, g_logind.rlen);
      }
    }
  }
}

static void start_logind_watch(void) {
  if (g_logind.active) return;
  g_logind.active = true;
  g_logind.reconnecting = false;
  g_logind.backoff_sec = 1;
  g_logind.retry_at_ms = 0;
  g_logind.next_sync_ms = mono_ms() + (long long)backstop_seconds * 1000LL;
  g_logind.owner[0] = '\0';
  g_logind.gno_serial = 0;
  g_logind.rlen = 0;
  logind_try_connect();
}

static void stop_logind_watch(void) {
  if (g_logind.fd >= 0) {
    close(g_logind.fd);
    g_logind.fd = -1;
    g_dbus_fd = -1;
  }
  free(g_logind.rbuf);
  g_logind.rbuf = NULL;
  g_logind.rcap = 0;
  g_logind.rlen = 0;
  g_logind.active = false;
  g_logind.reconnecting = false;
  g_logind.retry_at_ms = 0;
  g_logind.next_sync_ms = 0;
  g_logind.owner[0] = '\0';
  g_logind.gno_serial = 0;
}

static void sync_logind_watch(void) {
  if (!hw_is_laptop()) {
    logind_watch_recheck = false;
    stop_logind_watch();
    return;
  }

  int state = hypr_external_active();
  if (state == 0) {
    bool rechecked = logind_watch_recheck;
    logind_watch_recheck = false;
    start_logind_watch();
    if (rechecked) retry_clamshell_sync(false);
  } else if (state == 1) {
    bool rechecked = logind_watch_recheck;
    logind_watch_recheck = false;
    stop_logind_watch();
    if (rechecked) retry_clamshell_sync(true);
  } else {
    if (!logind_watch_recheck) {
      logind_recheck_at_ms = mono_ms() + (long long)backstop_seconds * 1000LL;
    }
    logind_watch_recheck = true;
    if (hw_external_drm_connected()) {
      start_logind_watch();
    }
  }
}

/* =========================================================================
 * External HDMI/DRM ghost-disconnect watchdog, workspace fast-evacuator,
 * and post-replug DRM/DPMS desync auto-healer
 * ========================================================================= */

#ifndef AF_NETLINK
#define AF_NETLINK 16
#endif
#ifndef NETLINK_KOBJECT_UEVENT
#define NETLINK_KOBJECT_UEVENT 15
#endif
#ifndef I2C_SLAVE
#define I2C_SLAVE 0x0703
#endif
#ifndef I2C_RDWR
#define I2C_RDWR 0x0707
#endif
#ifndef I2C_M_RD
#define I2C_M_RD 0x0001
#endif

struct i2c_msg_abi {
  uint16_t addr;
  uint16_t flags;
  uint16_t len;
  uint8_t *buf;
};

struct i2c_rdwr_ioctl_data_abi {
  struct i2c_msg_abi *msgs;
  uint32_t nmsgs;
};

struct nl_sockaddr_abi {
  uint16_t nl_family;
  uint16_t nl_pad;
  uint32_t nl_pid;
  uint32_t nl_groups;
};

struct drm_mode_get_connector_abi {
  uint64_t encoders_ptr;
  uint64_t modes_ptr;
  uint64_t props_ptr;
  uint64_t prop_values_ptr;
  uint32_t count_modes;
  uint32_t count_props;
  uint32_t count_encoders;
  uint32_t encoder_id;
  uint32_t connector_id;
  uint32_t connector_type;
  uint32_t connector_type_id;
  uint32_t connection; /* 1=connected, 2=disconnected, 3=unknown */
  uint32_t mm_width;
  uint32_t mm_height;
  uint32_t subpixel;
  uint32_t pad;
};

#define DRM_IOCTL_MODE_GETCONNECTOR_ABI \
  _IOWR('d', 0xA7, struct drm_mode_get_connector_abi)

typedef struct {
  bool in_use;
  char name[64];
  char card_path[32];
  char sys_conn[128];
  uint32_t conn_id;
  int i2c_bus;
  uint8_t edid_prefix[16];
  bool has_edid_prefix;
  long long next_bind_try_ms;
  long long bind_backoff_ms;
  int miss_count;
  int replug_hits;
  int dpms_desync_count;
  int dpms_kick_attempts;
  long long last_dpms_kick_ms;
  bool dpms_off;
  bool dpms_off_sysfs_dark;
  bool hypr_disabled;
  bool evacuated;
  long long disconn_since_ms;
  bool ghost_disabled;
  bool pending_reload_clear;
  long long disabled_at_ms;
} ExtTrack;

static ExtTrack ext_tracks[MAX_MONITORS];
static long long hotplug_next_check_ms = 0;
static int hotplug_burst_left = 0;
static bool hotplug_force_hypr_sync = true;
static long long watchdog_settle_until_ms = 0;
static long long watchdog_last_reload_ms = -10000;
static bool watchdog_reload_pending = false;
static long long last_boottime_delta_ms = -1;

static void note_settle_window(long long now_ms, long long duration_ms) {
  long long target = now_ms + duration_ms;
  if (target > watchdog_settle_until_ms) {
    watchdog_settle_until_ms = target;
  }
}

static void on_system_resume(long long now_ms) {
  note_settle_window(now_ms, 3000);
  for (int i = 0; i < MAX_MONITORS; i++) {
    if (ext_tracks[i].in_use) {
      ext_tracks[i].miss_count = 0;
      ext_tracks[i].dpms_desync_count = 0;
    }
  }
  hotplug_force_hypr_sync = true;
}

static void detect_suspend_resume(long long now_ms) {
  long long delta = boottime_ms() - now_ms;
  if (last_boottime_delta_ms >= 0 && delta - last_boottime_delta_ms > 2000) {
    /* System just woke from suspend; give HDMI/NVIDIA DDC time to wake up. */
    on_system_resume(now_ms);
  }
  last_boottime_delta_ms = delta;
}

static int drm_open_uevent_socket(void) {
  int fd = socket(AF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK,
                  NETLINK_KOBJECT_UEVENT);
  if (fd < 0) return -1;
  int rcvbuf = 262144;
  setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));
  struct nl_sockaddr_abi sa;
  memset(&sa, 0, sizeof(sa));
  sa.nl_family = AF_NETLINK;
  sa.nl_pid = (uint32_t)getpid();
  sa.nl_groups = 1; /* kernel uevents */
  if (bind(fd, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
    close(fd);
    return -1;
  }
  return fd;
}

static bool drm_drain_uevents(int fd) {
  bool saw_drm_change = false;
  char buf[4096];
  for (int iter = 0; iter < 128; iter++) {
    ssize_t n = recv(fd, buf, sizeof(buf) - 1, 0);
    if (n < 0) {
      if (errno == EINTR) continue;
      if (errno == ENOBUFS) {
        /* Netlink queue overflowed; trigger a DRM recheck. */
        saw_drm_change = true;
        continue;
      }
      break;
    }
    if (n == 0) break;
    buf[n] = '\0';
    bool is_drm = false;
    bool is_change = false;
    ssize_t pos = 0;
    while (pos < n) {
      const char *part = buf + pos;
      size_t plen = strlen(part);
      if (strcmp(part, "SUBSYSTEM=drm") == 0) is_drm = true;
      else if (strcmp(part, "ACTION=change") == 0) is_change = true;
      pos += (ssize_t)plen + 1;
    }
    if (is_drm && is_change) saw_drm_change = true;
  }
  return saw_drm_change;
}

static bool find_sysfs_connector(const char *mon_name, char *card_path,
                                 size_t card_sz, char *sys_conn, size_t sys_sz,
                                 uint32_t *conn_id) {
  DIR *d = opendir("/sys/class/drm");
  if (!d) return false;

  bool found = false;
  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (strncmp(ent->d_name, "card", 4) != 0) continue;
    const char *dash = strchr(ent->d_name + 4, '-');
    if (!dash) continue;
    if (strcmp(dash + 1, mon_name) != 0) continue;

    size_t clen = (size_t)(dash - ent->d_name);
    if (clen >= 32) continue;
    char card_name[32];
    memcpy(card_name, ent->d_name, clen);
    card_name[clen] = '\0';

    snprintf(card_path, card_sz, "/dev/dri/%.20s", card_name);
    snprintf(sys_conn, sys_sz, "/sys/class/drm/%.110s", ent->d_name);

    char id_path[320], id_buf[64];
    snprintf(id_path, sizeof(id_path), "%s/connector_id", sys_conn);
    *conn_id = 0;
    if (read_small_file(id_path, id_buf, sizeof(id_buf))) {
      *conn_id = (uint32_t)strtoul(id_buf, NULL, 10);
    }
    found = true;
    break;
  }
  closedir(d);
  return found;
}

/* Atomic repeated-START I2C read on /dev/i2c-<bus> addr 0x50 (EINTR-safe).
 * Returns 1 on success, 0 on NACK/IO failure, -1 if indeterminate. */
static int i2c_read_edid_slice(int bus, uint8_t offset, uint8_t *out,
                               uint16_t len) {
  if (bus < 0 || !out || len == 0) return -1;

  char path[64];
  snprintf(path, sizeof(path), "/dev/i2c-%d", bus);
  int fd = open(path, O_RDWR | O_CLOEXEC);
  if (fd < 0) return -1;

  uint8_t off = offset;
  struct i2c_msg_abi msgs[2];
  msgs[0].addr = 0x50;
  msgs[0].flags = 0;
  msgs[0].len = 1;
  msgs[0].buf = &off;
  msgs[1].addr = 0x50;
  msgs[1].flags = I2C_M_RD;
  msgs[1].len = len;
  msgs[1].buf = out;

  struct i2c_rdwr_ioctl_data_abi rdwr;
  rdwr.msgs = msgs;
  rdwr.nmsgs = 2;

  int rc;
  do {
    rc = ioctl(fd, I2C_RDWR, &rdwr);
  } while (rc < 0 && errno == EINTR && running);

  if (rc >= 0) {
    close(fd);
    return 1;
  }

  int err = errno;
  if (err == EINTR) {
    close(fd);
    return -1;
  }
  if (err != ENOTTY && err != EOPNOTSUPP) {
    close(fd);
    return (err == EBUSY || err == EACCES || err == EPERM || err == EAGAIN)
               ? -1
               : 0;
  }

  /* Fallback for adapters without I2C_RDWR support. */
  do {
    rc = ioctl(fd, I2C_SLAVE, 0x50);
  } while (rc < 0 && errno == EINTR && running);
  if (rc < 0) {
    err = errno;
    close(fd);
    return (err == EINTR || err == EBUSY || err == EACCES || err == EPERM ||
            err == EAGAIN)
               ? -1
               : 0;
  }

  ssize_t w;
  do {
    w = write(fd, &off, 1);
  } while (w < 0 && errno == EINTR && running);
  if (w != 1) {
    err = errno;
    close(fd);
    return (w < 0 && (err == EINTR || err == EBUSY || err == EACCES ||
                      err == EPERM || err == EAGAIN))
               ? -1
               : 0;
  }

  ssize_t r;
  do {
    r = read(fd, out, len);
  } while (r < 0 && errno == EINTR && running);
  err = errno;
  close(fd);
  if (r != (ssize_t)len) {
    return (r < 0 && (err == EINTR || err == EBUSY || err == EACCES ||
                      err == EPERM || err == EAGAIN))
               ? -1
               : 0;
  }
  return 1;
}

static int i2c_read_edid_prefix(int bus, uint8_t out[16]) {
  static const uint8_t edid_magic[8] = {0x00, 0xff, 0xff, 0xff,
                                        0xff, 0xff, 0xff, 0x00};
  uint8_t buf[16];
  int rc = i2c_read_edid_slice(bus, 0x00, buf, sizeof(buf));
  if (rc != 1) return rc;
  if (memcmp(buf, edid_magic, sizeof(edid_magic)) != 0) return 0;
  if (out) memcpy(out, buf, sizeof(buf));
  return 1;
}

static int i2c_probe_edid_id(int bus, const uint8_t expected_prefix[16]) {
  uint8_t id4[4];
  int rc = i2c_read_edid_slice(bus, 0x08, id4, sizeof(id4));
  if (rc != 1) return rc;
  return (memcmp(id4, expected_prefix + 8, sizeof(id4)) == 0) ? 1 : 0;
}

static int drm_probe_connector(const char *card_path, uint32_t conn_id) {
  if (!card_path[0] || conn_id == 0) return -1;
  int fd = open(card_path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) return -1;

  struct drm_mode_get_connector_abi req;
  memset(&req, 0, sizeof(req));
  req.connector_id = conn_id;
  int rc;
  do {
    rc = ioctl(fd, DRM_IOCTL_MODE_GETCONNECTOR_ABI, &req);
  } while (rc < 0 && errno == EINTR && running);
  close(fd);
  if (rc < 0) return -1;
  return (int)req.connection;
}

static bool read_sysfs_edid_prefix(const char *sys_conn, uint8_t out[16]) {
  static const uint8_t edid_magic[8] = {0x00, 0xff, 0xff, 0xff,
                                        0xff, 0xff, 0xff, 0x00};
  char path[320];
  snprintf(path, sizeof(path), "%s/edid", sys_conn);
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) return false;
  uint8_t buf[16];
  ssize_t n;
  do {
    n = read(fd, buf, sizeof(buf));
  } while (n < 0 && errno == EINTR && running);
  close(fd);
  if (n != (ssize_t)sizeof(buf)) return false;
  if (memcmp(buf, edid_magic, sizeof(edid_magic)) != 0) return false;
  memcpy(out, buf, sizeof(buf));
  return true;
}

static bool i2c_bus_claimed_by_other(int bus, const ExtTrack *self) {
  if (bus < 0) return false;
  for (int i = 0; i < MAX_MONITORS; i++) {
    if (ext_tracks[i].in_use && &ext_tracks[i] != self &&
        ext_tracks[i].i2c_bus == bus) {
      return true;
    }
  }
  return false;
}

static void bind_ddc_bus(ExtTrack *t, bool allow_any_edid_magic) {
  if (!t->sys_conn[0]) return;
  uint8_t sys_edid[16];
  bool have_sys_edid = read_sysfs_edid_prefix(t->sys_conn, sys_edid);
  if (!have_sys_edid && !allow_any_edid_magic) return;

  /* Direct ddc symlink (AMD/Intel drivers). */
  char ddc_link[320], target[320];
  snprintf(ddc_link, sizeof(ddc_link), "%s/ddc", t->sys_conn);
  ssize_t lr = readlink(ddc_link, target, sizeof(target) - 1);
  if (lr > 0) {
    target[lr] = '\0';
    const char *base = strrchr(target, '/');
    base = base ? base + 1 : target;
    if (strncmp(base, "i2c-", 4) == 0 && is_numeric(base + 4)) {
      int bus = atoi(base + 4);
      if (!i2c_bus_claimed_by_other(bus, t)) {
        uint8_t i2c_edid[16];
        if (i2c_read_edid_prefix(bus, i2c_edid) == 1 &&
            (!have_sys_edid ||
             memcmp(i2c_edid, sys_edid, sizeof(sys_edid)) == 0)) {
          t->i2c_bus = bus;
          memcpy(t->edid_prefix, i2c_edid, sizeof(i2c_edid));
          t->has_edid_prefix = true;
          t->bind_backoff_ms = 0;
          t->next_bind_try_ms = 0;
          return;
        }
      }
    }
  }

  /* Scan PCI device's i2c-* adapters (NVIDIA exposes i2c-* under cardN/device/). */
  char dev_dir[320];
  snprintf(dev_dir, sizeof(dev_dir), "%s/device/device", t->sys_conn);
  DIR *d = opendir(dev_dir);
  if (!d) return;
  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (strncmp(ent->d_name, "i2c-", 4) != 0 || !is_numeric(ent->d_name + 4))
      continue;
    int bus = atoi(ent->d_name + 4);
    if (i2c_bus_claimed_by_other(bus, t)) continue;
    uint8_t i2c_edid[16];
    if (i2c_read_edid_prefix(bus, i2c_edid) == 1 &&
        (!have_sys_edid || memcmp(i2c_edid, sys_edid, sizeof(sys_edid)) == 0)) {
      t->i2c_bus = bus;
      memcpy(t->edid_prefix, i2c_edid, sizeof(i2c_edid));
      t->has_edid_prefix = true;
      t->bind_backoff_ms = 0;
      t->next_bind_try_ms = 0;
      break;
    }
  }
  closedir(d);
}

static void schedule_bind_backoff(ExtTrack *t, long long now_ms) {
  if (t->bind_backoff_ms <= 0) {
    t->bind_backoff_ms = 3000;
  } else {
    t->bind_backoff_ms =
        (t->bind_backoff_ms * 2 > 60000) ? 60000 : (t->bind_backoff_ms * 2);
  }
  t->next_bind_try_ms = now_ms + t->bind_backoff_ms;
}

static ExtTrack *get_ext_track(const char *name) {
  int free_slot = -1;
  for (int i = 0; i < MAX_MONITORS; i++) {
    if (ext_tracks[i].in_use && strcmp(ext_tracks[i].name, name) == 0) {
      return &ext_tracks[i];
    }
    if (!ext_tracks[i].in_use && free_slot < 0) free_slot = i;
  }
  if (free_slot < 0) return NULL;
  ExtTrack *t = &ext_tracks[free_slot];
  memset(t, 0, sizeof(*t));
  t->in_use = true;
  t->i2c_bus = -1;
  snprintf(t->name, sizeof(t->name), "%.63s", name);
  return t;
}

static void schedule_hotplug_burst(void) {
  hotplug_burst_left = 6;
  hotplug_force_hypr_sync = true;
  for (int i = 0; i < MAX_MONITORS; i++) {
    if (ext_tracks[i].in_use) {
      ext_tracks[i].bind_backoff_ms = 0;
      ext_tracks[i].next_bind_try_ms = 0;
    }
  }
  long long target = mono_ms() + 30;
  if (hotplug_next_check_ms == 0 || target < hotplug_next_check_ms) {
    hotplug_next_check_ms = target;
  }
}

static bool sysfs_connector_disconnected(const char *sys_conn) {
  if (!sys_conn[0]) return false;
  char path[320], buf[32];
  snprintf(path, sizeof(path), "%s/status", sys_conn);
  if (!read_small_file(path, buf, sizeof(buf))) return false;
  return strncmp(buf, "disconnected", 12) == 0;
}

static bool sysfs_connector_dark(const char *sys_conn) {
  if (!sys_conn[0]) return false;
  char path[320], buf[32];
  snprintf(path, sizeof(path), "%s/enabled", sys_conn);
  if (read_small_file(path, buf, sizeof(buf)) &&
      strncmp(buf, "disabled", 8) == 0) {
    return true;
  }
  snprintf(path, sizeof(path), "%s/dpms", sys_conn);
  if (read_small_file(path, buf, sizeof(buf)) && strncmp(buf, "Off", 3) == 0) {
    return true;
  }
  return false;
}

static void ghost_marker_path(const char *name, char *out, size_t out_sz) {
  char rdir_fb[128];
  const char *rdir = get_runtime_dir(rdir_fb, sizeof(rdir_fb));
  snprintf(out, out_sz, "%s/desktop-ghost-%s", rdir, name);
}

static void ghost_marker_save(const char *name, int i2c_bus) {
  char path[320];
  ghost_marker_path(name, path, sizeof(path));
  char content[32];
  int clen = snprintf(content, sizeof(content), "%d\n", i2c_bus);
  if (clen > 0) {
    write_file_atomic(path, content, (size_t)clen, 0600);
  }
}

static void ghost_marker_clear(const char *name) {
  char path[320];
  ghost_marker_path(name, path, sizeof(path));
  unlink(path);
}

static bool ghost_marker_load(const char *name, int *i2c_bus_out) {
  char path[320], buf[32];
  ghost_marker_path(name, path, sizeof(path));
  if (!read_small_file(path, buf, sizeof(buf)) || !buf[0]) return false;
  char *end = NULL;
  errno = 0;
  long val = strtol(buf, &end, 10);
  if (errno != 0 || end == buf ||
      (*end != '\0' && !isspace((unsigned char)*end)) || val < -1 ||
      val > 65535) {
    return false;
  }
  if (i2c_bus_out) *i2c_bus_out = (int)val;
  return true;
}

/* Lock-free sysfs + I2C steady-state fast path.
 * Returns true if handled completely without querying Hyprland IPC. */
static bool try_steady_fast_path(long long now) {
  if (hotplug_force_hypr_sync || hotplug_burst_left > 0 ||
      watchdog_reload_pending) {
    return false;
  }

  int active_count = 0;
  int dpms_off_count = 0;
  bool settling = (now < watchdog_settle_until_ms);

  for (int i = 0; i < MAX_MONITORS; i++) {
    ExtTrack *t = &ext_tracks[i];
    if (!t->in_use) continue;

    if (t->ghost_disabled || t->pending_reload_clear || t->evacuated ||
        t->miss_count > 0 || t->dpms_desync_count > 0) {
      return false;
    }
    if (t->hypr_disabled) continue;

    active_count++;
    if (!t->sys_conn[0]) return false;

    if (t->dpms_off) {
      if (!t->dpms_off_sysfs_dark) return false;
      if (sysfs_connector_disconnected(t->sys_conn) ||
          !sysfs_connector_dark(t->sys_conn)) {
        return false;
      }
      dpms_off_count++;
      continue;
    }

    if (!t->has_edid_prefix) {
      if (now >= t->next_bind_try_ms) return false;
      if (sysfs_connector_disconnected(t->sys_conn) ||
          sysfs_connector_dark(t->sys_conn)) {
        return false;
      }
      continue;
    }

    if (sysfs_connector_disconnected(t->sys_conn)) return false;
    if (sysfs_connector_dark(t->sys_conn)) return false;

    t->dpms_kick_attempts = 0;

    int ddc = i2c_probe_edid_id(t->i2c_bus, t->edid_prefix);
    if (ddc == 1) {
      t->miss_count = 0;
    } else if (ddc == 0) {
      if (!settling) return false;
      t->miss_count = 0;
    } else {
      t->miss_count = 0;
    }
  }

  if (active_count == 0) {
    hotplug_next_check_ms = 0;
    return true;
  }

  long long end_now = mono_ms();
#ifdef __GLIBC__
  malloc_trim(0);
#endif
  if (dpms_off_count == active_count) {
    hotplug_next_check_ms = end_now + 5000;
  } else {
    hotplug_next_check_ms = end_now + 1500;
  }
  return true;
}

static void check_external_hotplug(void) {
  long long now = mono_ms();
  detect_suspend_resume(now);

  if (try_steady_fast_path(now)) return;

  HyprMonitor mons[MAX_MONITORS];
  int nm = hypr_get_monitors(true, mons, MAX_MONITORS);
  if (nm < 0) {
    hotplug_next_check_ms = mono_ms() + 1500;
    return;
  }
  hotplug_force_hypr_sync = false;

  bool seen[MAX_MONITORS];
  memset(seen, 0, sizeof(seen));
  bool need_fast = false;
  bool need_steady = false;
  bool need_dpms_poll = false;
  bool need_reload = false;
  bool settling = (now < watchdog_settle_until_ms);
  int guard_paused = -1;

  for (int i = 0; i < nm; i++) {
    const HyprMonitor *m = &mons[i];
    if (!m->name[0] || is_internal_prefix(m->name) ||
        strcmp(m->name, "FALLBACK") == 0 || !valid_connector(m->name)) {
      continue;
    }

    ExtTrack *t = get_ext_track(m->name);
    if (!t) continue;
    int tidx = (int)(t - ext_tracks);
    seen[tidx] = true;

    if (!t->sys_conn[0] || t->conn_id == 0) {
      find_sysfs_connector(t->name, t->card_path, sizeof(t->card_path),
                           t->sys_conn, sizeof(t->sys_conn), &t->conn_id);
    }

    if (!m->disabled) {
      t->hypr_disabled = false;
      if (t->ghost_disabled || t->pending_reload_clear) {
        t->ghost_disabled = false;
        t->pending_reload_clear = false;
        t->miss_count = 0;
        t->dpms_desync_count = 0;
        t->dpms_kick_attempts = 0;
        t->evacuated = false;
        t->disconn_since_ms = 0;
        ghost_marker_clear(t->name);
      }

      if (!m->dpmsStatus) {
        t->dpms_off = true;
        t->dpms_off_sysfs_dark = sysfs_connector_dark(t->sys_conn);
        t->miss_count = 0;
        t->dpms_desync_count = 0;
        t->evacuated = false;
        t->disconn_since_ms = 0;
        need_dpms_poll = true;
        continue;
      }

      if (t->dpms_off) {
        t->dpms_off = false;
        t->dpms_off_sysfs_dark = false;
        t->miss_count = 0;
        t->dpms_desync_count = 0;
        note_settle_window(now, 3000);
        settling = true;
      }

      if (!t->has_edid_prefix && now >= t->next_bind_try_ms) {
        bind_ddc_bus(t, false);
        if (!t->has_edid_prefix) {
          schedule_bind_backoff(t, now);
        }
      }
      if (t->has_edid_prefix || t->conn_id > 0) need_steady = true;

      bool sys_disconn = sysfs_connector_disconnected(t->sys_conn);
      if (sys_disconn) {
        t->dpms_desync_count = 0;
        if (!settling) {
          if (!t->evacuated) {
            if (guard_paused < 0) guard_paused = reload_guard_is_paused() ? 1 : 0;
            if (!guard_paused) {
              if (m->mirrorOf[0] && strcmp(m->mirrorOf, "none") != 0) {
                unlink(mirror_flag_path);
              }
              evacuate_monitor_workspaces(t->name, false);
              t->evacuated = true;
              t->disconn_since_ms = mono_ms();
              need_fast = true;
            }
          } else if (now - t->disconn_since_ms >= 500) {
            t->miss_count = 3;
          } else {
            need_fast = true;
          }
        }
      } else {
        t->evacuated = false;
        t->disconn_since_ms = 0;

        if (t->has_edid_prefix) {
          int ddc = i2c_probe_edid_id(t->i2c_bus, t->edid_prefix);
          if (ddc == 1) {
            t->miss_count = 0;
            bool dark = sysfs_connector_dark(t->sys_conn);
            if (!settling && dark) {
              t->dpms_desync_count++;
              if (t->dpms_desync_count >= 4 && t->dpms_kick_attempts < 2 &&
                  now - t->last_dpms_kick_ms >= 5000) {
                if (guard_paused < 0) {
                  guard_paused = reload_guard_is_paused() ? 1 : 0;
                }
                if (!guard_paused) {
                  char e_off[256], e_on[256];
                  snprintf(e_off, sizeof(e_off),
                           "hl.dispatch(hl.dsp.dpms({ action = \"disable\", monitor = \"%s\" }))",
                           t->name);
                  snprintf(e_on, sizeof(e_on),
                           "hl.dispatch(hl.dsp.dpms({ action = \"enable\", monitor = \"%s\" }))",
                           t->name);
                  hypr_eval_direct(e_off);
                  usleep(150000);
                  hypr_eval_direct(e_on);
                  t->last_dpms_kick_ms = mono_ms();
                  t->dpms_kick_attempts++;
                  t->dpms_desync_count = 0;
                }
              } else if (t->dpms_kick_attempts < 2) {
                need_fast = true;
              }
            } else {
              t->dpms_desync_count = 0;
              if (!dark) {
                t->dpms_kick_attempts = 0;
              }
            }
          } else if (ddc == 0) {
            if (!settling) {
              t->miss_count++;
            } else {
              t->miss_count = 0;
            }
            t->dpms_desync_count = 0;
          } else {
            t->miss_count = 0;
            t->dpms_desync_count = 0;
          }
        } else if (!settling && hotplug_burst_left > 0) {
          if (drm_probe_connector(t->card_path, t->conn_id) == 2) {
            t->miss_count = 3;
          }
        }
      }

      if (t->miss_count >= 3) {
        if (guard_paused < 0) guard_paused = reload_guard_is_paused() ? 1 : 0;
        if (guard_paused) {
          t->miss_count = 0;
          continue;
        }
        if (m->mirrorOf[0] && strcmp(m->mirrorOf, "none") != 0) {
          unlink(mirror_flag_path);
        }
        evacuate_monitor_workspaces(t->name, true);
        t->ghost_disabled = true;
        t->pending_reload_clear = false;
        t->disabled_at_ms = mono_ms();
        t->miss_count = 0;
        t->replug_hits = 0;
        t->dpms_desync_count = 0;
        t->dpms_kick_attempts = 0;
        t->evacuated = false;
        t->disconn_since_ms = 0;
        ghost_marker_save(t->name, t->i2c_bus);
        retry_clamshell_sync(true);
        sync_logind_watch();
        need_steady = true;
      } else if (t->miss_count > 0) {
        need_fast = true;
      }
    } else {
      t->hypr_disabled = true;
      t->dpms_off = false;
      t->dpms_off_sysfs_dark = false;
      t->evacuated = false;
      t->disconn_since_ms = 0;

      if (!t->ghost_disabled) {
        int saved_bus = -1;
        if (ghost_marker_load(t->name, &saved_bus)) {
          t->ghost_disabled = true;
          t->i2c_bus = saved_bus;
          t->disabled_at_ms = 0;
          t->replug_hits = 0;
        }
      }
      if (t->ghost_disabled) {
        need_steady = true;
        if (sysfs_connector_disconnected(t->sys_conn)) {
          t->pending_reload_clear = true;
          need_reload = true;
        } else if (now - t->disabled_at_ms >= 1200) {
          if (t->i2c_bus < 0 && now >= t->next_bind_try_ms) {
            bind_ddc_bus(t, true);
            if (t->i2c_bus < 0) {
              schedule_bind_backoff(t, now);
            }
          }
          if (t->i2c_bus >= 0) {
            int ddc = i2c_read_edid_prefix(t->i2c_bus, NULL);
            if (ddc == 1) {
              t->replug_hits++;
              if (t->replug_hits >= 3) {
                t->pending_reload_clear = true;
                need_reload = true;
              } else {
                need_fast = true;
              }
            } else if (ddc == 0) {
              t->replug_hits = 0;
            }
          }
        }
      }
    }
  }

  for (int i = 0; i < MAX_MONITORS; i++) {
    if (!ext_tracks[i].in_use || seen[i]) continue;
    if (ext_tracks[i].ghost_disabled || ext_tracks[i].pending_reload_clear) {
      ext_tracks[i].pending_reload_clear = true;
      need_reload = true;
      continue;
    }
    memset(&ext_tracks[i], 0, sizeof(ext_tracks[i]));
    ext_tracks[i].i2c_bus = -1;
  }

  if (need_reload) {
    watchdog_reload_pending = true;
  }
  long long cur_now = mono_ms();
  if (watchdog_reload_pending) {
    if (cur_now - watchdog_last_reload_ms >= 2500) {
      if (guard_paused < 0) guard_paused = reload_guard_is_paused() ? 1 : 0;
      if (!guard_paused) {
        watchdog_reload_pending = false;
        bool any_pending = false;
        for (int i = 0; i < MAX_MONITORS; i++) {
          if (!ext_tracks[i].in_use || !ext_tracks[i].pending_reload_clear)
            continue;
          any_pending = true;
          ghost_marker_clear(ext_tracks[i].name);
          if (!seen[i]) {
            memset(&ext_tracks[i], 0, sizeof(ext_tracks[i]));
            ext_tracks[i].i2c_bus = -1;
          } else {
            ext_tracks[i].pending_reload_clear = false;
            ext_tracks[i].ghost_disabled = false;
            ext_tracks[i].has_edid_prefix = false;
            ext_tracks[i].next_bind_try_ms = 0;
            ext_tracks[i].bind_backoff_ms = 0;
            ext_tracks[i].miss_count = 0;
            ext_tracks[i].replug_hits = 0;
            ext_tracks[i].dpms_kick_attempts = 0;
          }
        }
        if (any_pending) {
          hypr_reload_direct();
          long long after_reload = mono_ms();
          watchdog_last_reload_ms = after_reload;
          note_settle_window(after_reload, 2500);
          hotplug_burst_left = 4;
          hotplug_force_hypr_sync = true;
          need_fast = true;
        }
      } else {
        need_steady = true;
      }
    } else {
      need_steady = true;
    }
  }

  long long end_now = mono_ms();
#ifdef __GLIBC__
  malloc_trim(0);
#endif
  if (need_fast) {
    hotplug_next_check_ms = end_now + 110;
  } else if (watchdog_reload_pending) {
    long long target = watchdog_last_reload_ms + 2500;
    hotplug_next_check_ms = (target > end_now) ? target : (end_now + 1500);
  } else if (hotplug_burst_left > 0) {
    hotplug_burst_left--;
    hotplug_next_check_ms = end_now + 150;
  } else if (need_steady) {
    hotplug_next_check_ms = end_now + 1500;
  } else if (need_dpms_poll) {
    hotplug_next_check_ms = end_now + 5000;
  } else {
    hotplug_next_check_ms = 0;
  }
}

static void extract_hypr_mon_name(const char *event, bool is_v2, char *out,
                                  size_t out_sz) {
  out[0] = '\0';
  const char *p = strstr(event, ">>");
  if (!p) return;
  p += 2;
  if (is_v2) {
    const char *c1 = strchr(p, ',');
    if (!c1) return;
    p = c1 + 1;
    const char *c2 = strchr(p, ',');
    size_t len = c2 ? (size_t)(c2 - p) : strlen(p);
    if (len >= out_sz) len = out_sz - 1;
    memcpy(out, p, len);
    out[len] = '\0';
  } else {
    snprintf(out, out_sz, "%s", p);
  }
}

static void handle_hypr_event(const char *event) {
  static long long last_monitor_ms = 0;
  static bool last_is_add = false;
  static char last_mon_name[128] = "";

  bool is_add = false;
  bool is_v2 = false;
  bool is_mon_ev = false;

  if (strncmp(event, "monitoradded>>", 14) == 0) {
    is_mon_ev = true;
    is_add = true;
  } else if (strncmp(event, "monitoraddedv2>>", 16) == 0) {
    is_mon_ev = true;
    is_add = true;
    is_v2 = true;
  } else if (strncmp(event, "monitorremoved>>", 16) == 0) {
    is_mon_ev = true;
    is_add = false;
  } else if (strncmp(event, "monitorremovedv2>>", 18) == 0) {
    is_mon_ev = true;
    is_add = false;
    is_v2 = true;
  }

  if (is_mon_ev) {
    char mon_name[128];
    extract_hypr_mon_name(event, is_v2, mon_name, sizeof(mon_name));
    long long now = mono_ms();
    if (now - last_monitor_ms < 250 && is_add == last_is_add && mon_name[0] &&
        strcmp(mon_name, last_mon_name) == 0) {
      return;
    }
    last_monitor_ms = now;
    last_is_add = is_add;
    snprintf(last_mon_name, sizeof(last_mon_name), "%.127s", mon_name);

    if (is_add) {
      note_settle_window(now, 2500);
    }

    retry_clamshell_sync(true);
    sync_logind_watch();
    recover_modeless();
    schedule_hotplug_burst();
  } else if (strncmp(event, "configreloaded>>", 16) == 0) {
    note_settle_window(mono_ms(), 2000);
    recover_modeless();
    if (logind_watch_recheck) sync_logind_watch();
    schedule_hotplug_burst();
  }
}

int main(void) {
#ifdef __GLIBC__
  mallopt(M_TOP_PAD, 0);
  mallopt(M_TRIM_THRESHOLD, 4096);
#endif
  if (getpgrp() != getpid()) {
    setsid();
  }

  char rdir_fb[128];
  const char *rdir = get_runtime_dir(rdir_fb, sizeof(rdir_fb));

  char sock2_path[320];
  if (!find_hypr_socket_name(".socket2.sock", sock2_path, sizeof(sock2_path))) {
    return 1;
  }

  const char *state_home = getenv("XDG_STATE_HOME");
  if (state_home && state_home[0]) {
    snprintf(mirror_flag_path, sizeof(mirror_flag_path),
             "%s/desktop/toggles/internal-monitor-mirror", state_home);
  } else {
    snprintf(mirror_flag_path, sizeof(mirror_flag_path),
             "%s/.local/state/desktop/toggles/internal-monitor-mirror",
             get_home_dir());
  }

  snprintf(lock_path, sizeof(lock_path), "%s/desktop-monitor-clamshell.lock",
           rdir);
  snprintf(lock_wait_path, sizeof(lock_wait_path), "%s.wait", lock_path);
  snprintf(modeless_lock_path, sizeof(modeless_lock_path),
           "%s/desktop-monitor-modeless.lock", rdir);
  snprintf(clamshell_flag_path, sizeof(clamshell_flag_path),
           "%s/desktop-internal-monitor-clamshell", rdir);

  const char *bs = getenv("DESKTOP_CLAMSHELL_BACKSTOP_SECONDS");
  if (bs && bs[0]) {
    char *end = NULL;
    long v = strtol(bs, &end, 10);
    if (end && *end == '\0' && v > 0 && v < 86400) backstop_seconds = (int)v;
  }

  struct sigaction sa;
  memset(&sa, 0, sizeof(sa));
  sa.sa_handler = on_main_signal;
  sigaction(SIGTERM, &sa, NULL);
  sigaction(SIGINT, &sa, NULL);
  sa.sa_handler = on_sigchld;
  sigaction(SIGCHLD, &sa, NULL);

  int sock = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (sock < 0) return 1;

  struct sockaddr_un addr;
  memset(&addr, 0, sizeof(addr));
  addr.sun_family = AF_UNIX;
  snprintf(addr.sun_path, sizeof(addr.sun_path), "%.107s", sock2_path);

  if (connect(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
    close(sock);
    return 1;
  }
  g_hypr_sock = sock;

  int uevent_fd = drm_open_uevent_socket();
  g_uevent_fd = uevent_fd;

  retry_clamshell_sync(true);
  sync_logind_watch();
  recover_modeless();
  check_external_hotplug();

  char rbuf[4096];
  size_t rlen = 0;

  while (running) {
    reap_children();

    long long now_m = mono_ms();
    int timeout_ms = -1;

    if (logind_watch_recheck) {
      long long rem = logind_recheck_at_ms - now_m;
      if (rem <= 0) {
        logind_recheck_at_ms = now_m + (long long)backstop_seconds * 1000LL;
        sync_logind_watch();
        continue;
      }
      if (rem > INT_MAX) rem = INT_MAX;
      timeout_ms = (int)rem;
    }

    if (g_logind.active) {
      if (g_logind.fd >= 0) {
        long long rem = g_logind.next_sync_ms - now_m;
        if (rem <= 0) {
          spawn_sync_clamshell_once();
          g_logind.next_sync_ms = now_m + (long long)backstop_seconds * 1000LL;
          rem = (long long)backstop_seconds * 1000LL;
        }
        if (rem > INT_MAX) rem = INT_MAX;
        if (timeout_ms < 0 || (int)rem < timeout_ms) timeout_ms = (int)rem;
      } else {
        long long rem = g_logind.retry_at_ms - now_m;
        if (rem <= 0) {
          logind_try_connect();
          continue;
        }
        if (rem > INT_MAX) rem = INT_MAX;
        if (timeout_ms < 0 || (int)rem < timeout_ms) timeout_ms = (int)rem;
      }
    }

    if (hotplug_next_check_ms > 0) {
      long long rem = hotplug_next_check_ms - now_m;
      if (rem <= 0) {
        check_external_hotplug();
        continue;
      }
      if (rem > INT_MAX) rem = INT_MAX;
      if (timeout_ms < 0 || (int)rem < timeout_ms) timeout_ms = (int)rem;
    }

    struct pollfd pfs[3];
    nfds_t nfds = 0;
    int hypr_idx = (int)nfds;
    pfs[nfds].fd = sock;
    pfs[nfds].events = POLLIN;
    pfs[nfds].revents = 0;
    nfds++;

    int uevent_idx = -1;
    if (uevent_fd >= 0) {
      uevent_idx = (int)nfds;
      pfs[nfds].fd = uevent_fd;
      pfs[nfds].events = POLLIN;
      pfs[nfds].revents = 0;
      nfds++;
    }

    int dbus_idx = -1;
    if (g_logind.active && g_logind.fd >= 0) {
      dbus_idx = (int)nfds;
      pfs[nfds].fd = g_logind.fd;
      pfs[nfds].events = POLLIN;
      pfs[nfds].revents = 0;
      nfds++;
    }

    int pr = poll(pfs, nfds, timeout_ms);
    if (pr < 0) {
      if (errno == EINTR) continue;
      break;
    }
    if (pr == 0) {
      long long wake_m = mono_ms();
      if (logind_watch_recheck && wake_m >= logind_recheck_at_ms) {
        logind_recheck_at_ms = wake_m + (long long)backstop_seconds * 1000LL;
        sync_logind_watch();
      }
      if (g_logind.active) {
        if (g_logind.fd >= 0 && wake_m >= g_logind.next_sync_ms) {
          spawn_sync_clamshell_once();
          g_logind.next_sync_ms = wake_m + (long long)backstop_seconds * 1000LL;
        } else if (g_logind.fd < 0 && wake_m >= g_logind.retry_at_ms) {
          logind_try_connect();
        }
      }
      if (hotplug_next_check_ms > 0 && wake_m >= hotplug_next_check_ms) {
        check_external_hotplug();
      }
      continue;
    }

    if (uevent_idx >= 0 &&
        (pfs[uevent_idx].revents & (POLLIN | POLLERR | POLLHUP))) {
      if (drm_drain_uevents(uevent_fd)) {
        schedule_hotplug_burst();
      }
    }

    if (dbus_idx >= 0 &&
        (pfs[dbus_idx].revents & (POLLIN | POLLERR | POLLHUP))) {
      logind_on_readable();
    }

    if (pfs[hypr_idx].revents & (POLLIN | POLLHUP | POLLERR)) {
      ssize_t n = read(sock, rbuf + rlen, sizeof(rbuf) - 1 - rlen);
      if (n <= 0) {
        if (n < 0 && errno == EINTR) continue;
        break;
      }
      rlen += (size_t)n;
      rbuf[rlen] = '\0';

      char *line_start = rbuf;
      char *nl;
      while ((nl = strchr(line_start, '\n')) != NULL) {
        *nl = '\0';
        handle_hypr_event(line_start);
        line_start = nl + 1;
      }
      rlen = strlen(line_start);
      if (rlen > 0 && line_start != rbuf) memmove(rbuf, line_start, rlen);
      if (rlen >= sizeof(rbuf) - 1) rlen = 0;
    }
  }

  stop_logind_watch();
  close_daemon_fds();
  signal(SIGTERM, SIG_IGN);
  signal(SIGINT, SIG_IGN);
  if (getpgrp() == getpid()) {
    kill(-getpid(), SIGTERM);
  }
  while (waitpid(-1, NULL, 0) > 0 || errno == EINTR) {
  }
  return 0;
}
