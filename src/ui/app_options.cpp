// Options panel: shown in place of the playlist. Sections and items are declared in
// buildOptions(); drawing and input are generic over the item kinds.
#include <SDL3_ttf/SDL_ttf.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

#include "core/util.h"
#include "ui/app.h"

namespace ui {

using namespace wimanp;

namespace {
constexpr float kHeaderH = 18, kItemH = 17, kLabelX = 14, kControlX = 112;
constexpr float kPickerH = 104;  // height of the unfolded colour picker (logical px)

void hsvToRgb(float h, float s, float v, float& r, float& g, float& b) {
  h = std::fmod(h, 360.0f);
  if (h < 0) h += 360.0f;
  float c = v * s, x = c * (1 - std::fabs(std::fmod(h / 60.0f, 2.0f) - 1)), m = v - c;
  float r1 = 0, g1 = 0, b1 = 0;
  if (h < 60) { r1 = c; g1 = x; }
  else if (h < 120) { r1 = x; g1 = c; }
  else if (h < 180) { g1 = c; b1 = x; }
  else if (h < 240) { g1 = x; b1 = c; }
  else if (h < 300) { r1 = x; b1 = c; }
  else { r1 = c; b1 = x; }
  r = r1 + m; g = g1 + m; b = b1 + m;
}

uint32_t hsvToHex(float h, float s, float v) {
  float r, g, b;
  hsvToRgb(h, s, v, r, g, b);
  auto c = [](float f) { return (uint32_t)std::lround(std::clamp(f, 0.0f, 1.0f) * 255); };
  return (c(r) << 16) | (c(g) << 8) | c(b);
}

void hexToHsv(uint32_t rgb, float& h, float& s, float& v) {
  float r = ((rgb >> 16) & 255) / 255.0f, g = ((rgb >> 8) & 255) / 255.0f, b = (rgb & 255) / 255.0f;
  float mx = std::max({r, g, b}), mn = std::min({r, g, b}), d = mx - mn;
  v = mx;
  s = mx > 0 ? d / mx : 0;
  if (d <= 0) return;  // grey: keep the previous hue
  if (mx == r) h = 60 * std::fmod((g - b) / d, 6.0f);
  else if (mx == g) h = 60 * ((b - r) / d + 2);
  else h = 60 * ((r - g) / d + 4);
  if (h < 0) h += 360;
}

std::string hex6(uint32_t c) {
  char buf[8];
  std::snprintf(buf, sizeof buf, "%06x", (unsigned)(c & 0xffffff));
  return buf;
}
SDL_FRect inflate4(const SDL_FRect& r, float d) { return {r.x - d, r.y - d, r.w + 2 * d, r.h + 2 * d}; }

// Canonical hotkey key name (core/hotkey.h) for a key press; empty if the key cannot be used.
std::string hotkeyKeyName(SDL_Keycode k) {
  if (k >= SDLK_A && k <= SDLK_Z) return std::string(1, (char)('A' + (k - SDLK_A)));
  if (k >= SDLK_0 && k <= SDLK_9) return std::string(1, (char)('0' + (k - SDLK_0)));
  if (k >= SDLK_F1 && k <= SDLK_F12) return "F" + std::to_string((int)(k - SDLK_F1) + 1);
  switch (k) {
    case SDLK_SPACE: return "Space";
    case SDLK_LEFT: return "Left";
    case SDLK_RIGHT: return "Right";
    case SDLK_UP: return "Up";
    case SDLK_DOWN: return "Down";
    case SDLK_HOME: return "Home";
    case SDLK_END: return "End";
    case SDLK_PAGEUP: return "PageUp";
    case SDLK_PAGEDOWN: return "PageDown";
    case SDLK_INSERT: return "Insert";
    case SDLK_DELETE: return "Delete";
    default: return "";
  }
}
bool isModifierKey(SDL_Keycode k) {
  return k == SDLK_LCTRL || k == SDLK_RCTRL || k == SDLK_LALT || k == SDLK_RALT || k == SDLK_LSHIFT ||
         k == SDLK_RSHIFT || k == SDLK_LGUI || k == SDLK_RGUI;
}

}  // namespace

void App::buildOptions() {
  optionSections_.clear();

  // ---- Appearance
  OptionSection appearance{"Appearance", {}};
  const char* colorNames[4] = {"background", "accent", "panels", "text"};
  for (int i = 0; i < 4; ++i) {
    OptionItem it{OptionItem::Color, colorNames[i]};
    it.colorIndex = i;
    appearance.items.push_back(it);
  }
  {
    OptionItem it{OptionItem::Choice, "font"};
    it.choices = [this] { return fontChoices(); };
    it.current = [this] {
      if (settings_.fontPath.empty()) return 0;
      for (size_t i = 0; i < fonts_.size(); ++i)
        if (fonts_[i].second == settings_.fontPath) return (int)i + 1;
      return -1;
    };
    it.currentText = [this] {
      return settings_.fontPath.empty() ? std::string("Noto Sans (default)") : settings_.fontName;
    };
    it.pick = [this](int i) {
      std::string path = i <= 0 ? "" : fonts_[i - 1].second;
      std::string name = i <= 0 ? "" : fonts_[i - 1].first;
      if (gfx_.setFontFile(path)) {
        settings_.fontPath = path;
        settings_.fontName = name;
      } else {
        settings_.fontPath.clear();
        settings_.fontName.clear();
      }
      gfx_.fitTimeFont(std::round(110 * scale_), std::round(29 * scale_));
    };
    appearance.items.push_back(it);
  }
  optionSections_.push_back(appearance);

  // ---- Audio
  OptionSection audio{"Audio", {}};
  {
    OptionItem it{OptionItem::Choice, "output device"};
    it.choices = [this] {
      std::vector<std::string> v = {"system default"};
      for (auto& d : deviceCache_) v.push_back(d.name);
      return v;
    };
    it.current = [this] {
      if (settings_.outputDevice.empty()) return 0;
      for (size_t i = 0; i < deviceCache_.size(); ++i)
        if (deviceCache_[i].name == settings_.outputDevice) return (int)i + 1;
      return -1;
    };
    it.currentText = [this] { return settings_.outputDevice.empty() ? std::string("system default") : settings_.outputDevice; };
    it.pick = [this](int i) {
      settings_.outputDevice = i <= 0 ? "" : deviceCache_[i - 1].name;
      player_->setDevice(settings_.outputDevice);
    };
    audio.items.push_back(it);
  }
  {
    OptionItem it{OptionItem::Choice, "replaygain"};
    it.choices = [] { return std::vector<std::string>{"off", "track", "album"}; };
    it.current = [this] { return (int)settings_.replayGain; };
    it.currentText = [this] {
      static const char* n[] = {"off", "track", "album"};
      return std::string(n[(int)settings_.replayGain]);
    };
    it.pick = [this](int i) {
      settings_.replayGain = (ReplayGainMode)std::clamp(i, 0, 2);
      player_->setReplayGainMode(settings_.replayGain);
    };
    audio.items.push_back(it);
  }
  optionSections_.push_back(audio);

  // ---- System
  OptionSection system{"System", {}};
  {
    OptionItem it{OptionItem::Toggle, "minimise to tray"};
    it.get = [this] { return settings_.minimizeToTray; };
    it.set = [this](bool v) { settings_.minimizeToTray = v; };
    system.items.push_back(it);
  }
  {
    OptionItem it{OptionItem::Toggle, "global hotkeys"};
    it.get = [this] { return settings_.globalHotkeys; };
    it.set = [this](bool v) {
      settings_.globalHotkeys = v;
      applyHotkeys();
    };
    // "config" unfolds the four combinations below.
    it.buttons.push_back({"config", [this] {
                            if (hotkeyCapture_ >= 0) endHotkeyCapture();
                            hotkeyConfigOpen_ = !hotkeyConfigOpen_;
                            fitPanelPending_ = panelAutoOpened_;
                          }});
    system.items.push_back(it);
  }
  {
    const char* names[kHotkeyCount] = {"play", "pause", "next", "previous"};
    for (int h = 0; h < kHotkeyCount; ++h) {
      OptionItem it{OptionItem::Hotkey, std::string("   ") + names[h]};
      it.hotkeyIndex = h;
      it.visible = [this] { return hotkeyConfigOpen_; };
      system.items.push_back(it);
    }
  }
  {
    OptionItem it{OptionItem::Buttons, "shell integration"};
    it.buttons.push_back({"register", [this] {
                            std::string msg;
                            platform_->registerShellIntegration(msg);
                            shellStatus_ = msg;
                          }});
    it.buttons.push_back({"unregister", [this] {
                            std::string msg;
                            platform_->unregisterShellIntegration(msg);
                            shellStatus_ = msg;
                          }});
    it.status = [this] { return shellStatus_; };
    system.items.push_back(it);
  }
  {
    OptionItem it{OptionItem::Buttons, "WimAnp"};
    it.buttons.push_back({"about", [this] { openAbout(); }});
    system.items.push_back(it);
  }
  optionSections_.push_back(system);
}

std::vector<std::string> App::fontChoices() {
  std::vector<std::string> v = {"Noto Sans (default)"};
  for (auto& f : fonts_) v.push_back(f.first);
  if (!fontScanQueue_.empty()) v.push_back("(searching for fonts...)");
  return v;
}

void App::scanFontsStep() {
  for (int n = 0; n < 12 && !fontScanQueue_.empty(); ++n) {
    std::string path = fontScanQueue_.back();
    fontScanQueue_.pop_back();
    TTF_Font* f = TTF_OpenFont(path.c_str(), 10);
    if (!f) continue;
    const char* fam = TTF_GetFontFamilyName(f);
    const char* sty = TTF_GetFontStyleName(f);
    std::string family = fam ? fam : "", style = sty ? toLower(sty) : "";
    TTF_CloseFont(f);
    if (family.empty()) continue;
    if (!(style.empty() || style == "regular" || style == "book" || style == "normal" || style == "roman")) continue;
    bool dup = std::any_of(fonts_.begin(), fonts_.end(), [&](auto& p) { return p.first == family; });
    if (!dup) fonts_.emplace_back(family, path);
  }
  if (fontScanQueue_.empty())
    std::sort(fonts_.begin(), fonts_.end(), [](auto& a, auto& b) { return toLower(a.first) < toLower(b.first); });
}

void App::openOptions() {
  if (optionsOpen_) {
    fitPanelPending_ = panelAutoOpened_;  // back from a panel shown over it
    return;
  }
  overlay_ = Overlay::None;
  pickerColor_ = -1;
  savedOptions_ = settings_;
  optionsOpen_ = true;
  optionsScroll_ = 0;
  panelOpened();
  deviceCache_ = player_->devices();
  if (platform_->shellIntegrationSupported())
    shellStatus_ = platform_->shellIntegrationRegistered() ? "registered" : "not registered";
  else
    shellStatus_ = "not available on this system";
  if (!fontScanStarted_) {
    fontScanStarted_ = true;
    for (auto& dir : platform_->fontDirectories()) {
      std::error_code ec;
      for (fs::recursive_directory_iterator it(u8path(dir), fs::directory_options::skip_permission_denied, ec), end;
           !ec && it != end; it.increment(ec)) {
        std::string p = pathToUtf8(it->path());
        std::string ext = extensionOf(p);
        if (ext == "ttf" || ext == "otf" || ext == "ttc") fontScanQueue_.push_back(p);
      }
    }
  }
  buildOptions();
}

void App::applyOptions(const Settings& before) {
  if (before.fontPath != settings_.fontPath) {
    gfx_.setFontFile(settings_.fontPath);
    gfx_.fitTimeFont(std::round(110 * scale_), std::round(29 * scale_));
  }
  if (before.outputDevice != settings_.outputDevice) player_->setDevice(settings_.outputDevice);
  if (before.replayGain != settings_.replayGain) player_->setReplayGainMode(settings_.replayGain);
  bool keys = before.globalHotkeys != settings_.globalHotkeys;
  for (int h = 0; h < kHotkeyCount; ++h) keys = keys || before.hotkeys[h] != settings_.hotkeys[h];
  if (keys) applyHotkeys();
}

void App::closeOptions(bool keepChanges) {
  commitColorEdit(keepChanges);
  if (hotkeyCapture_ >= 0) endHotkeyCapture();
  if (!keepChanges) {
    Settings before = settings_;
    for (int i = 0; i < 4; ++i) settings_.colors[i] = savedOptions_.colors[i];
    settings_.fontPath = savedOptions_.fontPath;
    settings_.fontName = savedOptions_.fontName;
    settings_.outputDevice = savedOptions_.outputDevice;
    settings_.replayGain = savedOptions_.replayGain;
    settings_.minimizeToTray = savedOptions_.minimizeToTray;
    settings_.globalHotkeys = savedOptions_.globalHotkeys;
    for (int h = 0; h < kHotkeyCount; ++h) settings_.hotkeys[h] = savedOptions_.hotkeys[h];
    applyOptions(before);
  }
  optionsOpen_ = false;
  pickerColor_ = -1;
  if (drag_ == Drag::PickerSV || drag_ == Drag::PickerHue) drag_ = Drag::None;
  popup_.open = false;
  panelClosed();
}

void App::resetOptions() {
  // Every option back to its default, previewed live; persisted only by "save".
  commitColorEdit(false);
  if (hotkeyCapture_ >= 0) endHotkeyCapture();
  Settings defaults;
  Settings before = settings_;
  for (int i = 0; i < 4; ++i) settings_.colors[i] = defaults.colors[i];
  settings_.fontPath = defaults.fontPath;
  settings_.fontName = defaults.fontName;
  settings_.outputDevice = defaults.outputDevice;
  settings_.replayGain = defaults.replayGain;
  settings_.minimizeToTray = defaults.minimizeToTray;
  settings_.globalHotkeys = defaults.globalHotkeys;
  for (int h = 0; h < kHotkeyCount; ++h) settings_.hotkeys[h] = defaults.hotkeys[h];
  applyOptions(before);
  syncPickerFromColor();
  dirty_ = true;
}

void App::openPicker(int colorIndex) {
  pickerColor_ = colorIndex;
  syncPickerFromColor();
  dirty_ = true;
}

void App::syncPickerFromColor() {
  if (pickerColor_ < 0) return;
  hexToHsv(settings_.colors[pickerColor_], pickerH_, pickerS_, pickerV_);
}

void App::setColorFromPicker() {
  if (pickerColor_ < 0) return;
  settings_.colors[pickerColor_] = hsvToHex(pickerH_, pickerS_, pickerV_);
  if (editColor_ == pickerColor_) editText_ = hex6(settings_.colors[pickerColor_]);  // keep the hex field in sync
  dirty_ = true;
}

// Hands the configured combinations to the platform and (re)registers them.
void App::applyHotkeys() {
  platform_->setHotkeyBindings(settings_.hotkeys);
  platform_->setGlobalHotkeys(true, settings_.globalHotkeys);
}

// Recording a combination: our own hotkeys are released meanwhile, or pressing one of
// them would trigger it instead of reaching the window.
void App::beginHotkeyCapture(int action) {
  commitColorEdit(true);
  hotkeyCapture_ = action;
  hotkeyHint_ = "press a combination";
  platform_->setGlobalHotkeys(true, false);
  dirty_ = true;
}

void App::endHotkeyCapture() {
  if (hotkeyCapture_ < 0) return;
  hotkeyCapture_ = -1;
  hotkeyHint_.clear();
  applyHotkeys();
  dirty_ = true;
}

void App::saveOptions() {
  commitColorEdit(true);
  if (hotkeyCapture_ >= 0) endHotkeyCapture();
  savedOptions_ = settings_;
  saveState();
  std::fprintf(stderr, "[app] options saved\n");
}

void App::drawOptions() {
  const Color c1 = colorFromHex(settings_.colors[0]);
  const Color c2 = colorFromHex(settings_.colors[1]);
  const Color c3 = colorFromHex(settings_.colors[2]);
  const Color c4 = colorFromHex(settings_.colors[3]);
  const Color dark = mix(c1, Color{0, 0, 0, 255}, 0.6f);
  gfx_.fill(L_.list, c3);
  gfx_.outline(L_.list, mix(c3, c1, 0.35f));
  SDL_FRect in{L_.list.x + gfx_.line(), L_.list.y + gfx_.line(), L_.list.w - 2 * gfx_.line(), L_.list.h - 2 * gfx_.line()};
  optHits_.clear();

  float contentH = gfx_.px(6);
  for (auto& s : optionSections_) {
    contentH += gfx_.px(kHeaderH) + gfx_.px(4);
    for (auto& it : s.items) {
      if (it.visible && !it.visible()) continue;
      contentH += gfx_.px(kItemH);
      if (it.kind == OptionItem::Color && it.colorIndex == pickerColor_) contentH += gfx_.px(kPickerH);
    }
  }
  optionsScroll_ = std::clamp(optionsScroll_, 0.0f, std::max(0.0f, contentH - in.h));
  panelNeedListPx_ = contentH + (L_.list.h - in.h);
  panelContentPx_ = contentH;
  panelViewPx_ = in.h;

  gfx_.setClip(&in);
  float y = in.y + gfx_.px(6) - optionsScroll_;
  float cx = in.x + gfx_.px(kControlX);
  float right = in.x + in.w - gfx_.px(16);  // clear of the scrollbar
  float boxH = std::round(gfx_.px(13));
  for (int si = 0; si < (int)optionSections_.size(); ++si) {
    auto& sec = optionSections_[si];
    SDL_FRect hdr{in.x + gfx_.px(8), y, in.w, gfx_.px(kHeaderH)};
    gfx_.textIn(Font::Body, sec.title, hdr, c2);
    float tw = gfx_.textWidth(Font::Body, sec.title);
    gfx_.fill({hdr.x + tw + gfx_.px(6), std::round(hdr.y + hdr.h / 2), right - (hdr.x + tw + gfx_.px(6)), gfx_.line()},
              mix(c2, c3, 0.5f));
    y += gfx_.px(kHeaderH);
    for (int ii = 0; ii < (int)sec.items.size(); ++ii) {
      auto& it = sec.items[ii];
      if (it.visible && !it.visible()) continue;
      SDL_FRect row{in.x, y, in.w, gfx_.px(kItemH)};
      gfx_.textIn(Font::Body, it.label, {in.x + gfx_.px(kLabelX), row.y, cx - in.x, row.h}, c4);
      float by = std::round(row.y + (row.h - boxH) / 2);
      switch (it.kind) {
        case OptionItem::Color: {
          uint32_t col = settings_.colors[it.colorIndex];
          SDL_FRect sw{cx, by, boxH, boxH};
          gfx_.fill(sw, colorFromHex(col));
          gfx_.outline(sw, c2);
          SDL_FRect box{cx + boxH + gfx_.px(6), by, std::round(gfx_.px(62)), boxH};
          gfx_.fill(box, dark);
          bool editing = editColor_ == it.colorIndex;
          std::string text = "#" + (editing ? editText_ : hex6(col));
          if (editing) {
            gfx_.outline(box, c2);
            float caretX = box.x + gfx_.px(4) + gfx_.textWidth(Font::Body, text);
            if ((SDL_GetTicks() / 500) % 2 == 0) gfx_.fill({caretX + 1, box.y + gfx_.px(2), gfx_.line(), box.h - gfx_.px(4)}, c4);
            dirty_ = true;
          }
          gfx_.textIn(Font::Body, text, box, c4, 0, gfx_.px(4));
          optHits_.push_back({sw, si, ii, 0});
          optHits_.push_back({box, si, ii, 1});
          if (pickerColor_ == it.colorIndex) {
            // Unfolded picker: saturation/value square plus a vertical hue strip.
            float side = std::round(gfx_.px(kPickerH - 12));
            float top = std::round(row.y + gfx_.px(kItemH) + gfx_.px(4));
            pickerSV_ = {cx, top, side, side};
            pickerHue_ = {std::round(cx + side + gfx_.px(12)), top, std::round(gfx_.px(12)), side};
            float r, g, b;
            hsvToRgb(pickerH_, 1, 1, r, g, b);
            Color pure{(uint8_t)std::lround(r * 255), (uint8_t)std::lround(g * 255), (uint8_t)std::lround(b * 255), 255};
            Color white{255, 255, 255, 255}, black{0, 0, 0, 255}, clear{0, 0, 0, 0};
            gfx_.quad4(pickerSV_, white, pure, pure, white);
            gfx_.quad4(pickerSV_, clear, clear, black, black);
            gfx_.outline(pickerSV_, mix(c1, c4, 0.3f));
            float mx = pickerSV_.x + pickerS_ * pickerSV_.w, my = pickerSV_.y + (1 - pickerV_) * pickerSV_.h;
            Color ringCol = (pickerV_ > 0.65f && pickerS_ < 0.45f) ? black : white;
            gfx_.ring(mx, my, gfx_.px(4), std::max(1.0f, gfx_.px(1.2f)), ringCol);
            // Hue strip: red at the top, then magenta, blue, cyan, green, yellow, red.
            for (int k = 0; k < 6; ++k) {
              float h0 = 360.0f - 60.0f * k, h1 = 360.0f - 60.0f * (k + 1);
              float r0, g0, b0, r1, g1, b1;
              hsvToRgb(h0, 1, 1, r0, g0, b0);
              hsvToRgb(h1, 1, 1, r1, g1, b1);
              Color a{(uint8_t)std::lround(r0 * 255), (uint8_t)std::lround(g0 * 255), (uint8_t)std::lround(b0 * 255), 255};
              Color z{(uint8_t)std::lround(r1 * 255), (uint8_t)std::lround(g1 * 255), (uint8_t)std::lround(b1 * 255), 255};
              float y0 = pickerHue_.y + pickerHue_.h * k / 6, y1 = pickerHue_.y + pickerHue_.h * (k + 1) / 6;
              gfx_.quad4({pickerHue_.x, y0, pickerHue_.w, y1 - y0}, a, a, z, z);
            }
            gfx_.outline(pickerHue_, mix(c1, c4, 0.3f));
            float hy = pickerHue_.y + (1 - pickerH_ / 360.0f) * pickerHue_.h;
            float ts = gfx_.px(5);
            gfx_.triangle({pickerHue_.x - gfx_.px(2) - ts, hy - ts * 0.8f}, {pickerHue_.x - gfx_.px(2), hy},
                          {pickerHue_.x - gfx_.px(2) - ts, hy + ts * 0.8f}, c4);
            optHits_.push_back({inflate4(pickerSV_, gfx_.px(3)), si, ii, 2});
            optHits_.push_back({{pickerHue_.x - gfx_.px(9), pickerHue_.y - gfx_.px(3), pickerHue_.w + gfx_.px(12),
                                 pickerHue_.h + gfx_.px(6)}, si, ii, 3});
            y += gfx_.px(kPickerH);
          }
          break;
        }
        case OptionItem::Choice: {
          SDL_FRect box{cx, by, std::max(gfx_.px(60), std::min(right - cx, gfx_.px(200))), boxH};
          gfx_.fill(box, dark);
          SDL_FRect textClip{box.x, box.y, box.w - boxH, box.h};
          SDL_FRect clipI;
          // Scrolled out of the panel there is no intersection, and nothing to draw.
          if (SDL_GetRectIntersectionFloat(&textClip, &in, &clipI)) {
            gfx_.setClip(&clipI);
            gfx_.textIn(Font::Body, it.currentText(), box, c4, 0, gfx_.px(4));
            gfx_.setClip(&in);
          }
          gfx_.icon(Icon::ChevronDown, {box.x + box.w - boxH, box.y, boxH, boxH}, c2);
          optHits_.push_back({box, si, ii, 0});
          break;
        }
        case OptionItem::Toggle: {
          float sz = std::round(gfx_.px(11));
          SDL_FRect box{cx, std::round(row.y + (row.h - sz) / 2), sz, sz};
          gfx_.fill(box, dark);
          gfx_.outline(box, c2);
          if (it.get()) {
            float p = std::round(gfx_.px(2.5f));
            gfx_.fill({box.x + p, box.y + p, box.w - 2 * p, box.h - 2 * p}, c2);
          }
          SDL_FRect hit{box.x - gfx_.px(3), row.y, gfx_.px(17), row.h};
          optHits_.push_back({hit, si, ii, 0});
          // Optional buttons beside the checkbox (parts 1..n).
          float x = box.x + box.w + gfx_.px(8);
          float bh = std::round(gfx_.px(12));
          for (int bi = 0; bi < (int)it.buttons.size(); ++bi) {
            float bw = std::round(gfx_.textWidth(Font::Small, it.buttons[bi].first) + gfx_.px(10));
            SDL_FRect b{x, std::round(row.y + (row.h - bh) / 2), bw, bh};
            gfx_.fill(b, c2);
            gfx_.textIn(Font::Small, it.buttons[bi].first, {b.x, b.y - gfx_.px(0.5f), b.w, b.h}, c1, 1);
            optHits_.push_back({b, si, ii, bi + 1});
            x += bw + gfx_.px(3);
          }
          break;
        }
        case OptionItem::Hotkey: {
          // The combination in a field; click it, then press the new combination.
          const bool capturing = hotkeyCapture_ == it.hotkeyIndex;
          SDL_FRect box{cx, by, std::round(std::min(right - cx, gfx_.px(110))), boxH};
          gfx_.fill(box, dark);
          if (capturing) gfx_.outline(box, c2);
          SDL_FRect clipI;
          if (SDL_GetRectIntersectionFloat(&box, &in, &clipI)) {
            gfx_.setClip(&clipI);
            gfx_.textIn(Font::Body, capturing ? hotkeyHint_ : hotkeyToString(settings_.hotkeys[it.hotkeyIndex]), box,
                        capturing ? c2 : c4, 0, gfx_.px(4));
            gfx_.setClip(&in);
          }
          if (!capturing && hotkeyCapture_ < 0 && settings_.globalHotkeys && !platform_->hotkeyActive(it.hotkeyIndex))
            gfx_.textIn(Font::Body, "in use", {box.x + box.w + gfx_.px(6), row.y, right - box.x - box.w, row.h},
                        mix(c4, c3, 0.4f));
          optHits_.push_back({box, si, ii, 0});
          break;
        }
        case OptionItem::Buttons: {
          float x = cx;
          float bh = std::round(gfx_.px(12));
          for (int bi = 0; bi < (int)it.buttons.size(); ++bi) {
            float bw = std::round(gfx_.textWidth(Font::Small, it.buttons[bi].first) + gfx_.px(10));
            SDL_FRect b{x, std::round(row.y + (row.h - bh) / 2), bw, bh};
            gfx_.fill(b, c2);
            gfx_.textIn(Font::Small, it.buttons[bi].first, {b.x, b.y - gfx_.px(0.5f), b.w, b.h}, c1, 1);
            optHits_.push_back({b, si, ii, bi});
            x += bw + gfx_.px(3);
          }
          if (it.status) gfx_.textIn(Font::Body, it.status(), {x + gfx_.px(4), row.y, right - x, row.h}, c4);
          break;
        }
      }
      y += gfx_.px(kItemH);
    }
    y += gfx_.px(4);
  }
  gfx_.setClip(nullptr);
  drawPanelScrollbar(optionsScroll_);
}

bool App::optionsMouseDown(float x, float y) {
  for (auto& h : optHits_) {
    if (!(x >= h.rect.x && y >= h.rect.y && x < h.rect.x + h.rect.w && y < h.rect.y + h.rect.h)) continue;
    if (y < L_.list.y || y >= L_.list.y + L_.list.h) continue;
    auto& it = optionSections_[h.section].items[h.item];
    if (it.kind != OptionItem::Color && editColor_ >= 0) commitColorEdit(true);
    if (hotkeyCapture_ >= 0 && !(it.kind == OptionItem::Hotkey && it.hotkeyIndex == hotkeyCapture_)) endHotkeyCapture();
    switch (it.kind) {
      case OptionItem::Color:
        if (h.part == 0) {
          // Swatch: unfold / fold the picker (another swatch moves it there).
          if (editColor_ >= 0) commitColorEdit(true);
          if (pickerColor_ == it.colorIndex) pickerColor_ = -1;
          else openPicker(it.colorIndex);
          fitPanelPending_ = panelAutoOpened_;
        } else if (h.part == 2) {
          drag_ = Drag::PickerSV;
          onMouseMove(x, y);
        } else if (h.part == 3) {
          drag_ = Drag::PickerHue;
          onMouseMove(x, y);
        } else if (editColor_ != it.colorIndex) {
          commitColorEdit(true);
          editColor_ = it.colorIndex;
          editOrig_ = settings_.colors[it.colorIndex];
          editText_ = hex6(editOrig_);
          SDL_StartTextInput(window_);
        }
        break;
      case OptionItem::Choice: {
        auto pick = it.pick;
        auto items = it.choices();
        auto names = items;
        openPopup(h.rect.x, h.rect.y + h.rect.h, std::move(items), it.current(),
                  [pick, names](int i) {
                    if (i < 0 || i >= (int)names.size() || names[i] == "(searching for fonts...)") return;
                    pick(i);
                  },
                  h.rect.w);
        break;
      }
      case OptionItem::Toggle:
        if (h.part == 0) it.set(!it.get());
        else if (h.part - 1 < (int)it.buttons.size()) it.buttons[h.part - 1].second();
        break;
      case OptionItem::Hotkey:
        if (hotkeyCapture_ != it.hotkeyIndex) beginHotkeyCapture(it.hotkeyIndex);
        break;
      case OptionItem::Buttons:
        if (h.part >= 0 && h.part < (int)it.buttons.size()) it.buttons[h.part].second();
        break;
    }
    return true;
  }
  if (editColor_ >= 0) commitColorEdit(true);
  if (hotkeyCapture_ >= 0) endHotkeyCapture();
  return false;
}

void App::optionsWheel(float dy) { optionsScroll_ -= dy * 3 * gfx_.px(kItemH); }

void App::commitColorEdit(bool apply) {
  if (editColor_ < 0) return;
  if (apply && editText_.size() == 6)
    settings_.colors[editColor_] = (uint32_t)std::strtoul(editText_.c_str(), nullptr, 16);
  else
    settings_.colors[editColor_] = editOrig_;
  editColor_ = -1;
  editText_.clear();
  SDL_StopTextInput(window_);
  syncPickerFromColor();
}

void App::optionsTextInput(const char* text) {
  if (editColor_ < 0 || !text) return;
  for (const char* p = text; *p; ++p) {
    if (std::isxdigit((unsigned char)*p) && editText_.size() < 6) editText_ += (char)std::tolower((unsigned char)*p);
  }
  if (editText_.size() == 6) {
    settings_.colors[editColor_] = (uint32_t)std::strtoul(editText_.c_str(), nullptr, 16);
    if (pickerColor_ == editColor_) syncPickerFromColor();
  }
}

bool App::optionsKey(const SDL_KeyboardEvent& k) {
  if (hotkeyCapture_ >= 0) {
    // Recording a hotkey: Escape alone cancels; anything else must be Ctrl, Alt or Win
    // (Shift may join them) plus one ordinary key, and not already used by another action.
    int mods = 0;
    if (k.mod & SDL_KMOD_CTRL) mods |= kHotkeyCtrl;
    if (k.mod & SDL_KMOD_ALT) mods |= kHotkeyAlt;
    if (k.mod & SDL_KMOD_SHIFT) mods |= kHotkeyShift;
    if (k.mod & SDL_KMOD_GUI) mods |= kHotkeyWin;
    if (k.key == SDLK_ESCAPE && mods == 0) {
      endHotkeyCapture();
      return true;
    }
    if (isModifierKey(k.key)) return true;  // waiting for the key itself
    Hotkey h{mods, hotkeyKeyName(k.key)};
    if (h.key.empty()) {
      hotkeyHint_ = "key not usable";
    } else if (!hotkeyValid(h)) {
      hotkeyHint_ = "add Ctrl, Alt or Win";
    } else {
      bool taken = false;
      for (int i = 0; i < kHotkeyCount; ++i) taken = taken || (i != hotkeyCapture_ && settings_.hotkeys[i] == h);
      if (taken) {
        hotkeyHint_ = "already used";
      } else {
        settings_.hotkeys[hotkeyCapture_] = h;
        endHotkeyCapture();
      }
    }
    dirty_ = true;
    return true;
  }
  if (editColor_ < 0) return false;
  switch (k.key) {
    case SDLK_BACKSPACE:
      if (!editText_.empty()) editText_.pop_back();
      break;
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
      commitColorEdit(true);
      break;
    case SDLK_ESCAPE:
      commitColorEdit(false);
      break;
    case SDLK_V:
      if (k.mod & SDL_KMOD_CTRL) {
        if (char* clip = SDL_GetClipboardText()) {
          std::string s = clip;
          SDL_free(clip);
          editText_.clear();
          optionsTextInput(s.c_str());
        }
      }
      break;
    default:
      break;
  }
  return true;  // swallow other keys while editing
}

}  // namespace ui
