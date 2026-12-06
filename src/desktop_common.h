#ifndef DESKTOP_COMMON_H
#define DESKTOP_COMMON_H

#define _GNU_SOURCE

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

static inline const char *get_home(void) {
  const char *h = getenv("HOME");
  return (h && h[0]) ? h : "/";
}

static inline void get_runtime_dir(char *out, size_t out_sz) {
  const char *r = getenv("XDG_RUNTIME_DIR");
  if (r && r[0]) {
    snprintf(out, out_sz, "%s", r);
  } else {
    snprintf(out, out_sz, "/run/user/%u", (unsigned)getuid());
  }
}

static inline bool path_join(char *out, size_t out_sz, const char *base,
                             const char *rel) {
  if (!out || out_sz == 0 || !base || !rel) return false;
  size_t bl = strlen(base);
  size_t rl = strlen(rel);
  bool need_slash = (bl > 0 && base[bl - 1] != '/' && rel[0] != '/');
  size_t total = bl + (need_slash ? 1 : 0) + rl;
  if (total + 1 > out_sz) {
    out[0] = '\0';
    return false;
  }
  memcpy(out, base, bl);
  size_t pos = bl;
  if (need_slash) out[pos++] = '/';
  memcpy(out + pos, rel, rl + 1);
  return true;
}

static inline void get_state_home(char *out, size_t out_sz) {
  const char *s = getenv("XDG_STATE_HOME");
  if (s && s[0]) {
    snprintf(out, out_sz, "%s", s);
  } else {
    snprintf(out, out_sz, "%s/.local/state", get_home());
  }
}

static inline void get_config_home(char *out, size_t out_sz) {
  const char *c = getenv("XDG_CONFIG_HOME");
  if (c && c[0]) {
    snprintf(out, out_sz, "%s", c);
  } else {
    snprintf(out, out_sz, "%s/.config", get_home());
  }
}

static inline long long mono_ms(void) {
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) {
    return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
  }
  return (long long)time(NULL) * 1000LL;
}

static inline long long boottime_ms(void) {
  struct timespec ts;
#ifdef CLOCK_BOOTTIME
  if (clock_gettime(CLOCK_BOOTTIME, &ts) == 0) {
    return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
  }
#endif
  return mono_ms();
}

static inline void sleep_ms(int ms) {
  if (ms <= 0) return;
  struct timespec ts;
  ts.tv_sec = ms / 1000;
  ts.tv_nsec = (long)(ms % 1000) * 1000000L;
  while (nanosleep(&ts, &ts) < 0 && errno == EINTR) {
  }
}

static inline bool file_exists_regular(const char *path) {
  struct stat st;
  return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static inline bool dir_exists(const char *path) {
  struct stat st;
  return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static inline int mkdir_p(const char *dir) {
  char tmp[PATH_MAX];
  size_t len = strlen(dir);
  if (len == 0 || len >= sizeof(tmp)) return -1;
  memcpy(tmp, dir, len + 1);
  while (len > 1 && tmp[len - 1] == '/') tmp[--len] = '\0';

  for (char *p = tmp + 1; *p; p++) {
    if (*p == '/') {
      *p = '\0';
      if (mkdir(tmp, 0755) < 0 && errno != EEXIST) return -1;
      *p = '/';
    }
  }
  if (mkdir(tmp, 0755) < 0 && errno != EEXIST) return -1;
  return 0;
}

static inline bool read_small_file(const char *path, char *out, size_t out_sz) {
  if (!out || out_sz == 0) return false;
  out[0] = '\0';
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) return false;
  ssize_t n = read(fd, out, out_sz - 1);
  close(fd);
  if (n < 0) {
    out[0] = '\0';
    return false;
  }
  out[n] = '\0';
  while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == '\r' ||
                   out[n - 1] == ' ' || out[n - 1] == '\t')) {
    out[--n] = '\0';
  }
  return true;
}

static inline bool read_sysfs_ll(const char *path, long long *out) {
  char buf[64];
  if (!read_small_file(path, buf, sizeof(buf)) || !buf[0]) return false;
  char *end = NULL;
  errno = 0;
  long long v = strtoll(buf, &end, 10);
  if (errno != 0 || end == buf || *end != '\0') return false;
  *out = v;
  return true;
}

static inline bool is_internal_connector(const char *name) {
  if (!name) return false;
  return strncmp(name, "eDP-", 4) == 0 || strncmp(name, "LVDS-", 5) == 0 ||
         strncmp(name, "DSI-", 4) == 0;
}

