#include "desktop_common.h"

#define MAX_PIDS 512

static bool pid_seen(const int *pids, int count, int p) {
  for (int i = 0; i < count; i++) {
    if (pids[i] == p) return true;
  }
  return false;
}

int main(int argc, char **argv) {
  bool wait_exit = (argc >= 2 && strcmp(argv[1], "--wait") == 0);

  char *clients = hypr_ipc_query("j/clients");
  if (!clients) return 1;

  int pids[MAX_PIDS];
  int pid_count = 0;
  int addr_count = 0;

  StrBuf lua_batch, raw_batch;
  sb_init(&lua_batch);
  sb_init(&raw_batch);

  const char *p = json_skip_ws(clients);
  if (*p == '[') {
    const char *cur = p + 1;
    const char *es = NULL, *ee = NULL;
    while (json_array_next(&cur, &es, &ee)) {
      int pid = 0;
      if (wait_exit && json_obj_get_int(es, "pid", &pid) && pid > 0 &&
          pid_count < MAX_PIDS && !pid_seen(pids, pid_count, pid)) {
        pids[pid_count++] = pid;
      }

      char addr[128] = "";
      if (json_obj_get_str(es, "address", addr, sizeof(addr)) && addr[0]) {
        if (addr_count > 0) {
          sb_append(&lua_batch, " ; ");
          sb_append(&raw_batch, " ; ");
        }
        char item[256];
        snprintf(item, sizeof(item),
                 "dispatch hl.dsp.window.close({ window = \"address:%s\" })",
                 addr);
        sb_append(&lua_batch, item);
        snprintf(item, sizeof(item), "dispatch closewindow address:%s", addr);
        sb_append(&raw_batch, item);
        addr_count++;
      }
    }
  }
  free(clients);

  pid_t waiter = -1;
  if (wait_exit && pid_count > 0 && cmd_in_path("pidwait")) {
    StrBuf pid_csv;
    sb_init(&pid_csv);
    for (int i = 0; i < pid_count; i++) {
      char num[24];
      snprintf(num, sizeof(num), "%s%d", i > 0 ? "," : "", pids[i]);
      sb_append(&pid_csv, num);
    }
    char uid_str[32];
    snprintf(uid_str, sizeof(uid_str), "%u", (unsigned)getuid());
    waiter = fork();
    if (waiter == 0) {
      int devnull = open("/dev/null", O_RDWR);
      if (devnull >= 0) {
        dup2(devnull, STDIN_FILENO);
        dup2(devnull, STDOUT_FILENO);
        dup2(devnull, STDERR_FILENO);
        if (devnull > STDERR_FILENO) close(devnull);
      }
      char *wargv[] = {"pidwait", "--euid", uid_str, "--pid", pid_csv.data,
                       NULL};
      execvp(wargv[0], wargv);
      _exit(127);
    }
    sb_free(&pid_csv);
  }

  if (addr_count > 0) {
    if (hypr_batch_query(lua_batch.data, addr_count) != 0) {
      hypr_batch_query(raw_batch.data, addr_count);
    }
  }
  sb_free(&lua_batch);
  sb_free(&raw_batch);

  if (!hypr_dispatch_try("desktop.workspaces.focus(1)", NULL)) {
    hypr_dispatch_try("workspaces.focus(1)", "workspace 1");
  }

  if (waiter > 0) {
    int st = 0;
    while (waitpid(waiter, &st, 0) < 0 && errno == EINTR) {
    }
  }

  return 0;
}
