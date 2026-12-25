// Entry point: initializes framing state and serves a connected socket handed over by supervisor.
#include <cstdlib>
#include <cstring>

#include "request.h"
#include "util.h"

int main(int argc, char **argv) {
  struct frame f;
  frame_reset(&f);
  frame_tag(&f, (unsigned)argc);
  if (argc > 1) {
    frame_fill(&f, argv[1], strlen(argv[1]));
  }
  maintenance_sync();
  int sock = argc > 2 ? atoi(argv[2]) : 0;
  return serve_once(sock) >= 0 ? 0 : 1;
}
