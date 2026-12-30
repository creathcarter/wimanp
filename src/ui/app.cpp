#include "ui/app.h"

#include <SDL3_ttf/SDL_ttf.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "core/playlist_io.h"
#include "core/util.h"
#include "core/version.h"
#include "ui/about.h"

namespace ui {

using namespace wimanp;

namespace {

// Logical layout constants (1 logical px = scale_ render px). Derived from the mockup
// at 2/3 scale; the default view is 360 logical px wide.
//
// Rows, top to bottom, kRowGap apart: title bar; info field + time; seek bar; control row
// (transport buttons, volume slider, shuffle/repeat/options); spectrum (when "vis" is on);
// separator; button strip (save/load/clear, vis/list); separator and playlist (when "list"
// is on).
constexpr float kPad = 17, kColW = 110, kGap = 8;
constexpr float kDefaultW = 360;                // default (and mockup) width
constexpr float kTitleH = 17;
constexpr float kRowGap = 6;                    // the one vertical margin between rows
constexpr float kInfoY = kTitleH + kRowGap, kInfoH = 25;
constexpr float kThumbH = 11, kTrackH = 6;      // sliders: the thumb is taller than its track
constexpr float kSeekY = kInfoY + kInfoH + kRowGap + (kThumbH - kTrackH) / 2;
constexpr float kBtnH = 24;                     // control row
constexpr float kCtrlY = kSeekY + kTrackH + (kThumbH - kTrackH) / 2 + kRowGap;
constexpr float kBtnW = 24, kBtnGap = 2;        // transport buttons
constexpr float kBtn2W = 29;                    // shuffle / repeat / options
constexpr float kVolMinW = 98;                  // volume slider: stretches, never narrower than this
constexpr float kTransportW = 4 * kBtnW + 3 * kBtnGap;
constexpr float kModeW = 3 * kBtn2W + 2 * kBtnGap;
// The control row sets the minimum window width.
constexpr float kMinW = 2 * kPad + kTransportW + kGap + kVolMinW + kGap + kModeW;
constexpr float kCtrlBottom = kCtrlY + kBtnH;
constexpr float kSpecTop = kCtrlBottom + kRowGap;  // spectrum, when shown
constexpr float kSpecMaxH = 79;                 // full height
constexpr float kSpecMinH = 25;                 // one row (the height of the info field)
// Button strip: separator line 1, margin, buttons, margin, then either the window trim (2)
// or, with the playlist open, a second separator line, a margin and the list.
constexpr float kSmallBtnH = 14;
constexpr float kStripH = 1 + kRowGap + kSmallBtnH + kRowGap + 2;
constexpr float kListOff = 1 + kRowGap + kSmallBtnH + kRowGap + 1 + kRowGap;  // separator -> list top
constexpr float kBottomPad = 17;
constexpr float kMinListH = 61;
// Least height an open playlist adds to the window; dragged smaller, it closes.
constexpr float kMinListExtra = kListOff + kMinListH + kBottomPad - kStripH;
constexpr float kDefaultH = 620;
constexpr float kRowH = 13;

// Y of the separator above the button strip for a spectrum of the given height (0 = none).
constexpr float dividerFor(float spec) { return (spec > 0 ? kSpecTop + spec : kCtrlBottom) + kRowGap; }
// Window height with the playlist closed.
constexpr float closedHFor(float spec) { return dividerFor(spec) + kStripH; }

std::string join(std::initializer_list<std::string> parts) {
  std::string out;
  for (auto& p : parts) {
    if (p.empty()) continue;
    if (!out.empty()) out += ", ";
    out += p;
  }
  return out;
}


}  // namespace

App::App() = default;
App::~App() = default;

// ======================================================================= lifecycle

int App::run(int argc, char** argv) {
  std::vector<std::string> files;
  bool enqueue = false, unregisterShell = false;
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    auto nextArg = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
    if (a == "--enqueue") enqueue = true;
    else if (a == "--unregister-shell") unregisterShell = true;
    else if (a == "--quit-after") autoQuitSeconds_ = std::atof(nextArg().c_str());
    else if (a == "--screenshot") screenshotPath_ = nextArg();
    else if (a == "--screenshot-at") screenshotAt_ = std::atof(nextArg().c_str());
    else if (a == "--status-every") logEvery_ = std::atof(nextArg().c_str());
    else if (a == "--show-options") showOptionsAtStart_ = true;
    else if (a == "--show-about") showAboutAtStart_ = true;
    else if (a == "--show-track-info") showTrackInfoAtStart_ = true;
    else if (a == "--show-menu") showMenuAtStart_ = true;
    else if (a == "--show-picker") pickerAtStart_ = std::atoi(nextArg().c_str());
    else if (a == "--width") widthAtStart_ = std::atoi(nextArg().c_str());
    else if (a == "--press") pressAtStart_ = nextArg();
    else if (a == "--log") {
      std::string f = nextArg();
      if (!f.empty()) std::freopen(f.c_str(), "w", stderr);
    } else {
      files.push_back(a);
    }
  }
  std::setvbuf(stderr, nullptr, _IONBF, 0);
  // Make file arguments absolute so they survive forwarding to another process.
  for (auto& f : files) {
    if (isUrl(f)) continue;
    std::error_code ec;
    auto abs = fs::absolute(u8path(f), ec);
    if (!ec) f = pathToUtf8(abs.make_preferred());
  }

  platform_ = platform::createPlatform();
  if (unregisterShell) {
    // Used by the uninstaller: remove the Explorer integration and exit, without a window.
    std::string msg;
    platform_->unregisterShellIntegration(msg);
    return 0;
  }
  if (!platform_->acquireSingleInstance()) {
    platform::OpenRequest req;
    req.enqueue = enqueue;
    req.paths = files;
    bool ok = platform_->forwardToPrimary(req);
    std::fprintf(stderr, "[app] another instance is running; forwarded %zu item(s): %s\n", files.size(),
                 ok ? "ok" : "failed");
    return ok ? 0 : 1;
  }

  if (!init(files, enqueue)) {
    shutdown();
    return 1;
  }
  startTime_ = SDL_GetTicks() / 1000.0;
  lastTicks_ = SDL_GetTicks();
  while (running_) {
    SDL_WindowFlags flags = SDL_GetWindowFlags(window_);
    bool canRender = !hiddenToTray_ && !(flags & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN));
    bool animate = canRender && (player_->active() || drag_ != Drag::None || infoOverflow_);
    SDL_Event e;
    if (animate) {
      while (SDL_PollEvent(&e)) handleEvent(e);
    } else if (SDL_WaitEventTimeout(&e, canRender ? 33 : 100)) {
      handleEvent(e);
      while (SDL_PollEvent(&e)) handleEvent(e);
    }
    tick();
    if (canRender && (animate || dirty_)) {
      renderFrame();
      dirty_ = false;
    }
  }
  shutdown();
  return 0;
}