static inline bool cmd_in_path(const char *cmd) {
  if (!cmd || !cmd[0]) return false;
  if (strchr(cmd, '/')) return access(cmd, X_OK) == 0;
  const char *path = getenv("PATH");
  if (!path || !path[0]) path = "/usr/local/bin:/usr/bin:/bin";
  const char *p = path;
  while (*p) {
    const char *colon = strchr(p, ':');
    size_t len = colon ? (size_t)(colon - p) : strlen(p);
    char full[PATH_MAX];
    if (len == 0) {
      snprintf(full, sizeof(full), "./%s", cmd);
    } else if (len + 1 + strlen(cmd) + 1 < sizeof(full)) {
      memcpy(full, p, len);
      full[len] = '/';
      strcpy(full + len + 1, cmd);
    } else {
      full[0] = '\0';
    }
    if (full[0] && access(full, X_OK) == 0) return true;
    if (!colon) break;
    p = colon + 1;
  }
  return false;
}

/* ---------- Growable string buffer ---------- */

typedef struct {
  char *data;
  size_t len;
  size_t cap;
} StrBuf;

static inline void sb_init(StrBuf *sb) {
  sb->data = NULL;
  sb->len = 0;
  sb->cap = 0;
}

static inline void sb_free(StrBuf *sb) {
  free(sb->data);
  sb->data = NULL;
  sb->len = 0;
  sb->cap = 0;
}

static inline bool sb_reserve(StrBuf *sb, size_t extra) {
  size_t need = sb->len + extra + 1;
  if (need <= sb->cap) return true;
  size_t ncap = sb->cap ? sb->cap * 2 : 256;
  while (ncap < need) ncap *= 2;
  char *p = (char *)realloc(sb->data, ncap);
  if (!p) return false;
  sb->data = p;
  sb->cap = ncap;
  return true;
}

static inline bool sb_append_n(StrBuf *sb, const char *s, size_t n) {
  if (!sb_reserve(sb, n)) return false;
  if (n > 0) memcpy(sb->data + sb->len, s, n);
  sb->len += n;
  sb->data[sb->len] = '\0';
  return true;
}

static inline bool sb_append(StrBuf *sb, const char *s) {
  return sb_append_n(sb, s, strlen(s));
}

static inline bool sb_append_ch(StrBuf *sb, char c) {
  return sb_append_n(sb, &c, 1);
}

static inline bool sb_append_json_str(StrBuf *sb, const char *s) {
  if (!sb_append_ch(sb, '"')) return false;
  if (s) {
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
      unsigned char c = *p;
      if (c == '"' || c == '\\') {
        char esc[2] = {'\\', (char)c};
        if (!sb_append_n(sb, esc, 2)) return false;
      } else if (c == '\b') {
        if (!sb_append_n(sb, "\\b", 2)) return false;
      } else if (c == '\f') {
        if (!sb_append_n(sb, "\\f", 2)) return false;
      } else if (c == '\n') {
        if (!sb_append_n(sb, "\\n", 2)) return false;
      } else if (c == '\r') {
        if (!sb_append_n(sb, "\\r", 2)) return false;
      } else if (c == '\t') {
        if (!sb_append_n(sb, "\\t", 2)) return false;
      } else if (c < 0x20) {
        char u[8];
        snprintf(u, sizeof(u), "\\u%04x", c);
        if (!sb_append(sb, u)) return false;
      } else {
        if (!sb_append_ch(sb, (char)c)) return false;
      }
    }
  }
  return sb_append_ch(sb, '"');
}

/* ---------- Subprocess execution ---------- */

