// Inkshelf OS screen preview: runs the real screen code (src/inkshelf) on a PC
// and writes each screen as a 1-bit image the size of the X4's display, using
// the same UI fonts as the firmware (Ubuntu Sans at 150 dpi, 1-bit cutoff).
//   sim <library.txt> <font-semibold.ttf> <font-extrabold.ttf> <outdir>
#include <ft2build.h>
#include FT_FREETYPE_H

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../../src/inkshelf/InkshelfBrand.h"
#include "../../src/inkshelf/InkshelfUi.h"

using namespace ink;

static FT_Library ft;

struct Face {
  FT_Face face;
  int ppem, asc, lh;
};

class PngCanvas : public Canvas {
 public:
  static constexpr int W = 480, H = 800;
  std::vector<uint8_t> px = std::vector<uint8_t>(W * H, 255);
  Face fonts[6];
  int width() const override { return W; }
  int height() const override { return H; }
  int bottomReserved() const override { return 40; }
  const Face& f(Font font) const { return fonts[static_cast<int>(font)]; }
  static uint32_t next(const char*& p) {
    const unsigned char c = *p++;
    if (c < 0x80) return c;
    int n = (c >> 5) == 6 ? 1 : (c >> 4) == 14 ? 2 : 3;
    uint32_t cp = c & (n == 1 ? 0x1F : n == 2 ? 0x0F : 0x07);
    while (n-- && *p) cp = (cp << 6) | (static_cast<unsigned char>(*p++) & 0x3F);
    return cp;
  }
  int textWidth(Font font, const char* t) const override {
    const Face& fc = f(font);
    long w = 0;
    for (const char* p = t; *p;) {
      FT_Load_Char(fc.face, next(p), FT_LOAD_DEFAULT | FT_LOAD_FORCE_AUTOHINT);
      w += fc.face->glyph->advance.x;
    }
    return static_cast<int>(w >> 6);
  }
  int lineHeight(Font font) const override { return f(font).lh; }
  void dot(int x, int y, uint8_t v) {
    if (x >= 0 && y >= 0 && x < W && y < H) px[y * W + x] = v;
  }
  void text(Font font, int x, int y, const char* t, bool black) override {
    const Face& fc = f(font);
    int pen = x << 6;
    for (const char* p = t; *p;) {
      FT_Load_Char(fc.face, next(p), FT_LOAD_RENDER | FT_LOAD_FORCE_AUTOHINT);
      FT_GlyphSlot g = fc.face->glyph;
      for (unsigned r = 0; r < g->bitmap.rows; r++)
        for (unsigned col = 0; col < g->bitmap.width; col++)
          if (g->bitmap.buffer[r * g->bitmap.pitch + col] >= 128)  // 1-bit cutoff like fontconvert
            dot((pen >> 6) + g->bitmap_left + col, y + fc.asc - g->bitmap_top + r, black ? 0 : 255);
      pen += g->advance.x;
    }
  }
  static uint8_t level(Shade s) { return s == Shade::White ? 255 : s == Shade::Black ? 0 : 1; }
  void shadeDot(int x, int y, Shade s) {
    // 4x4 Bayer dithering like fillRectDither
    static const int bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    int on;
    switch (s) {
      case Shade::White: on = 0; break;
      case Shade::Black: on = 16; break;
      case Shade::Light: on = 5; break;
      default: on = 10; break;
    }
    dot(x, y, bayer[y & 3][x & 3] < on ? 0 : 255);
  }
  void fill(int x, int y, int w, int h, Shade s) override {
    for (int j = y; j < y + h; j++)
      for (int i = x; i < x + w; i++) shadeDot(i, j, s);
  }
  void rect(int x, int y, int w, int h, int lw) override {
    fill(x, y, w, lw, Shade::Black);
    fill(x, y + h - lw, w, lw, Shade::Black);
    fill(x, y, lw, h, Shade::Black);
    fill(x + w - lw, y, lw, h, Shade::Black);
  }
  static bool inRound(int i, int j, int x, int y, int w, int h, int r) {
    if (i < x || j < y || i >= x + w || j >= y + h) return false;
    int cx = i < x + r ? x + r : (i >= x + w - r ? x + w - r - 1 : i);
    int cy = j < y + r ? y + r : (j >= y + h - r ? y + h - r - 1 : j);
    return (i - cx) * (i - cx) + (j - cy) * (j - cy) <= r * r;
  }
  void roundFill(int x, int y, int w, int h, int r, Shade s) override {
    r = std::min(r, std::min(w, h) / 2);
    for (int j = y; j < y + h; j++)
      for (int i = x; i < x + w; i++)
        if (inRound(i, j, x, y, w, h, r)) shadeDot(i, j, s);
  }
  void roundRect(int x, int y, int w, int h, int r, int lw) override {
    r = std::min(r, std::min(w, h) / 2);
    for (int j = y; j < y + h; j++)
      for (int i = x; i < x + w; i++)
        if (inRound(i, j, x, y, w, h, r) && !inRound(i, j, x + lw, y + lw, w - 2 * lw, h - 2 * lw, std::max(0, r - lw))) dot(i, j, 0);
  }
  void line(int x1, int y1, int x2, int y2, int lw, bool black) override {
    const int n = std::max(std::abs(x2 - x1), std::abs(y2 - y1)) + 1;
    for (int k = 0; k <= n; k++) {
      const double t = static_cast<double>(k) / n;
      const int x = static_cast<int>(std::lround(x1 + (x2 - x1) * t)), y = static_cast<int>(std::lround(y1 + (y2 - y1) * t));
      for (int a = 0; a < lw; a++)
        for (int b = 0; b < lw; b++) dot(x + a - lw / 2, y + b - lw / 2, black ? 0 : 255);
    }
  }
  void polygon(const int* xs, const int* ys, int n, bool black) override {
    int y0 = 9999, y1 = -9999;
    for (int i = 0; i < n; i++) y0 = std::min(y0, ys[i]), y1 = std::max(y1, ys[i]);
    for (int y = y0; y <= y1; y++) {
      std::vector<double> xs2;
      for (int i = 0; i < n; i++) {
        const int j = (i + 1) % n;
        if ((ys[i] <= y && ys[j] > y) || (ys[j] <= y && ys[i] > y))
          xs2.push_back(xs[i] + static_cast<double>(y - ys[i]) * (xs[j] - xs[i]) / (ys[j] - ys[i]));
      }
      std::sort(xs2.begin(), xs2.end());
      for (size_t k = 0; k + 1 < xs2.size(); k += 2)
        for (int x = static_cast<int>(std::ceil(xs2[k])); x <= static_cast<int>(xs2[k + 1]); x++) dot(x, y, black ? 0 : 255);
    }
  }
  void bits(int x, int y, int w, int h, const uint8_t* data) override {
    const int stride = (w + 7) / 8;
    for (int j = 0; j < h; j++)
      for (int i = 0; i < w; i++)
        dot(x + i, y + j, (data[j * stride + i / 8] & (0x80 >> (i % 8))) ? 0 : 255);
  }
  // CrossPoint's button hint bar: four labelled boxes along the bottom
  void hints(const Hints& h) {
    const char* l[4] = {h.back, h.confirm, h.prev, h.next};
    const int bw = W / 4;
    for (int i = 0; i < 4; i++) {
      if (!l[i] || !l[i][0]) continue;
      const int x = i * bw + 6, y = H - 36;
      roundRect(x, y, bw - 12, 32, 6, 1);
      const int tw = textWidth(Font::Small, l[i]);
      text(Font::Small, x + (bw - 12 - tw) / 2, y + (32 - lineHeight(Font::Small)) / 2, l[i], true);
    }
  }
  void save(const std::string& path) {
    std::ofstream o(path, std::ios::binary);
    o << "P5\n" << W << " " << H << "\n255\n";
    o.write(reinterpret_cast<const char*>(px.data()), px.size());
  }
};