bool App::init(const std::vector<std::string>& files, bool enqueue) {
  SDL_SetAppMetadata("WimAnp", WIMANP_VERSION_STRING, "app.wimanp.player");
  SDL_SetHint(SDL_HINT_WINDOWS_INTRESOURCE_ICON, "1");
  SDL_SetHint(SDL_HINT_WINDOWS_INTRESOURCE_ICON_SMALL, "1");
  SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
  if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
    std::fprintf(stderr, "[app] SDL_Init failed: %s\n", SDL_GetError());
    return false;
  }
  if (!TTF_Init()) {
    std::fprintf(stderr, "[app] TTF_Init failed: %s\n", SDL_GetError());
    return false;
  }
  if (const char* base = SDL_GetBasePath()) baseDir_ = base;
  if (char* pref = SDL_GetPrefPath("WimAnp", "WimAnp")) {
    prefDir_ = pref;
    SDL_free(pref);
  }
  // Portable mode: a "portable.txt" marker next to the executable makes WimAnp
  // keep its settings in a "config" folder beside itself, leaving %APPDATA%
  // untouched so the whole folder can travel on a USB stick.
  if (!baseDir_.empty()) {
    std::vector<char> marker;
    if (readFileBytes(baseDir_ + "portable.txt", marker)) {
      std::string cfg = baseDir_ + "config/";
      std::error_code ec;
      fs::create_directories(u8path(cfg), ec);
      if (!ec) prefDir_ = cfg;
    }
  }
  if (const char* dir = SDL_getenv("WIMANP_CONFIG_DIR")) {  // diagnostics: isolated settings
    prefDir_ = dir;
    if (!prefDir_.empty() && prefDir_.back() != '/' && prefDir_.back() != '\\') prefDir_ += '/';
  }
  std::fprintf(stderr, "[app] config folder: %s\n", prefDir_.c_str());
  loadState();
  collapsed_ = settings_.collapsed;
  specH_ = settings_.spectrumH <= 0 ? kSpecMaxH : std::clamp((float)settings_.spectrumH, kSpecMinH, kSpecMaxH);
  visOpen_ = settings_.visOpen;
  listExtra_ = std::max(kMinListExtra, (settings_.windowH > 0 ? settings_.windowH : kDefaultH) - closedHFor(specH_));

  float s0 = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
  if (s0 <= 0) s0 = 1;
  int wl = settings_.windowW > 0 ? std::max<int>(settings_.windowW, (int)kMinW) : (int)kDefaultW;
  if (widthAtStart_ > 0) wl = std::max<int>(widthAtStart_, (int)kMinW);
  int hl = (int)std::lround(closedHFor(visOpen_ ? specH_ : 0) + (collapsed_ ? 0 : listExtra_));
  window_ = SDL_CreateWindow("WimAnp", (int)(wl * s0), (int)std::lround(hl * s0),
                             SDL_WINDOW_BORDERLESS | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
  if (!window_) {
    std::fprintf(stderr, "[app] cannot create window: %s\n", SDL_GetError());
    return false;
  }
  renderer_ = SDL_CreateRenderer(window_, nullptr);
  if (!renderer_) {
    std::fprintf(stderr, "[app] cannot create renderer: %s\n", SDL_GetError());
    return false;
  }
  SDL_SetRenderVSync(renderer_, 1);
  if (SDL_Surface* icon = SDL_LoadPNG((baseDir_ + "wimanp.png").c_str())) {
    SDL_SetWindowIcon(window_, icon);
    SDL_DestroySurface(icon);
  }
  if (!gfx_.init(renderer_, baseDir_ + "NotoSans-Regular.ttf")) return false;
  iconImage_ = gfx_.loadImage(baseDir_ + "wimanp.png");
  logoImage_ = gfx_.loadImage(baseDir_ + "logo_text.png");
  if (!settings_.fontPath.empty() && !gfx_.setFontFile(settings_.fontPath)) {
    settings_.fontPath.clear();
    settings_.fontName.clear();
  }
  updateScale();
  // Adjust if the window landed on a display with another scale than the primary one.
  if (std::fabs(scale_ - s0) > 0.01f) {
    float d = SDL_GetWindowPixelDensity(window_);
    SDL_SetWindowSize(window_, (int)(wl * scale_ / d), (int)(hl * scale_ / d));
  }
  applyWindowLimits();
  {
    int pw = 0, ph = 0;
    SDL_GetWindowSizeInPixels(window_, &pw, &ph);
    std::fprintf(stderr, "[app] window %dx%d px, scale %.2f\n", pw, ph, scale_);
  }
  SDL_SetWindowHitTest(window_, &App::hitTestCb, this);
  SDL_AddEventWatch(&App::eventWatch, this);
  dialogEvent_ = SDL_RegisterEvents(1);

  platform_->attach(window_);
  platform_->logDropDiagnostics("before audio init");
  player_ = std::make_unique<Player>();
  if (!player_->init(settings_.outputDevice))
    std::fprintf(stderr, "[app] no audio output available; playback will be silent\n");
  player_->setVolume(settings_.volume);
  player_->setReplayGainMode(settings_.replayGain);
  meta_ = std::make_unique<MetadataLoader>();

  platform_->logDropDiagnostics("after audio init");
  applyHotkeys();

  // Restore the last playlist.
  std::vector<Track> saved;
  if (loadPlaylistFile(prefDir_ + "playlist.m3u8", saved)) {
    addTracks(std::move(saved), true, false);
    if (settings_.currentIndex >= 0 && settings_.currentIndex < (int)playlist_.size())
      playlist_.setCurrentIndex(settings_.currentIndex);
  }
  if (!files.empty()) openRequest(files, enqueue);

  SDL_ShowWindow(window_);
  computeLayout();
  if (playlist_.currentIndex() >= 0) scrollToRow(playlist_.currentIndex());
  if (showOptionsAtStart_) openOptions();
  if (showAboutAtStart_) openAbout();
  if (pickerAtStart_ >= 0 && pickerAtStart_ < 4) {
    openOptions();
    openPicker(pickerAtStart_);
  }
  if (showTrackInfoAtStart_ && playlist_.currentIndex() >= 0) {
    const Track& t = playlist_.tracks()[playlist_.currentIndex()];
    openTrackInfo(t.location, t.id);
  }
  if (showMenuAtStart_) {
    computeLayout();
    showContextMenu(L_.W * 0.4f, L_.list.y + L_.rowH * 1.5f, Hit::List);
  }
  return true;
}

void App::shutdown() {
  if (window_) {
    if (overlay_ != Overlay::None) closeOverlay();
    if (optionsOpen_) closeOptions(false);
    saveState();
  }
  if (platform_) {
    platform_->setGlobalHotkeys(false, false);
    platform_->hideTray();
  }
  player_.reset();
  meta_.reset();
  if (window_) SDL_RemoveEventWatch(&App::eventWatch, this);
  gfx_.release();
  iconImage_ = logoImage_ = -1;
  if (renderer_) SDL_DestroyRenderer(renderer_);
  if (window_) SDL_DestroyWindow(window_);
  renderer_ = nullptr;
  window_ = nullptr;
  platform_.reset();
  TTF_Quit();
  SDL_Quit();
}

void App::loadState() {
  if (!settings_.load(prefDir_ + "wimanp.ini")) std::fprintf(stderr, "[app] no saved settings, using defaults\n");
}

void App::saveState() {
  int w = 0, h = 0;
  SDL_GetWindowSizeInPixels(window_, &w, &h);
  settings_.windowW = (int)std::lround(w / scale_);
  settleVertical();
  if (!collapsed_ && !panelAutoOpened_) listExtra_ = std::max(kMinListExtra, verticalFor(h / scale_).listSpan);
  settings_.windowH = (int)std::lround(closedHFor(specH_) + listExtra_);  // as if both sections were open
  settings_.spectrumH = (int)std::lround(specH_);
  settings_.visOpen = visOpen_;
  settings_.collapsed = collapsed_;
  settings_.volume = player_ ? player_->volume() : settings_.volume;
  settings_.currentIndex = playlist_.currentIndex();
  if (!settings_.save(prefDir_ + "wimanp.ini")) std::fprintf(stderr, "[app] cannot save settings\n");
  if (!savePlaylistFile(prefDir_ + "playlist.m3u8", playlist_.tracks()))
    std::fprintf(stderr, "[app] cannot save playlist\n");
}

bool SDLCALL App::eventWatch(void* userdata, SDL_Event* e) {
  // Keeps the window painted while Windows runs its modal move/resize loop.
  auto* app = static_cast<App*>(userdata);
  if (e->type == SDL_EVENT_WINDOW_EXPOSED && app->renderer_ && !app->hiddenToTray_) {
    app->updateScale();
    app->renderFrame();
  }
  return true;
}

