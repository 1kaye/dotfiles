#include "desktop_common.h"
#ifdef __GLIBC__
#include <malloc.h>
#endif

/*
 * Lock the desktop cleanly before systemd-logind suspends using a delay
 * inhibitor.
 *
 * Usage:
 *   sleep-lock --monitor   Resident raw system D-Bus PrepareForSleep watcher
 *   sleep-lock             Request Quickshell lock and wait until secure
 */

#define DEFAULT_BUDGET_MS 4500L
#define RESERVE_MS 500L
#define BUDGET_CAP_MS 14500L
#define LOCK_TIMEOUT_MS 1500L
#define STATUS_TIMEOUT_MS 500L
#define POLL_INTERVAL_MS 100

static volatile sig_atomic_t g_running = 1;
static int g_dbus_fd = -1;
static int g_inhibit_fd = -1;
static uint32_t g_serial = 1;

static void on_signal(int sig) {
  (void)sig;
  g_running = 0;
}

/* ---------- Minimal raw D-Bus client (little-endian wire format) ---------- */

static void db_pad(uint8_t *buf, size_t *pos, size_t align) {
  while ((*pos % align) != 0) buf[(*pos)++] = 0;
}

static void db_u32(uint8_t *buf, size_t *pos, uint32_t v) {
  db_pad(buf, pos, 4);
  memcpy(buf + *pos, &v, 4);
  *pos += 4;
}

static void db_str(uint8_t *buf, size_t *pos, const char *s) {
  uint32_t len = (uint32_t)strlen(s);
  db_u32(buf, pos, len);
  memcpy(buf + *pos, s, len + 1);
  *pos += len + 1;
}

static void db_hdr_str(uint8_t *buf, size_t *pos, uint8_t code, char sig_ch,
                       const char *val) {
  db_pad(buf, pos, 8);
  buf[(*pos)++] = code;
  buf[(*pos)++] = 1; /* signature length = 1 */
  buf[(*pos)++] = (uint8_t)sig_ch;
  buf[(*pos)++] = 0;
  if (sig_ch == 'g') {
    uint8_t len = (uint8_t)strlen(val);
    buf[(*pos)++] = len;
    memcpy(buf + *pos, val, len + 1);
    *pos += len + 1;
  } else {
    db_str(buf, pos, val);
  }
}

static bool db_write_all(int fd, const void *data, size_t len) {
  const uint8_t *p = (const uint8_t *)data;
  size_t off = 0;
  while (off < len) {
    ssize_t w = send(fd, p + off, len - off, MSG_NOSIGNAL);
    if (w < 0) {
      if (errno == EINTR) continue;
      return false;
    }
    if (w == 0) return false;
    off += (size_t)w;
  }
  return true;
}

static bool db_read_crlf(int fd, char *out, size_t out_sz) {
  size_t pos = 0;
  while (pos + 1 < out_sz) {
    char c = 0;
    ssize_t r = read(fd, &c, 1);
    if (r < 0) {
      if (errno == EINTR) continue;
      return false;
    }
    if (r == 0) return false;
    out[pos++] = c;
    if (pos >= 2 && out[pos - 2] == '\r' && out[pos - 1] == '\n') {
      out[pos - 2] = '\0';
      return true;
    }
  }
  out[pos] = '\0';
  return false;
}

static void resolve_system_bus_path(char *out, size_t out_sz) {
  const char *env = getenv("DBUS_SYSTEM_BUS_ADDRESS");
  if (env && strncmp(env, "unix:path=", 10) == 0) {
    const char *start = env + 10;
    const char *end = strpbrk(start, ",;");
    size_t len = end ? (size_t)(end - start) : strlen(start);
    if (len > 0 && len < out_sz) {
      memcpy(out, start, len);
      out[len] = '\0';
      return;
    }
  }
  snprintf(out, out_sz, "/run/dbus/system_bus_socket");
}