static inline int run_cmd_alloc(char *const argv[], int timeout_ms,
                                bool stderr_to_null, char **out_buf) {
  if (out_buf) *out_buf = NULL;
  int pfd[2] = {-1, -1};
  if (out_buf) {
    if (pipe2(pfd, O_CLOEXEC) < 0) return -1;
  }

  pid_t pid = fork();
  if (pid < 0) {
    if (pfd[0] >= 0) close(pfd[0]);
    if (pfd[1] >= 0) close(pfd[1]);
    return -1;
  }

  if (pid == 0) {
    int devnull = open("/dev/null", O_RDWR);
    if (devnull >= 0) {
      dup2(devnull, STDIN_FILENO);
      if (out_buf) {
        dup2(pfd[1], STDOUT_FILENO);
      } else {
        dup2(devnull, STDOUT_FILENO);
      }
      if (stderr_to_null) dup2(devnull, STDERR_FILENO);
      if (devnull > STDERR_FILENO) close(devnull);
    } else if (out_buf) {
      dup2(pfd[1], STDOUT_FILENO);
    }
    if (pfd[0] >= 0) close(pfd[0]);
    if (pfd[1] >= 0) close(pfd[1]);
    execvp(argv[0], argv);
    _exit(127);
  }

  if (pfd[1] >= 0) close(pfd[1]);

  StrBuf sb;
  sb_init(&sb);
  bool timed_out = false;
  long long deadline = (timeout_ms > 0) ? (mono_ms() + timeout_ms) : 0;

  if (pfd[0] >= 0) {
    int flags = fcntl(pfd[0], F_GETFL, 0);
    if (flags >= 0) fcntl(pfd[0], F_SETFL, flags | O_NONBLOCK);

    char chunk[2048];
    bool eof = false;
    while (!eof) {
      int wait_ms = -1;
      if (deadline > 0) {
        long long rem = deadline - mono_ms();
        if (rem <= 0) {
          timed_out = true;
          break;
        }
        wait_ms = (rem > INT_MAX) ? INT_MAX : (int)rem;
      }
      struct pollfd pf = {.fd = pfd[0], .events = POLLIN, .revents = 0};
      int pr = poll(&pf, 1, wait_ms);
      if (pr < 0) {
        if (errno == EINTR) continue;
        break;
      }
      if (pr == 0) {
        timed_out = true;
        break;
      }
      for (;;) {
        ssize_t n = read(pfd[0], chunk, sizeof(chunk));
        if (n > 0) {
          sb_append_n(&sb, chunk, (size_t)n);
        } else if (n == 0) {
          eof = true;
          break;
        } else {
          if (errno == EINTR) continue;
          if (errno == EAGAIN || errno == EWOULDBLOCK) break;
          eof = true;
          break;
        }
      }
    }
    close(pfd[0]);
  }

  int status = 0;
  bool reaped = false;
  if (!timed_out && deadline > 0) {
    while (true) {
      pid_t w = waitpid(pid, &status, WNOHANG);
      if (w == pid) {
        reaped = true;
        break;
      }
      if (w < 0) {
        if (errno == EINTR) continue;
        reaped = true;
        break;
      }
      long long rem = deadline - mono_ms();
      if (rem <= 0) {
        timed_out = true;
        break;
      }
      sleep_ms(rem < 10 ? (int)rem : 10);
    }
  } else if (!timed_out) {
    while (true) {
      pid_t w = waitpid(pid, &status, 0);
      if (w == pid || (w < 0 && errno != EINTR)) {
        reaped = true;
        break;
      }
    }
  }

  if (!reaped) {
    kill(pid, SIGTERM);
    long long kill_at = mono_ms() + 150;
    while (true) {
      pid_t w = waitpid(pid, &status, WNOHANG);
      if (w == pid || (w < 0 && errno != EINTR)) {
        reaped = true;
        break;
      }
      if (mono_ms() >= kill_at) {
        kill(pid, SIGKILL);
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
        }
        break;
      }
      sleep_ms(10);
    }
  }

  if (out_buf) {
    if (!sb.data) {
      *out_buf = strdup("");
    } else {
      while (sb.len > 0 &&
             (sb.data[sb.len - 1] == '\n' || sb.data[sb.len - 1] == '\r')) {
        sb.data[--sb.len] = '\0';
      }
      *out_buf = sb.data;
    }
  } else {
    sb_free(&sb);
  }

  if (timed_out) return 124;
  if (WIFEXITED(status)) return WEXITSTATUS(status);
  if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
  return 1;
}

static inline int run_cmd_capture(char *const argv[], int timeout_ms, char *out,
                                  size_t out_sz) {
  char *buf = NULL;
  int rc = run_cmd_alloc(argv, timeout_ms, true, out ? &buf : NULL);
  if (out && out_sz > 0) {
    if (buf) {
      snprintf(out, out_sz, "%s", buf);
    } else {
      out[0] = '\0';
    }
  }
  free(buf);
  return rc;
}

/* Double-fork detached spawn so callers never block or leave zombies. */
static inline void spawn_detached(char *const argv[]) {
  pid_t p1 = fork();
  if (p1 < 0) return;
  if (p1 == 0) {
    setsid();
    pid_t p2 = fork();
    if (p2 == 0) {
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
    _exit(0);
  }
  while (waitpid(p1, NULL, 0) < 0 && errno == EINTR) {
  }
}

static inline char *read_file_alloc(const char *path, size_t *len_out) {
  if (len_out) *len_out = 0;
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) return NULL;
  StrBuf sb;
  sb_init(&sb);
  char buf[4096];
  for (;;) {
    ssize_t r = read(fd, buf, sizeof(buf));
    if (r > 0) {
      if (!sb_append_n(&sb, buf, (size_t)r)) {
        sb_free(&sb);
        close(fd);
        return NULL;
      }
    } else if (r == 0) {
      break;
    } else {
      if (errno == EINTR) continue;
      sb_free(&sb);
      close(fd);
      return NULL;
    }
  }
  close(fd);
  if (!sb.data) {
    sb.data = strdup("");
    sb.len = 0;
  }
  if (len_out) *len_out = sb.len;
  return sb.data;
}

