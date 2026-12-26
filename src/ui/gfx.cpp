#include "ui/gfx.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ui {

static const float kBodySize = 11.0f;
static const float kSmallSize = 10.0f;

Color colorFromHex(uint32_t rgb) {
  return Color{(uint8_t)((rgb >> 16) & 255), (uint8_t)((rgb >> 8) & 255), (uint8_t)(rgb & 255), 255};
}

Color mix(Color a, Color b, float t) {
  auto m = [t](uint8_t x, uint8_t y) { return (uint8_t)std::lround(x + (y - x) * t); };
  return Color{m(a.r, b.r), m(a.g, b.g), m(a.b, b.b), m(a.a, b.a)};
}

static SDL_FColor fcol(Color c) { return SDL_FColor{c.r / 255.f, c.g / 255.f, c.b / 255.f, c.a / 255.f}; }

Gfx::~Gfx() { release(); }

void Gfx::release() {
  clearCaches();
  closeFonts();
  for (SDL_Surface* s : images_) SDL_DestroySurface(s);
  images_.clear();
}

bool Gfx::init(SDL_Renderer* r, const std::string& bundledFont) {
  r_ = r;
  bundledPath_ = bundledFont;
  return openFonts();
}

void Gfx::closeFonts() {
  for (TTF_Font** f : {&body_, &small_, &time_, &fallbackBody_, &fallbackSmall_, &fallbackTime_}) {
    if (*f) TTF_CloseFont(*f);
    *f = nullptr;
  }
}

bool Gfx::openFonts() {
  clearCaches();
  closeFonts();
  std::string path = fontPath_.empty() ? bundledPath_ : fontPath_;
  body_ = TTF_OpenFont(path.c_str(), kBodySize * scale_);
  if (!body_ && path != bundledPath_) {
    std::fprintf(stderr, "[ui] cannot open font %s, using bundled font\n", path.c_str());
    fontPath_.clear();
    path = bundledPath_;
    body_ = TTF_OpenFont(path.c_str(), kBodySize * scale_);
  }
  if (!body_) {
    std::fprintf(stderr, "[ui] cannot open bundled font %s: %s\n", bundledPath_.c_str(), SDL_GetError());
    return false;
  }
  small_ = TTF_OpenFont(path.c_str(), kSmallSize * scale_);
  time_ = TTF_OpenFont(path.c_str(), timeSize_);
  if (path != bundledPath_) {
    // Glyphs missing from the chosen font come from the bundled one.
    fallbackBody_ = TTF_OpenFont(bundledPath_.c_str(), kBodySize * scale_);
    fallbackSmall_ = TTF_OpenFont(bundledPath_.c_str(), kSmallSize * scale_);
    fallbackTime_ = TTF_OpenFont(bundledPath_.c_str(), timeSize_);
    if (fallbackBody_) TTF_AddFallbackFont(body_, fallbackBody_);
    if (fallbackSmall_ && small_) TTF_AddFallbackFont(small_, fallbackSmall_);
    if (fallbackTime_ && time_) TTF_AddFallbackFont(time_, fallbackTime_);
  }
  for (TTF_Font* f : {body_, small_, time_})
    if (f) TTF_SetFontHinting(f, TTF_HINTING_LIGHT);
  return small_ && time_;
}

void Gfx::setScale(float scale) {
  if (scale <= 0) scale = 1;
  if (scale == scale_ && body_) return;
  scale_ = scale;
  for (auto& kv : iconCache_) SDL_DestroyTexture(kv.second);
  iconCache_.clear();
  openFonts();
}

bool Gfx::setFontFile(const std::string& path) {
  std::string old = fontPath_;
  fontPath_ = path;
  if (!openFonts()) {
    fontPath_ = old;
    openFonts();
    return false;
  }
  return fontPath_ == path;
}