static Face load(const char* path, int pt) {
  Face fc{};
  FT_New_Face(ft, path, 0, &fc.face);
  // fontconvert.py: set_char_size(size << 6, size << 6, 150, 150)
  FT_Set_Char_Size(fc.face, pt << 6, pt << 6, 150, 150);
  fc.ppem = fc.face->size->metrics.y_ppem;
  fc.asc = static_cast<int>(fc.face->size->metrics.ascender >> 6);
  fc.lh = static_cast<int>((fc.face->size->metrics.ascender - fc.face->size->metrics.descender) >> 6);
  return fc;
}

class FileCovers : public CoverSource {
 public:
  std::string data;
  int w = 0, h = 0;
  size_t count = 0;
  bool open(const std::string& path, const char* stamp) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    data = ss.str();
    if (data.size() < COVERS_HEADER || data.compare(0, 4, "INKC") != 0) return false;
    w = static_cast<uint8_t>(data[5]) | (static_cast<uint8_t>(data[6]) << 8);
    h = static_cast<uint8_t>(data[7]) | (static_cast<uint8_t>(data[8]) << 8);
    count = static_cast<uint8_t>(data[9]) | (static_cast<uint8_t>(data[10]) << 8);
    if (data.compare(13, 16, stamp) != 0) w = h = 0;
    return w > 0;
  }
  int coverWidth() const override { return w; }
  int coverHeight() const override { return h; }
  bool read(int slot, uint8_t* out) override {
    const size_t n = static_cast<size_t>((w + 7) / 8) * h;
    const size_t off = COVERS_HEADER + slot * n;
    if (slot < 0 || static_cast<size_t>(slot) >= count || off + n > data.size()) return false;
    std::memcpy(out, data.data() + off, n);
    return true;
  }
};

