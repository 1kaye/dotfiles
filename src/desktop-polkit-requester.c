/*
 * Identify the coding agent behind a waiting pkexec prompt.
 *
 * Scans this user's pkexec processes matching the command line shown in the
 * prompt, walks up each one's parent chain (and checks the first parent's
 * environment) to the first known agent, and prints:
 *
 *   <mark>\t<display name>\t<1 if -light.svg exists else 0>
 *
 * or nothing when no single agent is identified.
 */
#include "desktop_common.h"

typedef struct {
  const char *key;
  const char *mark;
  const char *name;
} AgentInfo;

static const AgentInfo AGENTS[] = {
    {"claude", "claude", "Claude"},
    {"codex", "codex", "Codex"},
    {"agy", "agy", "Antigravity"},
    {"grok", "grok", "Grok"},
    {"opencode", "opencode", "OpenCode"},
    {"cursor-agent", "cursor", "Cursor"},
    {"copilot", "copilot", "Copilot"},
    {"hermes", "hermes", "Hermes"},
    {"kimi", "kimi", "Kimi"},
    {"qwen", "qwen", "Qwen"},
    {"devin", "devin", "Devin"},
    {"muse", "muse", "Muse"},
    {"dsh", "deepseek", "DeepSeek"},
    {"mcode", "minimax", "MiniMax"},
};

static const char *const INTERPRETERS[] = {
    "node", "bun", "deno", "python", "python3",
};

typedef struct {
  const char *needle;
  bool exact;
  const char *agent_key;
} EnvAgentRule;

static const EnvAgentRule ENV_AGENTS[] = {
    {"CLAUDECODE=1", true, "claude"},
    {"AI_AGENT=claude-code", false, "claude"},
    {"ANTIGRAVITY_AGENT=1", true, "agy"},
    {"OPENCODE=1", true, "opencode"},
    {"CURSOR_AGENT=1", true, "cursor-agent"},
};

static const AgentInfo *find_agent(const char *key) {
  if (!key || !key[0]) return NULL;
  for (size_t i = 0; i < sizeof(AGENTS) / sizeof(AGENTS[0]); i++) {
    if (strcmp(AGENTS[i].key, key) == 0) return &AGENTS[i];
  }
  return NULL;
}

static bool is_interpreter(const char *comm) {
  for (size_t i = 0; i < sizeof(INTERPRETERS) / sizeof(INTERPRETERS[0]); i++) {
    if (strcmp(INTERPRETERS[i], comm) == 0) return true;
  }
  return false;
}

static const char *path_basename(const char *p) {
  const char *s = strrchr(p, '/');
  return s ? (s + 1) : p;
}

static bool is_all_digits(const char *s) {
  if (!s || !s[0]) return false;
  for (; *s; s++) {
    if (!isdigit((unsigned char)*s)) return false;
  }
  return true;
}

/* Parse NUL-separated /proc/<pid>/{cmdline,environ} into pointer array. */
static char *read_nul_fields(const char *path, char ***fields_out,
                             size_t *count_out) {
  *fields_out = NULL;
  *count_out = 0;
  size_t len = 0;
  char *buf = read_file_alloc(path, &len);
  if (!buf || len == 0) {
    free(buf);
    return NULL;
  }
  if (buf[len - 1] == '\0') len--;
  if (len == 0) {
    free(buf);
    return NULL;
  }

  size_t cnt = 1;
  for (size_t i = 0; i < len; i++) {
    if (buf[i] == '\0') cnt++;
  }
  char **fields = malloc(cnt * sizeof(char *));
  if (!fields) {
    free(buf);
    return NULL;
  }

  size_t idx = 0;
  fields[idx++] = buf;
  for (size_t i = 0; i < len; i++) {
    if (buf[i] == '\0' && idx < cnt) {
      fields[idx++] = buf + i + 1;
    }
  }
  *fields_out = fields;
  *count_out = idx;
  return buf;
}