void Gfx::fitTimeFont(float widthPx, float heightPx) {
  if (!time_) return;
  TTF_SetFontSize(time_, 100.0f);
  if (fallbackTime_) TTF_SetFontSize(fallbackTime_, 100.0f);
  int w = 0, h = 0;
  TTF_GetStringSize(time_, "00:00:00", 0, &w, &h);
  float size = w > 0 ? 100.0f * widthPx / w : 26.0f * scale_;
  // Digits are roughly 0.72 em tall; keep them inside the box.
  size = std::min(size, heightPx / 0.75f);
  size = std::floor(size * 2) / 2;
  if (std::fabs(size - timeSize_) < 0.01f && time_) {
    TTF_SetFontSize(time_, timeSize_);
    if (fallbackTime_) TTF_SetFontSize(fallbackTime_, timeSize_);
    return;
  }
  timeSize_ = size;
  TTF_SetFontSize(time_, timeSize_);
  if (fallbackTime_) TTF_SetFontSize(fallbackTime_, timeSize_);
  // Drop cached time-font textures.
  for (auto it = textCache_.begin(); it != textCache_.end();) {
    if (!it->first.empty() && it->first[0] == '2') {
      SDL_DestroyTexture(it->second.tex);
      it = textCache_.erase(it);
    } else {
      ++it;
    }
  }
}

float Gfx::line() const { return std::max(1.0f, std::round(scale_)); }

void Gfx::fill(const SDL_FRect& r, Color c) {
  SDL_SetRenderDrawBlendMode(r_, c.a == 255 ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND);
  SDL_SetRenderDrawColor(r_, c.r, c.g, c.b, c.a);
  SDL_RenderFillRect(r_, &r);
}

void Gfx::outline(const SDL_FRect& r, Color c, float t) {
  if (t < 0) t = line();
  fill({r.x, r.y, r.w, t}, c);
  fill({r.x, r.y + r.h - t, r.w, t}, c);
  fill({r.x, r.y, t, r.h}, c);
  fill({r.x + r.w - t, r.y, t, r.h}, c);
}

void Gfx::vgradient(const SDL_FRect& r, Color top, Color bottom) {
  addGradientBar(r.x, r.y, r.w, r.y + r.h, top, bottom);
  flushBars();
}

void Gfx::addGradientBar(float x, float yTop, float w, float yBottom, Color top, Color bottom) {
  int base = (int)barVerts_.size();
  SDL_FColor ct = fcol(top), cb = fcol(bottom);
  barVerts_.push_back({{x, yTop}, ct, {0, 0}});
  barVerts_.push_back({{x + w, yTop}, ct, {0, 0}});
  barVerts_.push_back({{x + w, yBottom}, cb, {0, 0}});
  barVerts_.push_back({{x, yBottom}, cb, {0, 0}});
  for (int i : {0, 1, 2, 0, 2, 3}) barIdx_.push_back(base + i);
}

void Gfx::flushBars() {
  if (!barVerts_.empty()) {
    SDL_SetRenderDrawBlendMode(r_, SDL_BLENDMODE_BLEND);
    SDL_RenderGeometry(r_, nullptr, barVerts_.data(), (int)barVerts_.size(), barIdx_.data(), (int)barIdx_.size());
  }
  barVerts_.clear();
  barIdx_.clear();
}

// ------------------------------------------------------------------ text

TTF_Font* Gfx::font(Font f) {
  switch (f) {
    case Font::Body: return body_;
    case Font::Small: return small_;
    case Font::Time: return time_;
  }
  return body_;
}

Gfx::TextEntry* Gfx::textEntry(Font f, const std::string& s) {
  if (s.empty()) return nullptr;
  std::string key = std::string(1, (char)('0' + (int)f)) + s;
  auto it = textCache_.find(key);
  if (it != textCache_.end()) {
    it->second.lastUse = frame_;
    return &it->second;
  }
  TTF_Font* fnt = font(f);
  if (!fnt) return nullptr;
  SDL_Surface* surf = TTF_RenderText_Blended(fnt, s.c_str(), 0, SDL_Color{255, 255, 255, 255});
  if (!surf) return nullptr;
  SDL_Texture* tex = SDL_CreateTextureFromSurface(r_, surf);
  TextEntry e{tex, surf->w, surf->h, frame_};
  SDL_DestroySurface(surf);
  if (!tex) return nullptr;
  SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
  SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_NEAREST);
  return &(textCache_[key] = e);
}

