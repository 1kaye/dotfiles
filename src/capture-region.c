#include "desktop_common.h"

/*
 * Prints the picked geometry in slurp's "X,Y WxH" format, or exits 1 when
 * cancelled. Also handles slurp keyboard-navigation bindings (--take-window,
 * --take-fullscreen, --select-window <next|prev|left|right|up|down>).
 */

#define MAX_RECTS 256
#define MAX_MONS 32

typedef struct {
  int x;
  int y;
  int w;
  int h;
  char name[128];
} Rect;

static bool rect_eq(const Rect *a, const Rect *b) {
  return a->x == b->x && a->y == b->y && a->w == b->w && a->h == b->h;
}

static bool parse_rect_str(const char *s, Rect *out) {
  if (!s) return false;
  int x = 0, y = 0, w = 0, h = 0;
  char extra = 0;
  if (sscanf(s, "%d,%d %dx%d%c", &x, &y, &w, &h, &extra) == 4 && w >= 0 &&
      h >= 0) {
    out->x = x;
    out->y = y;
    out->w = w;
    out->h = h;
    out->name[0] = '\0';
    return true;
  }
  return false;
}

static void format_rect(const Rect *r, char *out, size_t out_sz) {
  snprintf(out, out_sz, "%d,%d %dx%d", r->x, r->y, r->w, r->h);
}

static int get_monitor_rects(Rect *out, int max_n, int *vis_ws, int *vis_ws_n,
                             Rect *focused_out, bool *has_focused) {
  if (vis_ws_n) *vis_ws_n = 0;
  if (has_focused) *has_focused = false;
  char *mons = hypr_ipc_query("j/monitors");
  if (!mons) return 0;

  int n = 0;
  const char *p = json_skip_ws(mons);
  if (*p == '[') {
    const char *cur = p + 1;
    const char *es = NULL, *ee = NULL;
    while (json_array_next(&cur, &es, &ee)) {
      char mirror_of[64] = "none";
      const char *mvs = NULL;
      if (json_obj_find(es, "mirrorOf", &mvs, NULL) && *mvs == '"') {
        json_decode_string(mvs, mirror_of, sizeof(mirror_of));
      }
      bool laid_out = (strcmp(mirror_of, "none") == 0);

      int x = 0, y = 0, w = 0, h = 0, transform = 0;
      double scale = 1.0;
      bool focused = false;
      char name[128] = "";
      json_obj_get_int(es, "x", &x);
      json_obj_get_int(es, "y", &y);
      json_obj_get_int(es, "width", &w);
      json_obj_get_int(es, "height", &h);
      json_obj_get_int(es, "transform", &transform);
      json_obj_get_double(es, "scale", &scale);
      json_obj_get_bool(es, "focused", &focused);
      json_obj_get_str(es, "name", name, sizeof(name));
      if (scale <= 0.0) scale = 1.0;

      int lw = (int)floor((double)w / scale);
      int lh = (int)floor((double)h / scale);
      Rect r = {x, y, (transform == 1 || transform == 3) ? lh : lw,
                (transform == 1 || transform == 3) ? lw : lh, ""};
      snprintf(r.name, sizeof(r.name), "%s", name);

      if (focused && focused_out && has_focused) {
        *focused_out = r;
        *has_focused = true;
      }

      if (laid_out) {
        if (n < max_n) out[n++] = r;
        if (vis_ws && vis_ws_n && *vis_ws_n < MAX_MONS) {
          const char *aws = NULL;
          if (json_obj_find(es, "activeWorkspace", &aws, NULL)) {
            int wid = -1;
            if (json_obj_get_int(aws, "id", &wid)) {
              vis_ws[(*vis_ws_n)++] = wid;
            }
          }
        }
      }
    }
  }
  free(mons);
  return n;
}

static bool int_in_list(const int *arr, int n, int v) {
  for (int i = 0; i < n; i++) {
    if (arr[i] == v) return true;
  }
  return false;
}

static int cmp_rect_lex(const void *a, const void *b) {
  char sa[64], sb[64];
  format_rect((const Rect *)a, sa, sizeof(sa));
  format_rect((const Rect *)b, sb, sizeof(sb));
  return strcmp(sa, sb);
}