void App::tick() {
  uint64_t now = SDL_GetTicks();
  float dt = (now - lastTicks_) / 1000.0f;
  lastTicks_ = now;
  if (dt > 0.25f) dt = 0.25f;

  // Platform: hotkeys, tray, forwarded file requests.
  platform_->poll();
  for (auto c : platform_->takeCommands()) {
    std::fprintf(stderr, "[app] global command %d (hotkey, media key or tray)\n", (int)c);
    switch (c) {
      case platform::Command::PlayPause: playPause(); break;
      case platform::Command::Play: play(); break;
      case platform::Command::Pause: pause(); break;
      case platform::Command::Stop: stop(); break;
      case platform::Command::Next: next(true); break;
      case platform::Command::Previous: previous(); break;
      case platform::Command::Restore: restoreWindow(); break;
      case platform::Command::Exit: running_ = false; break;
    }
    dirty_ = true;
  }
  for (auto& r : platform_->takeOpenRequests()) {
    std::fprintf(stderr, "[app] request from another instance: %s %zu item(s)\n", r.enqueue ? "enqueue" : "play",
                 r.paths.size());
    openRequest(r.paths, r.enqueue);
    dirty_ = true;
  }

  settleVertical();

  PlayerEvent ev;
  while (player_->pollEvent(ev)) onPlayerEvent(ev);
  applyMetadata();

  // Spectrum
  if (L_.spectrum.w > 0) {
    float barStep = std::max(1.0f, std::round(2 * scale_));
    spectrum_.setBarCount((int)((L_.spectrum.w - 2 * gfx_.line() - 2) / barStep));
    static float samples[SpectrumAnalyzer::kFftSize];
    player_->spectrumSamples(samples, SpectrumAnalyzer::kFftSize);
    spectrum_.update(samples, player_->sampleRate(), dt);
  }

  // Info text: automatic scrolling when it does not fit (paused while/after dragging).
  std::string info = infoText();
  double nowS = now / 1000.0;
  if (info != lastInfo_) {
    lastInfo_ = info;
    infoScroll_ = 0;
    infoPauseUntil_ = nowS + 1.5;
    dirty_ = true;
    platform_->setTrayTooltip(info.empty() ? "WimAnp" : "WimAnp - " + info);
  }
  float avail = L_.info.w - 2 * gfx_.px(5);
  float tw = info.empty() ? 0 : gfx_.textWidth(Font::Body, info);
  infoOverflow_ = L_.info.w > 0 && tw > avail;
  if (!infoOverflow_) {
    infoScroll_ = 0;
  } else if (drag_ != Drag::Info && nowS >= infoPauseUntil_) {
    float cycle = tw + gfx_.px(40);
    infoScroll_ += gfx_.px(28) * dt;
    if (infoScroll_ >= cycle) {
      infoScroll_ = 0;
      infoPauseUntil_ = nowS + 1.5;  // rest at the start of each cycle
    }
  }

  if (volumeShownUntil_ && now >= volumeShownUntil_) {
    volumeShownUntil_ = 0;
    dirty_ = true;
  }

  if (!fontScanQueue_.empty()) {
    scanFontsStep();
    dirty_ = true;
  }

  // Diagnostics for automated runs.
  double t = now / 1000.0 - startTime_;
  if (logEvery_ > 0 && t >= nextLog_) {
    nextLog_ = t + logEvery_;
    const char* st = player_->state() == PlayState::Playing ? (player_->paused() ? "paused" : "playing")
                     : player_->state() == PlayState::Opening ? "opening" : "stopped";
    std::fprintf(stderr, "[status] t=%.1f state=%s pos=%.2f dur=%.2f track=%d/%zu info='%s'\n", t, st,
                 player_->position(), player_->duration(), playlist_.currentIndex(), playlist_.size(), info.c_str());
  }
  if (!pressAtStart_.empty() && t >= 1.0) {  // one second after start
    const std::string p = pressAtStart_;
    pressAtStart_.clear();
    if (p == "volume") drag_ = Drag::Volume;       // as if the slider were held
    else if (p == "config") {  // unfold the hotkey rows
      hotkeyConfigOpen_ = true;
      fitPanelPending_ = panelAutoOpened_;
    }
    else if (p == "escape" || p == "delete") {
      SDL_Event e{};
      e.type = SDL_EVENT_KEY_DOWN;
      e.key.key = p == "escape" ? SDLK_ESCAPE : SDLK_DELETE;
      e.key.down = true;
      SDL_PushEvent(&e);
    } else activate(p == "vis" ? Hit::Vis : Hit::Collapse);
    dirty_ = true;
  }
  if (!screenshotPath_.empty() && t >= screenshotAt_) dirty_ = true;
  if (autoQuitSeconds_ > 0 && t >= autoQuitSeconds_) running_ = false;
}

void App::renderFrame() {
  computeLayout();
  panelNeedListPx_ = panelContentPx_ = panelViewPx_ = 0;
  draw();
  if (fitPanelPending_ && panelNeedListPx_ > 0) {
    // First frame of a panel that opened the playlist section itself: size it to its content.
    fitPanelPending_ = false;
    fitPanelToContent();
    computeLayout();
    draw();
  }
  double t = SDL_GetTicks() / 1000.0 - startTime_;
  if (!screenshotPath_.empty() && t >= std::max(0.0, screenshotAt_)) {
    if (SDL_Surface* s = SDL_RenderReadPixels(renderer_, nullptr)) {
      if (SDL_SaveBMP(s, screenshotPath_.c_str()))
        std::fprintf(stderr, "[app] screenshot saved to %s\n", screenshotPath_.c_str());
      SDL_DestroySurface(s);
    }
    screenshotPath_.clear();
  }
  SDL_RenderPresent(renderer_);
  gfx_.endFrame();
}

// ======================================================================= window / layout

void App::updateScale() {
  float s = SDL_GetWindowDisplayScale(window_);
  if (s <= 0) s = 1;
  if (std::fabs(s - scale_) < 0.001f && gfx_.scale() == s) return;
  scale_ = s;
  gfx_.setScale(s);
  gfx_.fitTimeFont(std::round(kColW * s), std::round(29 * s));
  applyWindowLimits();
  dirty_ = true;
}

void App::toPixels(float& x, float& y) const {
  float d = SDL_GetWindowPixelDensity(window_);
  x *= d;
  y *= d;
}

float App::minWidthPx() const { return kMinW * scale_; }
float App::windowLogicalH() const {
  int h = 0;
  SDL_GetWindowSizeInPixels(window_, nullptr, &h);
  return h / scale_;
}

// Sets the window height without the size limits or the settle logic getting in the way.
void App::setWindowLogicalH(float hl) {
  float d = SDL_GetWindowPixelDensity(window_);
  if (d <= 0) d = 1;
  int w = 0, h = 0;
  SDL_GetWindowSize(window_, &w, &h);
  const bool was = resizingSelf_;
  resizingSelf_ = true;
  SDL_SetWindowMinimumSize(window_, 1, 1);
  SDL_SetWindowMaximumSize(window_, 0, 0);
  SDL_SetWindowSize(window_, w, (int)std::ceil(std::round(hl * scale_) / d));
  resizingSelf_ = was;
  limitsKey_ = -1;
  applyWindowLimits();
  dirty_ = true;
}

void App::applyWindowLimits() {
  if (!window_) return;
  float d = SDL_GetWindowPixelDensity(window_);
  if (d <= 0) d = 1;
  auto px = [&](float logical) { return (int)std::ceil(std::round(logical * scale_) / d); };
  const int minW = (int)std::ceil(minWidthPx() / d);
  const float spec = visOpen_ ? specH_ : 0;
  if (!collapsed_) {
    // Playlist open: it takes the height. Dragged below its minimum it closes (and the
    // spectrum then shrinks), so the window may go all the way down, except while a panel
    // (Options, About, Track Info) is shown in its place.
    SDL_SetWindowMaximumSize(window_, 0, 0);
    SDL_SetWindowMinimumSize(window_, minW, px(panelShowing() ? closedHFor(spec) + kMinListExtra : closedHFor(0)));
  } else if (visOpen_) {
    // Only the spectrum: from nothing (which closes it) to its full height.
    SDL_SetWindowMaximumSize(window_, 0, px(closedHFor(kSpecMaxH)));
    SDL_SetWindowMinimumSize(window_, minW, px(closedHFor(0)));
  } else {
    // Both closed: the height is fixed.
    SDL_SetWindowMaximumSize(window_, 0, px(closedHFor(0)));
    SDL_SetWindowMinimumSize(window_, minW, px(closedHFor(0)));
  }
  limitsKey_ = (collapsed_ ? 1 : 0) | (visOpen_ ? 2 : 0) | (panelShowing() ? 4 : 0) | ((int)std::lround(specH_) << 3);
}