float Gfx::textWidth(Font f, const std::string& s) {
  if (s.empty() || !font(f)) return 0;
  int w = 0, h = 0;
  TTF_GetStringSize(font(f), s.c_str(), 0, &w, &h);
  return (float)w;
}

float Gfx::fontHeight(Font f) { return font(f) ? (float)TTF_GetFontHeight(font(f)) : 0; }
float Gfx::fontAscent(Font f) { return font(f) ? (float)TTF_GetFontAscent(font(f)) : 0; }

float Gfx::digitTop(Font f) {
  int minx, maxx, miny, maxy, adv;
  if (!font(f) || !TTF_GetGlyphMetrics(font(f), '0', &minx, &maxx, &miny, &maxy, &adv)) return 0;
  return fontAscent(f) - (float)maxy;
}

void Gfx::text(Font f, const std::string& s, float x, float y, Color c) {
  TextEntry* e = textEntry(f, s);
  if (!e) return;
  SDL_SetTextureColorMod(e->tex, c.r, c.g, c.b);
  SDL_SetTextureAlphaMod(e->tex, c.a);
  SDL_FRect dst{std::round(x), std::round(y), (float)e->w, (float)e->h};
  SDL_RenderTexture(r_, e->tex, nullptr, &dst);
}

void Gfx::textIn(Font f, const std::string& s, const SDL_FRect& r, Color c, int align, float padding) {
  if (s.empty()) return;
  float w = textWidth(f, s);
  float h = fontHeight(f);
  float x = align == 0 ? r.x + padding : align == 1 ? r.x + (r.w - w) / 2 : r.x + r.w - padding - w;
  text(f, s, x, r.y + (r.h - h) / 2, c);
}

void Gfx::setClip(const SDL_FRect* r) {
  if (!r) {
    SDL_SetRenderClipRect(r_, nullptr);
    return;
  }
  SDL_Rect ir{(int)std::floor(r->x), (int)std::floor(r->y), (int)std::ceil(r->w), (int)std::ceil(r->h)};
  SDL_SetRenderClipRect(r_, &ir);
}

void Gfx::endFrame() {
  ++frame_;
  if (frame_ % 120 != 0) return;
  for (auto it = textCache_.begin(); it != textCache_.end();) {
    if (frame_ - it->second.lastUse > 600) {
      SDL_DestroyTexture(it->second.tex);
      it = textCache_.erase(it);
    } else {
      ++it;
    }
  }
  for (auto it = imageCache_.begin(); it != imageCache_.end();) {
    if (frame_ - it->second.lastUse > 600) {
      SDL_DestroyTexture(it->second.tex);
      it = imageCache_.erase(it);
    } else {
      ++it;
    }
  }
}

void Gfx::clearCaches() {
  for (auto& kv : textCache_) SDL_DestroyTexture(kv.second.tex);
  textCache_.clear();
  for (auto& kv : iconCache_) SDL_DestroyTexture(kv.second);
  iconCache_.clear();
  for (auto& kv : imageCache_) SDL_DestroyTexture(kv.second.tex);
  imageCache_.clear();
}

// ------------------------------------------------------------------ images

int Gfx::loadImage(const std::string& path) {
  SDL_Surface* loaded = SDL_LoadPNG(path.c_str());
  if (!loaded) {
    std::fprintf(stderr, "[ui] cannot load image %s: %s\n", path.c_str(), SDL_GetError());
    return -1;
  }
  // Premultiplied alpha keeps transparent (black) pixels from darkening the edges
  // when the image is resampled.
  SDL_Surface* s = SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_ARGB8888);
  SDL_DestroySurface(loaded);
  if (!s || !SDL_PremultiplySurfaceAlpha(s, false)) {
    if (s) SDL_DestroySurface(s);
    return -1;
  }
  images_.push_back(s);
  return (int)images_.size() - 1;
}

