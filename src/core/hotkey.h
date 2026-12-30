// A configurable global hotkey: one or more modifiers plus one key, kept as text such as
// "Ctrl+Alt+W". Key names are the canonical ones listed in hotkeyKeyValid(); the UI maps
// key presses to them and each platform maps them to its own key codes.
#pragma once
#include <string>

namespace wimanp {

enum HotkeyMod { kHotkeyCtrl = 1, kHotkeyAlt = 2, kHotkeyShift = 4, kHotkeyWin = 8 };

// The configurable actions, in the order they are stored and shown.
enum HotkeyAction { kHotkeyPlay = 0, kHotkeyPause, kHotkeyNext, kHotkeyPrevious, kHotkeyCount };

struct Hotkey {
  int mods = 0;     // HotkeyMod bits
  std::string key;  // "A".."Z", "0".."9", "F1".."F12", "Space", "Left", "Right", "Up", "Down",
                    // "Home", "End", "PageUp", "PageDown", "Insert", "Delete"
  bool operator==(const Hotkey& o) const { return mods == o.mods && key == o.key; }
  bool operator!=(const Hotkey& o) const { return !(*this == o); }
};

inline bool hotkeyKeyValid(const std::string& k) {
  if (k.size() == 1) return (k[0] >= 'A' && k[0] <= 'Z') || (k[0] >= '0' && k[0] <= '9');
  if (k.size() >= 2 && k.size() <= 3 && k[0] == 'F') {
    int n = 0;
    for (size_t i = 1; i < k.size(); ++i) {
      if (k[i] < '0' || k[i] > '9') return false;
      n = n * 10 + (k[i] - '0');
    }
    return n >= 1 && n <= 12 && k[1] != '0';
  }
  for (const char* n : {"Space", "Left", "Right", "Up", "Down", "Home", "End", "PageUp", "PageDown", "Insert", "Delete"})
    if (k == n) return true;
  return false;
}

// A hotkey is usable when it has Ctrl, Alt or Win (Shift alone would swallow ordinary
// typing in every other program) and a known key.
inline bool hotkeyValid(const Hotkey& h) {
  return (h.mods & (kHotkeyCtrl | kHotkeyAlt | kHotkeyWin)) != 0 && hotkeyKeyValid(h.key);
}

inline std::string hotkeyToString(const Hotkey& h) {
  std::string s;
  if (h.mods & kHotkeyCtrl) s += "Ctrl+";
  if (h.mods & kHotkeyAlt) s += "Alt+";
  if (h.mods & kHotkeyShift) s += "Shift+";
  if (h.mods & kHotkeyWin) s += "Win+";
  return s + h.key;
}

inline bool hotkeyFromString(const std::string& s, Hotkey& out) {
  Hotkey h;
  size_t pos = 0;
  for (;;) {
    size_t plus = s.find('+', pos);
    std::string part = s.substr(pos, plus == std::string::npos ? std::string::npos : plus - pos);
    if (plus == std::string::npos) {
      h.key = part;
      break;
    }
    if (part == "Ctrl") h.mods |= kHotkeyCtrl;
    else if (part == "Alt") h.mods |= kHotkeyAlt;
    else if (part == "Shift") h.mods |= kHotkeyShift;
    else if (part == "Win") h.mods |= kHotkeyWin;
    else return false;
    pos = plus + 1;
  }
  if (!hotkeyValid(h)) return false;
  out = h;
  return true;
}

}  // namespace wimanp
