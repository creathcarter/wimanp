// Drawing helpers on top of SDL_Renderer: rectangles, gradients, cached text and
// tintable vector icons. All coordinates are in render (physical) pixels.
#pragma once
#include <SDL3/SDL.h>
#include <SDL3_ttf/SDL_ttf.h>

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace ui {

struct Color {
  uint8_t r = 0, g = 0, b = 0, a = 255;
};
Color colorFromHex(uint32_t rgb);
Color mix(Color a, Color b, float t);

enum class Font { Body, Small, Time };

enum class Icon {
  Play, Pause, Stop, Prev, Next, Shuffle, Repeat, Gear, Minimize, Close, Collapse, Expand, ChevronDown
};

class Gfx {
 public:
  ~Gfx();
  bool init(SDL_Renderer* r, const std::string& bundledFont);
  // Logical->pixel scale. Reopens fonts at the new size.
  void setScale(float scale);
  float scale() const { return scale_; }
  // Uses the given TTF/OTF (empty = bundled). Falls back to the bundled font on failure.
  bool setFontFile(const std::string& path);
  const std::string& fontFile() const { return fontPath_; }
  // Fits the time font so that "00:00:00" fills `widthPx`.
  void fitTimeFont(float widthPx, float heightPx);

  float px(float logical) const { return logical * scale_; }
  float line() const;  // 1-logical-px line thickness, at least 1 pixel

  void fill(const SDL_FRect& r, Color c);
  void outline(const SDL_FRect& r, Color c, float t = -1);
  void vgradient(const SDL_FRect& r, Color top, Color bottom);
  // Batched vertical-gradient bars: appended, then flushed in one draw call.
  void addGradientBar(float x, float yTop, float w, float yBottom, Color top, Color bottom);
  void flushBars();

  float textWidth(Font f, const std::string& s);
  float fontHeight(Font f);
  float fontAscent(Font f);
  float digitTop(Font f);  // distance from text top to the top of digits
  // Draws text with its top-left at (x, y).
  void text(Font f, const std::string& s, float x, float y, Color c);
  // Draws text vertically centred in rect, left aligned (align 0), centred (1) or right (2).
  void textIn(Font f, const std::string& s, const SDL_FRect& r, Color c, int align = 0, float padding = 0);

  void icon(Icon i, const SDL_FRect& r, Color c);

  // Bitmap images (PNG with alpha). loadImage returns a handle, or -1 if the file
  // cannot be read. image() draws it stretched to r; the texture for each drawn size
  // is resampled from the original once (box-filtered halving, so large downscales
  // stay smooth) and cached.
  int loadImage(const std::string& path);
  float imageAspect(int id) const;  // width / height, 0 for an invalid handle
  void image(int id, const SDL_FRect& r);

  // Quad with one colour per corner (top-left, top-right, bottom-right, bottom-left).
  void quad4(const SDL_FRect& r, Color tl, Color tr, Color br, Color bl);
  void triangle(SDL_FPoint a, SDL_FPoint b, SDL_FPoint c, Color col);
  void ring(float cx, float cy, float radius, float thickness, Color c);
  // Splits text into lines no wider than maxW (breaks at spaces or path separators when possible).
  std::vector<std::string> wrap(Font f, const std::string& s, float maxW);

  void setClip(const SDL_FRect* r);
  void endFrame();  // evicts unused text textures
  void clearCaches();
  void release();  // frees textures and fonts (call before destroying the renderer)

  SDL_Renderer* renderer() const { return r_; }

 private:
  struct TextEntry {
    SDL_Texture* tex;
    int w, h;
    uint64_t lastUse;
  };
  TTF_Font* font(Font f);
  TextEntry* textEntry(Font f, const std::string& s);
  SDL_Texture* iconTexture(Icon i, int w, int h);
  SDL_Texture* imageTexture(int id, int w, int h);
  bool openFonts();
  void closeFonts();

  SDL_Renderer* r_ = nullptr;
  float scale_ = 1.0f;
  std::string bundledPath_, fontPath_;
  TTF_Font* body_ = nullptr;
  TTF_Font* small_ = nullptr;
  TTF_Font* time_ = nullptr;
  TTF_Font* fallbackBody_ = nullptr;  // bundled font as glyph fallback
  TTF_Font* fallbackSmall_ = nullptr;
  TTF_Font* fallbackTime_ = nullptr;
  float timeSize_ = 26.0f;
  std::unordered_map<std::string, TextEntry> textCache_;
  std::unordered_map<uint64_t, SDL_Texture*> iconCache_;
  std::vector<SDL_Surface*> images_;  // premultiplied ARGB8888 originals
  std::unordered_map<uint64_t, TextEntry> imageCache_;
  std::vector<SDL_Vertex> barVerts_;
  std::vector<int> barIdx_;
  uint64_t frame_ = 0;
};

}  // namespace ui