// How a window of the given height is divided. The playlist, when open, takes every change
// in height; once it has nothing left to give, the spectrum shrinks. With the playlist
// closed the height goes to the spectrum alone.
App::Vertical App::verticalFor(float Hl) const {
  Vertical v;
  const float spec = visOpen_ ? specH_ : 0;
  if (!collapsed_) {
    const float span = Hl - closedHFor(spec);
    if (span >= 0 || resizingSelf_) {
      v.spec = spec;
      v.listSpan = std::max(0.0f, span);
    } else {
      v.spec = spec > 0 ? std::max(0.0f, std::min(spec, Hl - closedHFor(0) - kRowGap)) : 0;
    }
  } else if (visOpen_) {
    v.spec = resizingSelf_ ? spec : std::clamp(Hl - closedHFor(0) - kRowGap, 0.0f, kSpecMaxH);
  }
  return v;
}

// Once the mouse button is up after a resize: a playlist left smaller than its minimum
// closes, a spectrum left smaller than one row closes, and the window takes the exact
// height of what remains.
void App::settleVertical() {
  if (!window_ || resizingSelf_ || fitPanelPending_) return;
  if (SDL_GetGlobalMouseState(nullptr, nullptr) & SDL_BUTTON_LMASK) return;
  const float Hl = windowLogicalH();
  const Vertical v = verticalFor(Hl);
  bool changed = false;
  if (!collapsed_ && !panelShowing() && v.listSpan < kMinListExtra - 0.75f) {
    collapsed_ = true;
    settings_.collapsed = true;
    changed = true;
  }
  if (!collapsed_) {
    if (!panelAutoOpened_) listExtra_ = std::max(kMinListExtra, v.listSpan);
  } else if (visOpen_) {
    if (v.spec < kSpecMinH - 0.75f) {
      visOpen_ = false;
      specH_ = kSpecMaxH;  // "vis" brings it back at full height
      changed = true;
    } else {
      specH_ = std::clamp(std::round(v.spec), kSpecMinH, kSpecMaxH);
    }
  }
  const float target = closedHFor(visOpen_ ? specH_ : 0) + (collapsed_ ? 0 : std::max(kMinListExtra, v.listSpan));
  const int key = (collapsed_ ? 1 : 0) | (visOpen_ ? 2 : 0) | (panelShowing() ? 4 : 0) | ((int)std::lround(specH_) << 3);
  if (changed || std::fabs(target - Hl) * scale_ > 1.5f)
    setWindowLogicalH(target);
  else if (key != limitsKey_)
    applyWindowLimits();
}

// Opens or closes the playlist section ("list").
void App::setCollapsed(bool c) {
  if (c == collapsed_) return;
  const float spec = visOpen_ ? specH_ : 0;
  if (c) {
    if (!panelAutoOpened_) listExtra_ = std::max(kMinListExtra, verticalFor(windowLogicalH()).listSpan);
    collapsed_ = true;
    setWindowLogicalH(closedHFor(spec));
  } else {
    collapsed_ = false;
    setWindowLogicalH(closedHFor(visOpen_ ? specH_ : 0) + listExtra_);
  }
  settings_.collapsed = collapsed_;
  dirty_ = true;
}

// Opens or closes the spectrum ("vis"); the playlist keeps its height.
void App::setVisOpen(bool on) {
  if (on == visOpen_) return;
  const Vertical v = verticalFor(windowLogicalH());
  visOpen_ = on;
  setWindowLogicalH(closedHFor(on ? specH_ : 0) + (collapsed_ ? 0 : std::max(kMinListExtra, v.listSpan)));
}

// A panel was opened. If the playlist section is closed it opens for the panel, and is
// then sized to the panel's content on its first frame.
void App::panelOpened() {
  if (collapsed_) {
    panelAutoOpened_ = true;
    setCollapsed(false);
  }
  fitPanelPending_ = panelAutoOpened_;
  limitsKey_ = -1;
  dirty_ = true;
}

// A panel was closed. When the last one goes, a section opened for it closes again.
void App::panelClosed() {
  if (panelShowing()) {
    fitPanelPending_ = panelAutoOpened_;  // back to the panel underneath
    return;
  }
  fitPanelPending_ = false;
  if (panelAutoOpened_) {
    setCollapsed(true);  // before clearing the flag: the panel's height is not the playlist's
    panelAutoOpened_ = false;
  }
  if (panelShift_ != 0) {
    // Put the window back where it was, unless it has been moved since.
    int wx = 0, wy = 0;
    SDL_GetWindowPosition(window_, &wx, &wy);
    if (wy == panelHomeY_ - panelShift_) SDL_SetWindowPosition(window_, wx, panelHomeY_);
    panelShift_ = 0;
  }
  limitsKey_ = -1;
  dirty_ = true;
}

void App::fitPanelToContent() {
  float d = SDL_GetWindowPixelDensity(window_);
  if (d <= 0) d = 1;
  float want = dividerFor(visOpen_ ? specH_ : 0) + kListOff + panelNeedListPx_ / scale_ + kBottomPad;
  want = std::max(want, closedHFor(visOpen_ ? specH_ : 0) + kMinListExtra);
  // If the screen has no room for it below the window, move the window up first (it goes
  // back when the panel closes); what still does not fit scrolls.
  SDL_Rect usable;
  int wx = 0, wy = 0;
  SDL_GetWindowPosition(window_, &wx, &wy);
  if (SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(window_), &usable)) {
    const int need = (int)std::ceil(want * scale_ / d);
    int room = usable.y + usable.h - wy;
    if (need > room && wy > usable.y) {
      const int shift = std::min(need - room, wy - usable.y);
      if (panelShift_ == 0) panelHomeY_ = wy;
      panelShift_ += shift;
      wy -= shift;
      room += shift;
      SDL_SetWindowPosition(window_, wx, wy);
    }
    const float roomL = room * d / scale_;
    if (roomL > closedHFor(visOpen_ ? specH_ : 0) + kMinListExtra) want = std::min(want, roomL);
    std::fprintf(stderr, "[app] panel needs %.0f px of list; window height %.0f of %.0f available (logical)\n",
                 panelNeedListPx_, want, roomL);
  }
  setWindowLogicalH(want);
}

SDL_HitTestResult SDLCALL App::hitTestCb(SDL_Window*, const SDL_Point* p, void* data) {
  return static_cast<App*>(data)->hitTestWindow(p);
}

SDL_HitTestResult App::hitTestWindow(const SDL_Point* p) {
  float x = (float)p->x, y = (float)p->y;
  toPixels(x, y);
  int w = 0, h = 0;
  SDL_GetWindowSizeInPixels(window_, &w, &h);
  float band = 4 * scale_, topBand = 3 * scale_;
  bool left = x < band, right = x >= w - band, top = y < topBand, bottom = y >= h - band;
  const bool vertical = !collapsed_ || visOpen_;  // nothing to resize vertically with both closed
  if (!vertical) top = bottom = false;
  if (popup_.open) return SDL_HITTEST_NORMAL;
  if (top && left) return SDL_HITTEST_RESIZE_TOPLEFT;
  if (top && right) return SDL_HITTEST_RESIZE_TOPRIGHT;
  if (bottom && left) return SDL_HITTEST_RESIZE_BOTTOMLEFT;
  if (bottom && right) return SDL_HITTEST_RESIZE_BOTTOMRIGHT;
  SDL_FPoint pt{x, y};
  if (SDL_PointInRectFloat(&pt, &L_.grip)) return vertical ? SDL_HITTEST_RESIZE_BOTTOMRIGHT : SDL_HITTEST_RESIZE_RIGHT;
  if (left) return SDL_HITTEST_RESIZE_LEFT;
  if (right) return SDL_HITTEST_RESIZE_RIGHT;
  if (top) return SDL_HITTEST_RESIZE_TOP;
  if (bottom) return SDL_HITTEST_RESIZE_BOTTOM;
  if (y < kTitleH * scale_ && !SDL_PointInRectFloat(&pt, &L_.minBtn) && !SDL_PointInRectFloat(&pt, &L_.closeBtn))
    return SDL_HITTEST_DRAGGABLE;
  return SDL_HITTEST_NORMAL;
}

