#include "desktop_common.h"

/*
 * Print PulseAudio/PipeWire sink or source availability for the desktop shell.
 * Usage: audio-sink-availability [sources]
 * Output: "<name>\t<0|1>\n" per sink/source.
 */

static void emit_entry(const char *name, int port_count, bool available) {
  if (!name || !name[0]) return;
  printf("%s\t%d\n", name, (port_count == 0 || available) ? 1 : 0);
}

int main(int argc, char **argv) {
  const char *kind = "sinks";
  const char *header = "Sink #";
  if (argc >= 2 && strcmp(argv[1], "sources") == 0) {
    kind = "sources";
    header = "Source #";
  }
  size_t header_len = strlen(header);

  setenv("LC_ALL", "C", 1);

  char *pa_argv[] = {"pactl", "list", (char *)kind, NULL};
  char *out = NULL;
  run_cmd_alloc(pa_argv, 3000, true, &out);
  if (!out) return 0;

  char name[512] = "";
  bool in_ports = false;
  int port_count = 0;
  bool available = false;

  char *p = out;
  while (*p) {
    char *nl = strchr(p, '\n');
    if (nl) *nl = '\0';
    size_t len = strlen(p);
    if (len > 0 && p[len - 1] == '\r') p[--len] = '\0';

    if (strncmp(p, header, header_len) == 0) {
      emit_entry(name, port_count, available);
      name[0] = '\0';
      in_ports = false;
      port_count = 0;
      available = false;
    } else {
      const char *q = p;
      while (*q == ' ' || *q == '\t') q++;

      if (strncmp(q, "Name:", 5) == 0) {
        const char *v = q + 5;
        while (*v == ' ' || *v == '\t') v++;
        size_t i = 0;
        while (v[i] && v[i] != ' ' && v[i] != '\t' && i + 1 < sizeof(name)) {
          name[i] = v[i];
          i++;
        }
        name[i] = '\0';
      } else if (strcmp(q, "Ports:") == 0) {
        in_ports = true;
      } else if (in_ports && strncmp(p, "\tActive Port:", 13) == 0) {
        in_ports = false;
      } else if (in_ports && p[0] == '\t' && p[1] == '\t') {
        port_count++;
        if (strstr(p, "not available") == NULL) available = true;
      }
    }

    if (!nl) break;
    p = nl + 1;
  }

  emit_entry(name, port_count, available);
  free(out);
  return 0;
}
