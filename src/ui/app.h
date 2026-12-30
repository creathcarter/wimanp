// The WimAnp application: window, layout, drawing and interaction.
#pragma once
#include <SDL3/SDL.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/metadata_loader.h"
#include "core/player.h"
#include "core/playlist.h"
#include "core/settings.h"
#include "core/spectrum.h"
#include "platform/platform.h"
#include "ui/gfx.h"

namespace ui {

// All rectangles are in render pixels.
struct Layout {
  float W = 0, H = 0;
  SDL_FRect titleBar, minBtn, closeBtn;
  SDL_FRect info, time;
  SDL_FRect spectrum, controls, volume;
  SDL_FRect prev, play, stop, next, shuffle, repeat, options;
  SDL_FRect seek;
  float dividerY = 0;
  float divider2Y = 0;         // second separator, below the strip (playlist open)
  SDL_FRect visBtn, collapseBtn;  // "vis" (spectrum) and "list" (playlist) toggles
  SDL_FRect btn1, btn2, btn3;  // save/load/clear (or save/close in options)
  SDL_FRect list, listInner, scrollTrack;
  SDL_FRect grip;
  float rowH = 0;
};

enum class Hit {
  None, Minimize, Close, Info, Time, Volume, Prev, Play, Stop, Next, Shuffle, Repeat, Options, Seek,
  Vis, Collapse, Btn1, Btn2, Btn3, Scrollbar, List, OptionsPanel, Panel
};

// Panels shown over the playlist area (on top of Options when that is open).
enum class Overlay { None, About, TrackInfo };

// Result of an asynchronous file dialog, delivered through an SDL user event.
struct DialogResult {
  int kind;    // 1 = load playlist, 2 = save playlist, 3 = add files
  int filter;  // index of the chosen filter
  std::vector<std::string> paths;
};

struct Popup {
  bool open = false;
  SDL_FRect rect{};
  std::vector<std::string> items;  // "-" = separator
  std::vector<bool> disabled;       // greyed-out, not selectable
  int highlight = -1;     // item drawn in accent colour (current value)
  int hover = -1;
  int scroll = 0;
  int visibleRows = 0;
  std::function<void(int)> onPick;
};

// Options panel model: sections of items, built from small descriptors so new options
// only need a new entry in buildOptions().
struct OptionItem {
  enum Kind { Color, Choice, Toggle, Buttons, Hotkey } kind;
  std::string label;
  OptionItem(Kind k, std::string l) : kind(k), label(std::move(l)) {}
  int colorIndex = 0;                                    // Color
  std::function<std::vector<std::string>()> choices;     // Choice
  std::function<int()> current;                          // Choice: selected index (-1 = none)
  std::function<std::string()> currentText;              // Choice: shown text
  std::function<void(int)> pick;                         // Choice
  std::function<bool()> get;                             // Toggle
  std::function<void(bool)> set;                         // Toggle
  std::vector<std::pair<std::string, std::function<void()>>> buttons;  // Buttons
  std::function<std::string()> status;                   // Buttons: status text
  int hotkeyIndex = 0;                                   // Hotkey: wimanp::HotkeyAction
  std::function<bool()> visible;                         // any kind: unset = always shown
};
struct OptionSection {
  std::string title;
  std::vector<OptionItem> items;
};

class App {
 public:
  App();
  ~App();
  int run(int argc, char** argv);

 private:
  // ---- lifecycle (app.cpp)
  bool init(const std::vector<std::string>& files, bool enqueue);
  void shutdown();
  void loadState();
  void saveState();
  void tick();
  void renderFrame();
  static bool SDLCALL eventWatch(void* userdata, SDL_Event* e);

  // ---- window / layout
  void updateScale();
  void computeLayout();
  float minWidthPx() const;
  // Vertical arrangement for a window height: spectrum height, and the height the open
  // playlist section adds below the button strip (see app.cpp).
  struct Vertical {
    float spec = 0, listSpan = 0;
  };
  Vertical verticalFor(float logicalH) const;
  float windowLogicalH() const;
  void setWindowLogicalH(float h);
  void settleVertical();
  void applyWindowLimits();
  void setCollapsed(bool c);
  void setVisOpen(bool on);
  bool panelShowing() const { return optionsOpen_ || overlay_ != Overlay::None; }
  void panelOpened();
  void panelClosed();
  void fitPanelToContent();
  SDL_HitTestResult hitTestWindow(const SDL_Point* p);
  static SDL_HitTestResult SDLCALL hitTestCb(SDL_Window* w, const SDL_Point* p, void* data);
  void toPixels(float& x, float& y) const;