float App::thumbWidthPx() const {
  float w = std::round(gfx_.px(16));
  if ((int)w % 2 == 0) w += 1;
  return w;
}

void App::computeLayout() {
  int w = 0, h = 0;
  SDL_GetCurrentRenderOutputSize(renderer_, &w, &h);
  const float s = scale_;
  L_.W = (float)w;
  L_.H = (float)h;
  const float Wl = w / s, Hl = h / s;
  auto R = [s](float x, float y, float rw, float rh) {
    float x0 = std::round(x * s), y0 = std::round(y * s);
    return SDL_FRect{x0, y0, std::round((x + rw) * s) - x0, std::round((y + rh) * s) - y0};
  };
  const float fullW = Wl - 2 * kPad;
  const float colX = Wl - kPad - kColW;
  L_.titleBar = R(0, 0, Wl, kTitleH);
  L_.closeBtn = R(Wl - 13, 3, 10, 10);
  L_.minBtn = R(Wl - 30, 3, 10, 10);
  // Info field stretches, the time keeps its size at the right.
  L_.info = R(kPad, kInfoY, colX - kGap - kPad, kInfoH);
  L_.time = R(colX, kInfoY - 2, kColW, kInfoH + 4);
  L_.seek = R(kPad, kSeekY, fullW, kTrackH);
  // Control row: transport at the left, the mode buttons at the right, and the volume
  // slider stretching between them.
  L_.controls = R(kPad, kCtrlY, fullW, kBtnH);
  const float step = kBtnW + kBtnGap;
  L_.prev = R(kPad, kCtrlY, kBtnW, kBtnH);
  L_.play = R(kPad + step, kCtrlY, kBtnW, kBtnH);
  L_.stop = R(kPad + 2 * step, kCtrlY, kBtnW, kBtnH);
  L_.next = R(kPad + 3 * step, kCtrlY, kBtnW, kBtnH);
  const float mx = Wl - kPad - kModeW, step2 = kBtn2W + kBtnGap;
  const float volX = kPad + kTransportW + kGap;
  L_.volume = R(volX, kCtrlY + (kBtnH - kTrackH) / 2, std::max(kVolMinW, mx - kGap - volX), kTrackH);
  L_.shuffle = R(mx, kCtrlY, kBtn2W, kBtnH);
  L_.repeat = R(mx + step2, kCtrlY, kBtn2W, kBtnH);
  L_.options = R(mx + 2 * step2, kCtrlY, kBtn2W, kBtnH);
  // Spectrum, separator and strip. With the playlist closed the strip hugs the bottom edge.
  const Vertical v = verticalFor(Hl);
  const float spec = v.spec;
  const float divY = collapsed_ && !resizingSelf_ ? Hl - kStripH : dividerFor(spec);
  L_.spectrum = spec >= 4 ? R(kPad, kSpecTop, fullW, spec) : SDL_FRect{0, 0, 0, 0};
  L_.dividerY = std::round(divY * s);
  const float btnY = divY + 1 + kRowGap, listTop = divY + kListOff;
  L_.divider2Y = std::round((listTop - kRowGap - 1) * s);
  // "vis" and "list": equal widths, narrower than the buttons at the left.
  const float tw = std::max(gfx_.textWidth(Font::Small, "vis"), gfx_.textWidth(Font::Small, "list")) / s + 8;
  L_.collapseBtn = R(Wl - kPad - tw, btnY, tw, kSmallBtnH);
  L_.visBtn = R(Wl - kPad - 2 * tw - 3, btnY, tw, kSmallBtnH);
  auto bwFor = [&](const std::string& t) { return std::max(30.0f, gfx_.textWidth(Font::Small, t) / s + 10); };
  const char* l1 = overlay_ != Overlay::None ? "close" : "save";
  const char* l2 = optionsOpen_ ? "reset" : "load";
  const char* l3 = optionsOpen_ ? "close" : "clear";
  float w1 = bwFor(l1), w2 = bwFor(l2), w3 = bwFor(l3);
  L_.btn1 = R(kPad, btnY, w1, kSmallBtnH);
  L_.btn2 = R(kPad + w1 + 3, btnY, w2, kSmallBtnH);
  L_.btn3 = R(kPad + w1 + w2 + 6, btnY, w3, kSmallBtnH);
  float listH = collapsed_ ? 0 : std::max(0.0f, Hl - listTop - kBottomPad);
  if (listH < 24) listH = 0;  // being dragged shut
  L_.list = R(kPad, listTop, fullW, listH);
  L_.listInner = R(kPad + 1, listTop + 6, fullW - 16, std::max(0.0f, listH - 12));
  L_.scrollTrack = R(Wl - kPad - 10, listTop + 6, 3, std::max(0.0f, listH - 12));
  L_.grip = R(Wl - 10, Hl - 10, 9, 9);
  L_.rowH = std::round(kRowH * s);
}

// ======================================================================= playback actions

void App::playIndex(int index, double start) {
  if (index < 0 || index >= (int)playlist_.size()) return;
  playlist_.setCurrentIndex(index);
  nextHint_ = -1;
  player_->play(playlist_.tracks()[index].location, start);
  scrollToRow(index);
  dirty_ = true;
}

void App::play() {
  if (player_->active()) {
    if (player_->paused()) player_->setPaused(false);
    return;
  }
  int idx = playlist_.currentIndex();
  if (idx < 0) {
    for (size_t i = 0; i < playlist_.size(); ++i)
      if (playlist_.tracks()[i].selected) {
        idx = (int)i;
        break;
      }
  }
  if (idx < 0 && nextHint_ >= 0 && nextHint_ < (int)playlist_.size()) idx = nextHint_;
  if (idx < 0 && !playlist_.empty()) idx = 0;
  failCount_ = 0;
  playIndex(idx);
}

void App::pause() {
  if (player_->active()) player_->setPaused(!player_->paused());
}

void App::playPause() {
  if (player_->active() && !player_->paused())
    pause();
  else
    play();
}

void App::stop() {
  player_->stop();
  dirty_ = true;
}

void App::next(bool manual) {
  int idx;
  if (playlist_.currentIndex() < 0 && nextHint_ >= 0 && nextHint_ < (int)playlist_.size())
    idx = nextHint_;
  else
    idx = playlist_.nextIndex(settings_.shuffle, manual || settings_.repeat);
  if (idx < 0) {
    stop();
    return;
  }
  if (manual) failCount_ = 0;
  playIndex(idx);
}

void App::previous() {
  int idx = playlist_.prevIndex(settings_.shuffle, true);
  failCount_ = 0;
  if (idx >= 0) playIndex(idx);
}

void App::onPlayerEvent(const PlayerEvent& ev) {
  std::fprintf(stderr, "[app] track %s (%s)\n", ev.type == PlayerEvent::TrackFailed ? "failed" : "ended",
               ev.message.c_str());
  if (ev.type == PlayerEvent::TrackFailed)
    ++failCount_;
  else
    failCount_ = 0;
  if (failCount_ > 0 && failCount_ >= (int)playlist_.size()) {
    std::fprintf(stderr, "[app] every entry failed to play; stopping\n");
    failCount_ = 0;
    stop();
    return;
  }
  next(false);
}

void App::setVolume(float v) {
  v = std::clamp(v, 0.0f, 1.0f);
  player_->setVolume(v);
  settings_.volume = v;
  dirty_ = true;
}

void App::openRequest(const std::vector<std::string>& paths, bool enqueue) {
  if (paths.empty()) {
    restoreWindow();
    return;
  }
  uint64_t now = SDL_GetTicks();
  // Explorer starts one process per selected file; merge a burst of "play" requests.
  if (!enqueue && lastReplaceTicks_ && now - lastReplaceTicks_ < 1500) enqueue = true;
  auto tracks = expandLocations(paths);
  if (tracks.empty()) return;
  if (enqueue) {
    addTracks(std::move(tracks), false, false);  // adding never starts playback
  } else {
    lastReplaceTicks_ = now;
    addTracks(std::move(tracks), true, true);
  }
}