static int get_window_rects(Rect *out, int max_n) {
  Rect mons[MAX_MONS];
  int vis_ws[MAX_MONS];
  int vis_n = 0;
  get_monitor_rects(mons, MAX_MONS, vis_ws, &vis_n, NULL, NULL);

  char *clients = hypr_ipc_query("j/clients");
  if (!clients) return 0;

  int n = 0;
  const char *p = json_skip_ws(clients);
  if (*p == '[') {
    const char *cur = p + 1;
    const char *es = NULL, *ee = NULL;
    while (n < max_n && json_array_next(&cur, &es, &ee)) {
      bool hidden = false;
      json_obj_get_bool(es, "hidden", &hidden);
      if (hidden) continue;

      const char *ws_obj = NULL;
      int wid = -999999;
      if (!json_obj_find(es, "workspace", &ws_obj, NULL) ||
          !json_obj_get_int(ws_obj, "id", &wid) ||
          !int_in_list(vis_ws, vis_n, wid)) {
        continue;
      }

      int ax = 0, ay = 0, sw = 0, sh = 0;
      const char *at_v = NULL, *sz_v = NULL;
      if (!json_obj_find(es, "at", &at_v, NULL) ||
          !json_obj_find(es, "size", &sz_v, NULL)) {
        continue;
      }
      const char *ap = json_skip_ws(at_v);
      const char *sp = json_skip_ws(sz_v);
      if (*ap != '[' || *sp != '[') continue;
      if (sscanf(ap + 1, "%d , %d", &ax, &ay) != 2) continue;
      if (sscanf(sp + 1, "%d , %d", &sw, &sh) != 2) continue;

      Rect r = {ax, ay, sw, sh, ""};
      out[n++] = r;
    }
  }
  free(clients);

  /* Sort & deduplicate matching jq `unique` */
  if (n > 1) {
    qsort(out, (size_t)n, sizeof(Rect), cmp_rect_lex);
    int u = 0;
    for (int i = 0; i < n; i++) {
      if (u == 0 || !rect_eq(&out[u - 1], &out[i])) out[u++] = out[i];
    }
    n = u;
  }
  return n;
}

static bool resolve_rect_at(int x, int y, const Rect *cands, int n,
                            Rect *out) {
  bool found = false;
  long long smallest = 0;
  for (int i = 0; i < n; i++) {
    const Rect *r = &cands[i];
    if (x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h) {
      long long area = (long long)r->w * (long long)r->h;
      if (!found || area < smallest) {
        *out = *r;
        smallest = area;
        found = true;
      }
    }
  }
  return found;
}

typedef struct {
  int dist2;
  int fx;
  int fy;
} Probe;

static int cmp_probe(const void *a, const void *b) {
  const Probe *pa = (const Probe *)a;
  const Probe *pb = (const Probe *)b;
  if (pa->dist2 != pb->dist2) return pa->dist2 - pb->dist2;
  if (pa->fx != pb->fx) return pa->fx - pb->fx;
  return pa->fy - pb->fy;
}

static bool warp_point_in(const Rect *r, const Rect *cands, int n,
                          const Probe *probes, int nprobes, int *wx, int *wy) {
  for (int i = 0; i < nprobes; i++) {
    int x = r->x + (r->w * probes[i].fx) / 8;
    int y = r->y + (r->h * probes[i].fy) / 8;
    Rect hit;
    if (resolve_rect_at(x, y, cands, n, &hit) && rect_eq(&hit, r)) {
      *wx = x;
      *wy = y;
      return true;
    }
  }
  return false;
}

typedef struct {
  Rect rect;
  int wx;
  int wy;
} Reachable;

static int cmp_reading_order(const void *a, const void *b) {
  const Reachable *ra = (const Reachable *)a;
  const Reachable *rb = (const Reachable *)b;
  if (ra->rect.y != rb->rect.y) return ra->rect.y - rb->rect.y;
  return ra->rect.x - rb->rect.x;
}

static bool get_cursorpos(int *x_out, int *y_out) {
  char *cp = hypr_ipc_query("cursorpos");
  if (!cp) return false;
  int x = 0, y = 0;
  bool ok = (sscanf(cp, "%d , %d", &x, &y) == 2);
  free(cp);
  if (ok) {
    *x_out = x;
    *y_out = y;
  }
  return ok;
}