static bool runs_shown(const char *pdir, const char *shown) {
  char path[PATH_MAX];
  if (!path_join(path, sizeof(path), pdir, "cmdline")) return false;

  char **argv = NULL;
  size_t argc = 0;
  char *raw_buf = read_nul_fields(path, &argv, &argc);
  if (!raw_buf) return false;

  size_t i = 1;
  while (i < argc) {
    if (strcmp(argv[i], "--") == 0) {
      i++;
      break;
    }
    if (strcmp(argv[i], "--user") == 0 || strcmp(argv[i], "-u") == 0) {
      i += 2;
    } else if (strncmp(argv[i], "--", 2) == 0) {
      i++;
    } else {
      break;
    }
  }

  if (i >= argc) {
    free(argv);
    free(raw_buf);
    return false;
  }

  const char *program = argv[i];
  StrBuf rest;
  sb_init(&rest);
  for (size_t j = i + 1; j < argc; j++) {
    sb_append_ch(&rest, ' ');
    sb_append(&rest, argv[j]);
  }
  const char *rest_s = rest.data ? rest.data : "";

  bool matched = false;
  size_t shown_len = strlen(shown);

  if (program[0] == '/') {
    StrBuf full;
    sb_init(&full);
    sb_append(&full, program);
    sb_append(&full, rest_s);
    const char *fs = full.data ? full.data : "";
    size_t flen = full.len;
    if (flen > 80) {
      char line[81];
      memcpy(line, fs, 38);
      memcpy(line + 38, " ... ", 5);
      memcpy(line + 43, fs + flen - 37, 37);
      line[80] = '\0';
      matched = (strcmp(line, shown) == 0);
    } else {
      matched = (strcmp(fs, shown) == 0);
    }
    sb_free(&full);
  } else {
    const char *clean =
        (strncmp(program, "./", 2) == 0) ? (program + 2) : program;
    StrBuf bare;
    sb_init(&bare);
    sb_append_ch(&bare, '/');
    sb_append(&bare, clean);
    sb_append(&bare, rest_s);
    const char *bs = bare.data ? bare.data : "";
    size_t blen = bare.len;

    if (shown_len >= blen &&
        memcmp(shown + shown_len - blen, bs, blen) == 0) {
      size_t prefix_len = shown_len - blen;
      if (memchr(shown, ' ', prefix_len) == NULL) {
        matched = true;
      }
    }

    if (!matched && shown_len == 80 && memcmp(shown + 38, " ... ", 5) == 0) {
      const char *sp = strchr(shown, ' ');
      size_t exe_len = sp ? (size_t)(sp - shown) : shown_len;
      size_t clen = strlen(clean);
      bool exe_ends = (exe_len >= clen + 1 &&
                       shown[exe_len - clen - 1] == '/' &&
                       memcmp(shown + exe_len - clen, clean, clen) == 0);
      size_t tail_len = blen > 37 ? 37 : blen;
      bool tail_ends =
          (shown_len >= tail_len &&
           memcmp(shown + shown_len - tail_len, bs + blen - tail_len,
                  tail_len) == 0);
      matched = exe_ends && tail_ends;
    }

    sb_free(&bare);
  }

  sb_free(&rest);
  free(argv);
  free(raw_buf);
  return matched;
}

static bool real_uid_matches(const char *pdir, uid_t target) {
  char path[PATH_MAX];
  if (!path_join(path, sizeof(path), pdir, "status")) return false;
  char *text = read_file_alloc(path, NULL);
  if (!text) return false;
  bool ok = false;
  const char *p = text;
  while (*p) {
    if (strncmp(p, "Uid:", 4) == 0) {
      const char *q = p + 4;
      while (*q == ' ' || *q == '\t') q++;
      if (isdigit((unsigned char)*q)) {
        char *end = NULL;
        unsigned long u = strtoul(q, &end, 10);
        if (end && end != q && (uid_t)u == target) ok = true;
      }
      break;
    }
    const char *nl = strchr(p, '\n');
    if (!nl) break;
    p = nl + 1;
  }
  free(text);
  return ok;
}

static pid_t parent_pid_of(const char *pdir) {
  char path[PATH_MAX], buf[1024];
  if (!path_join(path, sizeof(path), pdir, "stat")) return 0;
  if (!read_small_file(path, buf, sizeof(buf))) return 0;
  char *end = strrchr(buf, ')');
  if (!end || end[1] != ' ') return 0;
  const char *p = end + 2;
  /* Field 1 after ') ' is state, field 2 is ppid. */
  while (*p && *p != ' ') p++;
  while (*p == ' ') p++;
  if (!isdigit((unsigned char)*p)) return 0;
  return (pid_t)strtol(p, NULL, 10);
}