static int db_connect_system(bool want_unix_fd) {
  char path[PATH_MAX];
  resolve_system_bus_path(path, sizeof(path));

  int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return -1;

  struct sockaddr_un addr;
  memset(&addr, 0, sizeof(addr));
  addr.sun_family = AF_UNIX;
  if (strlen(path) >= sizeof(addr.sun_path)) {
    close(fd);
    return -1;
  }
  strcpy(addr.sun_path, path);

  if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
    close(fd);
    return -1;
  }

  /* SASL EXTERNAL handshake */
  uint8_t nul = 0;
  if (!db_write_all(fd, &nul, 1)) {
    close(fd);
    return -1;
  }

  char uid_dec[32], uid_hex[64], auth_cmd[128], line[256];
  snprintf(uid_dec, sizeof(uid_dec), "%u", (unsigned)getuid());
  size_t hpos = 0;
  for (size_t i = 0; uid_dec[i] && hpos + 2 < sizeof(uid_hex); i++) {
    snprintf(uid_hex + hpos, sizeof(uid_hex) - hpos, "%02x",
             (unsigned char)uid_dec[i]);
    hpos += 2;
  }
  snprintf(auth_cmd, sizeof(auth_cmd), "AUTH EXTERNAL %s\r\n", uid_hex);
  if (!db_write_all(fd, auth_cmd, strlen(auth_cmd)) ||
      !db_read_crlf(fd, line, sizeof(line)) || strncmp(line, "OK ", 3) != 0) {
    close(fd);
    return -1;
  }

  if (want_unix_fd) {
    const char *neg = "NEGOTIATE_UNIX_FD\r\n";
    if (!db_write_all(fd, neg, strlen(neg)) ||
        !db_read_crlf(fd, line, sizeof(line)) ||
        strcmp(line, "AGREE_UNIX_FD") != 0) {
      close(fd);
      return -1;
    }
  }

  const char *begin = "BEGIN\r\n";
  if (!db_write_all(fd, begin, strlen(begin))) {
    close(fd);
    return -1;
  }
  return fd;
}

typedef struct {
  uint8_t type;
  uint32_t serial;
  uint32_t reply_serial;
  char member[128];
  char interface[128];
  uint8_t *body;
  uint32_t body_len;
  int received_fd;
} DbusMsg;

static void db_msg_free(DbusMsg *m) {
  free(m->body);
  m->body = NULL;
  if (m->received_fd >= 0) {
    close(m->received_fd);
    m->received_fd = -1;
  }
}

static bool db_recv_exact(int fd, uint8_t *buf, size_t len, int *fd_out) {
  size_t got = 0;
  while (got < len) {
    struct iovec iov = {.iov_base = buf + got, .iov_len = len - got};
    char cbuf[CMSG_SPACE(sizeof(int) * 8)];
    struct msghdr msg;
    memset(&msg, 0, sizeof(msg));
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    msg.msg_control = cbuf;
    msg.msg_controllen = sizeof(cbuf);

    ssize_t r = recvmsg(fd, &msg, MSG_CMSG_CLOEXEC);
    if (r < 0) {
      if (errno == EINTR) {
        if (!g_running) return false;
        continue;
      }
      return false;
    }
    if (r == 0) return false;

    for (struct cmsghdr *cm = CMSG_FIRSTHDR(&msg); cm != NULL;
         cm = CMSG_NXTHDR(&msg, cm)) {
      if (cm->cmsg_level == SOL_SOCKET && cm->cmsg_type == SCM_RIGHTS) {
        size_t nfds = (cm->cmsg_len - CMSG_LEN(0)) / sizeof(int);
        int *fds = (int *)CMSG_DATA(cm);
        for (size_t i = 0; i < nfds; i++) {
          if (fd_out && *fd_out < 0) {
            *fd_out = fds[i];
          } else {
            close(fds[i]);
          }
        }
      }
    }
    got += (size_t)r;
  }
  return true;
}