static bool geo_at_cursor(char *out, size_t out_sz) {
  out[0] = '\0';
  int cx = 0, cy = 0;
  Rect mons[MAX_MONS], wins[MAX_RECTS], focused;
  bool has_focused = false;
  int mn = get_monitor_rects(mons, MAX_MONS, NULL, NULL, &focused, &has_focused);
  int wn = get_window_rects(wins, MAX_RECTS);

  if (get_cursorpos(&cx, &cy)) {
    Rect hit;
    if (resolve_rect_at(cx, cy, wins, wn, &hit) ||
        resolve_rect_at(cx, cy, mons, mn, &hit)) {
      format_rect(&hit, out, out_sz);
      return true;
    }
  }
  if (has_focused) {
    format_rect(&focused, out, out_sz);
    return true;
  }
  return false;
}

static void touch_marker(const char *path) {
  int fd = open(path, O_CREAT | O_WRONLY | O_CLOEXEC, 0600);
  if (fd >= 0) close(fd);
}

static int handle_select_window(const char *direction) {
  if (proc_find_exact("slurp") == 0) return 0;

  int origin_x = 0, origin_y = 0;
  if (!get_cursorpos(&origin_x, &origin_y)) return 0;

  Rect cands[MAX_RECTS];
  int ncands = get_window_rects(cands, MAX_RECTS);
  if (ncands == 0) return 0;

  Probe probes[49];
  int np = 0;
  for (int fx = 1; fx <= 7; fx++) {
    for (int fy = 1; fy <= 7; fy++) {
      probes[np].dist2 = (fx - 4) * (fx - 4) + (fy - 4) * (fy - 4);
      probes[np].fx = fx;
      probes[np].fy = fy;
      np++;
    }
  }
  qsort(probes, (size_t)np, sizeof(Probe), cmp_probe);

  Reachable reach[MAX_RECTS];
  int nreach = 0;
  for (int i = 0; i < ncands; i++) {
    int wx = 0, wy = 0;
    if (warp_point_in(&cands[i], cands, ncands, probes, np, &wx, &wy)) {
      reach[nreach].rect = cands[i];
      reach[nreach].wx = wx;
      reach[nreach].wy = wy;
      nreach++;
    }
  }
  if (nreach == 0) return 0;

  qsort(reach, (size_t)nreach, sizeof(Reachable), cmp_reading_order);

  Rect current;
  bool has_current = resolve_rect_at(origin_x, origin_y, cands, ncands, &current);
  if (has_current) {
    origin_x = current.x + current.w / 2;
    origin_y = current.y + current.h / 2;
  }

  int target_idx = -1;
  if (strcmp(direction, "next") == 0 || strcmp(direction, "prev") == 0) {
    int cur_idx = -1;
    if (has_current) {
      for (int i = 0; i < nreach; i++) {
        if (rect_eq(&reach[i].rect, &current)) {
          cur_idx = i;
          break;
        }
      }
    }
    if (strcmp(direction, "next") == 0) {
      target_idx = (cur_idx + 1) % nreach;
    } else if (cur_idx == -1) {
      target_idx = nreach - 1;
    } else {
      target_idx = (cur_idx - 1 + nreach) % nreach;
    }
  } else if (strcmp(direction, "left") == 0 || strcmp(direction, "right") == 0 ||
             strcmp(direction, "up") == 0 || strcmp(direction, "down") == 0) {
    long long best_score = 0;
    for (int i = 0; i < nreach; i++) {
      if (has_current && rect_eq(&reach[i].rect, &current)) continue;
      int cx = reach[i].rect.x + reach[i].rect.w / 2;
      int cy = reach[i].rect.y + reach[i].rect.h / 2;
      long long primary = 0, perp = 0;
      if (strcmp(direction, "left") == 0) {
        primary = origin_x - cx;
        perp = cy - origin_y;
      } else if (strcmp(direction, "right") == 0) {
        primary = cx - origin_x;
        perp = cy - origin_y;
      } else if (strcmp(direction, "up") == 0) {
        primary = origin_y - cy;
        perp = cx - origin_x;
      } else {
        primary = cy - origin_y;
        perp = cx - origin_x;
      }
      if (primary <= 0) continue;
      if (perp < 0) perp = -perp;
      long long score = primary + perp * 2;
      if (target_idx < 0 || score < best_score) {
        best_score = score;
        target_idx = i;
      }
    }
  } else {
    return 1;
  }

  if (target_idx >= 0) {
    char cmd[256];
    snprintf(cmd, sizeof(cmd),
             "eval hl.dispatch(hl.dsp.cursor.move({ x = %d, y = %d }))",
             reach[target_idx].wx, reach[target_idx].wy);
    char *resp = hypr_ipc_query(cmd);
    free(resp);
  }
  return 0;
}