static inline pid_t proc_find_exact(const char *comm_name) {
  if (!comm_name || !comm_name[0]) return 0;
  DIR *d = opendir("/proc");
  if (!d) return 0;
  pid_t self = getpid();
  pid_t best = 0;
  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (!isdigit((unsigned char)ent->d_name[0])) continue;
    pid_t pid = (pid_t)strtol(ent->d_name, NULL, 10);
    if (pid <= 0 || pid == self) continue;
    char p[64], comm[64];
    snprintf(p, sizeof(p), "/proc/%ld/comm", (long)pid);
    if (read_small_file(p, comm, sizeof(comm)) && strcmp(comm, comm_name) == 0) {
      if (pid > best) best = pid;
    }
  }
  closedir(d);
  return best;
}

static inline bool proc_kill_exact(const char *comm_name, int sig) {
  if (!comm_name || !comm_name[0]) return false;
  DIR *d = opendir("/proc");
  if (!d) return false;
  pid_t self = getpid();
  bool killed = false;
  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (!isdigit((unsigned char)ent->d_name[0])) continue;
    pid_t pid = (pid_t)strtol(ent->d_name, NULL, 10);
    if (pid <= 0 || pid == self) continue;
    char p[64], comm[64];
    snprintf(p, sizeof(p), "/proc/%ld/comm", (long)pid);
    if (read_small_file(p, comm, sizeof(comm)) && strcmp(comm, comm_name) == 0) {
      if (kill(pid, sig) == 0) killed = true;
    }
  }
  closedir(d);
  return killed;
}

