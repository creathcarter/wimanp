// Panels shown in the playlist area (About, Track Info) and the popup menu.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <unordered_map>

#include "core/util.h"
#include "ui/about.h"
#include "ui/app.h"

namespace ui {

using namespace wimanp;

namespace {

bool isWebLink(const std::string& s) { return startsWithNoCase(s, "http://") || startsWithNoCase(s, "https://"); }

// Wrapping is relatively expensive; cache results per (font, width, text).
const std::vector<std::string>& wrapCached(Gfx& g, Font f, const std::string& s, float w) {
  static std::unordered_map<std::string, std::vector<std::string>> cache;
  if (cache.size() > 2000) cache.clear();
  std::string key = std::to_string((int)f) + "|" + std::to_string((int)w) + "|" + std::to_string(g.scale()) + "|" + s;
  auto it = cache.find(key);
  if (it != cache.end()) return it->second;
  return cache[key] = g.wrap(f, s, w);
}

}  // namespace

// ======================================================================= overlays

void App::openAbout() {
  overlay_ = Overlay::About;
  panelScroll_ = 0;
  popup_.open = false;
  panelOpened();
  dirty_ = true;
}

void App::closeOverlay() {
  overlay_ = Overlay::None;
  panelScroll_ = 0;
  panelClosed();
  dirty_ = true;
}

void App::openTrackInfo(const std::string& location, uint64_t trackId) {
  trackInfo_.clear();
  int idx = playlist_.indexOfId(trackId);
  const Track* t = idx >= 0 ? &playlist_.tracks()[idx] : nullptr;
  trackInfoName_ = t ? t->displayName() : fileNameOf(location);
  if (isUrl(location)) {
    bool live = player_->active() && player_->location() == location;
    StreamMeta m = live ? player_->streamMeta() : StreamMeta();
    auto add = [&](const char* k, const std::string& v) {
      if (!v.empty()) trackInfo_.emplace_back(k, v);
    };
    add("Station", m.station);
    add("Now playing", m.title);
    add("Website", m.url);
    if (t) add("Playlist title", t->listTitle);
    add("Type", "Network stream");
  } else if (!probeDetails(location, trackInfo_)) {
    trackInfo_.emplace_back("Error", "cannot read this file");
  }
  trackInfo_.emplace_back(isUrl(location) ? "URL" : "File", location);
  // Prefer the tags just read for the heading (the playlist may not have them yet).
  std::string artist, title;
  for (auto& f : trackInfo_) {
    if (f.first == "Artist") artist = f.second;
    if (f.first == "Title") title = f.second;
  }
  if (!title.empty()) trackInfoName_ = artist.empty() ? title : artist + ", " + title;
  overlay_ = Overlay::TrackInfo;
  panelScroll_ = 0;
  popup_.open = false;
  panelOpened();
  dirty_ = true;
}

// Scrollbar of a panel (Options, About, Track Info): the same one the playlist has.
void App::drawPanelScrollbar(float scroll) { drawScrollbar(panelContentPx_, panelViewPx_, scroll); }

void App::panelWheel(float dy) {
  panelScroll_ = std::max(0.0f, panelScroll_ - dy * 3 * L_.rowH);
  dirty_ = true;
}

void App::drawAbout() {
  const Color c2 = colorFromHex(settings_.colors[1]);
  const Color c3 = colorFromHex(settings_.colors[2]);
  const Color c4 = colorFromHex(settings_.colors[3]);
  gfx_.fill(L_.list, c3);
  gfx_.outline(L_.list, mix(c3, colorFromHex(settings_.colors[0]), 0.35f));
  const float t = gfx_.line();
  SDL_FRect in{L_.list.x + t, L_.list.y + t, L_.list.w - 2 * t, L_.list.h - 2 * t};
  gfx_.setClip(&in);
  const float cx = in.x + in.w / 2;
  const float textW = in.w - gfx_.px(24);
  const float top = in.y + gfx_.px(10);
  float y = top - panelScroll_;
  auto centred = [&](Font f, const std::string& s, Color c) {
    float w = gfx_.textWidth(f, s);
    gfx_.text(f, s, std::round(cx - w / 2), y, c);
    y += gfx_.fontHeight(f);
  };
  // Header: icon above the text logo. It takes exactly the room the old header did
  // (name line in the time font, 4 px, 56 px icon, 6 px), so nothing below moves.
  const float nameH = gfx_.fontHeight(Font::Time);
  const float iconSz = std::round(gfx_.px(56));
  const float logoAspect = gfx_.imageAspect(logoImage_);
  if (logoAspect > 0) {
    if (iconImage_ >= 0) gfx_.image(iconImage_, {std::round(cx - iconSz / 2), y, iconSz, iconSz});
    y += iconSz + gfx_.px(4);
    // Logo up to 30 px tall, never taller than the name line it replaces nor wider than the text.
    float lh = std::round(std::min(gfx_.px(30), nameH));
    float lw = std::round(lh * logoAspect);
    if (lw > textW) {
      lw = std::floor(textW);
      lh = std::round(lw / logoAspect);
    }
    gfx_.image(logoImage_, {std::round(cx - lw / 2), std::round(y + (nameH - lh) / 2), lw, lh});
    y += nameH + gfx_.px(6);
  } else {
    centred(Font::Time, about::kName, c2);
    if (iconImage_ >= 0) {
      gfx_.image(iconImage_, {std::round(cx - iconSz / 2), std::round(y + gfx_.px(4)), iconSz, iconSz});
      y += iconSz + gfx_.px(10);
    }
  }
  centred(Font::Body, about::kVersion, c4);
  centred(Font::Body, about::kBy, c4);
  centred(Font::Body, about::kAuthors, c4);
  centred(Font::Body, about::kCopyright, c4);
  y += gfx_.fontHeight(Font::Body);
  bool link = isWebLink(about::kGithubUrl);
  {
    float w = gfx_.textWidth(Font::Body, about::kGithubUrl);
    float x = std::round(cx - w / 2);
    gfx_.text(Font::Body, about::kGithubUrl, x, y, link ? c2 : c4);
    if (link) {
      float base = y + gfx_.fontAscent(Font::Body) + gfx_.px(1.5f);
      gfx_.fill({x, std::round(base), w, gfx_.line()}, c2);
      linkRect_ = {x, y, w, gfx_.fontHeight(Font::Body)};
    } else {
      linkRect_ = {0, 0, 0, 0};
    }
    y += gfx_.fontHeight(Font::Body);
  }
  y += gfx_.fontHeight(Font::Body);
  for (auto& line : wrapCached(gfx_, Font::Body, about::kLicenseNotice, textW)) centred(Font::Body, line, c4);
  y += gfx_.px(10);
  float contentH = y + panelScroll_ - top;
  panelScroll_ = std::clamp(panelScroll_, 0.0f, std::max(0.0f, contentH - in.h + gfx_.px(10)));
  panelNeedListPx_ = contentH + gfx_.px(10) + (L_.list.h - in.h);
  panelContentPx_ = contentH + gfx_.px(10);
  panelViewPx_ = in.h;
  gfx_.setClip(nullptr);
  drawPanelScrollbar(panelScroll_);
}

void App::drawTrackInfo() {
  const Color c2 = colorFromHex(settings_.colors[1]);
  const Color c3 = colorFromHex(settings_.colors[2]);
  const Color c4 = colorFromHex(settings_.colors[3]);
  gfx_.fill(L_.list, c3);
  gfx_.outline(L_.list, mix(c3, colorFromHex(settings_.colors[0]), 0.35f));
  const float t = gfx_.line();
  SDL_FRect in{L_.list.x + t, L_.list.y + t, L_.list.w - 2 * t, L_.list.h - 2 * t};
  gfx_.setClip(&in);
  const float x0 = in.x + gfx_.px(10);
  const float right = in.x + in.w - gfx_.px(10);
  const float fh = gfx_.fontHeight(Font::Body);
  const float top = in.y + gfx_.px(6);
  float y = top - panelScroll_;
  for (auto& line : wrapCached(gfx_, Font::Body, trackInfoName_, right - x0)) {
    gfx_.text(Font::Body, line, x0, y, c2);
    y += fh;
  }
  y += gfx_.px(4);
  float labelW = 0;
  for (auto& f : trackInfo_) labelW = std::max(labelW, gfx_.textWidth(Font::Body, f.first));
  labelW = std::min(labelW + gfx_.px(10), (right - x0) * 0.45f);
  float vx = x0 + labelW;
  for (auto& f : trackInfo_) {
    SDL_FRect lclip{x0, std::max(y, in.y), labelW - gfx_.px(6), fh};
    SDL_FRect lclipI;
    if (SDL_GetRectIntersectionFloat(&lclip, &in, &lclipI)) {
      gfx_.setClip(&lclipI);
      gfx_.text(Font::Body, f.first, x0, y, c2);
      gfx_.setClip(&in);
    }
    for (auto& line : wrapCached(gfx_, Font::Body, f.second, right - vx)) {
      gfx_.text(Font::Body, line, vx, y, c4);
      y += fh;
    }
  }
  y += gfx_.px(6);
  float contentH = y + panelScroll_ - top;
  panelScroll_ = std::clamp(panelScroll_, 0.0f, std::max(0.0f, contentH - in.h + gfx_.px(6)));
  panelNeedListPx_ = contentH + gfx_.px(6) + (L_.list.h - in.h);
  panelContentPx_ = contentH + gfx_.px(6);
  panelViewPx_ = in.h;
  gfx_.setClip(nullptr);
  drawPanelScrollbar(panelScroll_);
}

// ======================================================================= popup menu

namespace {
float popupRowH(const Gfx& g) { return std::round(g.px(15)); }
float popupSepH(const Gfx& g) { return std::round(g.px(7)); }
}  // namespace

void App::openPopup(float x, float y, std::vector<std::string> items, int highlight,
                    std::function<void(int)> onPick, float minWidth, std::vector<bool> disabled) {
  if (items.empty()) return;
  float pad = gfx_.px(3), rh = popupRowH(gfx_), sh = popupSepH(gfx_);
  float w = minWidth;
  bool hasSep = false;
  for (auto& it : items) {
    hasSep |= it == "-";
    w = std::max(w, gfx_.textWidth(Font::Body, it) + gfx_.px(10) + 2 * pad + gfx_.px(4));
  }
  w = std::min(w, L_.W - gfx_.px(8));
  int rows;
  float h;
  if (hasSep) {
    rows = (int)items.size();
    h = 2 * pad;
    for (auto& it : items) h += it == "-" ? sh : rh;
  } else {
    int maxRows = std::max(3, (int)((L_.H - gfx_.px(8) - 2 * pad) / rh));
    rows = std::min<int>({(int)items.size(), 16, maxRows});
    h = rows * rh + 2 * pad;
  }
  x = std::clamp(x, gfx_.px(4), std::max(gfx_.px(4), L_.W - w - gfx_.px(4)));
  if (y + h > L_.H - gfx_.px(4)) y = std::max(gfx_.px(4), L_.H - h - gfx_.px(4));
  disabled.resize(items.size(), false);
  popup_.open = true;
  popup_.rect = {std::round(x), std::round(y), std::round(w), std::round(h)};
  popup_.items = std::move(items);
  popup_.disabled = std::move(disabled);
  popup_.highlight = highlight;
  popup_.hover = -1;
  popup_.visibleRows = rows;
  popup_.scroll = std::clamp(highlight - rows / 2, 0, std::max(0, (int)popup_.items.size() - rows));
  popup_.onPick = std::move(onPick);
  dirty_ = true;
}

bool App::popupItemRect(int idx, SDL_FRect& out) const {
  if (idx < popup_.scroll || idx >= popup_.scroll + popup_.visibleRows || idx >= (int)popup_.items.size()) return false;
  float pad = gfx_.px(3), rh = popupRowH(gfx_), sh = popupSepH(gfx_);
  float y = popup_.rect.y + pad;
  for (int i = popup_.scroll; i < idx; ++i) y += popup_.items[i] == "-" ? sh : rh;
  out = {popup_.rect.x + pad, y, popup_.rect.w - 2 * pad, popup_.items[idx] == "-" ? sh : rh};
  return true;
}

int App::popupItemAt(float x, float y) const {
  for (int i = popup_.scroll; i < popup_.scroll + popup_.visibleRows && i < (int)popup_.items.size(); ++i) {
    SDL_FRect r;
    if (!popupItemRect(i, r)) continue;
    if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) {
      if (popup_.items[i] == "-" || popup_.disabled[i]) return -1;
      return i;
    }
  }
  return -1;
}

