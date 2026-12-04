#pragma once

#include <GfxRenderer.h>

#include "components/UITheme.h"
#include "fontIds.h"
#include "inkshelf/InkCanvas.h"

// ink::Canvas on top of the firmware's renderer and UI fonts (the UI fonts
// follow Settings > Display > UI Font).
class RendererCanvas final : public ink::Canvas {
 public:
  explicit RendererCanvas(GfxRenderer& r, bool hints = true) : r(r), hints(hints) {}
  int width() const override { return r.getScreenWidth(); }
  int height() const override { return r.getScreenHeight(); }
  int bottomReserved() const override { return hints ? UITheme::getInstance().getMetrics().buttonHintsHeight : 0; }
  int textWidth(ink::Font f, const char* t) const override { return r.getTextWidth(id(f), t, style(f)); }
  int lineHeight(ink::Font f) const override { return r.getLineHeight(id(f)); }
  void text(ink::Font f, int x, int y, const char* t, bool black) override { r.drawText(id(f), x, y, t, black, style(f)); }
  void fill(int x, int y, int w, int h, ink::Shade s) override {
    if (w <= 0 || h <= 0) return;
    switch (s) {
      case ink::Shade::White: r.fillRect(x, y, w, h, false); break;
      case ink::Shade::Black: r.fillRect(x, y, w, h, true); break;
      case ink::Shade::Light: r.fillRectDither(x, y, w, h, Color::LightGray); break;
      case ink::Shade::Dark: r.fillRectDither(x, y, w, h, Color::DarkGray); break;
    }
  }
  void rect(int x, int y, int w, int h, int lw) override { r.drawRect(x, y, w, h, lw, true); }
  void roundFill(int x, int y, int w, int h, int radius, ink::Shade s) override {
    if (w <= 0 || h <= 0) return;
    const Color c = s == ink::Shade::Black  ? Color::Black
                    : s == ink::Shade::Dark  ? Color::DarkGray
                    : s == ink::Shade::Light ? Color::LightGray
                                             : Color::White;
    r.fillRoundedRect(x, y, w, h, radius, c);
  }
  void roundRect(int x, int y, int w, int h, int radius, int lw) override {
    r.drawRoundedRect(x, y, w, h, lw, radius, true);
  }
  void line(int x1, int y1, int x2, int y2, int lw, bool black) override { r.drawLine(x1, y1, x2, y2, lw, black); }
  void polygon(const int* xs, const int* ys, int n, bool black) override { r.fillPolygon(xs, ys, n, black); }
  void bits(int x, int y, int w, int h, const uint8_t* data) override {
    const int stride = (w + 7) / 8;
    for (int j = 0; j < h; j++) {
      const uint8_t* row = data + j * stride;
      for (int i = 0; i < w; i++) r.drawPixel(x + i, y + j, (row[i >> 3] & (0x80 >> (i & 7))) != 0);
    }
  }

 private:
  static int id(ink::Font f) {
    switch (f) {
      case ink::Font::Small: return SMALL_FONT_ID;
      case ink::Font::Body:
      case ink::Font::BodyBold: return UI_10_FONT_ID;
#ifndef OMIT_FONTS
      case ink::Font::Display: return NOTOSANS_18_FONT_ID;
#endif
      default: return UI_12_FONT_ID;
    }
  }
  static EpdFontFamily::Style style(ink::Font f) {
    return (f == ink::Font::BodyBold || f == ink::Font::TitleBold || f == ink::Font::Display) ? EpdFontFamily::BOLD
                                                                                               : EpdFontFamily::REGULAR;
  }
  GfxRenderer& r;
  bool hints;
};
