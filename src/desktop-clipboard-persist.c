/*
 * Re-offers the last captured clipboard entry after its source app closes,
 * only when the live Wayland clipboard is still empty.
 * Exits 2 when skipped so Clipboard.qml knows wl-copy never ran.
 */
#include "desktop_common.h"

static bool clipboard_empty(void) {
  int pfd[2];
  if (pipe2(pfd, O_CLOEXEC) < 0) return false;

  pid_t pid = fork();
  if (pid < 0) {
    close(pfd[0]);
    close(pfd[1]);
    return false;
  }
  if (pid == 0) {
    int dn = open("/dev/null", O_RDWR);
    if (dn >= 0) {
      dup2(dn, STDIN_FILENO);
      dup2(dn, STDERR_FILENO);
      if (dn > STDERR_FILENO) close(dn);
    }
    close(pfd[0]);
    dup2(pfd[1], STDOUT_FILENO);
    close(pfd[1]);
    char *av[] = {"wl-paste", "--list-types", NULL};
    execvp(av[0], av);
    _exit(127);
  }

  close(pfd[1]);
  int fl = fcntl(pfd[0], F_GETFL, 0);
  if (fl >= 0) fcntl(pfd[0], F_SETFL, fl | O_NONBLOCK);

  long long deadline = mono_ms() + 1000;
  bool timed_out = false;
  bool pipe_eof = false;

  while (!pipe_eof) {
    long long rem = deadline - mono_ms();
    if (rem <= 0) {
      timed_out = true;
      break;
    }
    struct pollfd pf = {.fd = pfd[0], .events = POLLIN};
    int pr = poll(&pf, 1, (int)rem);
    if (pr < 0) {
      if (errno == EINTR) continue;
      break;
    }
    if (pr == 0) {
      timed_out = true;
      break;
    }
    char discard[1024];
    for (;;) {
      ssize_t n = read(pfd[0], discard, sizeof(discard));
      if (n > 0) continue;
      if (n == 0) {
        pipe_eof = true;
        break;
      }
      if (errno == EINTR) continue;
      if (errno == EAGAIN || errno == EWOULDBLOCK) break;
      pipe_eof = true;
      break;
    }
  }
  close(pfd[0]);

  int st = 0;
  pid_t wr = 0;
  if (!timed_out) {
    while ((wr = waitpid(pid, &st, WNOHANG)) == 0) {
      if (mono_ms() >= deadline) {
        timed_out = true;
        break;
      }
      sleep_ms(1);
    }
    if (wr < 0 && errno == EINTR) {
      while ((wr = waitpid(pid, &st, 0)) < 0 && errno == EINTR) {
      }
    }
  }
  if (timed_out) {
    kill(pid, SIGTERM);
    long long kill_at = mono_ms() + 100;
    while ((wr = waitpid(pid, &st, WNOHANG)) == 0) {
      if (mono_ms() >= kill_at) {
        kill(pid, SIGKILL);
        while ((wr = waitpid(pid, &st, 0)) < 0 && errno == EINTR) {
        }
        break;
      }
      sleep_ms(5);
    }
    return false;
  }

  return wr == pid && WIFEXITED(st) && WEXITSTATUS(st) == 1;
}

static char *read_stdin_alloc(void) {
  size_t cap = 4096, len = 0;
  char *buf = malloc(cap);
  if (!buf) return NULL;
  for (;;) {
    if (len + 4096 >= cap) {
      if (cap >= 64 * 1024 * 1024) break;
      size_t nc = cap * 2;
      char *nb = realloc(buf, nc);
      if (!nb) {
        free(buf);
        return NULL;
      }
      buf = nb;
      cap = nc;
    }
    ssize_t n = read(STDIN_FILENO, buf + len, cap - 1 - len);
    if (n > 0) len += (size_t)n;
    else if (n == 0) break;
    else if (errno != EINTR) {
      free(buf);
      return NULL;
    }
  }
  buf[len] = '\0';
  return buf;
}

int main(int argc, char **argv) {
  signal(SIGPIPE, SIG_IGN);
  const char *mode = (argc >= 2) ? argv[1] : "";

  if (strcmp(mode, "text") == 0) {
    if (!clipboard_empty()) return 2;

    char *raw = read_stdin_alloc();
    if (!raw) return 1;
    size_t slen = 0;
    char *decoded = json_decode_string_alloc(raw, &slen);
    free(raw);
    if (!decoded) return 1;

    int pfd[2];
    if (pipe2(pfd, O_CLOEXEC) < 0) {
      free(decoded);
      return 1;
    }
    pid_t pid = fork();
    if (pid < 0) {
      close(pfd[0]);
      close(pfd[1]);
      free(decoded);
      return 1;
    }
    if (pid == 0) {
      close(pfd[1]);
      dup2(pfd[0], STDIN_FILENO);
      close(pfd[0]);
      int dn = open("/dev/null", O_WRONLY);
      if (dn >= 0) {
        dup2(dn, STDOUT_FILENO);
        dup2(dn, STDERR_FILENO);
        if (dn > STDERR_FILENO) close(dn);
      }
      char *av[] = {"wl-copy", "--type", "text/plain", NULL};
      execvp(av[0], av);
      _exit(127);
    }

    close(pfd[0]);
    size_t off = 0;
    bool wok = true;
    while (off < slen) {
      ssize_t w = write(pfd[1], decoded + off, slen - off);
      if (w <= 0) {
        if (w < 0 && errno == EINTR) continue;
        wok = false;
        break;
      }
      off += (size_t)w;
    }
    close(pfd[1]);
    free(decoded);

    int st = 0;
    pid_t wr;
    while ((wr = waitpid(pid, &st, 0)) < 0 && errno == EINTR) {
    }
    return (wok && wr == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0) ? 0 : 1;
  }

  if (strcmp(mode, "image") == 0) {
    const char *mime = (argc >= 3) ? argv[2] : "";
    const char *path = (argc >= 4) ? argv[3] : "";
    if (!mime[0] || !path[0] || access(path, R_OK) != 0) return 2;
    if (!clipboard_empty()) return 2;

    pid_t pid = fork();
    if (pid < 0) return 1;
    if (pid == 0) {
      int fd = open(path, O_RDONLY);
      if (fd < 0) _exit(1);
      dup2(fd, STDIN_FILENO);
      close(fd);
      int dn = open("/dev/null", O_WRONLY);
      if (dn >= 0) {
        dup2(dn, STDOUT_FILENO);
        dup2(dn, STDERR_FILENO);
        if (dn > STDERR_FILENO) close(dn);
      }
      char *av[] = {"wl-copy", "--type", (char *)mime, NULL};
      execvp(av[0], av);
      _exit(127);
    }
    int st = 0;
    pid_t wr;
    while ((wr = waitpid(pid, &st, 0)) < 0 && errno == EINTR) {
    }
    return (wr == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0) ? 0 : 1;
  }

  return 2;
}