static void build_rects_text(const Rect *mons, int mn, const Rect *wins, int wn,
                             StrBuf *sb) {
  char line[64];
  for (int i = 0; i < mn; i++) {
    format_rect(&mons[i], line, sizeof(line));
    sb_append(sb, line);
    sb_append_ch(sb, '\n');
  }
  for (int i = 0; i < wn; i++) {
    format_rect(&wins[i], line, sizeof(line));
    sb_append(sb, line);
    sb_append_ch(sb, '\n');
  }
}

static void run_slurp_pick(bool restricted, const char *stdin_data,
                           const char *fs_marker, const char *win_marker,
                           char *sel_out, size_t sel_sz) {
  sel_out[0] = '\0';
  unlink(fs_marker);
  unlink(win_marker);

  char *sargv[4];
  int k = 0;
  sargv[k++] = "slurp";
  if (restricted) sargv[k++] = "-r";
  sargv[k] = NULL;

  char *out = NULL;
  run_cmd_stdin_alloc(sargv, stdin_data, stdin_data ? strlen(stdin_data) : 0, 0,
                      true, &out);
  if (out && out[0]) {
    snprintf(sel_out, sel_sz, "%s", out);
  }
  free(out);

  if (!sel_out[0] && access(fs_marker, F_OK) == 0) {
    unlink(fs_marker);
    Rect mons[MAX_MONS], focused;
    bool has_focused = false;
    get_monitor_rects(mons, MAX_MONS, NULL, NULL, &focused, &has_focused);
    if (has_focused) format_rect(&focused, sel_out, sel_sz);
  } else if (!sel_out[0] && access(win_marker, F_OK) == 0) {
    unlink(win_marker);
    geo_at_cursor(sel_out, sel_sz);
  }
}

static pid_t freeze_screen(void) {
  pid_t pid = fork();
  if (pid == 0) {
    int devnull = open("/dev/null", O_RDWR);
    if (devnull >= 0) {
      dup2(devnull, STDIN_FILENO);
      dup2(devnull, STDOUT_FILENO);
      dup2(devnull, STDERR_FILENO);
      if (devnull > STDERR_FILENO) close(devnull);
    }
    char *argv[] = {"hyprpicker", "-r", "-z", NULL};
    execvp(argv[0], argv);
    _exit(127);
  }
  if (pid > 0) sleep_ms(100);
  return pid;
}

