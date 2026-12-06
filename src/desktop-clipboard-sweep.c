/*
 * Sweeps orphaned files in clipboard-images/ no longer referenced by
 * clipboard-history.json. Runs under the same .lock as
 * desktop-clipboard-capture and fails safe on missing or malformed history.
 */
#include "desktop_common.h"
#include <sys/file.h>

typedef struct {
  char **items;
  size_t count;
  size_t cap;
} StrSet;

static bool strset_has(const StrSet *set, const char *s) {
  for (size_t i = 0; i < set->count; i++) {
    if (strcmp(set->items[i], s) == 0) return true;
  }
  return false;
}

static bool strset_add(StrSet *set, const char *s) {
  if (!s || !s[0]) return true;
  if (strset_has(set, s)) return true;
  if (set->count == set->cap) {
    size_t nc = set->cap ? set->cap * 2 : 32;
    char **ni = realloc(set->items, nc * sizeof(char *));
    if (!ni) return false;
    set->items = ni;
    set->cap = nc;
  }
  char *dup = strdup(s);
  if (!dup) return false;
  set->items[set->count++] = dup;
  return true;
}

static void strset_free(StrSet *set) {
  for (size_t i = 0; i < set->count; i++) free(set->items[i]);
  free(set->items);
  set->items = NULL;
  set->count = set->cap = 0;
}

static char *read_fd_all(int fd, size_t max_bytes) {
  size_t cap = 4096, len = 0;
  char *buf = malloc(cap);
  if (!buf) return NULL;
  for (;;) {
    if (len + 2048 >= cap) {
      if (cap >= max_bytes) {
        free(buf);
        return NULL;
      }
      size_t nc = cap * 2;
      if (nc > max_bytes) nc = max_bytes;
      char *nb = realloc(buf, nc);
      if (!nb) {
        free(buf);
        return NULL;
      }
      buf = nb;
      cap = nc;
    }
    ssize_t n = read(fd, buf + len, cap - 1 - len);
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

/* Verify the top-level JSON document is a complete, closed JSON array. */
static bool validate_json_array(const char *s) {
  const char *p = json_skip_ws(s);
  if (*p != '[') return false;
  const char *end = json_skip_value(p);
  if (!end || end <= p || end[-1] != ']') return false;
  end = json_skip_ws(end);
  return *end == '\0';
}

int main(int argc, char **argv) {
  umask(077);
  if (argc < 3) return 0;
  const char *history_path = argv[1];
  const char *image_dir = argv[2];

  struct stat hst;
  if (lstat(history_path, &hst) != 0 || !S_ISREG(hst.st_mode) ||
      !dir_exists(image_dir)) {
    return 0;
  }

  /* Fast-path: skip locking and parsing when no image files exist. */
  DIR *d = opendir(image_dir);
  if (!d) return 0;
  bool any_file = false;
  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (ent->d_name[0] != '.') {
      any_file = true;
      break;
    }
  }
  closedir(d);
  if (!any_file) return 0;

  char lock_path[PATH_MAX];
  if (!path_join(lock_path, sizeof(lock_path), image_dir, ".lock")) return 0;
  int lfd = open(lock_path, O_CREAT | O_RDWR | O_NOFOLLOW | O_CLOEXEC, 0600);
  if (lfd < 0) return 0;
  if (flock(lfd, LOCK_EX) < 0) {
    close(lfd);
    return 0;
  }

  int hfd = open(history_path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
  if (hfd < 0) {
    close(lfd);
    return 0;
  }
  char *hbuf = read_fd_all(hfd, 32 * 1024 * 1024);
  close(hfd);
  if (!hbuf || !validate_json_array(hbuf)) {
    free(hbuf);
    close(lfd);
    return 0;
  }

  StrSet keep = {0};
  bool oom = false;

  const char *cur = json_skip_ws(hbuf);
  if (*cur == '[') cur++;
  const char *es = NULL, *ee = NULL;
  while (json_array_next(&cur, &es, &ee)) {
    const char *obj = json_skip_ws(es);
    if (*obj != '{') continue;

    char tp[32] = "";
    if (!json_obj_get_str(obj, "type", tp, sizeof(tp))) {
      json_obj_get_str(obj, "kind", tp, sizeof(tp));
    }
    if (strcmp(tp, "image") != 0) continue;

    char p[PATH_MAX] = "";
    if (!json_obj_get_str(obj, "path", p, sizeof(p)) || !p[0]) continue;

    if (!strset_add(&keep, p)) {
      oom = true;
      break;
    }
    char *rp = realpath(p, NULL);
    if (rp) {
      bool ok = strset_add(&keep, rp);
      free(rp);
      if (!ok) {
        oom = true;
        break;
      }
    }
  }
  free(hbuf);

  if (oom) {
    strset_free(&keep);
    close(lfd);
    return 0;
  }

  time_t cutoff = time(NULL) - 60;
  d = opendir(image_dir);
  if (d) {
    while ((ent = readdir(d)) != NULL) {
      if (strncmp(ent->d_name, ".gen.tmp.", 9) == 0) {
        char gtmp[PATH_MAX];
        if (path_join(gtmp, sizeof(gtmp), image_dir, ent->d_name)) unlink(gtmp);
        continue;
      }
      if (ent->d_name[0] == '.') continue;

      char full[PATH_MAX];
      if (!path_join(full, sizeof(full), image_dir, ent->d_name)) continue;

      struct stat lst;
      if (lstat(full, &lst) != 0 || !S_ISREG(lst.st_mode)) continue;
      if (strset_has(&keep, full)) continue;

      char *rp = realpath(full, NULL);
      bool kept = (rp && strset_has(&keep, rp));
      free(rp);
      if (kept) continue;

      if (lst.st_mtime < cutoff) unlink(full);
    }
    closedir(d);
  }

  strset_free(&keep);
  close(lfd);
  return 0;
}