static inline int run_cmd_stdin_alloc(char *const argv[], const char *in_data,
                                      size_t in_len, int timeout_ms,
                                      bool stderr_to_null, char **out_buf) {
  if (out_buf) *out_buf = NULL;
  int in_pipe[2] = {-1, -1};
  int out_pipe[2] = {-1, -1};
  if (in_data && pipe2(in_pipe, O_CLOEXEC) < 0) return -1;
  if (out_buf && pipe2(out_pipe, O_CLOEXEC) < 0) {
    if (in_pipe[0] >= 0) close(in_pipe[0]);
    if (in_pipe[1] >= 0) close(in_pipe[1]);
    return -1;
  }

  pid_t pid = fork();
  if (pid < 0) {
    if (in_pipe[0] >= 0) close(in_pipe[0]);
    if (in_pipe[1] >= 0) close(in_pipe[1]);
    if (out_pipe[0] >= 0) close(out_pipe[0]);
    if (out_pipe[1] >= 0) close(out_pipe[1]);
    return -1;
  }

  if (pid == 0) {
    int devnull = open("/dev/null", O_RDWR);
    if (in_data) {
      dup2(in_pipe[0], STDIN_FILENO);
    } else if (devnull >= 0) {
      dup2(devnull, STDIN_FILENO);
    }
    if (out_buf) {
      dup2(out_pipe[1], STDOUT_FILENO);
    } else if (devnull >= 0) {
      dup2(devnull, STDOUT_FILENO);
    }
    if (stderr_to_null && devnull >= 0) dup2(devnull, STDERR_FILENO);
    if (devnull > STDERR_FILENO) close(devnull);
    if (in_pipe[0] >= 0) close(in_pipe[0]);
    if (in_pipe[1] >= 0) close(in_pipe[1]);
    if (out_pipe[0] >= 0) close(out_pipe[0]);
    if (out_pipe[1] >= 0) close(out_pipe[1]);
    execvp(argv[0], argv);
    _exit(127);
  }

  if (in_pipe[0] >= 0) close(in_pipe[0]);
  if (out_pipe[1] >= 0) close(out_pipe[1]);

  if (in_pipe[1] >= 0) {
    int fl = fcntl(in_pipe[1], F_GETFL, 0);
    if (fl >= 0) fcntl(in_pipe[1], F_SETFL, fl | O_NONBLOCK);
  }
  if (out_pipe[0] >= 0) {
    int fl = fcntl(out_pipe[0], F_GETFL, 0);
    if (fl >= 0) fcntl(out_pipe[0], F_SETFL, fl | O_NONBLOCK);
  }

  StrBuf sb;
  sb_init(&sb);
  size_t written = 0;
  bool in_open = (in_pipe[1] >= 0);
  bool out_open = (out_pipe[0] >= 0);
  if (in_open && in_len == 0) {
    close(in_pipe[1]);
    in_pipe[1] = -1;
    in_open = false;
  }

  bool timed_out = false;
  long long deadline = (timeout_ms > 0) ? (mono_ms() + timeout_ms) : 0;

  while (in_open || out_open) {
    struct pollfd pfs[2];
    nfds_t nfds = 0;
    int in_idx = -1, out_idx = -1;
    if (in_open) {
      in_idx = (int)nfds;
      pfs[nfds].fd = in_pipe[1];
      pfs[nfds].events = POLLOUT;
      pfs[nfds].revents = 0;
      nfds++;
    }
    if (out_open) {
      out_idx = (int)nfds;
      pfs[nfds].fd = out_pipe[0];
      pfs[nfds].events = POLLIN;
      pfs[nfds].revents = 0;
      nfds++;
    }

    int wait_ms = -1;
    if (deadline > 0) {
      long long rem = deadline - mono_ms();
      if (rem <= 0) {
        timed_out = true;
        break;
      }
      wait_ms = (rem > INT_MAX) ? INT_MAX : (int)rem;
    }

    int pr = poll(pfs, nfds, wait_ms);
    if (pr < 0) {
      if (errno == EINTR) continue;
      break;
    }
    if (pr == 0) {
      timed_out = true;
      break;
    }

    if (in_idx >= 0 && (pfs[in_idx].revents & (POLLOUT | POLLERR | POLLHUP))) {
      ssize_t w = write(in_pipe[1], in_data + written, in_len - written);
      if (w > 0) {
        written += (size_t)w;
        if (written >= in_len) {
          close(in_pipe[1]);
          in_pipe[1] = -1;
          in_open = false;
        }
      } else if (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
        /* retry */
      } else {
        close(in_pipe[1]);
        in_pipe[1] = -1;
        in_open = false;
      }
    }

    if (out_idx >= 0 && (pfs[out_idx].revents & (POLLIN | POLLERR | POLLHUP))) {
      char chunk[2048];
      for (;;) {
        ssize_t r = read(out_pipe[0], chunk, sizeof(chunk));
        if (r > 0) {
          sb_append_n(&sb, chunk, (size_t)r);
        } else if (r == 0) {
          close(out_pipe[0]);
          out_pipe[0] = -1;
          out_open = false;
          break;
        } else {
          if (errno == EINTR) continue;
          if (errno == EAGAIN || errno == EWOULDBLOCK) break;
          close(out_pipe[0]);
          out_pipe[0] = -1;
          out_open = false;
          break;
        }
      }
    }
  }

  if (in_pipe[1] >= 0) close(in_pipe[1]);
  if (out_pipe[0] >= 0) close(out_pipe[0]);

  int status = 0;
  bool reaped = false;
  if (!timed_out && deadline > 0) {
    while (true) {
      pid_t w = waitpid(pid, &status, WNOHANG);
      if (w == pid || (w < 0 && errno != EINTR)) {
        reaped = true;
        break;
      }
      long long rem = deadline - mono_ms();
      if (rem <= 0) {
        timed_out = true;
        break;
      }
      sleep_ms(rem < 10 ? (int)rem : 10);
    }
  } else if (!timed_out) {
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    reaped = true;
  }

  if (!reaped) {
    kill(pid, SIGTERM);
    long long kill_at = mono_ms() + 150;
    while (true) {
      pid_t w = waitpid(pid, &status, WNOHANG);
      if (w == pid || (w < 0 && errno != EINTR)) break;
      if (mono_ms() >= kill_at) {
        kill(pid, SIGKILL);
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
        }
        break;
      }
      sleep_ms(10);
    }
  }

  if (out_buf) {
    if (!sb.data) {
      *out_buf = strdup("");
    } else {
      while (sb.len > 0 &&
             (sb.data[sb.len - 1] == '\n' || sb.data[sb.len - 1] == '\r')) {
        sb.data[--sb.len] = '\0';
      }
      *out_buf = sb.data;
    }
  } else {
    sb_free(&sb);
  }

  if (timed_out) return 124;
  if (WIFEXITED(status)) return WEXITSTATUS(status);
  if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
  return 1;
}

/* ---------- Hyprland UNIX socket IPC ---------- */

static inline bool hypr_socket_path(char *out, size_t out_sz) {
  const char *sig = getenv("HYPRLAND_INSTANCE_SIGNATURE");
  if (!sig || !sig[0]) return false;
  char rdir[PATH_MAX];
  get_runtime_dir(rdir, sizeof(rdir));
  int n = snprintf(out, out_sz, "%s/hypr/%s/.socket.sock", rdir, sig);
  return n > 0 && (size_t)n < out_sz;
}