float Gfx::imageAspect(int id) const {
  if (id < 0 || id >= (int)images_.size() || images_[id]->h <= 0) return 0;
  return (float)images_[id]->w / (float)images_[id]->h;
}

SDL_Texture* Gfx::imageTexture(int id, int w, int h) {
  uint64_t key = ((uint64_t)id << 48) | ((uint64_t)w << 24) | (uint64_t)h;
  auto it = imageCache_.find(key);
  if (it != imageCache_.end()) {
    it->second.lastUse = frame_;
    return it->second.tex;
  }
  // Halve (a 2x2 box filter) until within 2x of the target, then one linear step.
  SDL_Surface* cur = images_[id];
  auto step = [&](int nw, int nh) {
    SDL_Surface* next = SDL_ScaleSurface(cur, nw, nh, SDL_SCALEMODE_LINEAR);
    if (cur != images_[id]) SDL_DestroySurface(cur);
    cur = next;
    return next != nullptr;
  };
  while (cur->w / 2 >= w && cur->h / 2 >= h)
    if (!step(cur->w / 2, cur->h / 2)) return nullptr;
  if ((cur->w != w || cur->h != h) && !step(w, h)) return nullptr;
  SDL_Texture* tex = SDL_CreateTextureFromSurface(r_, cur);
  if (cur != images_[id]) SDL_DestroySurface(cur);
  if (!tex) return nullptr;
  SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND_PREMULTIPLIED);
  SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_LINEAR);
  imageCache_[key] = TextEntry{tex, w, h, frame_};
  return tex;
}

void Gfx::image(int id, const SDL_FRect& r) {
  if (id < 0 || id >= (int)images_.size()) return;
  int w = (int)std::lround(r.w), h = (int)std::lround(r.h);
  if (w <= 0 || h <= 0) return;
  SDL_Texture* tex = imageTexture(id, w, h);
  if (!tex) return;
  SDL_FRect dst{std::round(r.x), std::round(r.y), (float)w, (float)h};
  SDL_RenderTexture(r_, tex, nullptr, &dst);
}

// ------------------------------------------------------------------ icons