  // ---- playback actions
  void playIndex(int index, double start = 0);
  void playPause();
  void play();
  void pause();
  void stop();
  void next(bool manual);
  void previous();
  void onPlayerEvent(const wimanp::PlayerEvent& ev);
  void setVolume(float v);
  void openRequest(const std::vector<std::string>& paths, bool enqueue);
  void addTracks(std::vector<wimanp::Track> tracks, bool replace, bool playFirst, size_t insertAt = SIZE_MAX);
  void requestMetadata();
  void applyMetadata();
  void removeSelected();
  void minimizeWindow();
  void restoreWindow();
  void savePlaylistDialog();
  void loadPlaylistDialog();
  void addFilesDialog();
  void openAbout();
  void closeOverlay();
  void drawAbout();
  void openTrackInfo(const std::string& location, uint64_t trackId);
  void drawTrackInfo();
  void panelWheel(float dy);
  void drawPanelScrollbar(float scroll);
  void drawScrollbar(float content, float view, float scroll);
  void drawVolumeValue();
  void removeMenuTrack();

  // ---- drawing (app.cpp)
  void draw();
  void drawTitleBar();
  void drawInfo();
  void drawTime();
  void drawSpectrum();
  void drawControls();
  void drawSlider(const SDL_FRect& track, float frac, bool enabled);
  float thumbWidthPx() const;  // odd number of pixels so the centre line is exact
  void drawButton(Hit id, const SDL_FRect& r, Icon icon, bool activated);
  void drawSmallButton(Hit id, const SDL_FRect& r, const std::string& label, bool activated = false);
  void drawPlaylist();
  void drawPopup();
  void drawGrip();
  std::string infoText();
  int infoModeCount() const;

  // ---- input (app_input.cpp)
  void handleEvent(const SDL_Event& e);
  void onMouseDown(float x, float y, int button, int clicks, SDL_Keymod mods);
  void onMouseUp(float x, float y, int button);
  void onMouseMove(float x, float y);
  void onWheel(float x, float y, float dy);
  void onKey(const SDL_KeyboardEvent& k);
  Hit hitTest(float x, float y) const;
  void activate(Hit h);
  int rowAt(float y) const;
  int dropIndexAt(float y) const;
  void scrollToRow(int row);
  void clampScroll();
  float listContentHeight() const;
  void openPopup(float x, float y, std::vector<std::string> items, int highlight, std::function<void(int)> onPick,
                 float minWidth = 0, std::vector<bool> disabled = {});
  bool popupItemRect(int idx, SDL_FRect& out) const;
  int popupItemAt(float x, float y) const;
  void showContextMenu(float x, float y, Hit where);
  void setVolumeFromX(float x);
  float seekFracFromX(float x) const;

  // ---- options (app_options.cpp)
  void buildOptions();
  void openOptions();
  void closeOptions(bool keepChanges);
  void saveOptions();
  void resetOptions();
  void openPicker(int colorIndex);
  void setColorFromPicker();
  void syncPickerFromColor();
  void applyOptions(const wimanp::Settings& before);
  void drawOptions();
  bool optionsMouseDown(float x, float y);
  void optionsWheel(float dy);
  void commitColorEdit(bool apply);
  void optionsTextInput(const char* text);
  bool optionsKey(const SDL_KeyboardEvent& k);
  void beginHotkeyCapture(int action);
  void endHotkeyCapture();
  void applyHotkeys();
  void scanFontsStep();
  std::vector<std::string> fontChoices();

