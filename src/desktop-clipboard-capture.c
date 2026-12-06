/*
 * Captures the current clipboard as a JSON entry on stdout.
 * In watch mode, wl-paste invokes this with payload on stdin and mime as $1
 * ("text" or "image/<ext>"). Without arguments, it snapshots the selection.
 *
 * Replaces bash + perl + sha256sum + awk + stat + jq + date with a single
 * static musl C binary.
 */
#include "desktop_common.h"
#include <sys/file.h>

/* ---------- RFC 6234 SHA-256 ---------- */

typedef struct {
  uint32_t state[8];
  uint64_t bitlen;
  uint8_t data[64];
  size_t datalen;
} Sha256Ctx;

static const uint32_t SHA256_K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1,
    0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
    0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786,
    0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
    0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
    0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
    0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a,
    0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
    0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

static inline uint32_t rotr32(uint32_t x, uint32_t n) {
  return (x >> n) | (x << (32 - n));
}

static void sha256_transform(Sha256Ctx *ctx, const uint8_t data[64]) {
  uint32_t m[64];
  for (int i = 0, j = 0; i < 16; i++, j += 4) {
    m[i] = ((uint32_t)data[j] << 24) | ((uint32_t)data[j + 1] << 16) |
           ((uint32_t)data[j + 2] << 8) | (uint32_t)data[j + 3];
  }
  for (int i = 16; i < 64; i++) {
    uint32_t s0 =
        rotr32(m[i - 15], 7) ^ rotr32(m[i - 15], 18) ^ (m[i - 15] >> 3);
    uint32_t s1 =
        rotr32(m[i - 2], 17) ^ rotr32(m[i - 2], 19) ^ (m[i - 2] >> 10);
    m[i] = m[i - 16] + s0 + m[i - 7] + s1;
  }
  uint32_t a = ctx->state[0], b = ctx->state[1], c = ctx->state[2],
           d = ctx->state[3], e = ctx->state[4], f = ctx->state[5],
           g = ctx->state[6], h = ctx->state[7];
  for (int i = 0; i < 64; i++) {
    uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
    uint32_t ch = (e & f) ^ ((~e) & g);
    uint32_t t1 = h + S1 + ch + SHA256_K[i] + m[i];
    uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
    uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
    uint32_t t2 = S0 + maj;
    h = g;
    g = f;
    f = e;
    e = d + t1;
    d = c;
    c = b;
    b = a;
    a = t1 + t2;
  }
  ctx->state[0] += a;
  ctx->state[1] += b;
  ctx->state[2] += c;
  ctx->state[3] += d;
  ctx->state[4] += e;
  ctx->state[5] += f;
  ctx->state[6] += g;
  ctx->state[7] += h;
}

static void sha256_hex(const uint8_t *buf, size_t len, char out[65]) {
  Sha256Ctx ctx = {{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                    0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19},
                   0,
                   {0},
                   0};
  for (size_t i = 0; i < len; i++) {
    ctx.data[ctx.datalen++] = buf[i];
    if (ctx.datalen == 64) {
      sha256_transform(&ctx, ctx.data);
      ctx.bitlen += 512;
      ctx.datalen = 0;
    }
  }
  size_t i = ctx.datalen;
  if (ctx.datalen < 56) {
    ctx.data[i++] = 0x80;
    while (i < 56) ctx.data[i++] = 0x00;
  } else {
    ctx.data[i++] = 0x80;
    while (i < 64) ctx.data[i++] = 0x00;
    sha256_transform(&ctx, ctx.data);
    memset(ctx.data, 0, 56);
  }
  ctx.bitlen += (uint64_t)ctx.datalen * 8;
  for (int b = 0; b < 8; b++) {
    ctx.data[63 - b] = (uint8_t)(ctx.bitlen >> (b * 8));
  }
  sha256_transform(&ctx, ctx.data);
  for (int w = 0; w < 8; w++) {
    snprintf(out + w * 8, 9, "%08x", ctx.state[w]);
  }
  out[64] = '\0';
}