static bool db_read_msg(int fd, DbusMsg *out) {
  memset(out, 0, sizeof(*out));
  out->received_fd = -1;

  uint8_t hdr[16];
  if (!db_recv_exact(fd, hdr, 16, &out->received_fd)) {
    db_msg_free(out);
    return false;
  }

  if (hdr[0] != 'l') {
    db_msg_free(out);
    return false;
  }

  out->type = hdr[1];
  uint32_t body_len = 0, serial = 0, fields_len = 0;
  memcpy(&body_len, hdr + 4, 4);
  memcpy(&serial, hdr + 8, 4);
  memcpy(&fields_len, hdr + 12, 4);
  out->serial = serial;
  out->body_len = body_len;

  if (fields_len > 65536 || body_len > 1048576) {
    db_msg_free(out);
    return false;
  }

  size_t hdr_total = 16 + (size_t)fields_len;
  size_t pad = (8 - (hdr_total % 8)) % 8;
  size_t fields_and_pad = (size_t)fields_len + pad;

  uint8_t *fbuf = (fields_and_pad > 0) ? (uint8_t *)malloc(fields_and_pad) : NULL;
  if (fields_and_pad > 0) {
    if (!fbuf || !db_recv_exact(fd, fbuf, fields_and_pad, &out->received_fd)) {
      free(fbuf);
      db_msg_free(out);
      return false;
    }
  }

  /* Parse header fields array a(yv) */
  size_t pos = 0;
  while (pos + 4 <= fields_len) {
    while (pos % 8 != 0) pos++;
    if (pos + 4 > fields_len) break;
    uint8_t code = fbuf[pos++];
    uint8_t sig_len = fbuf[pos++];
    if (pos + sig_len + 1 > fields_len) break;
    char sig_ch = (char)fbuf[pos];
    pos += sig_len + 1;

    if (sig_ch == 's' || sig_ch == 'o') {
      while (pos % 4 != 0) pos++;
      if (pos + 4 > fields_len) break;
      uint32_t slen = 0;
      memcpy(&slen, fbuf + pos, 4);
      pos += 4;
      if (pos + slen + 1 > fields_len) break;
      const char *sval = (const char *)(fbuf + pos);
      if (code == 2) snprintf(out->interface, sizeof(out->interface), "%.*s", (int)slen, sval);
      else if (code == 3) snprintf(out->member, sizeof(out->member), "%.*s", (int)slen, sval);
      pos += slen + 1;
    } else if (sig_ch == 'g') {
      if (pos + 1 > fields_len) break;
      uint8_t glen = fbuf[pos++];
      pos += glen + 1;
    } else if (sig_ch == 'u') {
      while (pos % 4 != 0) pos++;
      if (pos + 4 > fields_len) break;
      uint32_t uval = 0;
      memcpy(&uval, fbuf + pos, 4);
      pos += 4;
      if (code == 5) out->reply_serial = uval;
    } else {
      break;
    }
  }
  free(fbuf);

  if (body_len > 0) {
    out->body = (uint8_t *)malloc(body_len);
    if (!out->body ||
        !db_recv_exact(fd, out->body, body_len, &out->received_fd)) {
      db_msg_free(out);
      return false;
    }
  }
  return true;
}

static uint32_t db_send_method(int fd, const char *dest, const char *path,
                               const char *iface, const char *member,
                               const char *sig, const uint8_t *body,
                               size_t body_len) {
  uint8_t msg[2048];
  size_t pos = 0;
  uint32_t serial = g_serial++;

  msg[pos++] = 'l';
  msg[pos++] = 1; /* METHOD_CALL */
  msg[pos++] = 0;
  msg[pos++] = 1;
  uint32_t blen32 = (uint32_t)body_len;
  memcpy(msg + pos, &blen32, 4);
  pos += 4;
  memcpy(msg + pos, &serial, 4);
  pos += 4;

  size_t flen_pos = pos;
  pos += 4;
  size_t fstart = pos;

  db_hdr_str(msg, &pos, 1, 'o', path);
  db_hdr_str(msg, &pos, 2, 's', iface);
  db_hdr_str(msg, &pos, 3, 's', member);
  db_hdr_str(msg, &pos, 6, 's', dest);
  if (sig && sig[0]) db_hdr_str(msg, &pos, 8, 'g', sig);

  uint32_t flen = (uint32_t)(pos - fstart);
  memcpy(msg + flen_pos, &flen, 4);

  db_pad(msg, &pos, 8);
  if (body_len > 0 && pos + body_len <= sizeof(msg)) {
    memcpy(msg + pos, body, body_len);
    pos += body_len;
  }

  if (!db_write_all(fd, msg, pos)) return 0;
  return serial;
}

static bool db_wait_reply(int fd, uint32_t serial, DbusMsg *reply_out,
                          int timeout_ms) {
  long long deadline = (timeout_ms > 0) ? (mono_ms() + timeout_ms) : 0;
  while (g_running) {
    int wait_ms = -1;
    if (deadline > 0) {
      long long rem = deadline - mono_ms();
      if (rem <= 0) return false;
      wait_ms = (rem > INT_MAX) ? INT_MAX : (int)rem;
    }
    struct pollfd pf = {.fd = fd, .events = POLLIN, .revents = 0};
    int pr = poll(&pf, 1, wait_ms);
    if (pr < 0) {
      if (errno == EINTR) continue;
      return false;
    }
    if (pr == 0) return false;

    DbusMsg m;
    if (!db_read_msg(fd, &m)) return false;
    if ((m.type == 2 || m.type == 3) && m.reply_serial == serial) {
      if (m.type == 2 && reply_out) {
        *reply_out = m;
      } else {
        db_msg_free(&m);
      }
      return m.type == 2;
    }
    db_msg_free(&m);
  }
  return false;
}