void App::drawPopup() {
  if (!popup_.open) return;
  const Color c1 = colorFromHex(settings_.colors[0]);
  const Color c2 = colorFromHex(settings_.colors[1]);
  const Color c4 = colorFromHex(settings_.colors[3]);
  gfx_.fill(popup_.rect, c1);
  gfx_.outline(popup_.rect, c2);
  SDL_FRect clip{popup_.rect.x + 1, popup_.rect.y + 1, popup_.rect.w - 2, popup_.rect.h - 2};
  gfx_.setClip(&clip);
  for (int idx = popup_.scroll; idx < popup_.scroll + popup_.visibleRows && idx < (int)popup_.items.size(); ++idx) {
    SDL_FRect row;
    if (!popupItemRect(idx, row)) continue;
    if (popup_.items[idx] == "-") {
      // Separator: thin accent line that stops short of the menu's sides.
      float inset = gfx_.px(6);
      gfx_.fill({std::round(row.x + inset), std::round(row.y + row.h / 2), std::round(row.w - 2 * inset), gfx_.line()}, c2);
      continue;
    }
    Color tc = popup_.disabled[idx] ? mix(c4, c1, 0.6f) : idx == popup_.highlight ? c2 : c4;
    gfx_.textIn(Font::Body, popup_.items[idx], row, tc, 0, gfx_.px(5));
    if (idx == popup_.hover && !popup_.disabled[idx]) gfx_.outline(row, c2);
  }
  gfx_.setClip(nullptr);
  if ((int)popup_.items.size() > popup_.visibleRows) {
    float total = (float)popup_.items.size();
    float h = popup_.rect.h * popup_.visibleRows / total;
    float y = popup_.rect.y + (popup_.rect.h - h) * popup_.scroll / std::max(1.0f, total - popup_.visibleRows);
    gfx_.fill({popup_.rect.x + popup_.rect.w - gfx_.px(3), y, gfx_.px(2), h}, c2);
  }
}

