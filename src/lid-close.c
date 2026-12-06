#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

static bool path_exists(const char *p) {
  struct stat st;
  return stat(p, &st) == 0;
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
  return off > 0;
}

static bool is_internal_prefix(const char *name) {
  return strncmp(name, "eDP-", 4) == 0 || strncmp(name, "LVDS-", 5) == 0 ||
         strncmp(name, "DSI-", 4) == 0;
}

static bool lid_closed(void) {
  DIR *d = opendir("/proc/acpi/button/lid");
  if (!d) return false;
  struct dirent *ent;
  bool closed = false;
  while ((ent = readdir(d)) != NULL) {
    if (ent->d_name[0] == '.') continue;
    char p[512], buf[256];
    snprintf(p, sizeof(p), "/proc/acpi/button/lid/%.240s/state", ent->d_name);
    if (!read_small_file(p, buf, sizeof(buf))) continue;
    for (char *q = buf; *q; q++) *q = (char)tolower((unsigned char)*q);
    if (strstr(buf, "closed") != NULL) {
      closed = true;
      break;
    }
  }
  closedir(d);
  return closed;
}

static bool find_hypr_socket(char *out_path, size_t out_sz) {
  char rdir_fb[128];
  const char *rdir = getenv("XDG_RUNTIME_DIR");
  if (!rdir || !rdir[0]) {
    snprintf(rdir_fb, sizeof(rdir_fb), "/run/user/%u", (unsigned)getuid());
    rdir = rdir_fb;
  }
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

  size_t clen = strlen(cmd), sent = 0;
  while (sent < clen) {
    ssize_t w = write(sock, cmd + sent, clen - sent);
    if (w <= 0) {
      if (w < 0 && errno == EINTR) continue;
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
      if (n < 0 && errno == EINTR) continue;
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

static bool external_monitor_connected(void) {
  char *json = hypr_ipc_query("j/monitors all");
  if (!json) return false;

  int depth = 0;
  bool in_str = false, esc = false;
  char name[64] = "";
  bool disabled = false;
  bool found = false;

  for (const char *p = json; *p; p++) {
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
            a++;
            size_t i = 0;
            while (*a && *a != '"' && i + 1 < sizeof(name)) {
              if (*a == '\\' && a[1]) a++;
              name[i++] = *a++;
            }
            name[i] = '\0';
            p = *a ? a : a - 1;
            continue;
          } else if (kl == 8 && strncmp(ks, "disabled", 8) == 0) {
            disabled = (strncmp(a, "true", 4) == 0);
          }
        }
      }
      in_str = true;
    } else if (c == '{') {
      depth++;
      if (depth == 1) {
        name[0] = '\0';
        disabled = false;
      }
    } else if (c == '}') {
      if (depth == 1 && name[0] && !is_internal_prefix(name) &&
          strcmp(name, "FALLBACK") != 0 && !disabled) {
        found = true;
        break;
      }
      if (depth > 0) depth--;
    }
  }
  free(json);
  return found;
}

int main(void) {
  if (!lid_closed() || external_monitor_connected()) {
    return 0;
  }

  int devnull = open("/dev/null", O_RDWR);
  if (devnull >= 0) {
    dup2(devnull, STDOUT_FILENO);
    dup2(devnull, STDERR_FILENO);
    if (devnull > STDERR_FILENO) close(devnull);
  }

  char exe_path[PATH_MAX];
  ssize_t n = readlink("/proc/self/exe", exe_path, sizeof(exe_path) - 1);
  if (n > 0) {
    exe_path[n] = '\0';
    char *slash = strrchr(exe_path, '/');
    if (slash) {
      *slash = '\0';
      char target[PATH_MAX];
      snprintf(target, sizeof(target), "%.4000s/lock-screen", exe_path);
      if (access(target, X_OK) == 0) {
        char *argv[] = {target, NULL};
        execv(target, argv);
      }
    }
  }

  char *fallback[] = {"lock-screen", NULL};
  execvp("lock-screen", fallback);
  return 0;
}