int main(int argc, char** argv) {
  if (argc < 5) return 1;
  std::ifstream in(argv[1], std::ios::binary);
  std::stringstream ss;
  ss << in.rdbuf();
  static Library lib;
  if (!lib.load(ss.str())) {
    std::fprintf(stderr, "%s\n", lib.error());
    return 1;
  }
  FT_Init_FreeType(&ft);
  const std::string out = argv[4];
  static FileCovers covers;
  const bool haveCovers = argc > 6 && covers.open(argv[6], lib.coversStamp());
  const char* displayFont = argc > 5 ? argv[5] : argv[3];
  bool coversWanted = false;
  auto shot = [&](const char* name, auto setup) {
    PngCanvas c;
    c.fonts[0] = load(argv[2], 8);   // SMALL_FONT_ID: ubuntu_8 (SemiBold)
    c.fonts[1] = load(argv[2], 10);  // UI_10 regular (SemiBold)
    c.fonts[2] = load(argv[3], 10);  // UI_10 bold (ExtraBold)
    c.fonts[3] = load(argv[2], 12);  // UI_12
    c.fonts[4] = load(argv[3], 12);
    c.fonts[5] = load(displayFont, 18);  // NOTOSANS_18 bold
    Ui ui(lib, haveCovers ? &covers : nullptr);
    Ui::Prefs p;
    p.covers = coversWanted;
    ui.setPrefs(p);
    setup(ui, c);
    c.px.assign(c.px.size(), 255);
    ui.render(c);
    c.hints(ui.hints());
    c.save(out + "/" + name + ".pgm");
  };
  auto keys = [](Ui& ui, Canvas& c, std::initializer_list<Key> ks) {
    for (Key k : ks) {
      ui.render(c);  // layout (row heights) like the device, which renders after every key
      ui.key(k);
    }
  };
  {
    PngCanvas c;
    c.fonts[0] = load(argv[2], 8);
    c.fonts[2] = load(argv[3], 10);
    c.fonts[1] = load(argv[2], 10);
    c.fonts[5] = load(displayFont, 18);
    drawLockScreen(c, "");
    c.save(out + "/00-lock.pgm");
  }
  coversWanted = true;
  shot("20-home-covers", [](Ui&, Canvas&) {});
  shot("21-all-covers", [](Ui& ui, Canvas&) { ui.openForPreview(1, 0); });
  shot("22-read-covers", [](Ui& ui, Canvas&) { ui.openForPreview(8, 3); });
  shot("23-tiers-covers", [](Ui& ui, Canvas&) { ui.openForPreview(4, 0); });
  shot("24-settings", [](Ui& ui, Canvas&) { ui.openForPreview(10, 0); });
  shot("25-tbr", [](Ui& ui, Canvas&) { ui.openForPreview(11, 0); });
  shot("26-home-tbr", [](Ui&, Canvas&) {});
  shot("27-series-scrolled", [&](Ui& ui, Canvas& c) {
    ui.openForPreview(1, 0);
    for (int i = 0; i < 40; i++) keys(ui, c, {Key::Next});
  });
  coversWanted = false;
  shot("01-home", [](Ui&, Canvas&) {});
  shot("02-all-series", [](Ui& ui, Canvas&) { ui.openForPreview(1, 0); });
  shot("03-all-author", [&](Ui& ui, Canvas& c) { ui.openForPreview(1, 1); keys(ui, c, {Key::Next, Key::Next, Key::Next}); });
  shot("04-want-series", [](Ui& ui, Canvas&) { ui.openForPreview(2, 0); });
  shot("05-read-rating", [&](Ui& ui, Canvas& c) { ui.openForPreview(8, 3); keys(ui, c, {Key::Next}); });
  shot("06-book", [](Ui& ui, Canvas&) { ui.openForPreview(6, 1); });
  shot("07-tiers-books", [](Ui& ui, Canvas&) { ui.openForPreview(4, 0); });
  shot("08-tiers-authors", [](Ui& ui, Canvas&) { ui.openForPreview(4, 1); });
  shot("09-tiers-series", [](Ui& ui, Canvas&) { ui.openForPreview(9, 0); });
  shot("10-stats", [](Ui& ui, Canvas&) { ui.openForPreview(5, 0); });
  shot("11-stats-more", [](Ui& ui, Canvas&) { ui.openForPreview(5, 3); });
  shot("12-lookup", [](Ui& ui, Canvas&) { ui.openForPreview(3, 0); });
  shot("13-series-names", [](Ui& ui, Canvas&) { ui.openForPreview(7, 1); });
  shot("14-shelves", [](Ui& ui, Canvas&) { ui.openForPreview(7, 0); });
  shot("15-read-date", [](Ui& ui, Canvas&) { ui.openForPreview(8, 4); });
  shot("16-home-scrolled", [&](Ui& ui, Canvas& c) { keys(ui, c, {Key::Next, Key::Next, Key::Next, Key::Next, Key::Next, Key::Next, Key::Next, Key::Next}); });
  shot("28-book-options", [](Ui& ui, Canvas&) { ui.openForPreview(12, 1); });
  shot("29-rate-pick", [](Ui& ui, Canvas&) { ui.openForPreview(13, 1); });
  shot("31-book-touch", [](Ui& ui, Canvas&) { ui.setTouch(true); ui.openForPreview(6, 1); });
  // rate Characters down three quarter steps: the overall changes (this edits the library, so it's last)
  shot("30-rated", [&](Ui& ui, Canvas& c) {
    ui.openForPreview(13, 1);
    keys(ui, c, {Key::Next, Key::Next, Key::Next, Key::Confirm});
    int bi = -1;
    std::printf("rated: %d book %d\n", ui.takeRated(bi) ? 1 : 0, bi);
  });
  return 0;
}