namespace {
const float kPiF = 3.14159265358979f;

// Collects white triangles in icon-unit space (0..1) and renders them scaled.
struct Shape {
  std::vector<SDL_Vertex> v;
  float ox, oy, s, sy;
  SDL_FPoint P(float x, float y) const { return {ox + x * s, oy + y * sy}; }
  void tri(float x0, float y0, float x1, float y1, float x2, float y2) {
    SDL_FColor w{1, 1, 1, 1};
    v.push_back({P(x0, y0), w, {0, 0}});
    v.push_back({P(x1, y1), w, {0, 0}});
    v.push_back({P(x2, y2), w, {0, 0}});
  }
  void rect(float x0, float y0, float x1, float y1) {
    tri(x0, y0, x1, y0, x1, y1);
    tri(x0, y0, x1, y1, x0, y1);
  }
  void quad(SDL_FPoint a, SDL_FPoint b, SDL_FPoint c, SDL_FPoint d) {
    tri(a.x, a.y, b.x, b.y, c.x, c.y);
    tri(a.x, a.y, c.x, c.y, d.x, d.y);
  }
  void disc(float cx, float cy, float r, int seg = 24) {
    for (int i = 0; i < seg; ++i) {
      float a0 = 2 * kPiF * i / seg, a1 = 2 * kPiF * (i + 1) / seg;
      tri(cx, cy, cx + r * std::cos(a0), cy + r * std::sin(a0), cx + r * std::cos(a1), cy + r * std::sin(a1));
    }
  }
  void lineSeg(float x0, float y0, float x1, float y1, float w) {
    float dx = x1 - x0, dy = y1 - y0, len = std::sqrt(dx * dx + dy * dy);
    if (len <= 0) return;
    float nx = -dy / len * w / 2, ny = dx / len * w / 2;
    quad({x0 + nx, y0 + ny}, {x1 + nx, y1 + ny}, {x1 - nx, y1 - ny}, {x0 - nx, y0 - ny});
  }
  void polyline(const std::vector<SDL_FPoint>& pts, float w) {
    for (size_t i = 0; i + 1 < pts.size(); ++i) {
      lineSeg(pts[i].x, pts[i].y, pts[i + 1].x, pts[i + 1].y, w);
      if (i > 0) disc(pts[i].x, pts[i].y, w / 2, 10);
    }
  }
  // Arc from angle a0 to a1 (radians, screen coords: y down) appended to pts.
  static void arc(std::vector<SDL_FPoint>& pts, float cx, float cy, float r, float a0, float a1, int seg) {
    for (int i = 0; i <= seg; ++i) {
      float a = a0 + (a1 - a0) * i / seg;
      pts.push_back({cx + r * std::cos(a), cy + r * std::sin(a)});
    }
  }
  void ring(float cx, float cy, float r0, float r1, int seg = 32) {
    for (int i = 0; i < seg; ++i) {
      float a0 = 2 * kPiF * i / seg, a1 = 2 * kPiF * (i + 1) / seg;
      quad({cx + r0 * std::cos(a0), cy + r0 * std::sin(a0)}, {cx + r1 * std::cos(a0), cy + r1 * std::sin(a0)},
           {cx + r1 * std::cos(a1), cy + r1 * std::sin(a1)}, {cx + r0 * std::cos(a1), cy + r0 * std::sin(a1)});
    }
  }
};

void buildIcon(Icon icon, Shape& s) {
  const float PI = kPiF;
  switch (icon) {
    case Icon::Play: s.tri(0.22f, 0.12f, 0.86f, 0.5f, 0.22f, 0.88f); break;
    case Icon::Pause:
      s.rect(0.2f, 0.12f, 0.42f, 0.88f);
      s.rect(0.58f, 0.12f, 0.8f, 0.88f);
      break;
    case Icon::Stop: s.rect(0.16f, 0.16f, 0.84f, 0.84f); break;
    case Icon::Prev:
      s.rect(0.12f, 0.12f, 0.24f, 0.88f);
      s.tri(0.86f, 0.12f, 0.3f, 0.5f, 0.86f, 0.88f);
      break;
    case Icon::Next:
      s.rect(0.76f, 0.12f, 0.88f, 0.88f);
      s.tri(0.14f, 0.12f, 0.7f, 0.5f, 0.14f, 0.88f);
      break;
    case Icon::Shuffle: {
      const float w = 0.11f;
      s.polyline({{0.05f, 0.27f}, {0.28f, 0.27f}, {0.58f, 0.73f}, {0.76f, 0.73f}}, w);
      s.polyline({{0.05f, 0.73f}, {0.28f, 0.73f}, {0.58f, 0.27f}, {0.76f, 0.27f}}, w);
      s.tri(0.72f, 0.1f, 0.97f, 0.27f, 0.72f, 0.44f);
      s.tri(0.72f, 0.56f, 0.97f, 0.73f, 0.72f, 0.9f);
      break;
    }
    case Icon::Repeat: {
      const float w = 0.11f, r = 0.24f;
      std::vector<SDL_FPoint> a = {{0.42f, 0.26f}};
      Shape::arc(a, 0.31f, 0.5f, r, -PI / 2, -3 * PI / 2, 14);
      a.push_back({0.46f, 0.74f});
      s.polyline(a, w);
      s.tri(0.44f, 0.58f, 0.62f, 0.74f, 0.44f, 0.9f);
      std::vector<SDL_FPoint> b = {{0.58f, 0.74f}};
      Shape::arc(b, 0.69f, 0.5f, r, PI / 2, -PI / 2, 14);
      b.push_back({0.54f, 0.26f});
      s.polyline(b, w);
      s.tri(0.56f, 0.1f, 0.38f, 0.26f, 0.56f, 0.42f);
      break;
    }
    case Icon::Gear: {
      s.ring(0.5f, 0.5f, 0.13f, 0.31f, 32);
      for (int i = 0; i < 8; ++i) {
        float a = 2 * PI * i / 8;
        float c = std::cos(a), sn = std::sin(a);
        float tw = 0.075f;  // half tooth width
        float r0 = 0.26f, r1 = 0.44f;
        SDL_FPoint p0{0.5f + c * r0 - sn * tw, 0.5f + sn * r0 + c * tw};
        SDL_FPoint p1{0.5f + c * r1 - sn * tw * 0.8f, 0.5f + sn * r1 + c * tw * 0.8f};
        SDL_FPoint p2{0.5f + c * r1 + sn * tw * 0.8f, 0.5f + sn * r1 - c * tw * 0.8f};
        SDL_FPoint p3{0.5f + c * r0 + sn * tw, 0.5f + sn * r0 - c * tw};
        s.quad(p0, p1, p2, p3);
      }
      break;
    }
    case Icon::Minimize: s.rect(0.2f, 0.62f, 0.8f, 0.8f); break;
    case Icon::Close:
      s.lineSeg(0.22f, 0.22f, 0.78f, 0.78f, 0.2f);
      s.lineSeg(0.78f, 0.22f, 0.22f, 0.78f, 0.2f);
      break;
    case Icon::Collapse: s.tri(0.18f, 0.72f, 0.5f, 0.28f, 0.82f, 0.72f); break;
    case Icon::Expand: s.tri(0.18f, 0.28f, 0.82f, 0.28f, 0.5f, 0.72f); break;
    case Icon::ChevronDown: s.tri(0.2f, 0.35f, 0.8f, 0.35f, 0.5f, 0.7f); break;
  }
}

}  // namespace

