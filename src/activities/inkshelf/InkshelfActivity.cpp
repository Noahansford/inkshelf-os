#include "InkshelfActivity.h"

#include <GfxRenderer.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>

#include <cstdio>
#include <cstring>
#include <string>

#include "RendererCanvas.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace {

constexpr const char* PREFS_PATH = "/.inkshelf-os.txt";

// The library and where you were stay loaded between visits (reading a book,
// opening settings), so coming back is instant and lands on the same screen.
ink::Library gLibrary;
bool gLoaded = false;
size_t gLoadedSize = 0;
ink::Ui::Saved gSaved;

size_t fileSize(const char* path) {
  HalFile f = Storage.open(path);
  if (!f) return 0;
  const size_t n = f.fileSize();
  f.close();
  return n;
}

bool loadLibrary() {
  const size_t size = fileSize(ink::LIBRARY_PATH);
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
  // ratings made here that Inkshelf hasn't picked up yet
  std::string pending;
  if (gLoaded && Storage.readFileToString("INK", ink::RATINGS_PATH, 64 * 1024, pending)) {
    const int n = gLibrary.applyRatings(pending);
    LOG_INF("INK", "%d ratings waiting for Inkshelf", n);
    (void)n;
  }
  return gLoaded;
}

// A rating you made here, added to the file Inkshelf picks up at the next sync.
void saveRating(const ink::Book& b) {
  if (!b.onCard()) return;
  std::string text;
  Storage.readFileToString("INK", ink::RATINGS_PATH, 64 * 1024, text);
  char line[64];
  text += "R\t";
  text += b.path;
  for (int k = 0; k < 5; k++) {
    std::snprintf(line, sizeof line, "\t%u", static_cast<unsigned>(b.parts[k]));
    text += line;
  }
  text += "\n";
  HalFile f = Storage.open(ink::RATINGS_PATH, O_WRITE | O_CREAT | O_TRUNC);
  if (!f) {
    LOG_ERR("INK", "can't save %s", ink::RATINGS_PATH);
    return;
  }
  f.write(text.data(), text.size());
  f.close();
}

ink::Ui::Prefs loadPrefs() {
  ink::Ui::Prefs p;
  std::string text;
  if (Storage.readFileToString("INK", PREFS_PATH, 1024, text)) {
    if (text.find("covers=0") != std::string::npos) p.covers = false;
    if (text.find("start=home") != std::string::npos) p.startTbr = false;
  }
  return p;
}

void savePrefs(const ink::Ui::Prefs& p) {
  HalFile f = Storage.open(PREFS_PATH, O_WRITE | O_CREAT | O_TRUNC);
  if (!f) {
    LOG_ERR("INK", "can't save %s", PREFS_PATH);
    return;
  }
  std::string text = p.covers ? "covers=1\n" : "covers=0\n";
  text += p.startTbr ? "start=tbr\n" : "start=home\n";
  f.write(text.data(), text.size());
  f.close();
}

// Cover thumbnails Inkshelf put on the card (one file, read a slot at a time).
class SdCovers final : public ink::CoverSource {
 public:
  void open(const char* stamp) {
    w = h = 0;
    count = 0;
    HalFile f = Storage.open(ink::COVERS_PATH);
    if (!f) return;
    uint8_t head[ink::COVERS_HEADER];
    const bool ok = f.read(head, sizeof head) == static_cast<int>(sizeof head);
    f.close();
    if (!ok || std::memcmp(head, "INKC", 4) != 0 || head[4] != 1) return;
    // only covers made in the same sync as the library match its slots
    if (!stamp || std::strlen(stamp) != 16 || std::memcmp(head + 13, stamp, 16) != 0) return;
    w = head[5] | (head[6] << 8);
    h = head[7] | (head[8] << 8);
    count = head[9] | (head[10] << 8) | (head[11] << 16) | (static_cast<uint32_t>(head[12]) << 24);
    if (w <= 0 || h <= 0 || w > 200 || h > 300) w = h = 0;
  }
  int coverWidth() const override { return w; }
  int coverHeight() const override { return h; }
  bool read(int slot, uint8_t* out) override {
    if (w == 0 || slot < 0 || static_cast<uint32_t>(slot) >= count) return false;
    const size_t n = static_cast<size_t>((w + 7) / 8) * h;
    HalFile f = Storage.open(ink::COVERS_PATH);
    if (!f) return false;
    const bool ok =
        f.seekSet(ink::COVERS_HEADER + static_cast<size_t>(slot) * n) && f.read(out, n) == static_cast<int>(n);
    f.close();
    return ok;
  }

 private:
  int w = 0, h = 0;
  uint32_t count = 0;
};

SdCovers gCovers;

constexpr unsigned long HOLD_FOR_HOME_MS = 700;

}  // namespace

bool InkshelfActivity::available() { return fileSize(ink::LIBRARY_PATH) > 0; }

InkshelfActivity::InkshelfActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, HomeMenuItem from)
    : Activity("Home", renderer, mappedInput), from(from) {}

void InkshelfActivity::onEnter() {
  Activity::onEnter();
  if (loadLibrary()) {
    gCovers.open(gLibrary.coversStamp());
    ui = makeUniqueNoThrow<ink::Ui>(gLibrary, &gCovers);
    if (ui) {
      ui->setPrefs(loadPrefs());
      ui->setTouch(mappedInput.hasTouch());
      if (from == HomeMenuItem::FILE_BROWSER) ui->startAt(ink::Ui::Start::Files);
      else if (from == HomeMenuItem::FILE_TRANSFER) ui->startAt(ink::Ui::Start::Transfer);
      else if (from == HomeMenuItem::SETTINGS_MENU) ui->startAt(ink::Ui::Start::Settings);
      else if (gSaved.depth > 0) ui->restore(gSaved);
      // just unlocked (or first start): your TBR, unless set to the home menu
      else if (ui->prefs().startTbr) ui->startAt(ink::Ui::Start::Tbr);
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

void InkshelfActivity::handle(ink::Key key) { act(ui ? ui->key(key) : ink::Action::None); }

void InkshelfActivity::act(ink::Action a) {
  if (!ui) return;
  if (ui->takePrefsChanged()) savePrefs(ui->prefs());
  int rated = -1;
  if (ui->takeRated(rated) && rated >= 0) saveRating(gLibrary.books()[rated]);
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
    case ink::Action::None:
      break;
  }
  requestUpdate();
}

void InkshelfActivity::loop() {
  if (!ui) {
    // No library (or out of memory): CrossPoint's own screens still work.
    int tx = 0, ty = 0;
    if (mappedInput.wasReleased(MappedInputManager::Button::Confirm) ||
        mappedInput.wasReleased(MappedInputManager::Button::Back) || mappedInput.wasScreenTapped(tx, ty)) {
      activityManager.goToFileBrowser();
    }
    return;
  }
  if (mappedInput.hasTouch()) {
    int tx = 0, ty = 0;
    if (mappedInput.wasBackGesture()) {
      handle(ink::Key::Back);
      return;
    }
    if (mappedInput.wasScreenTapped(tx, ty)) {
      act(ui->tap(tx, ty));
      return;
    }
    switch (mappedInput.wasSwipe()) {
      case MappedInputManager::SwipeDir::Up:
        handle(ink::Key::PageNext);
        return;
      case MappedInputManager::SwipeDir::Down:
        handle(ink::Key::PagePrev);
        return;
      case MappedInputManager::SwipeDir::Right:
        handle(ink::Key::Back);
        return;
      default:
        break;
    }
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