static const AgentInfo *agent_of(const char *proc_root, pid_t pid) {
  char pdir[PATH_MAX];
  snprintf(pdir, sizeof(pdir), "%s/%ld", proc_root, (long)pid);
  pid_t first = parent_pid_of(pdir);
  if (first <= 0) return NULL;

  pid_t cur = first;
  for (int depth = 0; depth < 64 && cur > 1; depth++) {
    char cdir[PATH_MAX], comm_path[PATH_MAX], comm[256];
    snprintf(cdir, sizeof(cdir), "%s/%ld", proc_root, (long)cur);
    if (!path_join(comm_path, sizeof(comm_path), cdir, "comm")) break;
    if (!read_small_file(comm_path, comm, sizeof(comm)) || !comm[0]) break;

    const AgentInfo *a = find_agent(comm);
    if (a) return a;

    if (is_interpreter(comm)) {
      char cmd_path[PATH_MAX];
      if (path_join(cmd_path, sizeof(cmd_path), cdir, "cmdline")) {
        char **argv = NULL;
        size_t argc = 0;
        char *rb = read_nul_fields(cmd_path, &argv, &argc);
        if (rb) {
          if (argc >= 2) {
            a = find_agent(path_basename(argv[1]));
          }
          free(argv);
          free(rb);
          if (a) return a;
        }
      }
    }

    pid_t nxt = parent_pid_of(cdir);
    if (nxt <= 0 || nxt == cur) break;
    cur = nxt;
  }

  /* Environment fallback on the direct parent of pkexec. */
  char env_path[PATH_MAX];
  snprintf(env_path, sizeof(env_path), "%s/%ld/environ", proc_root,
           (long)first);
  char **envv = NULL;
  size_t envc = 0;
  char *eb = read_nul_fields(env_path, &envv, &envc);
  const AgentInfo *found = NULL;
  if (eb) {
    for (size_t i = 0; i < envc && !found; i++) {
      for (size_t r = 0; r < sizeof(ENV_AGENTS) / sizeof(ENV_AGENTS[0]); r++) {
        if (ENV_AGENTS[r].exact) {
          if (strcmp(envv[i], ENV_AGENTS[r].needle) == 0) {
            found = find_agent(ENV_AGENTS[r].agent_key);
            break;
          }
        } else {
          if (strncmp(envv[i], ENV_AGENTS[r].needle,
                      strlen(ENV_AGENTS[r].needle)) == 0) {
            found = find_agent(ENV_AGENTS[r].agent_key);
            break;
          }
        }
      }
    }
    free(envv);
    free(eb);
  }
  return found;
}

int main(int argc, char **argv) {
  if (argc < 2 || !argv[1][0]) return 0;
  const char *shown = argv[1];

  char assets_dir[PATH_MAX];
  if (argc >= 3 && argv[2][0]) {
    snprintf(assets_dir, sizeof(assets_dir), "%s", argv[2]);
  } else {
    char cfg[PATH_MAX];
    get_config_home(cfg, sizeof(cfg));
    path_join(assets_dir, sizeof(assets_dir), cfg,
              "quickshell/plugins/agents/assets");
  }

  const char *proc_root = getenv("DESKTOP_PROC_ROOT");
  if (!proc_root || !proc_root[0]) proc_root = "/proc";

  uid_t uid = getuid();
  DIR *d = opendir(proc_root);
  if (!d) return 0;

  bool any_found = false;
  bool ambiguous = false;
  const AgentInfo *result = NULL;

  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (!is_all_digits(ent->d_name)) continue;

    char pdir[PATH_MAX], comm_path[PATH_MAX], comm[256];
    if (!path_join(pdir, sizeof(pdir), proc_root, ent->d_name)) continue;
    if (!dir_exists(pdir)) continue;
    if (!path_join(comm_path, sizeof(comm_path), pdir, "comm")) continue;
    if (!read_small_file(comm_path, comm, sizeof(comm))) continue;
    if (strcmp(comm, "pkexec") != 0) continue;
    if (!real_uid_matches(pdir, uid)) continue;
    if (!runs_shown(pdir, shown)) continue;

    const AgentInfo *a = agent_of(proc_root, (pid_t)strtol(ent->d_name, NULL, 10));
    if (!any_found) {
      any_found = true;
      result = a;
    } else if (result != a) {
      ambiguous = true;
      break;
    }
  }
  closedir(d);

  if (any_found && !ambiguous && result != NULL) {
    char light_svg[PATH_MAX], light_name[128];
    snprintf(light_name, sizeof(light_name), "%s-light.svg", result->mark);
    int has_light =
        (path_join(light_svg, sizeof(light_svg), assets_dir, light_name) &&
         file_exists_regular(light_svg))
            ? 1
            : 0;
    printf("%s\t%s\t%d\n", result->mark, result->name, has_light);
  }
  return 0;
}