static inline char *hypr_ipc_query(const char *cmd) {
  char sock_path[PATH_MAX];
  if (!hypr_socket_path(sock_path, sizeof(sock_path))) return NULL;

  int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return NULL;

  struct sockaddr_un addr;
  memset(&addr, 0, sizeof(addr));
  addr.sun_family = AF_UNIX;
  if (strlen(sock_path) >= sizeof(addr.sun_path)) {
    close(fd);
    return NULL;
  }
  strcpy(addr.sun_path, sock_path);

  if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
    close(fd);
    return NULL;
  }

  size_t clen = strlen(cmd);
  size_t off = 0;
  while (off < clen) {
    ssize_t w = write(fd, cmd + off, clen - off);
    if (w < 0) {
      if (errno == EINTR) continue;
      close(fd);
      return NULL;
    }
    off += (size_t)w;
  }

  StrBuf sb;
  sb_init(&sb);
  long long deadline = mono_ms() + 3000;
  char buf[8192];
  for (;;) {
    long long rem = deadline - mono_ms();
    if (rem <= 0) break;
    struct pollfd pf = {.fd = fd, .events = POLLIN, .revents = 0};
    int pr = poll(&pf, 1, (int)rem);
    if (pr < 0) {
      if (errno == EINTR) continue;
      break;
    }
    if (pr == 0) break;
    ssize_t r = read(fd, buf, sizeof(buf));
    if (r > 0) {
      if (!sb_append_n(&sb, buf, (size_t)r)) {
        sb_free(&sb);
        close(fd);
        return NULL;
      }
    } else if (r == 0) {
      break;
    } else {
      if (errno == EINTR) continue;
      break;
    }
  }
  close(fd);
  if (!sb.data) return strdup("");
  return sb.data;
}

static inline bool hypr_dispatch_try(const char *lua_cmd, const char *raw_cmd) {
  char full[1024];
  if (lua_cmd && lua_cmd[0]) {
    snprintf(full, sizeof(full), "dispatch %s", lua_cmd);
    char *resp = hypr_ipc_query(full);
    if (resp) {
      bool ok = (strncmp(resp, "ok", 2) == 0);
      free(resp);
      if (ok) return true;
    }
  }
  if (raw_cmd && raw_cmd[0]) {
    snprintf(full, sizeof(full), "dispatch %s", raw_cmd);
    char *resp = hypr_ipc_query(full);
    if (resp) {
      bool ok = (strncmp(resp, "ok", 2) == 0);
      free(resp);
      return ok;
    }
  }
  return false;
}

/* Send a [[BATCH]] command over Hyprland socket. Returns:
 * 0 = all expected_count lines were "ok"
 * 1 = zero lines were "ok" (safe to try fallback)
 * 2 = partial failure */
static inline int hypr_batch_query(const char *joined_cmds, int expected_count) {
  if (!joined_cmds || !joined_cmds[0] || expected_count <= 0) return 0;
  size_t len = strlen(joined_cmds) + 16;
  char *req = (char *)malloc(len);
  if (!req) return 1;
  snprintf(req, len, "[[BATCH]]%s", joined_cmds);
  char *resp = hypr_ipc_query(req);
  free(req);
  if (!resp) return 1;

  int total = 0, ok_count = 0;
  char *sp = NULL;
  for (char *line = strtok_r(resp, "\n", &sp); line;
       line = strtok_r(NULL, "\n", &sp)) {
    size_t l = strlen(line);
    while (l > 0 && line[l - 1] == '\r') line[--l] = '\0';
    if (l == 0) continue;
    total++;
    if (strcmp(line, "ok") == 0) ok_count++;
  }
  free(resp);
  if (total == expected_count && ok_count == expected_count) return 0;
  if (ok_count == 0) return 1;
  return 2;
}

/* ---------- Quickshell IPC helper ---------- */

static inline void qs_ipc_call_detached(int argc, const char *const args[]) {
  if (!cmd_in_path("qs") || argc <= 0 || argc > 16) return;
  char *argv[24];
  int k = 0;
  argv[k++] = "qs";
  argv[k++] = "ipc";
  argv[k++] = "call";
  for (int i = 0; i < argc; i++) argv[k++] = (char *)args[i];
  argv[k] = NULL;
  spawn_detached(argv);
}

static inline int qs_ipc_call(int timeout_ms, char *out, size_t out_sz,
                              int argc, const char *const args[]) {
  if (!cmd_in_path("qs") || argc <= 0 || argc > 16) return 127;
  char *argv[24];
  int k = 0;
  argv[k++] = "qs";
  argv[k++] = "ipc";
  argv[k++] = "call";
  for (int i = 0; i < argc; i++) argv[k++] = (char *)args[i];
  argv[k] = NULL;
  return run_cmd_capture(argv, timeout_ms, out, out_sz);
}

/* ---------- Lightweight JSON scanner ---------- */

static inline const char *json_skip_ws(const char *p) {
  while (p && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) p++;
  return p;
}

static inline const char *json_skip_string(const char *p) {
  if (!p || *p != '"') return p;
  p++;
  while (*p) {
    if (*p == '\\') {
      p++;
      if (*p) p++;
    } else if (*p == '"') {
      return p + 1;
    } else {
      p++;
    }
  }
  return p;
}

