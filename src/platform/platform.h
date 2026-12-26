// OS integration that SDL does not cover: tray icon, global hotkeys, single-instance IPC,
// shell (file manager) integration and font folders. One implementation per OS:
//   platform_win.cpp  - Windows
//   platform_stub.cpp - other systems (no-op until implemented)
#pragma once
#include <memory>
#include <string>
#include <vector>

struct SDL_Window;

namespace platform {

enum class Command { PlayPause, Play, Pause, Stop, Next, Previous, Restore, Exit };

struct OpenRequest {
  bool enqueue = false;               // true: append; false: replace playlist and play
  std::vector<std::string> paths;     // absolute UTF-8 paths or URLs
};

class Platform {
 public:
  virtual ~Platform() = default;

  // Single instance. Returns true if this process is the primary instance.
  virtual bool acquireSingleInstance() = 0;
  // Sends a request to the primary instance. Returns true if it was delivered.
  virtual bool forwardToPrimary(const OpenRequest& req) = 0;

  // Called once the main window exists.
  virtual void attach(SDL_Window* window) = 0;
  // Logs OS state relevant to drag-and-drop (COM apartment, drop target).
  virtual void logDropDiagnostics(const char* when) {}
  // Must be called regularly from the main thread (after SDL has pumped events).
  virtual void poll() {}

  // Tray icon. showTray returns false if the tray is unavailable.
  virtual bool showTray(const std::string& tooltip) = 0;
  virtual void hideTray() = 0;
  virtual void setTrayTooltip(const std::string& tooltip) {}

  // Global hotkeys. Media keys are always registered; `extraHotkeys` toggles the
  // Ctrl+Alt set (Q previous, W play, E pause, R next). Failures are logged, never fatal.
  virtual void setGlobalHotkeys(bool mediaKeys, bool extraHotkeys) = 0;

  // Commands and open requests collected since the last call.
  virtual std::vector<Command> takeCommands() = 0;
  virtual std::vector<OpenRequest> takeOpenRequests() = 0;

  // Shell integration (Explorer context menu + file associations, per-user).
  virtual bool shellIntegrationSupported() const { return false; }
  virtual bool registerShellIntegration(std::string& message) { message = "not supported"; return false; }
  virtual bool unregisterShellIntegration(std::string& message) { message = "not supported"; return false; }
  virtual bool shellIntegrationRegistered() { return false; }

  // Folders containing installed fonts.
  virtual std::vector<std::string> fontDirectories() = 0;
};

std::unique_ptr<Platform> createPlatform();

}  // namespace platform
