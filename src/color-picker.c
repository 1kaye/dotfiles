#include "desktop_common.h"

/* Pick a hex color from the screen and copy it to the clipboard. */

int main(void) {
  if (proc_kill_exact("hyprpicker", SIGTERM)) return 0;
  char *argv[] = {"hyprpicker", "-a", NULL};
  execvp(argv[0], argv);
  perror("hyprpicker");
  return 127;
}
