// Mouse, keyboard, drag-and-drop and dialog handling.
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/playlist_io.h"
#include "core/util.h"
#include "ui/about.h"
#include "ui/app.h"

namespace ui {

using namespace wimanp;

namespace {

bool inRect(const SDL_FRect& r, float x, float y) {
  return r.w > 0 && r.h > 0 && x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

SDL_FRect inflate(const SDL_FRect& r, float dx, float dy) { return {r.x - dx, r.y - dy, r.w + 2 * dx, r.h + 2 * dy}; }

}  // namespace

void App::handleEvent(const SDL_Event& e) {
  dirty_ = true;
  switch (e.type) {
    case SDL_EVENT_QUIT:
      running_ = false;
      break;
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_EXPOSED:
      updateScale();
      break;
    case SDL_EVENT_MOUSE_MOTION: {
      float x = e.motion.x, y = e.motion.y;
      toPixels(x, y);
      onMouseMove(x, y);
      break;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN: {
      float x = e.button.x, y = e.button.y;
      toPixels(x, y);
      onMouseDown(x, y, e.button.button, e.button.clicks, SDL_GetModState());
      break;
    }
    case SDL_EVENT_MOUSE_BUTTON_UP: {
      float x = e.button.x, y = e.button.y;
      toPixels(x, y);
      onMouseUp(x, y, e.button.button);
      break;
    }
    case SDL_EVENT_MOUSE_WHEEL: {
      float x = e.wheel.mouse_x, y = e.wheel.mouse_y;
      toPixels(x, y);
      float dy = e.wheel.y;
      if (e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) dy = -dy;
      onWheel(x, y, dy);
      break;
    }
    case SDL_EVENT_KEY_DOWN:
      onKey(e.key);
      break;
    case SDL_EVENT_TEXT_INPUT:
      optionsTextInput(e.text.text);
      break;
    case SDL_EVENT_DROP_BEGIN:
      std::fprintf(stderr, "[app] drop begin\n");
      pendingDrops_.clear();
      break;
    case SDL_EVENT_DROP_FILE:
    case SDL_EVENT_DROP_TEXT:
      if (e.drop.data) {
        std::fprintf(stderr, "[app] drop item: %s\n", e.drop.data);
        pendingDrops_.push_back(e.drop.data);
      }
      break;
    case SDL_EVENT_DROP_COMPLETE:
      if (!pendingDrops_.empty()) {
        std::fprintf(stderr, "[app] dropped %zu item(s)\n", pendingDrops_.size());
        addTracks(expandLocations(pendingDrops_), false, false);  // adding never starts playback
        pendingDrops_.clear();
      }
      break;
    default:
      if (e.type == dialogEvent_ && e.user.data1) {
        auto* r = static_cast<DialogResult*>(e.user.data1);
        if (r->kind == 1 && !r->paths.empty()) {
          std::vector<Track> tracks;
          if (loadPlaylistFile(r->paths[0], tracks))
            addTracks(std::move(tracks), true, false);
          else
            std::fprintf(stderr, "[app] cannot read playlist %s\n", r->paths[0].c_str());
        } else if (r->kind == 3) {
          addTracks(expandLocations(r->paths), false, false);
        } else if (r->kind == 2 && !r->paths.empty()) {
          std::string path = r->paths[0];
          std::string ext = extensionOf(path);
          if (ext != "m3u" && ext != "m3u8" && ext != "pls") {
            static const char* exts[] = {".m3u8", ".m3u", ".pls"};
            path += exts[(r->filter >= 0 && r->filter < 3) ? r->filter : 0];
          }
          if (!savePlaylistFile(path, playlist_.tracks()))
            std::fprintf(stderr, "[app] cannot save playlist %s\n", path.c_str());
        }
        delete r;
      }
      break;
  }
}

Hit App::hitTest(float x, float y) const {
  if (inRect(L_.closeBtn, x, y)) return Hit::Close;
  if (inRect(L_.minBtn, x, y)) return Hit::Minimize;
  if (inRect(L_.info, x, y)) return Hit::Info;
  if (inRect(L_.time, x, y)) return Hit::Time;
  if (inRect(inflate(L_.volume, gfx_.px(2), gfx_.px(5)), x, y)) return Hit::Volume;
  const std::pair<Hit, const SDL_FRect*> buttons[] = {
      {Hit::Prev, &L_.prev},       {Hit::Play, &L_.play},       {Hit::Stop, &L_.stop},
      {Hit::Next, &L_.next},       {Hit::Shuffle, &L_.shuffle}, {Hit::Repeat, &L_.repeat},
      {Hit::Options, &L_.options}, {Hit::Collapse, &L_.collapseBtn}, {Hit::Vis, &L_.visBtn},
      {Hit::Btn1, &L_.btn1}};
  for (auto& b : buttons)
    if (inRect(*b.second, x, y)) return b.first;
  bool overlay = overlay_ != Overlay::None;
  if (!overlay && inRect(L_.btn2, x, y)) return Hit::Btn2;
  if (!overlay && inRect(L_.btn3, x, y)) return Hit::Btn3;
  if (inRect(inflate(L_.seek, gfx_.px(2), gfx_.px(5)), x, y)) return Hit::Seek;
  if (!collapsed_ && L_.list.h > 0) {
    const bool panelBar = panelContentPx_ > panelViewPx_ && inRect(inflate(L_.scrollTrack, gfx_.px(5), 0), x, y);
    if (overlay) {
      if (panelBar) return Hit::Scrollbar;
      if (inRect(L_.list, x, y)) return Hit::Panel;
    } else if (optionsOpen_) {
      if (panelBar) return Hit::Scrollbar;
      if (inRect(L_.list, x, y)) return Hit::OptionsPanel;
    } else {
      if (inRect(inflate(L_.scrollTrack, gfx_.px(5), 0), x, y)) return Hit::Scrollbar;
      if (inRect(L_.list, x, y)) return Hit::List;
    }
  }
  return Hit::None;
}

int App::rowAt(float y) const {
  const SDL_FRect& in = L_.listInner;
  if (y < in.y || y >= in.y + in.h || L_.rowH <= 0) return -1;
  int r = (int)std::floor((y - in.y + listScroll_) / L_.rowH);
  return r >= 0 && r < (int)playlist_.size() ? r : -1;
}

int App::dropIndexAt(float y) const {
  if (L_.rowH <= 0) return 0;
  int r = (int)std::lround((y - L_.listInner.y + listScroll_) / L_.rowH);
  return std::clamp(r, 0, (int)playlist_.size());
}

void App::clampScroll() {
  float maxScroll = std::max(0.0f, listContentHeight() - L_.listInner.h);
  listScroll_ = std::clamp(listScroll_, 0.0f, maxScroll);
}

void App::scrollToRow(int row) {
  if (row < 0 || L_.listInner.h <= 0 || L_.rowH <= 0) return;
  float top = row * L_.rowH, bottom = top + L_.rowH;
  if (top < listScroll_) listScroll_ = top;
  else if (bottom > listScroll_ + L_.listInner.h) listScroll_ = bottom - L_.listInner.h;
  clampScroll();
}

void App::setVolumeFromX(float x) {
  float tw = thumbWidthPx();
  float f = (x - L_.volume.x - tw / 2) / std::max(1.0f, L_.volume.w - tw);
  setVolume(std::clamp(f, 0.0f, 1.0f));
}

float App::seekFracFromX(float x) const {
  float tw = thumbWidthPx();
  float f = (x - L_.seek.x - tw / 2) / std::max(1.0f, L_.seek.w - tw);
  return std::clamp(f, 0.0f, 1.0f);
}

void App::onMouseDown(float x, float y, int button, int clicks, SDL_Keymod mods) {
  mouseX_ = x;
  mouseY_ = y;
  if (popup_.open) {
    if (inRect(popup_.rect, x, y)) {
      if (button == SDL_BUTTON_LEFT) {
        int idx = popupItemAt(x, y);
        if (idx >= 0) {
          auto cb = popup_.onPick;
          popup_.open = false;
          if (cb) cb(idx);
        }
      }
    } else {
      popup_.open = false;
    }
    return;
  }
  Hit h = hitTest(x, y);
  if (editColor_ >= 0 && h != Hit::OptionsPanel) commitColorEdit(true);
  if (hotkeyCapture_ >= 0 && h != Hit::OptionsPanel) endHotkeyCapture();
  if (button == SDL_BUTTON_RIGHT) {
    showContextMenu(x, y, h);  // anywhere in the window
    return;
  }
  if (button != SDL_BUTTON_LEFT) return;
  switch (h) {
    case Hit::Minimize: case Hit::Close: case Hit::Prev: case Hit::Play: case Hit::Stop: case Hit::Next:
    case Hit::Shuffle: case Hit::Repeat: case Hit::Options: case Hit::Collapse: case Hit::Vis:
    case Hit::Btn1: case Hit::Btn2: case Hit::Btn3:
      pressed_ = h;
      pressedInside_ = true;
      break;
    case Hit::Info:
      // Click (without dragging) cycles the view; dragging scrolls long text.
      drag_ = Drag::InfoPending;
      dragStartX_ = x;
      dragOffset_ = infoScroll_;
      break;
    case Hit::Time:
      settings_.timeRemaining = !settings_.timeRemaining;
      break;
    case Hit::Volume:
      drag_ = Drag::Volume;
      setVolumeFromX(x);
      break;
    case Hit::Seek:
      if (player_->seekable() && player_->duration() > 0) {
        drag_ = Drag::Seek;
        seekPreview_ = seekFracFromX(x);
      }
      break;
    case Hit::Scrollbar: {
      // The playlist's bar, or the bar of the panel shown in its place.
      const bool panel = panelShowing();
      float& scroll = !panel ? listScroll_ : overlay_ != Overlay::None ? panelScroll_ : optionsScroll_;
      float content = panel ? panelContentPx_ : listContentHeight(), view = panel ? panelViewPx_ : L_.listInner.h;
      if (content > view) {
        float thumbH = std::max(gfx_.px(20), L_.scrollTrack.h * view / content);
        float range = L_.scrollTrack.h - thumbH;
        float thumbY = L_.scrollTrack.y + range * scroll / (content - view);
        if (y < thumbY || y > thumbY + thumbH)
          scroll = std::clamp((y - L_.scrollTrack.y - thumbH / 2) / std::max(1.0f, range), 0.0f, 1.0f) * (content - view);
        drag_ = Drag::Scroll;
        dragStartY_ = y;
        dragOffset_ = scroll;
      }
      break;
    }
    case Hit::List: {
      int row = rowAt(y);
      bool ctrl = mods & SDL_KMOD_CTRL, shift = mods & SDL_KMOD_SHIFT;
      if (row < 0) {
        if (!ctrl) playlist_.selectAll(false);
        break;
      }
      if (clicks >= 2) {
        playlist_.selectOnly(row);
        failCount_ = 0;
        playIndex(row);
        break;
      }
      auto& t = playlist_.tracks()[row];
      if (ctrl) {
        t.selected = !t.selected;
        anchorRow_ = row;
      } else if (shift && anchorRow_ >= 0 && anchorRow_ < (int)playlist_.size()) {
        playlist_.selectAll(false);
        for (int i = std::min(anchorRow_, row); i <= std::max(anchorRow_, row); ++i)
          playlist_.tracks()[i].selected = true;
      } else if (!t.selected) {
        playlist_.selectOnly(row);
        anchorRow_ = row;
      } else {
        pendingSelectRow_ = row;  // keep a multi-selection so it can be dragged
        anchorRow_ = row;
      }
      if (!ctrl && !shift) {
        drag_ = Drag::RowsPending;
        dragStartY_ = y;
      }
      break;
    }
    case Hit::OptionsPanel:
      optionsMouseDown(x, y);
      break;
    case Hit::Panel:
      if (overlay_ == Overlay::About && inRect(linkRect_, x, y)) SDL_OpenURL(about::kGithubUrl.c_str());
      break;
    default:
      break;
  }
}

void App::onMouseUp(float x, float y, int button) {
  if (button != SDL_BUTTON_LEFT) return;
  switch (drag_) {
    case Drag::Seek:
      if (seekPreview_ >= 0 && player_->duration() > 0) player_->seek(seekPreview_ * player_->duration());
      seekPreview_ = -1;
      break;
    case Drag::Rows:
      if (dropIndex_ >= 0) playlist_.moveSelected((size_t)dropIndex_);
      dropIndex_ = -1;
      break;
    case Drag::RowsPending:
      if (pendingSelectRow_ >= 0 && pendingSelectRow_ < (int)playlist_.size()) playlist_.selectOnly(pendingSelectRow_);
      break;
    case Drag::InfoPending:
      settings_.infoMode = (std::max(0, settings_.infoMode) + 1) % infoModeCount();
      lastInfo_.clear();
      break;
    case Drag::Info:
      infoPauseUntil_ = SDL_GetTicks() / 1000.0 + 3.0;  // let the user read before auto-scroll resumes
      break;
    default:
      break;
  }
  drag_ = Drag::None;
  pendingSelectRow_ = -1;
  if (pressed_ != Hit::None) {
    Hit p = pressed_;
    pressed_ = Hit::None;
    if (hitTest(x, y) == p) activate(p);
  }
}

void App::onMouseMove(float x, float y) {
  mouseX_ = x;
  mouseY_ = y;
  if (popup_.open) popup_.hover = popupItemAt(x, y);
  if (pressed_ != Hit::None) pressedInside_ = hitTest(x, y) == pressed_;
  switch (drag_) {
    case Drag::Volume: setVolumeFromX(x); break;
    case Drag::Seek: seekPreview_ = seekFracFromX(x); break;
    case Drag::Scroll: {
      const bool panel = panelShowing();
      float& scroll = !panel ? listScroll_ : overlay_ != Overlay::None ? panelScroll_ : optionsScroll_;
      float content = panel ? panelContentPx_ : listContentHeight(), view = panel ? panelViewPx_ : L_.listInner.h;
      float thumbH = std::max(gfx_.px(20), L_.scrollTrack.h * view / std::max(1.0f, content));
      float range = std::max(1.0f, L_.scrollTrack.h - thumbH);
      scroll = std::clamp(dragOffset_ + (y - dragStartY_) * (content - view) / range, 0.0f, std::max(0.0f, content - view));
      break;
    }
    case Drag::RowsPending:
      if (std::fabs(y - dragStartY_) > gfx_.px(4)) {
        drag_ = Drag::Rows;
        pendingSelectRow_ = -1;
        dropIndex_ = dropIndexAt(y);
      }
      break;
    case Drag::Rows: {
      const SDL_FRect& in = L_.listInner;
      if (y < in.y) listScroll_ -= L_.rowH * 0.5f;
      if (y > in.y + in.h) listScroll_ += L_.rowH * 0.5f;
      clampScroll();
      dropIndex_ = dropIndexAt(std::clamp(y, in.y, in.y + in.h));
      break;
    }
    case Drag::InfoPending:
      if (std::fabs(x - dragStartX_) > gfx_.px(3)) {
        if (infoOverflow_)
          drag_ = Drag::Info;
        else
          drag_ = Drag::None;  // a drag that is not a click; nothing to scroll
      }
      if (drag_ != Drag::Info) break;
      [[fallthrough]];
    case Drag::Info: {
      float cycle = gfx_.textWidth(Font::Body, lastInfo_) + gfx_.px(40);
      if (cycle > 0) {
        float v = std::fmod(dragOffset_ - (x - dragStartX_), cycle);
        infoScroll_ = v < 0 ? v + cycle : v;
      }
      break;
    }
    case Drag::PickerSV:
    case Drag::PickerHue:
      if (drag_ == Drag::PickerSV) {
        pickerS_ = std::clamp((x - pickerSV_.x) / std::max(1.0f, pickerSV_.w), 0.0f, 1.0f);
        pickerV_ = 1.0f - std::clamp((y - pickerSV_.y) / std::max(1.0f, pickerSV_.h), 0.0f, 1.0f);
      } else {
        pickerH_ = 360.0f * (1.0f - std::clamp((y - pickerHue_.y) / std::max(1.0f, pickerHue_.h), 0.0f, 1.0f));
      }
      setColorFromPicker();
      break;
    default: break;
  }
}

void App::onWheel(float x, float y, float dy) {
  if (popup_.open) {
    int maxScroll = std::max(0, (int)popup_.items.size() - popup_.visibleRows);
    popup_.scroll = std::clamp(popup_.scroll - (int)std::round(dy * 3), 0, maxScroll);
    return;
  }
  Hit h = hitTest(x, y);
  if (h == Hit::Scrollbar && panelShowing()) h = overlay_ != Overlay::None ? Hit::Panel : Hit::OptionsPanel;
  if (h == Hit::List || h == Hit::Scrollbar) {
    listScroll_ -= dy * 3 * L_.rowH;
    clampScroll();
  } else if (h == Hit::OptionsPanel) {
    optionsWheel(dy);
  } else if (h == Hit::Panel) {
    panelWheel(dy);
  } else if (inRect(L_.controls, x, y)) {
    setVolume(player_->volume() + dy * 0.05f);
    volumeShownUntil_ = SDL_GetTicks() + 1000;  // show the readout for a second
  } else if (h == Hit::Seek && player_->seekable()) {
    player_->seek(std::max(0.0, player_->position() + dy * 5));
  }
}

void App::onKey(const SDL_KeyboardEvent& k) {
  // Text entry and hotkey recording in Options come first. Otherwise the only in-window
  // keys are Escape (back out of a menu or panel), Delete (remove the selected tracks) and
  // the hardware media keys (which arrive here when the global registration is held by
  // another program).
  if (optionsKey(k)) return;
  switch (k.key) {
    case SDLK_ESCAPE:
      // What the panel's "close" button does: back to the playlist, or to a closed section.
      if (popup_.open) popup_.open = false;
      else if (overlay_ != Overlay::None) closeOverlay();
      else if (optionsOpen_) closeOptions(false);
      break;
    case SDLK_DELETE:
      if (!collapsed_ && !panelShowing() && !popup_.open && playlist_.selectedCount() > 0) removeSelected();
      break;
    case SDLK_MEDIA_PLAY_PAUSE: playPause(); break;
    case SDLK_MEDIA_PLAY: play(); break;
    case SDLK_MEDIA_PAUSE: pause(); break;
    case SDLK_MEDIA_STOP: stop(); break;
    case SDLK_MEDIA_NEXT_TRACK: next(true); break;
    case SDLK_MEDIA_PREVIOUS_TRACK: previous(); break;
    default: break;
  }
}

void App::activate(Hit h) {
  switch (h) {
    case Hit::Minimize: minimizeWindow(); break;
    case Hit::Close: running_ = false; break;
    case Hit::Prev: previous(); break;
    case Hit::Play: playPause(); break;
    case Hit::Stop: stop(); break;
    case Hit::Next: next(true); break;
    case Hit::Shuffle: settings_.shuffle = !settings_.shuffle; break;
    case Hit::Repeat: settings_.repeat = !settings_.repeat; break;
    case Hit::Options:
      if (optionsOpen_ && overlay_ == Overlay::None) {
        closeOptions(false);
      } else {
        overlay_ = Overlay::None;
        if (!optionsOpen_) openOptions();
      }
      break;
    case Hit::Vis: setVisOpen(!visOpen_); break;
    case Hit::Collapse:
      if (panelShowing()) {
        // Showing Options / About / Track Info: put them away and close the section; the
        // playlist is what appears the next time it opens.
        panelAutoOpened_ = true;
        if (overlay_ != Overlay::None) {
          overlay_ = Overlay::None;
          panelScroll_ = 0;
        }
        if (optionsOpen_) closeOptions(false);
        else panelClosed();
      } else {
        setCollapsed(!collapsed_);
      }
      break;
    case Hit::Btn1:
      if (overlay_ != Overlay::None) closeOverlay();
      else if (optionsOpen_) saveOptions();
      else savePlaylistDialog();
      break;
    case Hit::Btn2:
      if (optionsOpen_) resetOptions();
      else loadPlaylistDialog();
      break;
    case Hit::Btn3:
      if (optionsOpen_) {
        closeOptions(false);
      } else {
        playlist_.clear();
        meta_->cancelAll();
        metaRequested_.clear();
        listScroll_ = 0;
        nextHint_ = -1;
      }
      break;
    default: break;
  }
  dirty_ = true;
}

}  // namespace ui
