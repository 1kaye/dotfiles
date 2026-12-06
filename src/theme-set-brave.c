#include "desktop_common.h"

/* Sync rendered brave-theme.json into /etc/brave/policies/managed/color.json
 * in-place so Brave's inotify policy watcher applies theme changes live. */

#define BRAVE_POLICY_PATH "/etc/brave/policies/managed/color.json"

int main(void) {
  char sh[PATH_MAX], src_path[PATH_MAX];
  get_state_home(sh, sizeof(sh));
  if (!path_join(src_path, sizeof(src_path), sh,
                 "desktop/current/theme/brave-theme.json")) {
    return 0;
  }

  size_t len = 0;
  char *data = read_file_alloc(src_path, &len);
  if (!data || len == 0) {
    free(data);
    return 0;
  }

  int fd = open(BRAVE_POLICY_PATH, O_WRONLY | O_TRUNC | O_CLOEXEC);
  if (fd < 0) {
    free(data);
    return 0;
  }

  size_t off = 0;
  while (off < len) {
    ssize_t w = write(fd, data + off, len - off);
    if (w < 0) {
      if (errno == EINTR) continue;
      break;
    }
    off += (size_t)w;
  }

  close(fd);
  free(data);
  return 0;
}