static bool db_hello(int fd) {
  uint32_t s = db_send_method(fd, "org.freedesktop.DBus",
                              "/org/freedesktop/DBus", "org.freedesktop.DBus",
                              "Hello", NULL, NULL, 0);
  if (!s) return false;
  return db_wait_reply(fd, s, NULL, 3000);
}

/* ---------- Lock-wait sequence ---------- */

static long derive_budget_ms(void) {
  int fd = db_connect_system(false);
  if (fd < 0) return DEFAULT_BUDGET_MS;

  long budget = DEFAULT_BUDGET_MS;
  if (db_hello(fd)) {
    uint8_t body[256];
    size_t bpos = 0;
    db_str(body, &bpos, "org.freedesktop.login1.Manager");
    db_str(body, &bpos, "InhibitDelayMaxUSec");
    uint32_t s = db_send_method(
        fd, "org.freedesktop.login1", "/org/freedesktop/login1",
        "org.freedesktop.DBus.Properties", "Get", "ss", body, bpos);
    DbusMsg rep;
    if (s && db_wait_reply(fd, s, &rep, 1000)) {
      /* Reply body is variant: 1 byte siglen, sig('t'), NUL, pad8, uint64 */
      if (rep.body && rep.body_len >= 16 && rep.body[0] == 1 &&
          rep.body[1] == 't') {
        uint64_t usec = 0;
        memcpy(&usec, rep.body + 8, 8);
        if (usec > (uint64_t)RESERVE_MS * 1000ULL) {
          long ms = (long)(usec / 1000ULL) - RESERVE_MS;
          if (ms > BUDGET_CAP_MS) ms = BUDGET_CAP_MS;
          budget = ms;
        }
      }
      db_msg_free(&rep);
    }
  }
  close(fd);
  return budget;
}

typedef enum { LOCK_IDLE = 0, LOCK_LOCKING = 1, LOCK_SECURE = 2 } LockState;

static bool hyprlock_running(void) {
  char *argv[] = {"pidof", "hyprlock", NULL};
  return run_cmd_capture(argv, 300, NULL, 0) == 0;
}

static void request_lock(long remaining_ms) {
  if (remaining_ms <= 0) return;
  if (cmd_in_path("qs")) {
    int t = (int)((remaining_ms < LOCK_TIMEOUT_MS) ? remaining_ms
                                                   : LOCK_TIMEOUT_MS);
    const char *args[] = {"lock", "lock"};
    char out[256] = "";
    qs_ipc_call(t, out, sizeof(out), 2, args);
    if (strstr(out, "missing-pam")) {
      fprintf(stderr, "sleep-lock: no PAM config for Quickshell lock\n");
    }
  } else if (cmd_in_path("hyprlock")) {
    if (!hyprlock_running()) {
      char *argv[] = {"hyprlock", NULL};
      spawn_detached(argv);
    }
  }
}

static LockState check_lock_state(long remaining_ms) {
  if (remaining_ms <= 0) return LOCK_IDLE;
  if (cmd_in_path("qs")) {
    int t = (int)((remaining_ms < STATUS_TIMEOUT_MS) ? remaining_ms
                                                     : STATUS_TIMEOUT_MS);
    const char *args[] = {"lock", "status"};
    char out[1024] = "";
    if (qs_ipc_call(t, out, sizeof(out), 2, args) != 0 || !out[0]) {
      return LOCK_IDLE;
    }
    bool secure = false, requested = false;
    if (json_obj_get_bool(out, "secure", &secure) && secure) return LOCK_SECURE;
    if (json_obj_get_bool(out, "requested", &requested) && requested) {
      return LOCK_LOCKING;
    }
    return LOCK_IDLE;
  }
  return hyprlock_running() ? LOCK_SECURE : LOCK_IDLE;
}

static int lock_and_wait(void) {
  long budget_ms = derive_budget_ms();
  long long deadline = boottime_ms() + budget_ms;

  request_lock(deadline - boottime_ms());

  while (true) {
    long rem = (long)(deadline - boottime_ms());
    if (rem <= 0) break;
    LockState st = check_lock_state(rem);
    if (st == LOCK_SECURE) return 0;
    if (st == LOCK_IDLE) {
      request_lock(deadline - boottime_ms());
    }
    sleep_ms(POLL_INTERVAL_MS);
  }

  fprintf(stderr,
          "sleep-lock: timed out after %ldms waiting for secure lock\n",
          budget_ms);
  if (cmd_in_path("notify-send")) {
    char *nargv[] = {"notify-send",
                     "-u",
                     "critical",
                     "Lock Screen",
                     "System suspended before lock screen was secured",
                     NULL};
    spawn_detached(nargv);
  }
  return 1;
}

