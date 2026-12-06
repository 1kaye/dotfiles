#include "desktop_common.h"

static void notify_shell(void) {
  const char *args[] = {"panel", "refresh", "audio"};
  qs_ipc_call_detached(3, args);
}

static int run_wpctl(char *const argv[]) {
  return run_cmd_capture(argv, 2000, NULL, 0);
}

int main(int argc, char **argv) {
  const char *action = (argc >= 2 && argv[1][0]) ? argv[1] : "status";

  if (strcmp(action, "up") == 0 || strcmp(action, "raise") == 0 ||
      strcmp(action, "+5") == 0 || strcmp(action, "+5%") == 0) {
    char *u[] = {"wpctl", "set-mute", "@DEFAULT_AUDIO_SINK@", "0", NULL};
    char *v[] = {"wpctl", "set-volume", "-l", "1.0", "@DEFAULT_AUDIO_SINK@",
                 "5%+", NULL};
    int rc = run_wpctl(u);
    if (rc != 0) return rc;
    rc = run_wpctl(v);
    if (rc != 0) return rc;
    notify_shell();
    return 0;
  }

  if (strcmp(action, "down") == 0 || strcmp(action, "lower") == 0 ||
      strcmp(action, "-5") == 0 || strcmp(action, "5%-") == 0) {
    char *u[] = {"wpctl", "set-mute", "@DEFAULT_AUDIO_SINK@", "0", NULL};
    char *v[] = {"wpctl", "set-volume", "-l", "1.0", "@DEFAULT_AUDIO_SINK@",
                 "5%-", NULL};
    int rc = run_wpctl(u);
    if (rc != 0) return rc;
    rc = run_wpctl(v);
    if (rc != 0) return rc;
    notify_shell();
    return 0;
  }

  if (strcmp(action, "up-small") == 0 || strcmp(action, "+1") == 0 ||
      strcmp(action, "+1%") == 0) {
    char *u[] = {"wpctl", "set-mute", "@DEFAULT_AUDIO_SINK@", "0", NULL};
    char *v[] = {"wpctl", "set-volume", "-l", "1.0", "@DEFAULT_AUDIO_SINK@",
                 "1%+", NULL};
    int rc = run_wpctl(u);
    if (rc != 0) return rc;
    rc = run_wpctl(v);
    if (rc != 0) return rc;
    notify_shell();
    return 0;
  }

  if (strcmp(action, "down-small") == 0 || strcmp(action, "-1") == 0 ||
      strcmp(action, "1%-") == 0) {
    char *u[] = {"wpctl", "set-mute", "@DEFAULT_AUDIO_SINK@", "0", NULL};
    char *v[] = {"wpctl", "set-volume", "-l", "1.0", "@DEFAULT_AUDIO_SINK@",
                 "1%-", NULL};
    int rc = run_wpctl(u);
    if (rc != 0) return rc;
    rc = run_wpctl(v);
    if (rc != 0) return rc;
    notify_shell();
    return 0;
  }

  if (strcmp(action, "mute") == 0 || strcmp(action, "mute-toggle") == 0) {
    char *m[] = {"wpctl", "set-mute", "@DEFAULT_AUDIO_SINK@", "toggle", NULL};
    int rc = run_wpctl(m);
    if (rc != 0) return rc;
    notify_shell();
    return 0;
  }

  if (strcmp(action, "mic-mute") == 0) {
    char *m[] = {"wpctl", "set-mute", "@DEFAULT_AUDIO_SOURCE@", "toggle", NULL};
    int rc = run_wpctl(m);
    if (rc != 0) return rc;
    notify_shell();
    return 0;
  }

  if (strcmp(action, "status") == 0) {
    char *s[] = {"wpctl", "get-volume", "@DEFAULT_AUDIO_SINK@", NULL};
    execvp(s[0], s);
    perror("wpctl");
    return 127;
  }

  fprintf(
      stderr,
      "Usage: audio-volume <up|down|up-small|down-small|mute|mic-mute|status>\n");
  return 2;
}
