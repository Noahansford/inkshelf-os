#pragma once

// What the Inkshelf screens draw with. The firmware implements it on top of
// GfxRenderer (InkshelfActivity.cpp); the PC preview tool implements it with
// FreeType so the same screen code can be checked before flashing.

#include <cstdint>

namespace ink {

enum class Font { Small, Body, BodyBold, Title, TitleBold, Display };
enum class Shade { White, Light, Dark, Black };

class Canvas {
 public:
  virtual ~Canvas() = default;
  virtual int width() const = 0;
  virtual int height() const = 0;
  // Pixels the bottom button labels take (drawn by the host, not the UI).
  virtual int bottomReserved() const = 0;
  virtual int textWidth(Font font, const char* text) const = 0;
  virtual int lineHeight(Font font) const = 0;
  // y is the top of the line.
  virtual void text(Font font, int x, int y, const char* text, bool black = true) = 0;
  virtual void fill(int x, int y, int w, int h, Shade shade) = 0;
  virtual void rect(int x, int y, int w, int h, int lineWidth = 1) = 0;
  virtual void roundFill(int x, int y, int w, int h, int radius, Shade shade) = 0;
  virtual void roundRect(int x, int y, int w, int h, int radius, int lineWidth = 1) = 0;
  virtual void line(int x1, int y1, int x2, int y2, int lineWidth = 1, bool black = true) = 0;
  virtual void polygon(const int* xs, const int* ys, int n, bool black = true) = 0;
  // 1-bit image, rows of (w + 7) / 8 bytes, most significant bit first, 1 = black.
  virtual void bits(int x, int y, int w, int h, const uint8_t* data) = 0;
};

}  // namespace ink