/* ---------- Bounded I/O & signal-safe temp cleanup ---------- */

static char g_active_tmp[PATH_MAX];
static volatile sig_atomic_t g_active_tmp_valid = 0;

static void on_term_sig(int sig) {
  if (g_active_tmp_valid) unlink(g_active_tmp);
  _exit(128 + sig);
}

static bool write_all_fd(int fd, const void *data, size_t len) {
  const uint8_t *p = (const uint8_t *)data;
  while (len > 0) {
    ssize_t w = write(fd, p, len);
    if (w <= 0) {
      if (w < 0 && errno == EINTR) continue;
      return false;
    }
    p += w;
    len -= (size_t)w;
  }
  return true;
}

static bool read_fd_bounded(int fd, int timeout_ms, uint8_t **out_buf,
                            size_t *out_len) {
  size_t cap = 4096, len = 0;
  uint8_t *buf = malloc(cap);
  if (!buf) return false;

  int flags = fcntl(fd, F_GETFL, 0);
  if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);

  long long deadline = mono_ms() + timeout_ms;
  for (;;) {
    long long rem = deadline - mono_ms();
    if (rem <= 0) {
      free(buf);
      return false;
    }
    struct pollfd pf = {.fd = fd, .events = POLLIN};
    int pr = poll(&pf, 1, (int)rem);
    if (pr < 0) {
      if (errno == EINTR) continue;
      free(buf);
      return false;
    }
    if (pr == 0) {
      free(buf);
      return false;
    }
    for (;;) {
      if (len + 4096 >= cap) {
        if (cap >= 64 * 1024 * 1024) {
          free(buf);
          return false;
        }
        size_t nc = cap * 2;
        uint8_t *nb = realloc(buf, nc);
        if (!nb) {
          free(buf);
          return false;
        }
        buf = nb;
        cap = nc;
      }
      ssize_t n = read(fd, buf + len, cap - 1 - len);
      if (n > 0) len += (size_t)n;
      else if (n == 0) {
        if (len == 0) {
          free(buf);
          return false;
        }
        buf[len] = '\0';
        *out_buf = buf;
        *out_len = len;
        return true;
      } else {
        if (errno == EINTR) continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK) break;
        free(buf);
        return false;
      }
    }
  }
}

static bool capture_source(const char *mime, bool from_stdin, uint8_t **out_buf,
                           size_t *out_len) {
  if (from_stdin) {
    return read_fd_bounded(STDIN_FILENO, 2000, out_buf, out_len);
  }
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
    if (mime && strncmp(mime, "image/", 6) == 0) {
      char *av[] = {"wl-paste", "--type", (char *)mime, NULL};
      execvp(av[0], av);
    } else {
      char *av[] = {"wl-paste", "--type", "text", "--no-newline", NULL};
      execvp(av[0], av);
    }
    _exit(127);
  }
  close(pfd[1]);
  bool ok = read_fd_bounded(pfd[0], 2000, out_buf, out_len);
  close(pfd[0]);

  int st = 0;
  pid_t wr = 0;
  long long kdeadline = mono_ms() + 200;
  for (;;) {
    wr = waitpid(pid, &st, WNOHANG);
    if (wr == pid) break;
    if (wr < 0) {
      if (errno == EINTR) continue;
      ok = false;
      break;
    }
    if (mono_ms() >= kdeadline) {
      kill(pid, SIGTERM);
      sleep_ms(50);
      wr = waitpid(pid, &st, WNOHANG);
      if (wr == 0 || (wr < 0 && errno == EINTR)) {
        kill(pid, SIGKILL);
        while ((wr = waitpid(pid, &st, 0)) < 0 && errno == EINTR) {
        }
      }
      ok = false;
      break;
    }
    sleep_ms(5);
  }
  if (wr != pid || !WIFEXITED(st) || WEXITSTATUS(st) != 0) ok = false;
  if (!ok) {
    free(*out_buf);
    *out_buf = NULL;
    *out_len = 0;
  }
  return ok;
}