SDL_Texture* Gfx::iconTexture(Icon i, int w, int h) {
  uint64_t key = ((uint64_t)i << 40) | ((uint64_t)w << 20) | (uint64_t)h;
  auto it = iconCache_.find(key);
  if (it != iconCache_.end()) return it->second;
  const int ss = 2;  // supersampling factor (2x box filter via linear downscale)
  SDL_Texture* tex = SDL_CreateTexture(r_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, w * ss, h * ss);
  if (!tex) return nullptr;
  SDL_Texture* prevTarget = SDL_GetRenderTarget(r_);
  SDL_Rect prevClip;
  bool hadClip = SDL_RenderClipEnabled(r_);
  SDL_GetRenderClipRect(r_, &prevClip);
  SDL_SetRenderTarget(r_, tex);
  SDL_SetRenderClipRect(r_, nullptr);
  SDL_SetRenderDrawBlendMode(r_, SDL_BLENDMODE_NONE);
  SDL_SetRenderDrawColor(r_, 255, 255, 255, 0);
  SDL_RenderClear(r_);
  // Wide icons (shuffle, repeat) stretch to the full box; the others stay square.
  bool wide = i == Icon::Shuffle || i == Icon::Repeat;
  float side = (float)std::min(w, h) * ss;
  Shape s{{}, wide ? 0.0f : (w * ss - side) / 2, wide ? 0.0f : (h * ss - side) / 2,
          wide ? (float)w * ss : side, wide ? (float)h * ss : side};
  buildIcon(i, s);
  SDL_RenderGeometry(r_, nullptr, s.v.data(), (int)s.v.size(), nullptr, 0);
  SDL_SetRenderTarget(r_, prevTarget);
  if (hadClip) SDL_SetRenderClipRect(r_, &prevClip);
  SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
  SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_LINEAR);
  iconCache_[key] = tex;
  return tex;
}