/* ---------- 24/7 PrepareForSleep monitor daemon ---------- */

static void release_inhibit(void) {
  if (g_inhibit_fd >= 0) {
    close(g_inhibit_fd);
    g_inhibit_fd = -1;
  }
}

static bool acquire_inhibit(int fd) {
  release_inhibit();
  uint8_t body[256];
  size_t bpos = 0;
  db_str(body, &bpos, "sleep");
  db_str(body, &bpos, "Desktop");
  db_str(body, &bpos, "Lock screen before suspend");
  db_str(body, &bpos, "delay");

  uint32_t s =
      db_send_method(fd, "org.freedesktop.login1", "/org/freedesktop/login1",
                     "org.freedesktop.login1.Manager", "Inhibit", "ssss", body,
                     bpos);
  if (!s) return false;

  DbusMsg rep;
  if (!db_wait_reply(fd, s, &rep, 5000)) return false;

  if (rep.received_fd >= 0) {
    g_inhibit_fd = rep.received_fd;
    rep.received_fd = -1;
  }
  db_msg_free(&rep);
  return g_inhibit_fd >= 0;
}

static bool add_prepare_for_sleep_match(int fd) {
  uint8_t body[256];
  size_t bpos = 0;
  db_str(body, &bpos,
         "type='signal',sender='org.freedesktop.login1',"
         "interface='org.freedesktop.login1.Manager',member='PrepareForSleep'");
  uint32_t s = db_send_method(fd, "org.freedesktop.DBus",
                              "/org/freedesktop/DBus", "org.freedesktop.DBus",
                              "AddMatch", "s", body, bpos);
  if (!s) return false;
  return db_wait_reply(fd, s, NULL, 3000);
}

static int run_monitor(void) {
#ifdef __GLIBC__
  mallopt(M_TOP_PAD, 0);
  mallopt(M_TRIM_THRESHOLD, 4096);
#endif
  struct sigaction sa;
  memset(&sa, 0, sizeof(sa));
  sa.sa_handler = on_signal;
  sigaction(SIGTERM, &sa, NULL);
  sigaction(SIGINT, &sa, NULL);
  signal(SIGPIPE, SIG_IGN);

  while (g_running) {
    g_dbus_fd = db_connect_system(true);
    if (g_dbus_fd < 0) {
      sleep_ms(2000);
      continue;
    }

    if (!db_hello(g_dbus_fd) || !add_prepare_for_sleep_match(g_dbus_fd) ||
        !acquire_inhibit(g_dbus_fd)) {
      release_inhibit();
      close(g_dbus_fd);
      g_dbus_fd = -1;
      sleep_ms(2000);
      continue;
    }
#ifdef __GLIBC__
    malloc_trim(0);
#endif

    while (g_running) {
      struct pollfd pf = {.fd = g_dbus_fd, .events = POLLIN, .revents = 0};
      int pr = poll(&pf, 1, -1);
      if (pr < 0) {
        if (errno == EINTR) continue;
        break;
      }
      if (pf.revents & (POLLERR | POLLHUP | POLLNVAL)) break;
      if (!(pf.revents & POLLIN)) continue;

      DbusMsg m;
      if (!db_read_msg(g_dbus_fd, &m)) break;

      if (m.type == 4 && strcmp(m.member, "PrepareForSleep") == 0 &&
          m.body && m.body_len >= 4) {
        uint32_t going_to_sleep = 0;
        memcpy(&going_to_sleep, m.body, 4);
        if (going_to_sleep != 0) {
          lock_and_wait();
          release_inhibit();
        } else {
          if (!acquire_inhibit(g_dbus_fd)) {
            db_msg_free(&m);
            break;
          }
        }
      }
      db_msg_free(&m);
    }

    release_inhibit();
    if (g_dbus_fd >= 0) {
      close(g_dbus_fd);
      g_dbus_fd = -1;
    }
    if (g_running) sleep_ms(1000);
  }

  release_inhibit();
  return 0;
}

int main(int argc, char **argv) {
  if (argc >= 2 && (strcmp(argv[1], "--monitor") == 0 ||
                    strcmp(argv[1], "--inhibited") == 0)) {
    return run_monitor();
  }
  return lock_and_wait();
}
