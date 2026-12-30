#include "core/settings.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>

#include "core/util.h"

namespace wimanp {

static const char* kColorKeys[4] = {"color_background", "color_accent", "color_panel", "color_text"};

const char* kHotkeyKeys[kHotkeyCount] = {"hotkey_play", "hotkey_pause", "hotkey_next", "hotkey_previous"};

bool Settings::load(const std::string& path) {
  std::vector<char> data;
  if (!readFileBytes(path, data)) return false;
  std::map<std::string, std::string> kv;
  std::istringstream in(std::string(data.begin(), data.end()));
  std::string line;
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    auto eq = line.find('=');
    if (eq == std::string::npos || line[0] == '#') continue;
    kv[trim(line.substr(0, eq))] = trim(line.substr(eq + 1));
  }
  auto has = [&](const char* k) { return kv.count(k) > 0; };
  auto i = [&](const char* k, int def) { return has(k) ? std::atoi(kv[k].c_str()) : def; };
  auto b = [&](const char* k, bool def) { return has(k) ? kv[k] == "1" : def; };
  for (int c = 0; c < 4; ++c)
    if (has(kColorKeys[c])) {
      std::string v = kv[kColorKeys[c]];
      if (!v.empty() && v[0] == '#') v.erase(0, 1);
      if (v.size() == 6) colors[c] = (uint32_t)std::strtoul(v.c_str(), nullptr, 16);
    }
  if (has("font_path")) fontPath = kv["font_path"];
  if (has("font_name")) fontName = kv["font_name"];
  if (has("output_device")) outputDevice = kv["output_device"];
  int rg = i("replaygain", 0);
  replayGain = (ReplayGainMode)(rg < 0 || rg > 2 ? 0 : rg);
  if (has("volume")) volume = (float)std::atof(kv["volume"].c_str());
  if (volume < 0) volume = 0;
  if (volume > 1) volume = 1;
  minimizeToTray = b("minimize_to_tray", minimizeToTray);
  globalHotkeys = b("global_hotkeys", globalHotkeys);
  for (int h = 0; h < kHotkeyCount; ++h)
    if (has(kHotkeyKeys[h])) hotkeyFromString(kv[kHotkeyKeys[h]], hotkeys[h]);  // invalid: keep the default
  shuffle = b("shuffle", shuffle);
  repeat = b("repeat", repeat);
  windowW = i("window_w", 0);
  windowH = i("window_h", 0);
  collapsed = b("collapsed", collapsed);
  spectrumH = i("spectrum_h", -1);
  visOpen = b("vis_open", spectrumH != 0);
  infoMode = i("info_mode", 0);
  timeRemaining = b("time_remaining", false);
  currentIndex = i("current_index", -1);
  return true;
}

bool Settings::save(const std::string& path) const {
  std::string tmp = path + ".tmp";
  {
    std::ofstream f(u8path(tmp), std::ios::binary | std::ios::trunc);
    if (!f) return false;
    char buf[16];
    f << "# WimAnp settings\n";
    for (int c = 0; c < 4; ++c) {
      std::snprintf(buf, sizeof buf, "#%06x", (unsigned)(colors[c] & 0xffffff));
      f << kColorKeys[c] << "=" << buf << "\n";
    }
    f << "font_path=" << fontPath << "\n";
    f << "font_name=" << fontName << "\n";
    f << "output_device=" << outputDevice << "\n";
    f << "replaygain=" << (int)replayGain << "\n";
    std::snprintf(buf, sizeof buf, "%.3f", volume);
    f << "volume=" << buf << "\n";
    f << "minimize_to_tray=" << (minimizeToTray ? 1 : 0) << "\n";
    f << "global_hotkeys=" << (globalHotkeys ? 1 : 0) << "\n";
    for (int h = 0; h < kHotkeyCount; ++h) f << kHotkeyKeys[h] << "=" << hotkeyToString(hotkeys[h]) << "\n";
    f << "shuffle=" << (shuffle ? 1 : 0) << "\n";
    f << "repeat=" << (repeat ? 1 : 0) << "\n";
    f << "window_w=" << windowW << "\n";
    f << "window_h=" << windowH << "\n";
    f << "collapsed=" << (collapsed ? 1 : 0) << "\n";
    f << "spectrum_h=" << spectrumH << "\n";
    f << "vis_open=" << (visOpen ? 1 : 0) << "\n";
    f << "info_mode=" << infoMode << "\n";
    f << "time_remaining=" << (timeRemaining ? 1 : 0) << "\n";
    f << "current_index=" << currentIndex << "\n";
    if (!f) return false;
  }
  std::error_code ec;
  fs::rename(u8path(tmp), u8path(path), ec);
  return !ec;
}

}  // namespace wimanp