void App::showContextMenu(float x, float y, Hit where) {
  menuRow_ = -1;
  menuTargetLocation_.clear();
  menuTargetId_ = 0;
  if (y < L_.dividerY) {
    // Main body: Track Info refers to the track that is playing.
    if (player_->active()) {
      menuTargetLocation_ = player_->location();
      int cur = playlist_.currentIndex();
      if (cur >= 0 && playlist_.tracks()[cur].location == menuTargetLocation_) menuTargetId_ = playlist_.tracks()[cur].id;
    }
  } else if (where == Hit::List) {
    menuRow_ = rowAt(y);
    if (menuRow_ >= 0) {
      menuTargetLocation_ = playlist_.tracks()[menuRow_].location;
      menuTargetId_ = playlist_.tracks()[menuRow_].id;
    }
  }
  bool canRemove = menuRow_ >= 0 || playlist_.selectedCount() > 0;
  bool canInfo = !menuTargetLocation_.empty();
  std::vector<std::string> items = {"Add Track",     "Remove Track",  "Track Info",     "-", "Save Playlist",
                                    "Load Playlist", "Clear Playlist", "-",             "Options", "About"};
  std::vector<bool> disabled = {false, !canRemove, !canInfo, false, false, false, false, false, false, false};
  openPopup(x, y, items, -1,
            [this](int i) {
              switch (i) {
                case 0: addFilesDialog(); break;
                case 1: removeMenuTrack(); break;
                case 2: openTrackInfo(menuTargetLocation_, menuTargetId_); break;
                case 4: savePlaylistDialog(); break;
                case 5: loadPlaylistDialog(); break;
                case 6:
                  playlist_.clear();
                  meta_->cancelAll();
                  metaRequested_.clear();
                  listScroll_ = 0;
                  nextHint_ = -1;
                  break;
                case 8:
                  overlay_ = Overlay::None;
                  openOptions();
                  break;
                case 9: openAbout(); break;
                default: break;
              }
            },
            0, disabled);
}

void App::removeMenuTrack() {
  if (menuRow_ >= 0 && menuRow_ < (int)playlist_.size() && !playlist_.tracks()[menuRow_].selected) {
    // The row under the cursor is not part of the selection: remove just that row.
    if (menuRow_ == playlist_.currentIndex()) nextHint_ = menuRow_;
    playlist_.removeAt((size_t)menuRow_);
    clampScroll();
  } else {
    removeSelected();
  }
  menuRow_ = -1;
  dirty_ = true;
}

}  // namespace ui
