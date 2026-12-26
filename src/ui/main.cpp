// WimAnp entry point.
//   wimanp [--enqueue] [files/folders/playlists/URLs...]
// Diagnostics (for automated checks):
//   --log <file>            write log output to a file
//   --status-every <sec>    log playback status periodically
//   --quit-after <sec>      exit after the given time
//   --screenshot <file.bmp> save a screenshot of the window (see --screenshot-at <sec>)
#include <SDL3/SDL_main.h>

#include "ui/app.h"

int main(int argc, char** argv) {
  ui::App app;
  return app.run(argc, argv);
}