void App::addTracks(std::vector<Track> tracks, bool replace, bool playFirst, size_t insertAt) {
  if (replace) {
    playlist_.clear();
    meta_->cancelAll();
    metaRequested_.clear();
    listScroll_ = 0;
    nextHint_ = -1;
  }
  bool any = !tracks.empty();
  size_t first = playlist_.add(std::move(tracks), insertAt);
  requestMetadata();
  if (playFirst && any) {
    failCount_ = 0;
    playIndex((int)first);
  }
  dirty_ = true;
}

void App::requestMetadata() {
  for (auto& t : playlist_.tracks()) {
    if (t.infoLoaded) continue;
    auto it = std::lower_bound(metaRequested_.begin(), metaRequested_.end(), t.id);
    if (it != metaRequested_.end() && *it == t.id) continue;
    metaRequested_.insert(it, t.id);
    meta_->request(t.id, t.location);
  }
}

void App::applyMetadata() {
  auto results = meta_->takeResults();
  for (auto& r : results) {
    int idx = playlist_.indexOfId(r.id);
    if (idx < 0) continue;
    Track& t = playlist_.tracks()[idx];
    t.infoLoaded = true;
    if (!r.ok) continue;
    t.title = r.tags.title;
    t.artist = r.tags.artist;
    t.album = r.tags.album;
    t.trackNumber = r.tags.trackNumber;
    if (r.tags.duration > 0) t.duration = r.tags.duration;
  }
  if (!results.empty()) dirty_ = true;
}

void App::removeSelected() {
  int cur = playlist_.currentIndex();
  if (cur >= 0 && playlist_.tracks()[cur].selected) {
    int before = 0;
    for (int i = 0; i < cur; ++i) before += !playlist_.tracks()[i].selected;
    nextHint_ = before;
  }
  playlist_.removeSelected();
  clampScroll();
  dirty_ = true;
}

void App::minimizeWindow() {
  if (settings_.minimizeToTray && platform_->showTray(lastInfo_.empty() ? "WimAnp" : "WimAnp - " + lastInfo_)) {
    SDL_HideWindow(window_);
    hiddenToTray_ = true;
  } else {
    SDL_MinimizeWindow(window_);
  }
}

void App::restoreWindow() {
  SDL_ShowWindow(window_);
  SDL_RestoreWindow(window_);
  SDL_RaiseWindow(window_);
  if (hiddenToTray_) platform_->hideTray();
  hiddenToTray_ = false;
  dirty_ = true;
}

static void SDLCALL dialogCallback(void* userdata, const char* const* filelist, int filter) {
  intptr_t kind = (intptr_t)userdata & 0xff;
  uint32_t evType = (uint32_t)((intptr_t)userdata >> 8);
  if (!filelist || !filelist[0]) return;
  auto* res = new DialogResult{(int)kind, filter, {}};
  for (const char* const* f = filelist; *f; ++f) res->paths.push_back(*f);
  SDL_Event e{};
  e.type = evType;
  e.user.data1 = res;
  if (!SDL_PushEvent(&e)) delete res;
}

void App::loadPlaylistDialog() {
  static const SDL_DialogFileFilter filters[] = {{"Playlists", "m3u;m3u8;pls"}, {"All files", "*"}};
  SDL_ShowOpenFileDialog(dialogCallback, (void*)(((intptr_t)dialogEvent_ << 8) | 1), window_, filters, 2, nullptr, false);
}

void App::addFilesDialog() {
  static std::string pattern;
  if (pattern.empty()) {
    for (auto& e : audioExtensions()) pattern += e + ";";
    pattern += "m3u;m3u8;pls";
  }
  static SDL_DialogFileFilter filters[2];
  filters[0] = {"Audio files and playlists", pattern.c_str()};
  filters[1] = {"All files", "*"};
  SDL_ShowOpenFileDialog(dialogCallback, (void*)(((intptr_t)dialogEvent_ << 8) | 3), window_, filters, 2, nullptr, true);
}

void App::savePlaylistDialog() {
  static const SDL_DialogFileFilter filters[] = {
      {"M3U8 playlist", "m3u8"}, {"M3U playlist", "m3u"}, {"PLS playlist", "pls"}};
  SDL_ShowSaveFileDialog(dialogCallback, (void*)(((intptr_t)dialogEvent_ << 8) | 2), window_, filters, 3, nullptr);
}

// ======================================================================= drawing

std::string App::infoText() {
  int cur = playlist_.currentIndex();
  std::string loc = player_->active() ? player_->location() : (cur >= 0 ? playlist_.tracks()[cur].location : "");
  if (loc.empty()) return "";
  const Track* t = (cur >= 0 && playlist_.tracks()[cur].location == loc) ? &playlist_.tracks()[cur] : nullptr;
  int mode = std::max(0, settings_.infoMode);
  if (isUrl(loc)) {
    StreamMeta m = player_->streamMeta();
    std::string station = !m.station.empty() ? m.station : (t && !t->listTitle.empty() ? t->listTitle : fileNameOf(loc));
    if (player_->state() == PlayState::Opening) return "connecting: " + station;
    std::string artist, title;
    if (!splitArtistTitle(m.title, artist, title)) title = m.title;
    switch (mode % 3) {
      case 0: {
        std::string s = join({artist, title});
        return s.empty() ? station : s;
      }
      case 1: return join({station, title});
      default: return !m.url.empty() ? m.url : loc;
    }
  }
  TrackTags tags;
  if (player_->active() && player_->location() == loc) tags = player_->tags();
  if (t) {
    if (tags.title.empty()) tags.title = t->title;
    if (tags.artist.empty()) tags.artist = t->artist;
    if (tags.trackNumber.empty()) tags.trackNumber = t->trackNumber;
    if (tags.duration <= 0) tags.duration = t->duration;
  }
  std::string file = fileNameOf(loc);
  std::string title = !tags.title.empty() ? tags.title : (t && !t->listTitle.empty() ? t->listTitle : file);
  std::string len = tags.duration > 0 ? formatHMS(tags.duration) : "";
  switch (mode % 4) {
    case 0: return join({tags.trackNumber, tags.artist, title, len});
    case 1: return join({!tags.artist.empty() ? tags.artist : title, len});
    case 2: return join({title, len});
    default: return join({file, len});
  }
}

int App::infoModeCount() const {
  std::string loc = player_->active() ? player_->location() : "";
  int cur = playlist_.currentIndex();
  if (loc.empty() && cur >= 0) loc = playlist_.tracks()[cur].location;
  return isUrl(loc) ? 3 : 4;
}

void App::draw() {
  const Color c1 = colorFromHex(settings_.colors[0]);
  const Color c2 = colorFromHex(settings_.colors[1]);
  gfx_.setClip(nullptr);
  SDL_SetRenderDrawColor(renderer_, c1.r, c1.g, c1.b, 255);
  SDL_RenderClear(renderer_);

  drawTitleBar();
  drawInfo();
  drawTime();
  drawSpectrum();
  drawControls();

  // Seek ("tracking") bar
  double dur = player_->duration();
  bool seekable = player_->seekable() && dur > 0;
  float frac = 0;
  if (seekPreview_ >= 0 && drag_ == Drag::Seek)
    frac = seekPreview_;
  else if (seekable)
    frac = (float)std::clamp(player_->position() / dur, 0.0, 1.0);
  drawSlider(L_.seek, frac, seekable);
  drawVolumeValue();

  // Separator above the button strip, and below it when the playlist section is open.
  const Color c3 = colorFromHex(settings_.colors[2]);
  gfx_.fill({2 * gfx_.line(), L_.dividerY, L_.W - 4 * gfx_.line(), gfx_.line()}, c3);
  if (!collapsed_ && L_.list.h > 0)
    gfx_.fill({2 * gfx_.line(), L_.divider2Y, L_.W - 4 * gfx_.line(), gfx_.line()}, c3);

  if (overlay_ != Overlay::None) {
    drawSmallButton(Hit::Btn1, L_.btn1, "close");
  } else if (optionsOpen_) {
    drawSmallButton(Hit::Btn1, L_.btn1, "save");
    drawSmallButton(Hit::Btn2, L_.btn2, "reset");
    drawSmallButton(Hit::Btn3, L_.btn3, "close");
  } else {
    drawSmallButton(Hit::Btn1, L_.btn1, "save");
    drawSmallButton(Hit::Btn2, L_.btn2, "load");
    drawSmallButton(Hit::Btn3, L_.btn3, "clear");
  }
  drawSmallButton(Hit::Vis, L_.visBtn, "vis", visOpen_);
  drawSmallButton(Hit::Collapse, L_.collapseBtn, "list", !collapsed_);
  if (!collapsed_ && L_.list.h > 0) {
    if (overlay_ == Overlay::About)
      drawAbout();
    else if (overlay_ == Overlay::TrackInfo)
      drawTrackInfo();
    else if (optionsOpen_)
      drawOptions();
    else
      drawPlaylist();
  }
  gfx_.setClip(nullptr);
  // Window trim: inset by its own thickness, leaving a colour-1 band outside it.
  const float trim = gfx_.line();
  gfx_.outline({trim, trim, L_.W - 2 * trim, L_.H - 2 * trim}, c2);
  drawGrip();
  drawPopup();
}

