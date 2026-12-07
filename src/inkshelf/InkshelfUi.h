#pragma once

#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <vector>

#include "InkCanvas.h"
#include "InkshelfLibrary.h"

// The Inkshelf screens: home, book lists (by series, author, title, rating,
// date read), look up, a book's page with its ratings, the tier list and
// reading stats. Pure logic and drawing: no hardware, so the PC preview tool
// runs exactly this code.

namespace ink {

enum class Key { Prev, Next, PagePrev, PageNext, Confirm, Back, Home };

enum class Action { None, OpenBook, Files, Transfer, Settings };

struct Hints {
  const char* back;
  const char* confirm;
  const char* prev;
  const char* next;
};

class Ui {
 public:
  explicit Ui(Library& lib, CoverSource* covers = nullptr);

  // Your Inkshelf OS settings (kept on the card by the firmware).
  struct Prefs {
    bool covers = true;    // book covers in lists
    bool startTbr = true;  // open on the TBR (not the home menu) after unlocking
  };
  void setPrefs(const Prefs& p) { prefs_ = p; }
  const Prefs& prefs() const { return prefs_; }
  // True once after a setting changed (time to save it).
  bool takePrefsChanged();
  // True once after you rated a book here; book = its index (time to save it).
  bool takeRated(int& book);

  // Touch screens (Picco): a back arrow in the header, a Read button on a book's page.
  void setTouch(bool on) { touch_ = on; }
  // A tap at (x, y), in the coordinates the last render used.
  Action tap(int x, int y);

  void render(Canvas& c);
  // Handles a button; returns what the firmware should do (open a book...).
  Action key(Key k);
  const char* actionPath() const { return actionPath_; }
  Hints hints() const;
  // The screen changed completely (worth a cleaner e-ink refresh).
  bool takeBigChange();

  // The menu entry to start on after coming back from Files / Settings / a book.
  enum class Start { Top, Files, Transfer, Settings, Tbr };
  void startAt(Start s);

  // Navigation that survives leaving to read a book and coming back.
  struct Saved;
  void save(Saved& out) const;
  void restore(const Saved& in);

  // For the preview tool: go straight to a screen.
  void openForPreview(int what, int arg = 0);

  enum class Screen : uint8_t { Home, List, LookKinds, LookNames, Book, Tiers, TierSeries, Stats, Settings, BookMenu, RatePick };
  enum class Filter : uint8_t {
    All, Reading, Want, Read, Dnf, Unread, OnCard, NotOnCard, Nonfiction, Shelf, Series, Author, Genre, Tbr
  };
  enum class Sort : uint8_t { Series, Author, Title, Rating, DateRead, Count };
  enum class LookKind : uint8_t { Shelves, Series, Authors, Genres };

  struct View {
    Screen screen = Screen::Home;
    Filter filter = Filter::All;
    Sort sort = Sort::Series;
    LookKind look = LookKind::Series;
    const char* name = nullptr;  // shelf / series / author / genre for the filter
    int sel = 0;
    int top = 0;
    int scroll = 0;  // stats page
    int book = -1;   // book page
    int part = 0;    // rating part being picked (0..4)
  };

  struct Saved {
    View stack[8];
    int depth = 0;
    bool tierAuthors = false;
    const char* tierSeries = nullptr;
  };

 private:
  struct Row {
    int16_t book;         // -1 = not a book
    uint8_t kind;         // RowKind
    int16_t tier;         // tier rows: tier index
    const char* text;     // heading / menu label / name
    const char* sub;      // second line or count text
    int value;            // menu: target, names: count, author tier: avg ×100
  };
  enum RowKind : uint8_t { R_BOOK, R_HEAD, R_MENU, R_SORT, R_NAME, R_TIERHEAD, R_TOGGLE, R_AUTHOR, R_SECTION, R_PREF, R_NOTE, R_RATE, R_PICK };
  enum Menu : int {
    M_ALL, M_WANT, M_READ, M_READING, M_SHELVES, M_LOOKUP, M_TIERS, M_STATS, M_FILES, M_TRANSFER, M_SETTINGS,
    M_INKSETTINGS, M_TBR, M_READBOOK, M_CLEARRATING
  };

  View& v() { return stack_.back(); }
  const View& v() const { return stack_.back(); }
  void push(const View& nv);
  void pop();
  void rebuild();
  void buildHome();
  void buildList();
  void buildTbr();
  void buildLookKinds();
  void buildLookNames();
  void buildTiers();
  void buildTierSeries();
  void buildSettings();
  void buildBookMenu();
  static const char* partName(int part);
  void buildRatePick();
  bool coversOn() const;
  void drawCover(Canvas& c, const Book& b, int x, int y);
  bool passes(const Book& b) const;
  const char* listTitle() const;
  bool selectable(int i) const;
  void moveSel(int dir, bool page);
  int rowHeight(const Row& r) const;
  void ensureVisible(int listTop, int listBottom);

  // drawing
  int drawHeader(Canvas& c, const char* title, const char* right);
  void drawRows(Canvas& c, int y0);
  void drawRow(Canvas& c, const Row& r, int y, int h, bool selected);
  void drawBookRow(Canvas& c, const Book& b, int y, int h, bool selected, bool showSeries, int16_t tierIdx);
  void drawBookPage(Canvas& c);
  void drawStats(Canvas& c);
  void drawStar(Canvas& c, int cx, int cy, int r, bool filled);
  void drawScore(Canvas& c, int rightX, int y, uint16_t score);
  void drawChip(Canvas& c, int x, int y, const char* text, bool dark);
  int chipWidth(Canvas& c, const char* text) const;
  std::string fit(Canvas& c, Font f, const char* text, int maxW) const;
  std::string tierRange(int i) const;
  void scoreText(uint16_t score, char* out, size_t n) const;

  Action activate();

  Library& lib_;
  int rated_ = -1;
  std::vector<View> stack_;
  std::vector<Row> rows_;
  // series name -> its author's sort name ("Last, First"), so an author's series sit together
  const char* seriesAuthor(const char* series);
  const char* seriesAuthorName(const char* series);  // as shown ("First Last")
  const Book* seriesFirst(const char* series);
  std::map<std::string, const Book*> seriesFirst_;
  std::deque<std::string> owned_;  // text the rows point at (headings built on the fly); deque keeps it in place
  std::vector<int16_t> listBooks_;  // books of the list the book page was opened from
  int lastPageRows_ = 8;
  int canvasW_ = 480;
  int canvasH_ = 800;
  const char* actionPath_ = "";
  bool bigChange_ = true;
  bool tierAuthors_ = false;
  const char* tierSeries_ = nullptr;
  mutable Canvas* measure_ = nullptr;
  CoverSource* covers_ = nullptr;
  std::vector<uint8_t> coverBuf_;
  Prefs prefs_;
  bool prefsChanged_ = false;
  bool touch_ = false;
  // where things were drawn, for taps
  struct Hit {
    int row, y, h;
  };
  std::vector<Hit> hits_;
  int backX_ = -1, backY_ = 0, backW_ = 0, backH_ = 0;  // header back arrow
  int readX_ = -1, readY_ = 0, readW_ = 0, readH_ = 0;  // book page Read button
  int rateX_ = -1, rateY_ = 0, rateW_ = 0, rateH_ = 0;  // book page Rate button (touch)
  int sortChipX_[8] = {}, sortChipW_[8] = {}, sortChipSort_[8] = {};
  int sortChipCount_ = 0;
};

}  // namespace ink