static inline const char *json_skip_value(const char *p) {
  p = json_skip_ws(p);
  if (!p || !*p) return p;
  if (*p == '"') return json_skip_string(p);
  if (*p == '{' || *p == '[') {
    char open_ch = *p;
    char close_ch = (open_ch == '{') ? '}' : ']';
    int depth = 1;
    p++;
    while (*p && depth > 0) {
      if (*p == '"') {
        p = json_skip_string(p);
        continue;
      }
      if (*p == open_ch) depth++;
      else if (*p == close_ch) depth--;
      p++;
    }
    return p;
  }
  while (*p && *p != ',' && *p != '}' && *p != ']' && *p != ' ' &&
         *p != '\t' && *p != '\n' && *p != '\r') {
    p++;
  }
  return p;
}

static inline int json_hex_val(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

static inline bool json_decode_string(const char *p, char *out, size_t out_sz) {
  if (!p || !out || out_sz == 0) return false;
  p = json_skip_ws(p);
  if (*p != '"') return false;
  p++;
  size_t w = 0;
  while (*p && *p != '"') {
    if (*p == '\\') {
      p++;
      if (!*p) break;
      char c = *p++;
      char rep = 0;
      if (c == '"' || c == '\\' || c == '/') rep = c;
      else if (c == 'b') rep = '\b';
      else if (c == 'f') rep = '\f';
      else if (c == 'n') rep = '\n';
      else if (c == 'r') rep = '\r';
      else if (c == 't') rep = '\t';
      else if (c == 'u' && p[0] && p[1] && p[2] && p[3]) {
        int h0 = json_hex_val(p[0]), h1 = json_hex_val(p[1]),
            h2 = json_hex_val(p[2]), h3 = json_hex_val(p[3]);
        if (h0 >= 0 && h1 >= 0 && h2 >= 0 && h3 >= 0) {
          unsigned cp = (unsigned)((h0 << 12) | (h1 << 8) | (h2 << 4) | h3);
          p += 4;
          if (cp < 0x80) {
            if (w + 1 < out_sz) out[w++] = (char)cp;
          } else if (cp < 0x800) {
            if (w + 2 < out_sz) {
              out[w++] = (char)(0xC0 | (cp >> 6));
              out[w++] = (char)(0x80 | (cp & 0x3F));
            }
          } else {
            if (w + 3 < out_sz) {
              out[w++] = (char)(0xE0 | (cp >> 12));
              out[w++] = (char)(0x80 | ((cp >> 6) & 0x3F));
              out[w++] = (char)(0x80 | (cp & 0x3F));
            }
          }
          continue;
        }
      } else {
        rep = c;
      }
      if (w + 1 < out_sz) out[w++] = rep;
    } else {
      if (w + 1 < out_sz) out[w++] = *p;
      p++;
    }
  }
  out[w] = '\0';
  return *p == '"';
}

/* Dynamically allocate and decode a JSON string of arbitrary length (supports
 * embedded NUL via *out_len). Returns NULL on error. */
static inline char *json_decode_string_alloc(const char *p, size_t *out_len) {
  if (out_len) *out_len = 0;
  if (!p) return NULL;
  p = json_skip_ws(p);
  if (*p != '"') return NULL;
  p++;
  StrBuf sb;
  sb_init(&sb);
  while (*p && *p != '"') {
    if (*p == '\\') {
      p++;
      if (!*p) break;
      char c = *p++;
      if (c == '"' || c == '\\' || c == '/') {
        if (!sb_append_ch(&sb, c)) goto fail;
      } else if (c == 'b') {
        if (!sb_append_ch(&sb, '\b')) goto fail;
      } else if (c == 'f') {
        if (!sb_append_ch(&sb, '\f')) goto fail;
      } else if (c == 'n') {
        if (!sb_append_ch(&sb, '\n')) goto fail;
      } else if (c == 'r') {
        if (!sb_append_ch(&sb, '\r')) goto fail;
      } else if (c == 't') {
        if (!sb_append_ch(&sb, '\t')) goto fail;
      } else if (c == 'u' && p[0] && p[1] && p[2] && p[3]) {
        int h0 = json_hex_val(p[0]), h1 = json_hex_val(p[1]),
            h2 = json_hex_val(p[2]), h3 = json_hex_val(p[3]);
        if (h0 >= 0 && h1 >= 0 && h2 >= 0 && h3 >= 0) {
          unsigned cp = (unsigned)((h0 << 12) | (h1 << 8) | (h2 << 4) | h3);
          p += 4;
          /* Handle UTF-16 surrogate pairs */
          if (cp >= 0xD800 && cp <= 0xDBFF && p[0] == '\\' && p[1] == 'u' &&
              p[2] && p[3] && p[4] && p[5]) {
            int l0 = json_hex_val(p[2]), l1 = json_hex_val(p[3]),
                l2 = json_hex_val(p[4]), l3 = json_hex_val(p[5]);
            if (l0 >= 0 && l1 >= 0 && l2 >= 0 && l3 >= 0) {
              unsigned low = (unsigned)((l0 << 12) | (l1 << 8) | (l2 << 4) | l3);
              if (low >= 0xDC00 && low <= 0xDFFF) {
                cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                p += 6;
              }
            }
          }
          char utf8[4];
          size_t ulen = 0;
          if (cp < 0x80) {
            utf8[0] = (char)cp;
            ulen = 1;
          } else if (cp < 0x800) {
            utf8[0] = (char)(0xC0 | (cp >> 6));
            utf8[1] = (char)(0x80 | (cp & 0x3F));
            ulen = 2;
          } else if (cp < 0x10000) {
            utf8[0] = (char)(0xE0 | (cp >> 12));
            utf8[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
            utf8[2] = (char)(0x80 | (cp & 0x3F));
            ulen = 3;
          } else {
            utf8[0] = (char)(0xF0 | (cp >> 18));
            utf8[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
            utf8[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
            utf8[3] = (char)(0x80 | (cp & 0x3F));
            ulen = 4;
          }
          if (!sb_append_n(&sb, utf8, ulen)) goto fail;
        }
      } else {
        if (!sb_append_ch(&sb, c)) goto fail;
      }
    } else {
      if (!sb_append_ch(&sb, *p)) goto fail;
      p++;
    }
  }
  if (*p != '"') goto fail;
  if (!sb.data) {
    sb.data = strdup("");
    sb.len = 0;
  }
  if (out_len) *out_len = sb.len;
  return sb.data;
fail:
  sb_free(&sb);
  return NULL;
}

/* Locate a top-level field inside a JSON object string starting at obj_json. */
static inline bool json_obj_find(const char *obj_json, const char *target_key,
                                 const char **val_start, const char **val_end) {
  if (!obj_json || !target_key) return false;
  const char *p = json_skip_ws(obj_json);
  if (*p != '{') return false;
  p++;
  while (*p) {
    p = json_skip_ws(p);
    if (*p == '}' || !*p) break;
    if (*p == ',') {
      p++;
      continue;
    }
    if (*p != '"') break;
    char key[128];
    const char *after_key = json_skip_string(p);
    bool key_ok = json_decode_string(p, key, sizeof(key));
    p = json_skip_ws(after_key);
    if (*p != ':') break;
    p = json_skip_ws(p + 1);
    const char *vs = p;
    const char *ve = json_skip_value(vs);
    if (key_ok && strcmp(key, target_key) == 0) {
      if (val_start) *val_start = vs;
      if (val_end) *val_end = ve;
      return true;
    }
    p = ve;
  }
  return false;
}

static inline bool json_obj_get_str(const char *obj, const char *key,
                                    char *out, size_t out_sz) {
  const char *vs = NULL;
  if (!json_obj_find(obj, key, &vs, NULL)) return false;
  return json_decode_string(vs, out, out_sz);
}

static inline bool json_obj_get_int(const char *obj, const char *key, int *out) {
  const char *vs = NULL;
  if (!json_obj_find(obj, key, &vs, NULL)) return false;
  vs = json_skip_ws(vs);
  if (!*vs || (*vs != '-' && !isdigit((unsigned char)*vs))) return false;
  char *end = NULL;
  long v = strtol(vs, &end, 10);
  if (end == vs) return false;
  *out = (int)v;
  return true;
}

static inline bool json_obj_get_double(const char *obj, const char *key,
                                       double *out) {
  const char *vs = NULL;
  if (!json_obj_find(obj, key, &vs, NULL)) return false;
  vs = json_skip_ws(vs);
  if (!*vs || (*vs != '-' && !isdigit((unsigned char)*vs))) return false;
  char *end = NULL;
  double v = strtod(vs, &end);
  if (end == vs) return false;
  *out = v;
  return true;
}

static inline bool json_obj_get_bool(const char *obj, const char *key,
                                     bool *out) {
  const char *vs = NULL;
  if (!json_obj_find(obj, key, &vs, NULL)) return false;
  vs = json_skip_ws(vs);
  if (strncmp(vs, "true", 4) == 0) {
    *out = true;
    return true;
  }
  if (strncmp(vs, "false", 5) == 0) {
    *out = false;
    return true;
  }
  return false;
}

/* Iterate elements of a JSON array. Initialize *cursor = json_skip_ws(arr) + 1
 * after checking *json_skip_ws(arr) == '['. */
static inline bool json_array_next(const char **cursor, const char **elem_start,
                                   const char **elem_end) {
  if (!cursor || !*cursor) return false;
  const char *p = json_skip_ws(*cursor);
  while (*p == ',') p = json_skip_ws(p + 1);
  if (!*p || *p == ']') {
    *cursor = p;
    return false;
  }
  const char *es = p;
  const char *ee = json_skip_value(es);
  *elem_start = es;
  *elem_end = ee;
  *cursor = ee;
  return true;
}

#endif /* DESKTOP_COMMON_H */
