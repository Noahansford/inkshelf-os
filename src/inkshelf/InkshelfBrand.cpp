#include "InkshelfBrand.h"

#include <algorithm>

namespace ink {

namespace {
int at(int base, int s, int permille) { return base + s * permille / 1000; }
}  // namespace

void drawIcon(Canvas& c, int x, int y, int s) {
  // dark rounded square
  c.roundFill(x, y, s, s, s * 22 / 100, Shade::Black);
  // the open book: two white pages with a dark gutter
  const int top = at(y, s, 270), bottom = at(y, s, 700);
  const int lx0 = at(x, s, 175), lx1 = at(x, s, 492);
  const int rx0 = at(x, s, 508), rx1 = at(x, s, 825);
  {
    const int xs[4] = {lx0, lx1, lx1, lx0};
    const int ys[4] = {top, top + s * 15 / 1000, bottom, bottom - s * 15 / 1000};
    c.polygon(xs, ys, 4, false);
  }
  {
    const int xs[4] = {rx0, rx1, rx1, rx0};
    const int ys[4] = {top + s * 15 / 1000, top, bottom - s * 15 / 1000, bottom};
    c.polygon(xs, ys, 4, false);
  }
  // text lines on the pages
  const int lw = std::max(1, s / 55);
  for (int i = 0; i < 4; i++) {
    const int ly = at(y, s, 360 + i * 85);
    c.fill(at(x, s, 225), ly, s * 215 / 1000, lw, Shade::Dark);
    if (i > 0) c.fill(at(x, s, 560), ly, s * 215 / 1000, lw, Shade::Dark);
  }
  // the bookmark ribbon, hanging from the top of the right page
  {
    const int bx0 = at(x, s, 660), bx1 = at(x, s, 735);
    const int by0 = at(y, s, 235), by1 = at(y, s, 470), notch = at(y, s, 430);
    const int xs[5] = {bx0, bx1, bx1, (bx0 + bx1) / 2, bx0};
    const int ys[5] = {by0, by0, by1, notch, by1};
    c.polygon(xs, ys, 5, true);
  }
  // the shelf
  c.roundFill(at(x, s, 150), at(y, s, 735), s * 700 / 1000, std::max(3, s * 45 / 1000), s / 50, Shade::White);
}

void drawLockScreen(Canvas& c, const char* line) {
  const int W = c.width(), H = c.height();
  const int s = std::min(W, H) * 42 / 100;
  const int y = H / 2 - s / 2 - 50;
  drawIcon(c, (W - s) / 2, y, s);
  int ty = y + s + 28;
  const char* name = "Inkshelf";
  c.text(Font::Display, (W - c.textWidth(Font::Display, name)) / 2, ty, name);
  ty += c.lineHeight(Font::Display) + 6;
  if (line && line[0]) {
    c.text(Font::Small, (W - c.textWidth(Font::Small, line)) / 2, ty, line);
  }
  const char* by = "by Noah Hansford";
  const int bh = c.lineHeight(Font::Body);
  c.fill(W / 2 - 40, H - bh - 58, 80, 2, Shade::Black);
  c.text(Font::Body, (W - c.textWidth(Font::Body, by)) / 2, H - bh - 40, by);
}

}  // namespace ink
