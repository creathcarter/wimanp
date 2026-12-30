// Persistent user settings, stored as a simple "key=value" UTF-8 text file.
#pragma once
#include <cstdint>
#include <string>

#include "core/hotkey.h"

namespace wimanp {

enum class ReplayGainMode { Off = 0, Track = 1, Album = 2 };

struct Settings {
  // Theme: background, accent, panels, text (0xRRGGBB).
  uint32_t colors[4] = {0x141414, 0xff5000, 0x283048, 0x9696b4};
  std::string fontPath;      // empty = bundled Noto Sans
  std::string fontName;      // display name for the options panel

  // Audio
  std::string outputDevice;  // empty = system default
  ReplayGainMode replayGain = ReplayGainMode::Off;
  float volume = 0.8f;       // 0..1

  // System
  bool minimizeToTray = true;
  bool globalHotkeys = true;
  // Global hotkeys besides the media keys: play, pause, next, previous.
  Hotkey hotkeys[kHotkeyCount] = {{kHotkeyCtrl | kHotkeyAlt, "W"}, {kHotkeyCtrl | kHotkeyAlt, "E"},
                                  {kHotkeyCtrl | kHotkeyAlt, "R"}, {kHotkeyCtrl | kHotkeyAlt, "Q"}};

  // Player / window state
  bool shuffle = false;
  bool repeat = false;
  int windowW = 0, windowH = 0;  // logical px, 0 = default
  bool collapsed = false;
  int spectrumH = -1;  // logical px; -1 = full height
  bool visOpen = true;  // spectrum shown
  int infoMode = 0;
  bool timeRemaining = false;
  int currentIndex = -1;

  bool load(const std::string& path);
  bool save(const std::string& path) const;
};

}  // namespace wimanp