  // ---- members
  SDL_Window* window_ = nullptr;
  SDL_Renderer* renderer_ = nullptr;
  Gfx gfx_;
  std::unique_ptr<platform::Platform> platform_;
  wimanp::Settings settings_;
  wimanp::Settings savedOptions_;  // snapshot taken when the options panel opens
  wimanp::Playlist playlist_;
  std::unique_ptr<wimanp::Player> player_;
  std::unique_ptr<wimanp::MetadataLoader> meta_;
  wimanp::SpectrumAnalyzer spectrum_;
  std::string prefDir_, baseDir_;
  Layout L_;
  float scale_ = 1.0f;
  bool running_ = true;
  bool hiddenToTray_ = false;
  bool collapsed_ = false;
  // Vertical state (logical px). Two sections open and close independently: the spectrum
  // ("vis", specH_ tall) and the playlist ("list", adding listExtra_ to the window).
  bool visOpen_ = true;
  float specH_ = 79;
  float listExtra_ = 400;
  bool resizingSelf_ = false;   // changing the window size ourselves: size and state are out of step
  int limitsKey_ = -1;          // state the current window size limits were set for
  // Options / About / Track Info opened while the playlist was closed: the section was
  // opened for them, is sized to their content and closes again with them.
  bool panelAutoOpened_ = false;
  bool fitPanelPending_ = false;
  int panelShift_ = 0, panelHomeY_ = 0;  // window moved up to make room for a panel
  float panelContentPx_ = 0, panelViewPx_ = 0;  // scrolling extent of the panel shown (set while drawing)
  float panelNeedListPx_ = 0;   // list height that shows the whole panel (set while drawing)
  uint64_t lastTicks_ = 0;
  // info field scrolling: offset in pixels; auto-scroll pauses until infoPauseUntil_ (seconds)
  float infoScroll_ = 0;
  double infoPauseUntil_ = 0;
  bool infoOverflow_ = false;
  std::string lastInfo_;
  bool dirty_ = true;

  // interaction state
  Hit pressed_ = Hit::None;
  bool pressedInside_ = false;
  enum class Drag { None, Volume, Seek, Scroll, Rows, RowsPending, InfoPending, Info, PickerSV, PickerHue } drag_ =
      Drag::None;
  float dragStartX_ = 0;
  float seekPreview_ = -1;
  uint64_t volumeShownUntil_ = 0;  // ticks: the volume readout stays up briefly after a wheel change
  float dragStartY_ = 0, dragOffset_ = 0;
  float mouseX_ = -1, mouseY_ = -1;
  int anchorRow_ = -1;
  int pendingSelectRow_ = -1;
  int dropIndex_ = -1;
  float listScroll_ = 0;  // pixels
  Popup popup_;
  int nextHint_ = -1;     // where to continue after the current track was removed
  int failCount_ = 0;
  uint64_t lastReplaceTicks_ = 0;
  std::vector<std::string> pendingDrops_;
  std::vector<uint64_t> metaRequested_;  // ids already queued for tag reading (sorted)
  uint32_t dialogEvent_ = 0;

  // overlay panels (About / Track Info)
  Overlay overlay_ = Overlay::None;
  float panelScroll_ = 0;
  SDL_FRect linkRect_{};
  wimanp::InfoFields trackInfo_;
  std::string trackInfoName_;
  int iconImage_ = -1;  // Gfx image handles: app icon (About panel)
  int logoImage_ = -1;  // and text logo (title bar, About panel)
  // right-click menu context
  int menuRow_ = -1;
  std::string menuTargetLocation_;
  uint64_t menuTargetId_ = 0;

  // options panel
  bool optionsOpen_ = false;
  std::vector<OptionSection> optionSections_;
  float optionsScroll_ = 0;
  struct OptHit {
    SDL_FRect rect;
    int section, item, part;
  };
  std::vector<OptHit> optHits_;
  int editColor_ = -1;  // colour index being edited as hex
  uint32_t editOrig_ = 0;
  std::string editText_;
  std::string shellStatus_;
  bool hotkeyConfigOpen_ = false;  // the four hotkey rows are unfolded
  int hotkeyCapture_ = -1;         // action whose combination is being recorded
  std::string hotkeyHint_;
  std::vector<std::pair<std::string, std::string>> fonts_;  // (family, path)
  std::vector<std::string> fontScanQueue_;
  bool fontScanStarted_ = false;
  std::vector<wimanp::OutputDevice> deviceCache_;
  // colour picker (unfolds under a colour row)
  int pickerColor_ = -1;
  float pickerH_ = 0, pickerS_ = 0, pickerV_ = 0;
  SDL_FRect pickerSV_{}, pickerHue_{};

  // diagnostics
  double autoQuitSeconds_ = -1;
  std::string screenshotPath_;
  double screenshotAt_ = -1;
  double logEvery_ = 0, nextLog_ = 0;
  double startTime_ = 0;
  bool showOptionsAtStart_ = false;
  bool showAboutAtStart_ = false;
  bool showTrackInfoAtStart_ = false;
  bool showMenuAtStart_ = false;
  int pickerAtStart_ = -1;
  int widthAtStart_ = 0;
  std::string pressAtStart_;
};

}  // namespace ui