static bool has_exact_line(const char *hay, const char *needle) {
  if (!hay) return false;
  size_t nl = strlen(needle);
  const char *p = hay;
  while (*p) {
    const char *e = strchr(p, '\n');
    size_t ll = e ? (size_t)(e - p) : strlen(p);
    if (ll == nl && strncmp(p, needle, nl) == 0) return true;
    if (!e) break;
    p = e + 1;
  }
  return false;
}

static bool is_digits(const char *s) {
  if (!s || !s[0]) return false;
  for (; *s; s++) {
    if (!isdigit((unsigned char)*s)) return false;
  }
  return true;
}

/* ---------- UTF-16 decoding & UTF-8 JSON escaping ---------- */

static bool append_utf8_cp(StrBuf *sb, uint32_t cp) {
  char b[4];
  size_t n = 0;
  if (cp <= 0x7F) {
    b[0] = (char)cp;
    n = 1;
  } else if (cp <= 0x7FF) {
    b[0] = (char)(0xC0 | (cp >> 6));
    b[1] = (char)(0x80 | (cp & 0x3F));
    n = 2;
  } else if (cp <= 0xFFFF) {
    b[0] = (char)(0xE0 | (cp >> 12));
    b[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
    b[2] = (char)(0x80 | (cp & 0x3F));
    n = 3;
  } else if (cp <= 0x10FFFF) {
    b[0] = (char)(0xF0 | (cp >> 18));
    b[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    b[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    b[3] = (char)(0x80 | (cp & 0x3F));
    n = 4;
  } else {
    return false;
  }
  return sb_append_n(sb, b, n);
}

static bool utf16_to_utf8(const uint8_t *raw, size_t len, bool big_endian,
                          bool reject_ctrl, char **out_s, size_t *out_len) {
  if (len % 2 != 0) return false;
  StrBuf sb;
  sb_init(&sb);

  for (size_t i = 0; i < len; i += 2) {
    uint16_t u = big_endian ? (uint16_t)(((uint16_t)raw[i] << 8) | raw[i + 1])
                            : (uint16_t)(raw[i] | ((uint16_t)raw[i + 1] << 8));
    uint32_t cp = u;
    if (u >= 0xD800 && u <= 0xDBFF) {
      if (i + 3 >= len) {
        sb_free(&sb);
        return false;
      }
      uint16_t lo =
          big_endian ? (uint16_t)(((uint16_t)raw[i + 2] << 8) | raw[i + 3])
                     : (uint16_t)(raw[i + 2] | ((uint16_t)raw[i + 3] << 8));
      if (lo < 0xDC00 || lo > 0xDFFF) {
        sb_free(&sb);
        return false;
      }
      cp = 0x10000u + (((uint32_t)(u - 0xD800u) << 10) | (uint32_t)(lo - 0xDC00u));
      i += 2;
    } else if (u >= 0xDC00 && u <= 0xDFFF) {
      sb_free(&sb);
      return false;
    }

    if (reject_ctrl &&
        (cp <= 0x08 || (cp >= 0x0E && cp <= 0x1A) ||
         (cp >= 0x1C && cp <= 0x1F))) {
      sb_free(&sb);
      return false;
    }
    if (!append_utf8_cp(&sb, cp)) {
      sb_free(&sb);
      return false;
    }
  }

  *out_s = sb.data ? sb.data : strdup("");
  *out_len = sb.len;
  return *out_s != NULL;
}

static bool utf8_valid_cp(uint32_t cp, int need) {
  if (need == 2) return cp >= 0x80 && cp <= 0x7FF;
  if (need == 3) {
    return cp >= 0x800 && cp <= 0xFFFF && !(cp >= 0xD800 && cp <= 0xDFFF);
  }
  if (need == 4) return cp >= 0x10000 && cp <= 0x10FFFF;
  return false;
}

static void append_utf8_json_escaped(StrBuf *sb, const char *s, size_t len) {
  sb_append_ch(sb, '"');
  for (size_t i = 0; i < len;) {
    unsigned char c = (unsigned char)s[i];
    if (c < 0x80) {
      if (c == '"') sb_append(sb, "\\\"");
      else if (c == '\\') sb_append(sb, "\\\\");
      else if (c == '\b') sb_append(sb, "\\b");
      else if (c == '\f') sb_append(sb, "\\f");
      else if (c == '\n') sb_append(sb, "\\n");
      else if (c == '\r') sb_append(sb, "\\r");
      else if (c == '\t') sb_append(sb, "\\t");
      else if (c < 0x20) {
        char esc[8];
        snprintf(esc, sizeof(esc), "\\u%04x", c);
        sb_append(sb, esc);
      } else {
        sb_append_ch(sb, (char)c);
      }
      i++;
      continue;
    }

    int need = 0;
    uint32_t cp = 0;
    if ((c & 0xE0) == 0xC0) {
      need = 2;
      cp = c & 0x1F;
    } else if ((c & 0xF0) == 0xE0) {
      need = 3;
      cp = c & 0x0F;
    } else if ((c & 0xF8) == 0xF0) {
      need = 4;
      cp = c & 0x07;
    }
    bool ok = (need >= 2 && i + (size_t)need <= len);
    if (ok) {
      for (int k = 1; k < need; k++) {
        unsigned char cc = (unsigned char)s[i + (size_t)k];
        if ((cc & 0xC0) != 0x80) {
          ok = false;
          break;
        }
        cp = (cp << 6) | (cc & 0x3F);
      }
      if (ok && !utf8_valid_cp(cp, need)) ok = false;
    }
    if (ok) {
      sb_append_n(sb, s + i, (size_t)need);
      i += (size_t)need;
    } else {
      sb_append_n(sb, "\xef\xbf\xbd", 3);
      i++;
    }
  }
  sb_append_ch(sb, '"');
}

/* ---------- Emitters ---------- */

static bool emit_image(const char *mime, bool from_stdin,
                       const char *image_dir) {
  const char *ext = mime + 6;
  char extbuf[32];
  if (strcmp(ext, "jpeg") == 0) ext = "jpg";
  if (!ext[0] || strlen(ext) >= sizeof(extbuf)) return false;
  for (const unsigned char *c = (const unsigned char *)ext; *c; c++) {
    if (!isalnum(*c)) return false;
  }
  snprintf(extbuf, sizeof(extbuf), "%s", ext);

  uint8_t *raw = NULL;
  size_t len = 0;
  if (!capture_source(mime, from_stdin, &raw, &len)) return false;

  char hash[65];
  sha256_hex(raw, len, hash);

  char tmp_tmpl[PATH_MAX], dst_file[PATH_MAX], lock_path[PATH_MAX],
      gen_path[PATH_MAX];
  snprintf(tmp_tmpl, sizeof(tmp_tmpl), "%s/clipboard.XXXXXX", image_dir);
  snprintf(dst_file, sizeof(dst_file), "%s/%s.%s", image_dir, hash, extbuf);
  snprintf(lock_path, sizeof(lock_path), "%s/.lock", image_dir);
  snprintf(gen_path, sizeof(gen_path), "%s/.gen", image_dir);

  int tfd = mkstemp(tmp_tmpl);
  if (tfd < 0) {
    free(raw);
    return false;
  }
  snprintf(g_active_tmp, sizeof(g_active_tmp), "%s", tmp_tmpl);
  g_active_tmp_valid = 1;

  bool wok = write_all_fd(tfd, raw, len);
  close(tfd);
  free(raw);
  if (!wok) {
    g_active_tmp_valid = 0;
    unlink(tmp_tmpl);
    return false;
  }

  int lfd = open(lock_path, O_CREAT | O_RDWR | O_NOFOLLOW | O_CLOEXEC, 0600);
  if (lfd < 0 || flock(lfd, LOCK_EX) < 0) {
    if (lfd >= 0) close(lfd);
    g_active_tmp_valid = 0;
    unlink(tmp_tmpl);
    return false;
  }

  if (rename(tmp_tmpl, dst_file) != 0) {
    g_active_tmp_valid = 0;
    unlink(tmp_tmpl);
    close(lfd);
    return false;
  }
  g_active_tmp_valid = 0;

  unsigned long long gen = 0;
  char gen_buf[64] = "";
  if (read_small_file(gen_path, gen_buf, sizeof(gen_buf)) &&
      is_digits(gen_buf)) {
    gen = strtoull(gen_buf, NULL, 10);
  }
  gen++;
  char next_gen[64];
  int ngl = snprintf(next_gen, sizeof(next_gen), "%llu\n", gen);
  char gen_tmp[PATH_MAX];
  snprintf(gen_tmp, sizeof(gen_tmp), "%s/.gen.tmp.%ld", image_dir,
           (long)getpid());
  int gfd = open(gen_tmp, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC,
                 0600);
  if (gfd >= 0) {
    bool gok = (ngl > 0) && write_all_fd(gfd, next_gen, (size_t)ngl);
    if (close(gfd) != 0) gok = false;
    if (!gok || rename(gen_tmp, gen_path) != 0) unlink(gen_tmp);
  }

  struct stat st;
  char inode_str[64] = "";
  if (stat(dst_file, &st) == 0) {
    snprintf(inode_str, sizeof(inode_str), "%llu",
             (unsigned long long)st.st_ino);
  }
  close(lfd);

  char captured_at[64] = "";
  time_t now = time(NULL);
  struct tm tm_now;
  if (localtime_r(&now, &tm_now) != NULL) {
    /* Format matching `date '+%b %-d, %H:%M'` without spawning date(1). */
    char mon[16] = "";
    strftime(mon, sizeof(mon), "%b", &tm_now);
    snprintf(captured_at, sizeof(captured_at), "%s %d, %02d:%02d", mon,
             tm_now.tm_mday, tm_now.tm_hour, tm_now.tm_min);
  }

  StrBuf out;
  sb_init(&out);
  sb_append(&out, "{\"type\":\"image\",\"mime\":");
  sb_append_json_str(&out, mime);
  sb_append(&out, ",\"path\":");
  sb_append_json_str(&out, dst_file);
  sb_append(&out, ",\"inode\":");
  sb_append_json_str(&out, inode_str);
  char gen_field[64];
  snprintf(gen_field, sizeof(gen_field), ",\"gen\":%llu,\"capturedAt\":", gen);
  sb_append(&out, gen_field);
  sb_append_json_str(&out, captured_at);
  sb_append(&out, "}\n");
  if (out.data && out.len > 0) fwrite(out.data, 1, out.len, stdout);
  sb_free(&out);
  return true;
}

static bool emit_text(bool from_stdin) {
  uint8_t *raw = NULL;
  size_t len = 0;
  if (!capture_source(NULL, from_stdin, &raw, &len)) return false;

  char *decoded = NULL;
  size_t dlen = 0;

  if (len >= 2 && ((raw[0] == 0xFF && raw[1] == 0xFE) ||
                   (raw[0] == 0xFE && raw[1] == 0xFF))) {
    bool be = (raw[0] == 0xFE);
    if (utf16_to_utf8(raw + 2, len - 2, be, false, &decoded, &dlen)) {
      goto done_decode;
    }
  }

  if (len >= 2 && (len % 2 == 0) && memchr(raw, 0, len) != NULL) {
    size_t units = len / 2;
    size_t total_nuls = 0, even_nuls = 0, odd_nuls = 0;
    for (size_t i = 0; i < len; i += 2) {
      if (raw[i] == 0) {
        even_nuls++;
        total_nuls++;
      }
      if (raw[i + 1] == 0) {
        odd_nuls++;
        total_nuls++;
      }
    }
    if (total_nuls * 4 >= units * 3) {
      if (odd_nuls * 4 >= units * 3 && even_nuls * 4 < units) {
        if (utf16_to_utf8(raw, len, false, true, &decoded, &dlen))
          goto done_decode;
      } else if (even_nuls * 4 >= units * 3 && odd_nuls * 4 < units) {
        if (utf16_to_utf8(raw, len, true, true, &decoded, &dlen))
          goto done_decode;
      }
    }
  }

done_decode: {
  StrBuf out;
  sb_init(&out);
  sb_append(&out, "{\"type\":\"text\",\"text\":");
  if (decoded) append_utf8_json_escaped(&out, decoded, dlen);
  else append_utf8_json_escaped(&out, (const char *)raw, len);
  sb_append(&out, "}\n");
  if (out.data && out.len > 0) fwrite(out.data, 1, out.len, stdout);
  sb_free(&out);
}
  free(decoded);
  free(raw);
  return true;
}

int main(int argc, char **argv) {
  umask(077);
  signal(SIGPIPE, SIG_IGN);
  struct sigaction sa;
  memset(&sa, 0, sizeof(sa));
  sa.sa_handler = on_term_sig;
  sigaction(SIGTERM, &sa, NULL);
  sigaction(SIGINT, &sa, NULL);

  const char *arg1 = (argc >= 2) ? argv[1] : "";
  const char *source_kind = "";
  if (strcmp(arg1, "text") == 0) source_kind = "text";
  else if (strncmp(arg1, "image/", 6) == 0) source_kind = "image";

  const char *cstate = getenv("CLIPBOARD_STATE");
  if (cstate) {
    if (strcmp(cstate, "nil") == 0) {
      if (source_kind[0]) {
        printf("{\"type\":\"empty\",\"source\":\"%s\"}\n", source_kind);
      }
      return 0;
    }
    if (strcmp(cstate, "clear") == 0 || strcmp(cstate, "sensitive") == 0) {
      if (source_kind[0]) printf("{\"type\":\"%s\"}\n", cstate);
      return 0;
    }
  }

  char state_home[PATH_MAX], state_dir[PATH_MAX], image_dir[PATH_MAX];
  get_state_home(state_home, sizeof(state_home));
  path_join(state_dir, sizeof(state_dir), state_home, "desktop");
  path_join(image_dir, sizeof(image_dir), state_dir, "clipboard-images");
  mkdir_p(image_dir);
  chmod(image_dir, 0700);

  char *lt_av[] = {"wl-paste", "--list-types", NULL};
  char *types = NULL;
  int ltrc = run_cmd_alloc(lt_av, 2000, true, &types);
  if (ltrc != 0) {
    free(types);
    types = NULL;
  }

  if (types && has_exact_line(types, "x-kde-passwordManagerHint")) {
    free(types);
    if (source_kind[0]) printf("{\"type\":\"sensitive\"}\n");
    return 0;
  }

  if (strcmp(arg1, "text") == 0) {
    free(types);
    if (!emit_text(true)) printf("{\"type\":\"disarm\"}\n");
    return 0;
  }
  if (strncmp(arg1, "image/", 6) == 0) {
    free(types);
    if (!emit_image(arg1, true, image_dir)) printf("{\"type\":\"disarm\"}\n");
    return 0;
  }

  static const char *const IMG_MIMES[] = {
      "image/png", "image/jpeg", "image/webp",
      "image/gif", "image/bmp",  "image/tiff",
  };
  for (size_t i = 0; i < sizeof(IMG_MIMES) / sizeof(IMG_MIMES[0]); i++) {
    if (types && has_exact_line(types, IMG_MIMES[i])) {
      emit_image(IMG_MIMES[i], false, image_dir);
      free(types);
      return 0;
    }
  }

  bool is_text = false;
  if (types) {
    if (has_exact_line(types, "UTF8_STRING") ||
        has_exact_line(types, "STRING")) {
      is_text = true;
    } else {
      const char *p = types;
      while (*p) {
        if (strncmp(p, "text/", 5) == 0) {
          is_text = true;
          break;
        }
        const char *nl = strchr(p, '\n');
        if (!nl) break;
        p = nl + 1;
      }
    }
  }
  free(types);

  if (is_text) emit_text(false);
  return 0;
}
