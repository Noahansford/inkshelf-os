#include "InkshelfActivity.h"

#include <GfxRenderer.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>

#include <string>

#include "components/UITheme.h"
#include "fontIds.h"

namespace {

// The library and where you were stay loaded between visits (reading a book,
// opening settings), so coming back is instant and lands on the same screen.
ink::Library gLibrary;
bool gLoaded = false;
size_t gLoadedSize = 0;
ink::Ui::Saved gSaved;

size_t librarySize() {
  HalFile f = Storage.open(ink::LIBRARY_PATH);
  if (!f) return 0;
  const size_t n = f.fileSize();
  f.close();
  return n;
}

bool loadLibrary() {
  const size_t size = librarySize();
  if (size == 0) return false;
  if (gLoaded && size == gLoadedSize) return true;
  std::string text;
  if (!Storage.readFileToString("INK", ink::LIBRARY_PATH, ink::LIBRARY_MAX_BYTES, text)) {
    LOG_ERR("INK", "can't read %s", ink::LIBRARY_PATH);
    return false;
  }
  gSaved = {};  // saved screens point into the old text
  gLoaded = gLibrary.load(std::move(text));
  gLoadedSize = gLoaded ? size : 0;
  if (!gLoaded) LOG_ERR("INK", "%s", gLibrary.error());
  return gLoaded;
}

// ink::Canvas on top of the firmware's renderer and UI fonts.
class RendererCanvas final : public ink::Canvas {
 public:
  explicit RendererCanvas(GfxRenderer& r) : r(r) {}
  int width() const override { return r.getScreenWidth(); }
  int height() const override { return r.getScreenHeight(); }
  int bottomReserved() const override { return UITheme::getInstance().getMetrics().buttonHintsHeight; }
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
    const Color c = s == ink::Shade::Black ? Color::Black
                    : s == ink::Shade::Dark ? Color::DarkGray
                    : s == ink::Shade::Light ? Color::LightGray
                                             : Color::White;
    r.fillRoundedRect(x, y, w, h, radius, c);
  }
  void roundRect(int x, int y, int w, int h, int radius, int lw) override {
    r.drawRoundedRect(x, y, w, h, lw, radius, true);
  }
  void line(int x1, int y1, int x2, int y2, int lw, bool black) override { r.drawLine(x1, y1, x2, y2, lw, black); }
  void polygon(const int* xs, const int* ys, int n, bool black) override { r.fillPolygon(xs, ys, n, black); }

 private:
  static int id(ink::Font f) {
    switch (f) {
      case ink::Font::Small: return SMALL_FONT_ID;
      case ink::Font::Body:
      case ink::Font::BodyBold: return UI_10_FONT_ID;
      default: return UI_12_FONT_ID;
    }
  }
  static EpdFontFamily::Style style(ink::Font f) {
    return (f == ink::Font::BodyBold || f == ink::Font::TitleBold) ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
  }
  GfxRenderer& r;
};

constexpr unsigned long HOLD_FOR_HOME_MS = 700;

}  // namespace

bool InkshelfActivity::available() { return librarySize() > 0; }

InkshelfActivity::InkshelfActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, HomeMenuItem from)
    : Activity("Home", renderer, mappedInput), from(from) {}

void InkshelfActivity::onEnter() {
  Activity::onEnter();
  if (loadLibrary()) {
    ui = makeUniqueNoThrow<ink::Ui>(gLibrary);
    if (ui) {
      if (from == HomeMenuItem::FILE_BROWSER) ui->startAt(ink::Ui::Start::Files);
      else if (from == HomeMenuItem::FILE_TRANSFER) ui->startAt(ink::Ui::Start::Transfer);
      else if (from == HomeMenuItem::SETTINGS_MENU) ui->startAt(ink::Ui::Start::Settings);
      else ui->restore(gSaved);
    }
  }
  fullRefreshNext = true;
  swallowBack = mappedInput.isPressed(MappedInputManager::Button::Back);
  swallowConfirm = mappedInput.isPressed(MappedInputManager::Button::Confirm);
  requestUpdate();
}

void InkshelfActivity::onExit() {
  if (ui) ui->save(gSaved);
  ui.reset();
  Activity::onExit();
}

void InkshelfActivity::handle(ink::Key key) {
  if (!ui) return;
  const ink::Action a = ui->key(key);
  switch (a) {
    case ink::Action::OpenBook: {
      ui->save(gSaved);
      const std::string path = ui->actionPath();
      activityManager.goToReader(path);
      return;
    }
    case ink::Action::Files:
      ui->save(gSaved);
      activityManager.goToFileBrowser();
      return;
    case ink::Action::Transfer:
      ui->save(gSaved);
      activityManager.goToFileTransfer();
      return;
    case ink::Action::Settings:
      ui->save(gSaved);
      activityManager.goToSettings();
      return;
    case ink::Action::None: break;
  }
  requestUpdate();
}

void InkshelfActivity::loop() {
  if (!ui) {
    // No library (or out of memory): CrossPoint's own home still works.
    if (mappedInput.wasReleased(MappedInputManager::Button::Confirm) ||
        mappedInput.wasReleased(MappedInputManager::Button::Back)) {
      activityManager.goToFileBrowser();
    }
    return;
  }
  buttonNavigator.onNext([this] { handle(ink::Key::Next); });
  buttonNavigator.onPrevious([this] { handle(ink::Key::Prev); });
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    if (swallowConfirm) swallowConfirm = false;
    else handle(ink::Key::Confirm);
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    if (swallowBack) swallowBack = false;
    else handle(mappedInput.getHeldTime() >= HOLD_FOR_HOME_MS ? ink::Key::Home : ink::Key::Back);
  }
}

void InkshelfActivity::render(RenderLock&&) {
  renderer.clearScreen();
  if (!ui) {
    const int lh = renderer.getLineHeight(UI_10_FONT_ID);
    int y = renderer.getScreenHeight() / 3;
    renderer.drawCenteredText(UI_12_FONT_ID, y, "Inkshelf", true, EpdFontFamily::BOLD);
    y += lh * 2;
    const char* msg = gLibrary.error()[0] ? gLibrary.error() : "Couldn't load your Inkshelf library.";
    for (const auto& line : renderer.wrappedText(UI_10_FONT_ID, msg, renderer.getScreenWidth() - 60, 4)) {
      renderer.drawCenteredText(UI_10_FONT_ID, y, line.c_str());
      y += lh;
    }
    y += lh;
    renderer.drawCenteredText(SMALL_FONT_ID, y, "Press any button to open your files.");
    renderer.displayBuffer(HalDisplay::HALF_REFRESH);
    return;
  }
  RendererCanvas canvas(renderer);
  ui->render(canvas);
  const ink::Hints h = ui->hints();
  const auto labels = mappedInput.mapLabels(h.back, h.confirm, h.prev, h.next);
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  const bool big = ui->takeBigChange() || fullRefreshNext;
  fullRefreshNext = false;
  renderer.displayBuffer(big ? HalDisplay::HALF_REFRESH : HalDisplay::FAST_REFRESH);
}
