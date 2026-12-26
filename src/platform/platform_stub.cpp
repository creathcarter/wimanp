// Placeholder platform layer for systems without a dedicated implementation yet
// (macOS, Linux). Everything degrades gracefully: no tray, no global keys,
// no single-instance forwarding.
#include <cstdlib>

#include "platform/platform.h"

namespace platform {

namespace {

class StubPlatform : public Platform {
 public:
  bool acquireSingleInstance() override { return true; }
  bool forwardToPrimary(const OpenRequest&) override { return false; }
  void attach(SDL_Window*) override {}
  bool showTray(const std::string&) override { return false; }
  void hideTray() override {}
  void setGlobalHotkeys(bool, bool) override {}
  std::vector<Command> takeCommands() override { return {}; }
  std::vector<OpenRequest> takeOpenRequests() override { return {}; }
  std::vector<std::string> fontDirectories() override {
    std::vector<std::string> dirs;
#if defined(__APPLE__)
    dirs = {"/System/Library/Fonts", "/Library/Fonts"};
    if (const char* h = std::getenv("HOME")) dirs.push_back(std::string(h) + "/Library/Fonts");
#else
    dirs = {"/usr/share/fonts", "/usr/local/share/fonts"};
    if (const char* h = std::getenv("HOME")) {
      dirs.push_back(std::string(h) + "/.fonts");
      dirs.push_back(std::string(h) + "/.local/share/fonts");
    }
#endif
    return dirs;
  }
};

}  // namespace

std::unique_ptr<Platform> createPlatform() { return std::make_unique<StubPlatform>(); }

}  // namespace platform