void App::drawTitleBar() {
  const Color c1 = colorFromHex(settings_.colors[0]);
  const Color c2 = colorFromHex(settings_.colors[1]);
  const Color c3 = colorFromHex(settings_.colors[2]);
  const SDL_FRect nameBox{gfx_.px(4), 0, std::min(gfx_.px(100), L_.minBtn.x - gfx_.px(8)), L_.titleBar.h + gfx_.px(1)};
  if (float aspect = gfx_.imageAspect(logoImage_); aspect > 0) {
    // Text logo, 13 logical px tall (its lettering about matches the old caption's
    // cap height; the swoosh sits below), vertically centred where the caption was.
    float h = std::round(gfx_.px(13));
    float w = std::round(h * aspect);
    if (w > nameBox.w) {
      w = std::floor(nameBox.w);
      h = std::round(w / aspect);
    }
    gfx_.image(logoImage_, {nameBox.x, std::round(nameBox.y + (nameBox.h - h) / 2), w, h});
  } else {
    gfx_.textIn(Font::Body, "WimAnp", nameBox, c2);
  }
  for (auto [id, r, ic] : {std::make_tuple(Hit::Minimize, L_.minBtn, Icon::Minimize),
                           std::make_tuple(Hit::Close, L_.closeBtn, Icon::Close)}) {
    bool down = pressed_ == id && pressedInside_;
    gfx_.fill(r, c2);
    gfx_.icon(ic, {r.x + 1, r.y + 1, r.w - 2, r.h - 2}, down ? c3 : c1);
  }
}

void App::drawInfo() {
  const Color c3 = colorFromHex(settings_.colors[2]);
  const Color c4 = colorFromHex(settings_.colors[3]);
  if (L_.info.w <= 0) return;
  gfx_.fill(L_.info, c3);
  const std::string& s = lastInfo_;
  if (s.empty()) return;
  float pad = gfx_.px(5);
  SDL_FRect clip{L_.info.x + pad, L_.info.y, L_.info.w - 2 * pad, L_.info.h};
  gfx_.setClip(&clip);
  float y = L_.info.y + (L_.info.h - gfx_.fontHeight(Font::Body)) / 2;
  if (!infoOverflow_) {
    gfx_.text(Font::Body, s, clip.x, y, c4);
  } else {
    // The text repeats after a gap; infoScroll_ is kept within one cycle.
    float tw = gfx_.textWidth(Font::Body, s), gap = gfx_.px(40);
    float off = std::round(infoScroll_);
    gfx_.text(Font::Body, s, clip.x - off, y, c4);
    gfx_.text(Font::Body, s, clip.x - off + tw + gap, y, c4);
  }
  gfx_.setClip(nullptr);
}

void App::drawTime() {
  const Color c4 = colorFromHex(settings_.colors[3]);
  double pos = player_->active() ? player_->position() : 0;
  if (drag_ == Drag::Seek && seekPreview_ >= 0 && player_->duration() > 0) pos = seekPreview_ * player_->duration();
  double dur = player_->duration();
  bool remaining = settings_.timeRemaining && dur > 0 && player_->active() && !player_->isStream();
  double shown = remaining ? std::max(0.0, dur - pos) : pos;
  std::string s = formatHMS(shown);
  float tw = gfx_.textWidth(Font::Time, s);
  float digitTop = gfx_.digitTop(Font::Time);
  float digitH = gfx_.fontAscent(Font::Time) - digitTop;
  float x = L_.time.x + L_.time.w - tw;
  float y = L_.time.y + (L_.time.h - digitH) / 2 - digitTop;
  gfx_.text(Font::Time, s, x, y, c4);
  if (remaining) {
    float mw = gfx_.px(5), mh = std::max(1.0f, std::round(gfx_.px(2)));
    gfx_.fill({std::round(x - mw - gfx_.px(2)), std::round(L_.time.y + L_.time.h / 2 - mh / 2), mw, mh}, c4);
  }
}

void App::drawSpectrum() {
  const Color c1 = colorFromHex(settings_.colors[0]);
  const Color c2 = colorFromHex(settings_.colors[1]);
  const Color c3 = colorFromHex(settings_.colors[2]);
  if (L_.spectrum.w <= 0) return;
  gfx_.fill(L_.spectrum, c3);
  float t = gfx_.line();
  SDL_FRect in{L_.spectrum.x + t + 1, L_.spectrum.y + t + 1, L_.spectrum.w - 2 * t - 2, L_.spectrum.h - 2 * t - 2};
  float barW = std::max(1.0f, std::round(scale_));
  float step = std::max(1.0f, std::round(2 * scale_));
  const auto& bars = spectrum_.bars();
  float bottom = in.y + in.h;
  for (size_t i = 0; i < bars.size(); ++i) {
    float h = std::round(bars[i] * in.h);
    if (h < 1) continue;
    float x = in.x + i * step;
    if (x + barW > in.x + in.w) break;
    gfx_.addGradientBar(x, bottom - h, barW, bottom, c2, c1);
  }
  gfx_.flushBars();
  gfx_.outline(L_.spectrum, mix(c3, c1, 0.35f));  // the quiet border the buttons use
}

void App::drawSlider(const SDL_FRect& track, float frac, bool enabled) {
  const Color c1 = colorFromHex(settings_.colors[0]);
  const Color c2 = colorFromHex(settings_.colors[1]);
  const Color c3 = colorFromHex(settings_.colors[2]);
  const Color dark = mix(c1, Color{0, 0, 0, 255}, 0.6f);
  gfx_.fill(track, dark);
  // Odd thumb width and odd centre-line width, both on whole pixels, so the line is exactly centred.
  float tw = thumbWidthPx(), th = std::round(gfx_.px(11));
  float x = std::round(track.x + (track.w - tw) * std::clamp(frac, 0.0f, 1.0f));
  SDL_FRect thumb{x, std::round(track.y + track.h / 2 - th / 2), tw, th};
  gfx_.fill(thumb, mix(dark, c3, 0.45f));
  float ow = gfx_.line();
  gfx_.outline(thumb, enabled ? c2 : mix(c2, c1, 0.5f), ow);
  float lw = gfx_.line();
  if ((int)lw % 2 == 0) lw -= 1;
  gfx_.fill({x + (tw - lw) / 2, thumb.y + ow, lw, thumb.h - 2 * ow}, enabled ? c2 : mix(c2, c1, 0.5f));
}