void Gfx::icon(Icon i, const SDL_FRect& r, Color c) {
  int w = (int)std::lround(r.w), h = (int)std::lround(r.h);
  if (w <= 0 || h <= 0) return;
  SDL_Texture* tex = iconTexture(i, w, h);
  if (!tex) return;
  SDL_SetTextureColorMod(tex, c.r, c.g, c.b);
  SDL_SetTextureAlphaMod(tex, c.a);
  SDL_FRect dst{std::round(r.x), std::round(r.y), (float)w, (float)h};
  SDL_RenderTexture(r_, tex, nullptr, &dst);
}

void Gfx::quad4(const SDL_FRect& r, Color tl, Color tr, Color br, Color bl) {
  SDL_Vertex v[4] = {{{r.x, r.y}, fcol(tl), {0, 0}},
                     {{r.x + r.w, r.y}, fcol(tr), {0, 0}},
                     {{r.x + r.w, r.y + r.h}, fcol(br), {0, 0}},
                     {{r.x, r.y + r.h}, fcol(bl), {0, 0}}};
  int idx[6] = {0, 1, 2, 0, 2, 3};
  SDL_SetRenderDrawBlendMode(r_, SDL_BLENDMODE_BLEND);
  SDL_RenderGeometry(r_, nullptr, v, 4, idx, 6);
}

void Gfx::triangle(SDL_FPoint a, SDL_FPoint b, SDL_FPoint c, Color col) {
  SDL_FColor fc = fcol(col);
  SDL_Vertex v[3] = {{a, fc, {0, 0}}, {b, fc, {0, 0}}, {c, fc, {0, 0}}};
  SDL_SetRenderDrawBlendMode(r_, SDL_BLENDMODE_BLEND);
  SDL_RenderGeometry(r_, nullptr, v, 3, nullptr, 0);
}

void Gfx::ring(float cx, float cy, float radius, float thickness, Color c) {
  const int seg = 32;
  std::vector<SDL_Vertex> v;
  SDL_FColor fc = fcol(c);
  float r0 = radius - thickness / 2, r1 = radius + thickness / 2;
  for (int i = 0; i < seg; ++i) {
    float a0 = 2 * 3.14159265f * i / seg, a1 = 2 * 3.14159265f * (i + 1) / seg;
    SDL_FPoint p[4] = {{cx + r0 * std::cos(a0), cy + r0 * std::sin(a0)}, {cx + r1 * std::cos(a0), cy + r1 * std::sin(a0)},
                       {cx + r1 * std::cos(a1), cy + r1 * std::sin(a1)}, {cx + r0 * std::cos(a1), cy + r0 * std::sin(a1)}};
    for (int k : {0, 1, 2, 0, 2, 3}) v.push_back({p[k], fc, {0, 0}});
  }
  SDL_SetRenderDrawBlendMode(r_, SDL_BLENDMODE_BLEND);
  SDL_RenderGeometry(r_, nullptr, v.data(), (int)v.size(), nullptr, 0);
}

std::vector<std::string> Gfx::wrap(Font f, const std::string& s, float maxW) {
  std::vector<std::string> lines;
  if (s.empty() || maxW <= 0) {
    lines.push_back(s);
    return lines;
  }
  size_t start = 0;
  while (start < s.size()) {
    // Find the longest prefix (on UTF-8 boundaries) that fits.
    size_t end = start, lastBreak = std::string::npos;
    while (end < s.size()) {
      size_t next = end + 1;
      while (next < s.size() && ((unsigned char)s[next] & 0xC0) == 0x80) ++next;
      if (textWidth(f, s.substr(start, next - start)) > maxW && end > start) break;
      char ch = s[end];
      if (ch == ' ' || ch == '\\' || ch == '/' || ch == '-' || ch == ',') lastBreak = next;
      end = next;
    }
    if (end < s.size() && lastBreak != std::string::npos && lastBreak > start) end = lastBreak;
    std::string line = s.substr(start, end - start);
    while (!line.empty() && line.back() == ' ') line.pop_back();
    lines.push_back(line);
    start = end;
    while (start < s.size() && s[start] == ' ') ++start;
  }
  return lines;
}

}  // namespace ui