int main(int argc, char **argv) {
  char rdir[PATH_MAX], fs_marker[PATH_MAX], win_marker[PATH_MAX];
  const char *env_r = getenv("XDG_RUNTIME_DIR");
  if (env_r && env_r[0]) {
    snprintf(rdir, sizeof(rdir), "%s", env_r);
  } else {
    snprintf(rdir, sizeof(rdir), "/tmp");
  }
  path_join(fs_marker, sizeof(fs_marker), rdir, "capture-region-fullscreen");
  path_join(win_marker, sizeof(win_marker), rdir, "capture-region-window");

  if (argc >= 2 && strcmp(argv[1], "--take-fullscreen") == 0) {
    if (proc_find_exact("slurp") == 0) return 0;
    touch_marker(fs_marker);
    proc_kill_exact("slurp", SIGTERM);
    return 0;
  }
  if (argc >= 2 && strcmp(argv[1], "--take-window") == 0) {
    if (proc_find_exact("slurp") == 0) return 0;
    touch_marker(win_marker);
    proc_kill_exact("slurp", SIGTERM);
    return 0;
  }
  if (argc >= 2 && strcmp(argv[1], "--select-window") == 0) {
    return handle_select_window(argc >= 3 ? argv[2] : "");
  }

  const char *mode = "smart";
  bool keep_freeze = false;
  bool match_monitor = false;
  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--keep-freeze") == 0) keep_freeze = true;
    else if (strcmp(argv[i], "--match-monitor") == 0) match_monitor = true;
    else mode = argv[i];
  }

  pid_t freeze_pid = -1;
  char selection[128] = "";

  if (strcmp(mode, "region") == 0) {
    freeze_pid = freeze_screen();
    run_slurp_pick(false, NULL, fs_marker, win_marker, selection,
                   sizeof(selection));
  } else if (strcmp(mode, "windows") == 0) {
    Rect mons[MAX_MONS], wins[MAX_RECTS];
    int mn = get_monitor_rects(mons, MAX_MONS, NULL, NULL, NULL, NULL);
    int wn = get_window_rects(wins, MAX_RECTS);
    StrBuf sb;
    sb_init(&sb);
    build_rects_text(mons, mn, wins, wn, &sb);
    freeze_pid = freeze_screen();
    run_slurp_pick(true, sb.data ? sb.data : "", fs_marker, win_marker,
                   selection, sizeof(selection));
    sb_free(&sb);
  } else if (strcmp(mode, "fullscreen") == 0) {
    Rect mons[MAX_MONS], focused;
    bool has_focused = false;
    get_monitor_rects(mons, MAX_MONS, NULL, NULL, &focused, &has_focused);
    if (has_focused) format_rect(&focused, selection, sizeof(selection));
  } else {
    Rect mons[MAX_MONS], wins[MAX_RECTS];
    int mn = get_monitor_rects(mons, MAX_MONS, NULL, NULL, NULL, NULL);
    int wn = get_window_rects(wins, MAX_RECTS);
    StrBuf sb;
    sb_init(&sb);
    build_rects_text(mons, mn, wins, wn, &sb);
    freeze_pid = freeze_screen();
    run_slurp_pick(false, sb.data ? sb.data : "", fs_marker, win_marker,
                   selection, sizeof(selection));
    sb_free(&sb);

    /* Snap bare click (area < 20px^2) to first containing rect (monitors then windows) */
    Rect sel_r;
    if (parse_rect_str(selection, &sel_r) &&
        (long long)sel_r.w * (long long)sel_r.h < 20) {
      bool snapped = false;
      for (int i = 0; i < mn && !snapped; i++) {
        if (sel_r.x >= mons[i].x && sel_r.x < mons[i].x + mons[i].w &&
            sel_r.y >= mons[i].y && sel_r.y < mons[i].y + mons[i].h) {
          format_rect(&mons[i], selection, sizeof(selection));
          snapped = true;
        }
      }
      for (int i = 0; i < wn && !snapped; i++) {
        if (sel_r.x >= wins[i].x && sel_r.x < wins[i].x + wins[i].w &&
            sel_r.y >= wins[i].y && sel_r.y < wins[i].y + wins[i].h) {
          format_rect(&wins[i], selection, sizeof(selection));
          snapped = true;
        }
      }
    }
  }

  if (keep_freeze) {
    if (freeze_pid > 0) printf("%ld\n", (long)freeze_pid);
    else printf("\n");
  } else if (freeze_pid > 0) {
    kill(freeze_pid, SIGTERM);
    while (waitpid(freeze_pid, NULL, 0) < 0 && errno == EINTR) {
    }
  }

  if (!selection[0]) return 1;

  if (match_monitor) {
    Rect mons[MAX_MONS];
    int mn = get_monitor_rects(mons, MAX_MONS, NULL, NULL, NULL, NULL);
    for (int i = 0; i < mn; i++) {
      char geo[64];
      format_rect(&mons[i], geo, sizeof(geo));
      if (strcmp(geo, selection) == 0 && mons[i].name[0]) {
        printf("monitor:%s\n", mons[i].name);
        return 0;
      }
    }
  }

  printf("%s\n", selection);
  return 0;
}