// "0%" to "100%" in a small label above the volume thumb, while it is being dragged and
// for a moment after a mouse-wheel change.
void App::drawVolumeValue() {
  if (drag_ != Drag::Volume && !volumeShownUntil_) return;
  const Color c1 = colorFromHex(settings_.colors[0]);
  const Color c3 = colorFromHex(settings_.colors[2]);
  const Color c4 = colorFromHex(settings_.colors[3]);
  const float vol = std::clamp(settings_.volume, 0.0f, 1.0f);
  const std::string s = std::to_string((int)std::lround(vol * 100)) + "%";
  const float tw = thumbWidthPx(), th = std::round(gfx_.px(kThumbH));
  const float thumbX = std::round(L_.volume.x + (L_.volume.w - tw) * vol);
  const float thumbTop = std::round(L_.volume.y + L_.volume.h / 2 - th / 2);
  const float digitTop = gfx_.digitTop(Font::Small), digitH = gfx_.fontAscent(Font::Small) - digitTop;
  const float padX = gfx_.px(3), padY = gfx_.px(2);
  const float w = std::round(gfx_.textWidth(Font::Small, s) + 2 * padX), h = std::round(digitH + 2 * padY);
  float x = std::round(thumbX + tw / 2 - w / 2);
  x = std::clamp(x, L_.controls.x, L_.controls.x + L_.controls.w - w);
  const SDL_FRect box{x, thumbTop - gfx_.px(2) - h, w, h};
  gfx_.fill(box, mix(c1, Color{0, 0, 0, 255}, 0.6f));
  gfx_.outline(box, c3);
  gfx_.text(Font::Small, s, std::round(box.x + padX), std::round(box.y + padY - digitTop), c4);
}

void App::drawButton(Hit id, const SDL_FRect& r, Icon icon, bool activated) {
  const Color c1 = colorFromHex(settings_.colors[0]);
  const Color c2 = colorFromHex(settings_.colors[1]);
  const Color c3 = colorFromHex(settings_.colors[2]);
  const Color c4 = colorFromHex(settings_.colors[3]);
  gfx_.fill(r, mix(c1, Color{0, 0, 0, 255}, 0.6f));
  gfx_.outline(r, c3);  // the buttons stand directly on the window background
  bool down = pressed_ == id && pressedInside_;
  Color ic = down ? c3 : activated ? c2 : c4;
  float side = std::round(std::min(r.w, r.h) * 0.66f);
  float w = (icon == Icon::Shuffle || icon == Icon::Repeat) ? std::round(side * 1.3f) : side;
  gfx_.icon(icon, {std::round(r.x + (r.w - w) / 2), std::round(r.y + (r.h - side) / 2), w, side}, ic);
}

void App::drawControls() {
  float vol = drag_ == Drag::Volume ? settings_.volume : player_->volume();
  drawSlider(L_.volume, vol, true);
  bool playing = player_->active() && !player_->paused();
  drawButton(Hit::Prev, L_.prev, Icon::Prev, false);
  drawButton(Hit::Play, L_.play, playing ? Icon::Pause : Icon::Play, false);
  drawButton(Hit::Stop, L_.stop, Icon::Stop, false);
  drawButton(Hit::Next, L_.next, Icon::Next, false);
  drawButton(Hit::Shuffle, L_.shuffle, Icon::Shuffle, settings_.shuffle);
  drawButton(Hit::Repeat, L_.repeat, Icon::Repeat, settings_.repeat);
  drawButton(Hit::Options, L_.options, Icon::Gear, optionsOpen_);
}

void App::drawSmallButton(Hit id, const SDL_FRect& r, const std::string& label, bool activated) {
  // Same look and states as the control buttons: dark face, quiet border, grey / navy
  // (pressed) / accent (activated) lettering.
  const Color c1 = colorFromHex(settings_.colors[0]);
  const Color c2 = colorFromHex(settings_.colors[1]);
  const Color c3 = colorFromHex(settings_.colors[2]);
  const Color c4 = colorFromHex(settings_.colors[3]);
  bool down = pressed_ == id && pressedInside_;
  gfx_.fill(r, mix(c1, Color{0, 0, 0, 255}, 0.6f));
  gfx_.outline(r, c3);
  gfx_.textIn(Font::Small, label, {r.x, r.y - gfx_.px(0.5f), r.w, r.h}, down ? c3 : activated ? c2 : c4, 1);
}

float App::listContentHeight() const { return playlist_.size() * L_.rowH; }

void App::drawPlaylist() {
  const Color c1 = colorFromHex(settings_.colors[0]);
  const Color c2 = colorFromHex(settings_.colors[1]);
  const Color c3 = colorFromHex(settings_.colors[2]);
  const Color c4 = colorFromHex(settings_.colors[3]);
  gfx_.fill(L_.list, c3);
  gfx_.outline(L_.list, mix(c3, c1, 0.35f));
  clampScroll();

  const SDL_FRect& in = L_.listInner;
  gfx_.setClip(&in);
  const auto& tracks = playlist_.tracks();
  int cur = playlist_.currentIndex();
  float rowH = L_.rowH;
  float textX = in.x + gfx_.px(11);
  float durRight = in.x + in.w - gfx_.px(6);
  float durW = gfx_.textWidth(Font::Body, "00:00:00");
  int first = std::max(0, (int)(listScroll_ / rowH));
  int last = std::min((int)tracks.size(), (int)((listScroll_ + in.h) / rowH) + 1);
  for (int i = first; i < last; ++i) {
    const Track& t = tracks[i];
    float y = in.y + i * rowH - listScroll_;
    SDL_FRect row{in.x + gfx_.px(3), y, in.w - gfx_.px(3), rowH};
    Color tc = i == cur ? c2 : c4;
    float ty = y + (rowH - gfx_.fontHeight(Font::Body)) / 2;
    SDL_FRect nameClip{textX, std::max(y, in.y), durRight - durW - gfx_.px(8) - textX, rowH};
    SDL_FRect nameClipI;
    if (SDL_GetRectIntersectionFloat(&nameClip, &in, &nameClipI)) {
      gfx_.setClip(&nameClipI);
      gfx_.text(Font::Body, t.displayName(), textX, ty, tc);
      gfx_.setClip(&in);
    }
    std::string dur = t.isStream ? "" : t.duration > 0 ? formatHMS(t.duration) : "";
    if (!dur.empty()) gfx_.text(Font::Body, dur, durRight - gfx_.textWidth(Font::Body, dur), ty, tc);
    if (t.selected) gfx_.outline(row, c1);
  }
  if (drag_ == Drag::Rows && dropIndex_ >= 0) {
    float y = in.y + dropIndex_ * rowH - listScroll_;
    gfx_.fill({in.x + gfx_.px(3), std::round(y - gfx_.line()), in.w - gfx_.px(3), 2 * gfx_.line()}, c2);
  }
  if (tracks.empty()) {
    gfx_.textIn(Font::Body, "playlist empty", {in.x, in.y, in.w, std::min(in.h, gfx_.px(60))},
                Color{c4.r, c4.g, c4.b, 110}, 1);
  }
  gfx_.setClip(nullptr);

  drawScrollbar(listContentHeight(), in.h, listScroll_);
}

// The scrollbar of the playlist section: its dark track is always there; when the content
// is taller than the view, a thin accent line in the track shows the position.
void App::drawScrollbar(float content, float view, float scroll) {
  const Color c1 = colorFromHex(settings_.colors[0]);
  const Color c2 = colorFromHex(settings_.colors[1]);
  const SDL_FRect& tr = L_.scrollTrack;
  gfx_.fill(tr, mix(c1, Color{0, 0, 0, 255}, 0.6f));
  if (content <= view || view <= 0) return;
  const float thumbH = std::max(gfx_.px(20), tr.h * view / content);
  const float thumbY = tr.y + (tr.h - thumbH) * std::clamp(scroll / (content - view), 0.0f, 1.0f);
  const float lw = gfx_.line();
  gfx_.fill({std::round(tr.x + (tr.w - lw) / 2), std::round(thumbY), lw, std::round(thumbH)}, c2);
}

void App::drawGrip() {
  // A small solid corner, tucked inside the window trim.
  const Color c2 = colorFromHex(settings_.colors[1]);
  const float x1 = L_.W - 2 * gfx_.line(), y1 = L_.H - 2 * gfx_.line();
  const int n = (int)std::round(gfx_.px(6));
  for (int k = 0; k < n; ++k) gfx_.fill({x1 - (n - k), y1 - k - 1, (float)(n - k), 1}, c2);
}

}  // namespace ui
