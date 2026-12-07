#include "InkshelfUi.h"

#include "InkshelfBrand.h"

#include <strings.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <map>

namespace ink {

namespace {

constexpr int M = 16;  // side margin

const char* sortLabel(Ui::Sort s) {
  switch (s) {
    case Ui::Sort::Series: return "Series";
    case Ui::Sort::Author: return "Author";
    case Ui::Sort::Title: return "Title";
    case Ui::Sort::Rating: return "Rating";
    case Ui::Sort::DateRead: return "Date read";
    default: return "";
  }
}

const char* statusLabel(char s) {
  switch (s) {
    case 'r': return "Reading";
    case 'f': return "Read";
    case 'd': return "DNF";
    case 'w': return "Want";
    default: return nullptr;
  }
}

// Length of the UTF-8 character starting at p.
size_t u8len(const char* p) {
  const unsigned char c = static_cast<unsigned char>(*p);
  if (c < 0x80) return 1;
  if ((c >> 5) == 6) return 2;
  if ((c >> 4) == 14) return 3;
  return 4;
}

void fmtThousands(long v, char* out, size_t n) {
  if (v >= 10000) std::snprintf(out, n, "%ld,%03ld", v / 1000, v % 1000);
  else std::snprintf(out, n, "%ld", v);
}

}  // namespace

Ui::Ui(Library& lib, CoverSource* covers) : lib_(lib), covers_(covers) {
  stack_.push_back(View{});
  rebuild();
}

bool Ui::takePrefsChanged() {
  const bool c = prefsChanged_;
  prefsChanged_ = false;
  return c;
}

bool Ui::coversOn() const { return prefs_.covers && covers_ && covers_->coverWidth() > 0; }

// ---------------------------------------------------------------- navigation

bool Ui::takeRated(int& book) {
  if (rated_ < 0) return false;
  book = rated_;
  rated_ = -1;
  return true;
}

void Ui::push(const View& nv) {
  if (stack_.size() >= 8) stack_.erase(stack_.begin() + 1);  // keep Home at the bottom
  stack_.push_back(nv);
  bigChange_ = true;
  rebuild();
}

void Ui::pop() {
  if (stack_.size() > 1) {
    stack_.pop_back();
    bigChange_ = true;
    rebuild();
  }
}

bool Ui::takeBigChange() {
  const bool b = bigChange_;
  bigChange_ = false;
  return b;
}

void Ui::startAt(Start s) {
  stack_.clear();
  stack_.push_back(View{});
  rebuild();
  if (s == Start::Tbr) {  // the TBR over the home menu, so Back goes to the menu
    View t;
    t.screen = Screen::List;
    t.filter = Filter::Tbr;
    stack_.push_back(t);
    rebuild();
    return;
  }
  const int want = s == Start::Files ? M_FILES : s == Start::Transfer ? M_TRANSFER : s == Start::Settings ? M_SETTINGS : -1;
  if (want < 0) return;
  for (size_t i = 0; i < rows_.size(); i++)
    if (rows_[i].kind == R_MENU && rows_[i].value == want) v().sel = static_cast<int>(i);
}

void Ui::save(Saved& out) const {
  out.depth = static_cast<int>(std::min<size_t>(stack_.size(), 8));
  for (int i = 0; i < out.depth; i++) out.stack[i] = stack_[i];
  out.tierAuthors = tierAuthors_;
  out.tierSeries = tierSeries_;
}

void Ui::restore(const Saved& in) {
  if (in.depth <= 0) return;
  stack_.clear();
  for (int i = 0; i < in.depth; i++) stack_.push_back(in.stack[i]);
  tierAuthors_ = in.tierAuthors;
  tierSeries_ = in.tierSeries;
  // the book page needs the list it came from (for Prev / Next)
  if (v().screen == Screen::Book && stack_.size() > 1) {
    const View keep = v();
    stack_.pop_back();
    rebuild();
    listBooks_.clear();
    for (const auto& r : rows_)
      if (r.kind == R_BOOK) listBooks_.push_back(r.book);
    stack_.push_back(keep);
  }
  rebuild();
}

void Ui::openForPreview(int what, int arg) {
  View nv;
  switch (what) {
    case 1: nv.screen = Screen::List; nv.filter = Filter::All; nv.sort = static_cast<Sort>(arg); break;
    case 2: nv.screen = Screen::List; nv.filter = Filter::Want; nv.sort = static_cast<Sort>(arg); break;
    case 3: nv.screen = Screen::LookKinds; break;
    case 4: nv.screen = Screen::Tiers; tierAuthors_ = arg == 1; break;
    case 5: nv.screen = Screen::Stats; nv.scroll = arg; break;
    case 6: {  // a book page: the arg-th rated book of the Read list
      View lv;
      lv.screen = Screen::List;
      lv.filter = Filter::Read;
      lv.sort = Sort::Rating;
      push(lv);
      int n = 0;
      for (const auto& r : rows_)
        if (r.kind == R_BOOK && n++ == arg) {
          nv.screen = Screen::Book;
          nv.book = r.book;
          listBooks_.clear();
          for (const auto& r2 : rows_)
            if (r2.kind == R_BOOK) listBooks_.push_back(r2.book);
          break;
        }
      break;
    }
    case 7: nv.screen = Screen::LookNames; nv.look = static_cast<LookKind>(arg); break;
    case 8: nv.screen = Screen::List; nv.filter = Filter::Read; nv.sort = static_cast<Sort>(arg); break;
    case 10: nv.screen = Screen::Settings; break;
    case 11: nv.screen = Screen::List; nv.filter = Filter::Tbr; break;
    case 12:    // a book's options / a part's stars: the arg-th rated book of the Read list
    case 13: {
      openForPreview(6, arg);
      View m;
      m.screen = Screen::BookMenu;
      m.book = v().book;
      m.sel = 2;
      push(m);
      if (what == 13) {
        View p;
        p.screen = Screen::RatePick;
        p.book = m.book;
        p.part = 1;
        const int cur = lib_.books()[m.book].parts[1];
        p.sel = cur ? 1 + (500 - cur) / 25 : 18;
        push(p);
      }
      return;
    }
    case 9: {
      nv.screen = Screen::Tiers;
      for (const auto& b : lib_.books())
        if (b.series[0] && std::strstr(b.series, "Ice and Fire")) tierSeries_ = b.series;
      break;
    }
    default: return;
  }
  push(nv);
}

// ---------------------------------------------------------------- rows

void Ui::rebuild() {
  rows_.clear();
  owned_.clear();
  switch (v().screen) {
    case Screen::Home: buildHome(); break;
    case Screen::List: buildList(); break;
    case Screen::LookKinds: buildLookKinds(); break;
    case Screen::LookNames: buildLookNames(); break;
    case Screen::Tiers: buildTiers(); break;
    case Screen::TierSeries: buildTierSeries(); break;
    case Screen::Settings: buildSettings(); break;
    case Screen::BookMenu: buildBookMenu(); break;
    case Screen::RatePick: buildRatePick(); break;
    default: break;
  }
  if (!rows_.empty()) {
    int& sel = v().sel;
    sel = std::max(0, std::min(sel, static_cast<int>(rows_.size()) - 1));
    if (!selectable(sel)) {
      for (int i = sel; i < static_cast<int>(rows_.size()); i++)
        if (selectable(i)) { sel = i; break; }
    }
  }
}

void Ui::buildHome() {
  const auto& books = lib_.books();
  int reading = 0, want = 0, read = 0;
  std::vector<int16_t> now;
  for (size_t i = 0; i < books.size(); i++) {
    const Book& b = books[i];
    if (b.status == 'r') { reading++; now.push_back(static_cast<int16_t>(i)); }
    if (b.status == 'w') want++;
    if (b.status == 'f') read++;
  }
  std::sort(now.begin(), now.end(), [&](int16_t a, int16_t b) { return books[a].percent > books[b].percent; });
  if (!now.empty()) {
    rows_.push_back({-1, R_SECTION, 0, "Currently reading", nullptr, 0});
    for (int16_t i : now) rows_.push_back({i, R_BOOK, -1, nullptr, nullptr, 0});
  }
  rows_.push_back({-1, R_SECTION, 0, "Library", nullptr, 0});
  auto menu = [&](const char* label, int count, int target) {
    char buf[16] = "";
    if (count >= 0) std::snprintf(buf, sizeof buf, "%d", count);
    owned_.emplace_back(buf);
    rows_.push_back({-1, R_MENU, 0, label, owned_.back().c_str(), target});
  };
  int tbr = 0;
  for (const Book& b : books) tbr += b.tbr && b.status != 'r' && b.status != 'f' && b.status != 'd';
  menu("TBR", tbr, M_TBR);
  menu("All books", static_cast<int>(books.size()), M_ALL);
  menu("Want to read", want, M_WANT);
  menu("Read", read, M_READ);
  menu("Shelves", -1, M_SHELVES);
  menu("Look up", -1, M_LOOKUP);
  menu("Tier list", -1, M_TIERS);
  menu("Reading stats", -1, M_STATS);
  rows_.push_back({-1, R_SECTION, 0, "Reader", nullptr, 0});
  menu("Files on this card", -1, M_FILES);
  menu("File transfer (Wi-Fi)", -1, M_TRANSFER);
  menu("Inkshelf settings", -1, M_INKSETTINGS);
  menu("Reader settings", -1, M_SETTINGS);
  (void)reading;
}

bool Ui::passes(const Book& b) const {
  const View& w = v();
  switch (w.filter) {
    case Filter::All: return true;
    case Filter::Reading: return b.status == 'r';
    case Filter::Want: return b.status == 'w';
    case Filter::Read: return b.status == 'f';
    case Filter::Dnf: return b.status == 'd';
    case Filter::Unread: return b.status == 'u';
    case Filter::OnCard: return b.onCard();
    case Filter::NotOnCard: return !b.onCard() && !(b.flags & FLAG_NOT_OWNED);
    case Filter::Nonfiction: return b.nonfiction();
    case Filter::Shelf: return w.name && b.onShelf(w.name);
    case Filter::Series: return w.name && std::strcmp(b.series, w.name) == 0;
    case Filter::Author: return w.name && std::strcmp(b.author, w.name) == 0;
    case Filter::Genre: return w.name && std::strcmp(b.genre, w.name) == 0;
    case Filter::Tbr: return b.status == 'r' || (b.tbr && b.status != 'f' && b.status != 'd');
  }
  return false;
}

const char* Ui::listTitle() const {
  const View& w = v();
  switch (w.filter) {
    case Filter::All: return "All books";
    case Filter::Reading: return "Currently reading";
    case Filter::Want: return "Want to read";
    case Filter::Read: return "Read";
    case Filter::Dnf: return "Did not finish";
    case Filter::Unread: return "Not started";
    case Filter::OnCard: return "On this reader";
    case Filter::NotOnCard: return "Only on the PC";
    case Filter::Nonfiction: return "Nonfiction";
    case Filter::Tbr: return "TBR";
    default: return w.name ? w.name : "";
  }
}

// TBR: what you're reading now, then your to-be-read list in your order.
// Just the books, no headings by date.
void Ui::buildTbr() {
  const auto& books = lib_.books();
  std::vector<int16_t> now, next;
  for (size_t i = 0; i < books.size(); i++) {
    const Book& b = books[i];
    if (b.status == 'r') now.push_back(static_cast<int16_t>(i));
    else if (b.tbr && b.status != 'f' && b.status != 'd') next.push_back(static_cast<int16_t>(i));
  }
  std::stable_sort(now.begin(), now.end(), [&](int16_t a, int16_t b) {
    if (books[a].tbr && books[b].tbr && books[a].tbr != books[b].tbr) return books[a].tbr < books[b].tbr;
    return books[a].percent > books[b].percent;
  });
  std::stable_sort(next.begin(), next.end(), [&](int16_t a, int16_t b) { return books[a].tbr < books[b].tbr; });
  if (!now.empty()) {
    rows_.push_back({-1, R_SECTION, 0, "Reading now", nullptr, 0});
    for (int16_t i : now) rows_.push_back({i, R_BOOK, -1, nullptr, nullptr, 0});
  }
  rows_.push_back({-1, R_SECTION, 0, "To be read", nullptr, 0});
  for (int16_t i : next) rows_.push_back({i, R_BOOK, -1, nullptr, nullptr, 0});
  if (next.empty()) rows_.push_back({-1, R_NOTE, 0, "Nothing on your TBR on this reader.", "Add books in Inkshelf on your PC, send them here, then sync.", 0});
}

// The author of a series is the author of its earliest book in the library.
const Book* Ui::seriesFirst(const char* series) {
  if (seriesFirst_.empty()) {
    for (const Book& b : lib_.books()) {
      if (!b.series[0]) continue;
      const float idx = b.index > 0 ? b.index : 9999.f;
      auto it = seriesFirst_.find(b.series);
      if (it == seriesFirst_.end() || idx < (it->second->index > 0 ? it->second->index : 9999.f)) seriesFirst_[b.series] = &b;
    }
    if (seriesFirst_.empty()) seriesFirst_[""] = nullptr;  // built (no series)
  }
  auto it = seriesFirst_.find(series);
  return it == seriesFirst_.end() ? nullptr : it->second;
}
const char* Ui::seriesAuthor(const char* series) {
  const Book* b = seriesFirst(series);
  return !b ? "" : b->authorSort[0] ? b->authorSort : b->author;
}
const char* Ui::seriesAuthorName(const char* series) {
  const Book* b = seriesFirst(series);
  return b ? b->author : "";
}

const char* Ui::partName(int part) {
  static const char* names[5] = {"Emotional impact", "Characters", "Plot", "Dialogue / prose", "Worldbuilding / magic"};
  return names[part < 0 || part > 4 ? 0 : part];
}

// A book's options: read it, and your rating, part by part.
void Ui::buildBookMenu() {
  const Book& b = lib_.books()[v().book];
  if (b.onCard()) rows_.push_back({-1, R_MENU, 0, "Read", nullptr, M_READBOOK});
  rows_.push_back({-1, R_SECTION, 0, "Your rating", nullptr, 0});
  if (b.nonfiction()) {
    rows_.push_back({-1, R_NOTE, 0, "Nonfiction isn't rated.", nullptr, 0});
    return;
  }
  for (int k = 0; k < 5; k++) rows_.push_back({static_cast<int16_t>(v().book), R_RATE, static_cast<int16_t>(k), partName(k), nullptr, b.parts[k]});
  if (b.score) {
    char sc[12];
    scoreText(b.score, sc, sizeof sc);
    owned_.push_back(std::string(sc) + "  ·  tier " + lib_.tiers()[lib_.tierFor(b.score)].name);
    rows_.push_back({-1, R_NOTE, 0, "Overall (the average of the parts you rated)", owned_.back().c_str(), 0});
    rows_.push_back({-1, R_MENU, 0, "Clear rating", nullptr, M_CLEARRATING});
  } else {
    rows_.push_back({-1, R_NOTE, 0, "Rate any parts that apply; skip the rest.", "Not rated yet", 0});
  }
  rows_.push_back({-1, R_NOTE, 0, "Inkshelf on your PC gets it at the next sync.", nullptr, 0});
}

// Stars for one part, in quarter steps, or leave the part out.
void Ui::buildRatePick() {
  rows_.push_back({-1, R_SECTION, 0, "How many stars?", nullptr, 0});
  for (int s = 500; s >= 100; s -= 25) rows_.push_back({-1, R_PICK, 0, nullptr, nullptr, s});
  rows_.push_back({-1, R_PICK, 0, "Leave this part out", nullptr, 0});
}

void Ui::buildList() {
  if (v().filter == Filter::Tbr) {
    buildTbr();
    return;
  }
  const auto& books = lib_.books();
  const Sort sort = v().sort;
  std::vector<int16_t> idx;
  for (size_t i = 0; i < books.size(); i++)
    if (passes(books[i])) idx.push_back(static_cast<int16_t>(i));

  // Series order: by author (last name) first, then that author's series
  // together (each in order), then the author's books not in a series.
  auto authorKey = [&](const Book& b) -> const char* {
    if (b.series[0]) return seriesAuthor(b.series);
    return b.authorSort[0] ? b.authorSort : b.author;
  };
  auto bySeries = [&](const Book& a, const Book& b) {
    int c = compareNoCase(authorKey(a), authorKey(b));
    if (c) return c < 0;
    const bool sa = a.series[0], sb = b.series[0];
    if (sa != sb) return sa;  // the author's series first, then their other books
    if (sa) {
      c = compareTitles(a.series, b.series);
      if (c) return c < 0;
      if (a.index != b.index) return a.index < b.index;
    }
    return compareTitles(a.title, b.title) < 0;
  };
  auto byAuthor = [&](const Book& a, const Book& b) {
    int c = compareNoCase(a.authorSort, b.authorSort);
    if (c) return c < 0;
    c = compareNoCase(a.author, b.author);
    if (c) return c < 0;
    return bySeries(a, b);
  };
  std::stable_sort(idx.begin(), idx.end(), [&](int16_t ia, int16_t ib) {
    const Book& a = books[ia];
    const Book& b = books[ib];
    switch (sort) {
      case Sort::Series: return bySeries(a, b);
      case Sort::Author: return byAuthor(a, b);
      case Sort::Title: return compareTitles(a.title, b.title) < 0;
      case Sort::Rating:
        if (a.score != b.score) return a.score > b.score;
        return bySeries(a, b);
      case Sort::DateRead: {
        const int c = std::strcmp(a.dateRead, b.dateRead);
        if (c) return c > 0;
        return compareTitles(a.title, b.title) < 0;
      }
      default: return false;
    }
  });

  rows_.push_back({-1, R_SORT, 0, nullptr, nullptr, 0});
  // In one series' list the heading would only repeat the screen title.
  const bool headings = v().filter != Filter::Series;
  std::string last = "\x01";
  for (int16_t i : idx) {
    const Book& b = books[i];
    std::string head;
    const char* sub = nullptr;
    switch (sort) {
      case Sort::Series:
        if (b.series[0]) {
          head = b.series;
          sub = b.author;
        } else {
          head = std::string("Other books by ") + (b.author[0] ? b.author : "unknown author");
        }
        break;
      case Sort::Author: head = b.author[0] ? b.author : "Unknown author"; break;
      case Sort::Title: {
        const char* t = b.title;
        if (strncasecmp(t, "the ", 4) == 0) t += 4;
        else if (strncasecmp(t, "an ", 3) == 0) t += 3;
        else if (strncasecmp(t, "a ", 2) == 0) t += 2;
        while (*t && !std::isalnum(static_cast<unsigned char>(*t)) && static_cast<unsigned char>(*t) < 0x80) t++;
        char c = static_cast<char>(std::toupper(static_cast<unsigned char>(*t)));
        head = (c >= 'A' && c <= 'Z') ? std::string(1, c) : std::string("#");
        break;
      }
      case Sort::Rating:
        if (b.score && !b.nonfiction()) {
          const int t = lib_.tierFor(b.score);
          head = std::string(lib_.tiers()[t].name) + " tier  \xC2\xB7  " + tierRange(t);
        } else {
          head = b.nonfiction() ? "Nonfiction (not rated)" : "Not rated";
        }
        break;
      case Sort::DateRead: head = b.dateRead[0] ? std::string(b.dateRead, 4) : "No date"; break;
      default: break;
    }
    if (headings && head != last) {
      owned_.push_back(head);
      rows_.push_back({-1, R_HEAD, -1, owned_.back().c_str(), sub, 0});
      last = head;
    }
    int16_t tier = -1;
    if (b.score && !b.nonfiction()) tier = static_cast<int16_t>(lib_.tierFor(b.score));
    rows_.push_back({i, R_BOOK, tier, nullptr, nullptr, 0});
  }
  if (idx.empty()) rows_.push_back({-1, R_SECTION, 0, "No books here", nullptr, 0});
}

void Ui::buildLookKinds() {
  rows_.push_back({-1, R_NAME, 0, "Shelves", "Reading, want to read, your own shelves", 0});
  rows_.push_back({-1, R_NAME, 1, "Series", "Every series, with the books in order", 0});
  rows_.push_back({-1, R_NAME, 2, "Authors", "Everyone you have books by", 0});
  rows_.push_back({-1, R_NAME, 3, "Genres", "Fantasy, science fiction...", 0});
}

void Ui::buildLookNames() {
  const auto& books = lib_.books();
  auto count = [&](Filter f, const char* name) {
    View probe = v();
    probe.filter = f;
    probe.name = name;
    stack_.push_back(probe);
    int n = 0;
    for (const auto& b : books) n += passes(b);
    stack_.pop_back();
    return n;
  };
  auto add = [&](const char* label, Filter f, const char* name, int n) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%d", n);
    owned_.emplace_back(buf);
    rows_.push_back({-1, R_NAME, static_cast<int16_t>(f), label, owned_.back().c_str(), 0});
    rows_.back().value = n;
    (void)name;  // the label is the name the filter matches (it points into the library text)
  };
  // R_NAME rows here keep: tier = Filter, sub = count text, text = label; the
  // filter value comes from text (for Shelf/Series/Author/Genre).
  if (v().look == LookKind::Shelves) {
    const struct {
      const char* label;
      Filter f;
    } fixed[] = {{"Currently reading", Filter::Reading}, {"Want to read", Filter::Want}, {"Read", Filter::Read},
                 {"Did not finish", Filter::Dnf}, {"Not started", Filter::Unread}, {"Nonfiction", Filter::Nonfiction}};
    for (const auto& x : fixed) {
      const int n = count(x.f, nullptr);
      if (n) add(x.label, x.f, nullptr, n);
    }
    for (const char* s : lib_.shelves()) {
      if (strcasecmp(s, "Did not finish") == 0) continue;
      const int n = count(Filter::Shelf, s);
      if (n) add(s, Filter::Shelf, s, n);
    }
    return;
  }
  std::map<std::string, std::pair<const char*, int>> names;  // sort key -> (name in buffer, count)
  for (const auto& b : books) {
    const char* name = v().look == LookKind::Series ? b.series : v().look == LookKind::Authors ? b.author : b.genre;
    if (!name[0]) continue;
    std::string key;
    const char* k = v().look == LookKind::Authors ? b.authorSort : name;
    if (v().look != LookKind::Authors) {
      if (strncasecmp(k, "the ", 4) == 0) k += 4;
    }
    if (v().look == LookKind::Series) {  // series by their author's last name, then name
      for (const char* p = seriesAuthor(name); *p; p++) key += static_cast<char>(std::tolower(static_cast<unsigned char>(*p)));
      key += '\x02';
    }
    for (const char* p = k; *p; p++) key += static_cast<char>(std::tolower(static_cast<unsigned char>(*p)));
    key += '\x01';
    key += name;
    auto& e = names[key];
    e.first = name;
    e.second++;
  }
  const Filter f = v().look == LookKind::Series ? Filter::Series : v().look == LookKind::Authors ? Filter::Author : Filter::Genre;
  const char* lastAuthor = nullptr;
  for (const auto& kv : names) {
    if (v().look == LookKind::Series) {  // a heading for each author
      const char* a = seriesAuthorName(kv.second.first);
      if (!lastAuthor || compareNoCase(a, lastAuthor) != 0) {
        rows_.push_back({-1, R_SECTION, 0, a[0] ? a : "Unknown author", nullptr, 0});
        lastAuthor = a;
      }
    }
    add(kv.second.first, f, kv.second.first, kv.second.second);
  }
}

void Ui::buildTiers() {
  const auto& books = lib_.books();
  rows_.push_back({-1, R_TOGGLE, 0, nullptr, nullptr, 0});
  rows_.push_back({-1, R_TOGGLE, 1, nullptr, nullptr, 1});
  const char* series = tierSeries_;
  std::vector<int16_t> rated, unrated, notRead;
  for (size_t i = 0; i < books.size(); i++) {
    const Book& b = books[i];
    if (b.nonfiction()) continue;
    if (series ? std::strcmp(b.series, series) != 0 : (b.flags & FLAG_NOT_OWNED) != 0) continue;
    if (b.status != 'f') {
      if (series) notRead.push_back(static_cast<int16_t>(i));
      continue;
    }
    (b.score ? rated : unrated).push_back(static_cast<int16_t>(i));
  }
  std::stable_sort(rated.begin(), rated.end(), [&](int16_t a, int16_t b) {
    if (books[a].score != books[b].score) return books[a].score > books[b].score;
    return compareTitles(books[a].title, books[b].title) < 0;
  });
  auto inOrder = [&](int16_t a, int16_t b) {
    if (books[a].index != books[b].index) return books[a].index < books[b].index;
    return compareTitles(books[a].title, books[b].title) < 0;
  };
  std::sort(unrated.begin(), unrated.end(), inOrder);
  std::sort(notRead.begin(), notRead.end(), inOrder);

  struct Auth {
    const char* name;
    int sum = 0, n = 0;
  };
  std::vector<Auth> authors;
  if (tierAuthors_) {
    for (int16_t i : rated) {
      const Book& b = books[i];
      auto it = std::find_if(authors.begin(), authors.end(), [&](const Auth& a) { return std::strcmp(a.name, b.author) == 0; });
      if (it == authors.end()) {
        authors.push_back({b.author});
        it = authors.end() - 1;
      }
      it->sum += b.score;
      it->n++;
    }
    std::sort(authors.begin(), authors.end(), [](const Auth& a, const Auth& b) {
      const int aa = a.sum / a.n, bb = b.sum / b.n;
      if (aa != bb) return aa > bb;
      if (a.n != b.n) return a.n > b.n;
      return compareNoCase(a.name, b.name) < 0;
    });
  }
  const auto& tiers = lib_.tiers();
  for (size_t t = 0; t < tiers.size(); t++) {
    int n = 0;
    if (tierAuthors_) {
      for (const auto& a : authors) n += lib_.tierFor(static_cast<uint16_t>(a.sum / a.n)) == static_cast<int>(t);
    } else {
      for (int16_t i : rated) n += lib_.tierFor(books[i].score) == static_cast<int>(t);
    }
    char buf[24];
    std::snprintf(buf, sizeof buf, "%d", n);
    owned_.emplace_back(buf);
    rows_.push_back({-1, R_TIERHEAD, static_cast<int16_t>(t), tiers[t].name, owned_.back().c_str(), n});
    if (tierAuthors_) {
      for (const auto& a : authors) {
        const int avg = a.sum / a.n;
        if (lib_.tierFor(static_cast<uint16_t>(avg)) != static_cast<int>(t)) continue;
        char sub[32];
        std::snprintf(sub, sizeof sub, a.n == 1 ? "%d book rated" : "%d books rated", a.n);
        owned_.emplace_back(sub);
        rows_.push_back({-1, R_AUTHOR, static_cast<int16_t>(t), a.name, owned_.back().c_str(), avg});
      }
    } else {
      for (int16_t i : rated)
        if (lib_.tierFor(books[i].score) == static_cast<int>(t)) rows_.push_back({i, R_BOOK, static_cast<int16_t>(t), nullptr, nullptr, 0});
    }
  }
  if (!tierAuthors_ && series) {
    if (!unrated.empty()) {
      rows_.push_back({-1, R_SECTION, 0, "Read, not rated yet", nullptr, 0});
      for (int16_t i : unrated) rows_.push_back({i, R_BOOK, -1, nullptr, nullptr, 0});
    }
    if (!notRead.empty()) {
      rows_.push_back({-1, R_SECTION, 0, "Not read yet", nullptr, 0});
      for (int16_t i : notRead) rows_.push_back({i, R_BOOK, -1, nullptr, nullptr, 0});
    }
  }
}

void Ui::buildTierSeries() {
  const auto& books = lib_.books();
  rows_.push_back({-1, R_NAME, -1, "All series", "every book you've rated", 0});
  std::map<std::string, std::pair<const char*, int>> names;
  for (const auto& b : books) {
    if (!b.series[0] || b.nonfiction() || b.status != 'f') continue;
    const char* k = b.series;
    if (strncasecmp(k, "the ", 4) == 0) k += 4;
    std::string key;
    for (const char* p = k; *p; p++) key += static_cast<char>(std::tolower(static_cast<unsigned char>(*p)));
    auto& e = names[key];
    e.first = b.series;
    e.second++;
  }
  for (const auto& kv : names) {
    char buf[24];
    std::snprintf(buf, sizeof buf, "%d read", kv.second.second);
    owned_.emplace_back(buf);
    rows_.push_back({-1, R_NAME, -1, kv.second.first, owned_.back().c_str(), kv.second.second});
  }
}

void Ui::buildSettings() {
  rows_.push_back({-1, R_SECTION, 0, "Book lists", nullptr, 0});
  rows_.push_back({-1, R_PREF, 0, "Book covers", nullptr, 0});
  if (!covers_ || covers_->coverWidth() == 0)
    rows_.push_back({-1, R_NOTE, 0, "No covers on this card yet.", "Inkshelf on your PC adds them the next time it syncs.", 0});
  rows_.push_back({-1, R_SECTION, 0, "Start screen", nullptr, 0});
  rows_.push_back({-1, R_PREF, 1, "Open on TBR when unlocked", nullptr, 0});
  rows_.push_back({-1, R_NOTE, 0, "Off opens the Inkshelf home menu instead.", nullptr, 0});
  rows_.push_back({-1, R_SECTION, 0, "Fonts", nullptr, 0});
  rows_.push_back({-1, R_NOTE, 0, "Font for book text", "Reader settings \xE2\x80\xBA Reader \xE2\x80\xBA Font Family", 0});
  rows_.push_back({-1, R_NOTE, 0, "Font for menus and these screens", "Reader settings \xE2\x80\xBA Display \xE2\x80\xBA UI Font", 0});
  rows_.push_back({-1, R_NOTE, 0, "More fonts", "Inkshelf on your PC \xE2\x80\xBA Settings \xE2\x80\xBA Reader fonts", 0});
  auto owned = [&](const char* t) {
    owned_.emplace_back(t);
    return owned_.back().c_str();
  };
  rows_.push_back({-1, R_MENU, 0, "Reader settings", owned(""), M_SETTINGS});
}

bool Ui::selectable(int i) const {
  if (i < 0 || i >= static_cast<int>(rows_.size())) return false;
  const uint8_t k = rows_[i].kind;
  return k != R_HEAD && k != R_SECTION && k != R_TIERHEAD && k != R_NOTE;
}

void Ui::moveSel(int dir, bool page) {
  if (rows_.empty()) return;
  int& sel = v().sel;
  const int n = static_cast<int>(rows_.size());
  int steps = page ? std::max(1, lastPageRows_ - 1) : 1;
  int i = sel;
  while (steps-- > 0) {
    int j = i + dir;
    while (j >= 0 && j < n && !selectable(j)) j += dir;
    if (j < 0 || j >= n) {
      if (!page) {  // wrap around
        j = dir > 0 ? 0 : n - 1;
        while (j >= 0 && j < n && !selectable(j)) j += dir;
        if (j < 0 || j >= n) return;
        if (j == i) return;
        i = j;
        // a wrap moves the view a long way
        bigChange_ = true;
      }
      break;
    }
    i = j;
  }
  sel = i;
}

// ---------------------------------------------------------------- input

Action Ui::key(Key k) {
  actionPath_ = "";
  View& w = v();
  if (k == Key::Home) {
    startAt(prefs_.startTbr ? Start::Tbr : Start::Top);
    bigChange_ = true;
    return Action::None;
  }
  if (k == Key::Back) {
    pop();
    return Action::None;
  }
  if (w.screen == Screen::Stats) {
    if (k == Key::Next || k == Key::PageNext) w.scroll++;
    if ((k == Key::Prev || k == Key::PagePrev) && w.scroll > 0) w.scroll--;
    return Action::None;
  }
  if (w.screen == Screen::Book) {
    auto it = std::find(listBooks_.begin(), listBooks_.end(), static_cast<int16_t>(w.book));
    if ((k == Key::Next || k == Key::PageNext) && it != listBooks_.end() && it + 1 != listBooks_.end()) {
      w.book = *(it + 1);
      bigChange_ = true;
    }
    if ((k == Key::Prev || k == Key::PagePrev) && it != listBooks_.end() && it != listBooks_.begin()) {
      w.book = *(it - 1);
      bigChange_ = true;
    }
    if (k == Key::Confirm && w.book >= 0) {  // options: read it, rate it
      View nv;
      nv.screen = Screen::BookMenu;
      nv.book = w.book;
      push(nv);
    }
    return Action::None;
  }
  switch (k) {
    case Key::Prev: moveSel(-1, false); break;
    case Key::Next: moveSel(1, false); break;
    case Key::PagePrev: moveSel(-1, true); break;
    case Key::PageNext: moveSel(1, true); break;
    case Key::Confirm: return activate();
    default: break;
  }
  return Action::None;
}

Action Ui::activate() {
  if (rows_.empty()) return Action::None;
  const Row r = rows_[v().sel];
  const Screen screen = v().screen;
  View nv;
  switch (r.kind) {
    case R_BOOK: {
      const Book& b = lib_.books()[r.book];
      const bool tbrNow = screen == Screen::List && v().filter == Filter::Tbr && b.status == 'r';
      if ((screen == Screen::Home || tbrNow) && b.onCard()) {  // currently reading: straight into the book
        actionPath_ = b.path;
        return Action::OpenBook;
      }
      listBooks_.clear();
      for (const auto& x : rows_)
        if (x.kind == R_BOOK) listBooks_.push_back(x.book);
      nv.screen = Screen::Book;
      nv.book = r.book;
      push(nv);
      return Action::None;
    }
    case R_MENU:
      switch (r.value) {
        case M_ALL: nv.screen = Screen::List; nv.filter = Filter::All; break;
        case M_TBR: nv.screen = Screen::List; nv.filter = Filter::Tbr; break;
        case M_WANT: nv.screen = Screen::List; nv.filter = Filter::Want; break;
        case M_READ: nv.screen = Screen::List; nv.filter = Filter::Read; nv.sort = Sort::DateRead; break;
        case M_READING: nv.screen = Screen::List; nv.filter = Filter::Reading; break;
        case M_SHELVES: nv.screen = Screen::LookNames; nv.look = LookKind::Shelves; break;
        case M_LOOKUP: nv.screen = Screen::LookKinds; break;
        case M_TIERS: nv.screen = Screen::Tiers; break;
        case M_STATS: nv.screen = Screen::Stats; break;
        case M_INKSETTINGS: nv.screen = Screen::Settings; break;
        case M_FILES: return Action::Files;
        case M_TRANSFER: return Action::Transfer;
        case M_SETTINGS: return Action::Settings;
        case M_READBOOK: {
          const Book& b = lib_.books()[v().book];
          actionPath_ = b.path;
          pop();  // come back to the book's page
          return Action::OpenBook;
        }
        case M_CLEARRATING: {
          const uint16_t none[5] = {0, 0, 0, 0, 0};
          lib_.setRating(static_cast<size_t>(v().book), none);
          rated_ = v().book;
          rebuild();
          return Action::None;
        }
        default: return Action::None;
      }
      push(nv);
      return Action::None;
    case R_SORT: {
      View& w = v();
      int s = static_cast<int>(w.sort);
      do {
        s = (s + 1) % static_cast<int>(Sort::Count);
      } while (static_cast<Sort>(s) == Sort::DateRead && w.filter != Filter::Read);
      w.sort = static_cast<Sort>(s);
      w.sel = 0;
      w.top = 0;
      bigChange_ = true;
      rebuild();
      return Action::None;
    }
    case R_NAME:
      if (screen == Screen::LookKinds) {
        nv.screen = Screen::LookNames;
        nv.look = static_cast<LookKind>(r.tier);
        push(nv);
      } else if (screen == Screen::TierSeries) {
        tierSeries_ = r.tier == -1 && v().sel == 0 ? nullptr : r.text;
        pop();
        v().sel = 1;
        rebuild();
      } else {
        nv.screen = Screen::List;
        nv.filter = static_cast<Filter>(r.tier);
        nv.name = r.text;
        if (nv.filter == Filter::Author) nv.sort = Sort::Series;
        push(nv);
      }
      return Action::None;
    case R_RATE: {  // pick a part's stars
      const int cur = lib_.books()[v().book].parts[r.tier];
      nv.screen = Screen::RatePick;
      nv.book = v().book;
      nv.part = r.tier;
      nv.sel = cur ? 1 + (500 - cur) / 25 : 18;  // the row with the current value
      push(nv);
      return Action::None;
    }
    case R_PICK: {
      const Book& b = lib_.books()[v().book];
      uint16_t parts[5];
      for (int k = 0; k < 5; k++) parts[k] = b.parts[k];
      parts[v().part] = static_cast<uint16_t>(r.value);
      lib_.setRating(static_cast<size_t>(v().book), parts);
      rated_ = v().book;
      pop();
      return Action::None;
    }
    case R_TOGGLE:
      if (r.value == 0) {
        tierAuthors_ = !tierAuthors_;
        bigChange_ = true;
        rebuild();
      } else {
        nv.screen = Screen::TierSeries;
        push(nv);
      }
      return Action::None;
    case R_PREF:
      if (r.tier == 0) prefs_.covers = !prefs_.covers;
      if (r.tier == 1) prefs_.startTbr = !prefs_.startTbr;
      prefsChanged_ = true;
      bigChange_ = true;
      return Action::None;
    case R_AUTHOR:
      nv.screen = Screen::List;
      nv.filter = Filter::Author;
      nv.name = r.text;
      nv.sort = Sort::Rating;
      push(nv);
      return Action::None;
    default: return Action::None;
  }
}

Hints Ui::hints() const {
  const bool home = stack_.size() == 1;
  const View& w = v();
  if (w.screen == Screen::Book) {
    const bool can = w.book >= 0 && lib_.books()[w.book].onCard();
    (void)can;
    return {"Back", "Options", "Prev", "Next"};
  }
  if (w.screen == Screen::Stats) return {"Back", "", "Up", "Down"};
  const char* confirm = "Open";
  if (!rows_.empty()) {
    const Row& r = rows_[w.sel];
    if (r.kind == R_SORT) confirm = "Sort";
    else if (r.kind == R_TOGGLE && r.value == 0) confirm = "Switch";
    else if (r.kind == R_TOGGLE) confirm = "Pick";
    else if (r.kind == R_BOOK && (w.screen == Screen::Home || (w.screen == Screen::List && w.filter == Filter::Tbr &&
                                                                lib_.books()[r.book].status == 'r')))
      confirm = lib_.books()[r.book].onCard() ? "Read" : "Details";
    else if (r.kind == R_BOOK) confirm = "Details";
    else if (r.kind == R_RATE) confirm = "Change";
    else if (r.kind == R_PICK) confirm = "Choose";
    else if (r.kind == R_MENU && r.value == M_READBOOK) confirm = "Read";
    else if (r.kind == R_MENU && r.value == M_CLEARRATING) confirm = "Clear";
    else if (r.kind == R_NAME && w.screen == Screen::TierSeries) confirm = "Choose";
    else if (r.kind == R_PREF) confirm = "Switch";
  }
  return {home ? "" : "Back", confirm, "Up", "Down"};
}

// ---------------------------------------------------------------- drawing helpers

std::string Ui::fit(Canvas& c, Font f, const char* text, int maxW) const {
  if (c.textWidth(f, text) <= maxW) return text;
  std::string s;
  const int dots = c.textWidth(f, "...");
  for (const char* p = text; *p;) {
    const size_t n = u8len(p);
    std::string next = s;
    next.append(p, n);
    if (c.textWidth(f, next.c_str()) + dots > maxW) break;
    s = next;
    p += n;
  }
  while (!s.empty() && s.back() == ' ') s.pop_back();
  return s + "...";
}

void Ui::scoreText(uint16_t score, char* out, size_t n) const {
  // 4.75 -> "4.75", 4.5 -> "4.5", 4 -> "4"
  const int whole = score / 100, frac = score % 100;
  if (frac == 0) std::snprintf(out, n, "%d", whole);
  else if (frac % 10 == 0) std::snprintf(out, n, "%d.%d", whole, frac / 10);
  else std::snprintf(out, n, "%d.%02d", whole, frac);
}

std::string Ui::tierRange(int i) const {
  const auto& t = lib_.tiers();
  char a[12], b[12];
  if (i == 0) {
    if (t.size() == 1) return "all";
    scoreText(t[0].min, a, sizeof a);
    return std::string(a) + "\xE2\x80\x93" + "5";
  }
  if (t[i].min >= t[i - 1].min) return "empty";
  scoreText(static_cast<uint16_t>(t[i - 1].min - 1), b, sizeof b);
  if (i == static_cast<int>(t.size()) - 1 && t[i].min <= 100) {
    scoreText(t[i - 1].min, a, sizeof a);
    return std::string("under ") + a;
  }
  scoreText(t[i].min, a, sizeof a);
  return std::string(a) + "\xE2\x80\x93" + b;
}

void Ui::drawStar(Canvas& c, int cx, int cy, int r, bool filled) {
  int xs[10], ys[10];
  for (int i = 0; i < 10; i++) {
    const double ang = -M_PI / 2 + i * M_PI / 5;
    const double rr = (i % 2) ? r * 0.45 : r;
    xs[i] = cx + static_cast<int>(std::lround(std::cos(ang) * rr));
    ys[i] = cy + static_cast<int>(std::lround(std::sin(ang) * rr));
  }
  if (filled) {
    c.polygon(xs, ys, 10, true);
  } else {
    for (int i = 0; i < 10; i++) c.line(xs[i], ys[i], xs[(i + 1) % 10], ys[(i + 1) % 10], 1, true);
  }
}

// Draws "★ 4.6" right-aligned at rightX; y is the text top.
void Ui::drawScore(Canvas& c, int rightX, int y, uint16_t score) {
  char buf[12];
  scoreText(score, buf, sizeof buf);
  const int w = c.textWidth(Font::BodyBold, buf);
  c.text(Font::BodyBold, rightX - w, y, buf);
  const int lh = c.lineHeight(Font::BodyBold);
  drawStar(c, rightX - w - 12, y + lh / 2, 8, true);
}

int Ui::chipWidth(Canvas& c, const char* text) const { return c.textWidth(Font::Small, text) + 14; }

void Ui::drawChip(Canvas& c, int x, int y, const char* text, bool dark) {
  const int w = chipWidth(c, text);
  const int h = c.lineHeight(Font::Small) + 4;
  if (dark) {
    c.roundFill(x, y, w, h, h / 2, Shade::Black);
    c.text(Font::Small, x + 7, y + 2, text, false);
  } else {
    c.roundRect(x, y, w, h, h / 2, 1);
    c.text(Font::Small, x + 7, y + 2, text, true);
  }
}

int Ui::drawHeader(Canvas& c, const char* title, const char* right) {
  const int W = c.width();
  const int th = c.lineHeight(Font::TitleBold);
  const int y = 10;
  int x = M;
  backX_ = -1;
  if (stack_.size() == 1) {
    drawIcon(c, x, y + 1, th - 2);  // the Inkshelf mark
    x += th + 8;
  } else if (touch_) {
    // back arrow to tap
    const int cy = y + th / 2;
    c.line(x + 12, cy - 10, x + 2, cy, 3);
    c.line(x + 2, cy, x + 12, cy + 10, 3);
    backX_ = 0;
    backY_ = 0;
    backW_ = x + 30;
    backH_ = y + th + 8;
    x += 26;
  }
  int rw = right && right[0] ? c.textWidth(Font::Small, right) : 0;
  const std::string t = fit(c, Font::TitleBold, title, W - x - M - rw - 12);
  c.text(Font::TitleBold, x, y, t.c_str());
  if (rw) c.text(Font::Small, W - M - rw, y + (th - c.lineHeight(Font::Small)) / 2 + 2, right);
  const int bottom = y + th + 8;
  c.fill(0, bottom, W, 3, Shade::Black);
  return bottom + 3;
}

// ---------------------------------------------------------------- rows

int Ui::rowHeight(const Row& r) const {
  Canvas& c = *measure_;
  const int body = c.lineHeight(Font::Body), small = c.lineHeight(Font::Small);
  switch (r.kind) {
    case R_BOOK: {
      const bool bar = v().screen == Screen::Home || (v().screen == Screen::List && v().filter == Filter::Tbr &&
                                                      lib_.books()[r.book].status == 'r');
      const int text = body + small + (bar ? 28 : 20);
      return coversOn() ? std::max(text, covers_->coverHeight() + 14) : text;
    }
    case R_PREF: return body + 24;
    case R_RATE: return body + 24;
    case R_PICK: return body + 18;
    case R_NOTE: return small + body + 12;
    case R_HEAD: return body + (r.sub ? small : 0) + 16;
    case R_SECTION: return small + 18;
    case R_MENU: return body + 24;
    case R_SORT: return small + 26;
    case R_NAME: return body + (r.sub && v().screen != Screen::LookNames ? small : 0) + 22;
    case R_TIERHEAD: return c.lineHeight(Font::TitleBold) + 18;
    case R_TOGGLE: return body + 22;
    case R_AUTHOR: return body + small + 20;
  }
  return body + 20;
}

void Ui::ensureVisible(int listTop, int listBottom) {
  View& w = v();
  const int n = static_cast<int>(rows_.size());
  if (n == 0) return;
  w.top = std::max(0, std::min(w.top, n - 1));
  if (w.sel < w.top) w.top = w.sel;
  // pull a heading right above the selection into view too
  if (w.sel == w.top && w.top > 0 && !selectable(w.top - 1)) w.top--;
  for (;;) {
    int y = listTop;
    int last = w.top;
    for (int i = w.top; i < n; i++) {
      const int h = rowHeight(rows_[i]);
      if (y + h > listBottom) break;
      y += h;
      last = i;
    }
    if (w.sel <= last || w.top >= w.sel) break;
    w.top++;
  }
}

void Ui::drawRows(Canvas& c, int y0) {
  const int bottom = c.height() - c.bottomReserved() - 4;
  ensureVisible(y0 + 4, bottom);
  View& w = v();
  int y = y0 + 4;
  int shown = 0;
  const int n = static_cast<int>(rows_.size());
  int i = w.top;
  hits_.clear();
  for (; i < n; i++) {
    const int h = rowHeight(rows_[i]);
    if (y + h > bottom) break;
    drawRow(c, rows_[i], y, h, i == w.sel);
    hits_.push_back({i, y, h});
    y += h;
    shown++;
  }
  lastPageRows_ = std::max(1, shown);
  // scroll bar when the list doesn't fit
  if (w.top > 0 || i < n) {
    const int trackTop = y0 + 6, trackH = bottom - trackTop;
    const int thumbH = std::max(24, trackH * shown / n);
    const int thumbY = trackTop + (trackH - thumbH) * w.top / std::max(1, n - shown);
    c.fill(c.width() - 5, trackTop, 1, trackH, Shade::Dark);
    c.fill(c.width() - 7, thumbY, 5, thumbH, Shade::Black);
  }
}

void Ui::drawRow(Canvas& c, const Row& r, int y, int h, bool selected) {
  const int W = c.width();
  const int body = c.lineHeight(Font::Body), small = c.lineHeight(Font::Small);
  if (selected) {
    c.roundRect(M - 8, y + 2, W - 2 * M + 8, h - 4, 8, 2);
    c.fill(M - 8, y + 10, 5, h - 20, Shade::Black);
  }
  switch (r.kind) {
    case R_BOOK: {
      const Book& b = lib_.books()[r.book];
      const bool inSeriesList = v().screen == Screen::List && v().sort == Sort::Series &&
                                v().filter != Filter::Author && v().filter != Filter::Tbr;
      drawBookRow(c, b, y, h, selected, !inSeriesList, r.tier);
      break;
    }
    case R_HEAD: {
      std::string t = fit(c, Font::BodyBold, r.text, W - 2 * M);
      c.text(Font::BodyBold, M, y + 10, t.c_str());
      int ly = y + 10 + body;
      if (r.sub) {
        std::string s = fit(c, Font::Small, r.sub, W - 2 * M);
        c.text(Font::Small, M, ly - 2, s.c_str());
        ly += small;
      }
      c.fill(M, y + h - 3, W - 2 * M, 1, Shade::Black);
      break;
    }
    case R_SECTION: {
      std::string up;
      for (const char* p = r.text; *p; p++) up += static_cast<char>(std::toupper(static_cast<unsigned char>(*p)));
      c.text(Font::Small, M, y + 12, up.c_str());
      const int tw = c.textWidth(Font::Small, up.c_str());
      c.fill(M + tw + 10, y + 12 + small / 2, W - 2 * M - tw - 10, 1, Shade::Dark);
      break;
    }
    case R_MENU: {
      c.text(Font::BodyBold, M + 6, y + (h - body) / 2, r.text);
      int rx = W - M - 4;
      // chevron
      const int cy = y + h / 2;
      c.line(rx - 7, cy - 7, rx, cy, 2);
      c.line(rx, cy, rx - 7, cy + 7, 2);
      rx -= 20;
      if (r.sub && r.sub[0]) {
        const int tw = c.textWidth(Font::Body, r.sub);
        c.text(Font::Body, rx - tw, y + (h - body) / 2, r.sub);
      }
      break;
    }
    case R_SORT: {
      // segmented control: every sort, the active one dark
      int x = M;
      const int cy = y + 10;
      sortChipCount_ = 0;
      c.text(Font::Small, x, cy + 2, "Sort");
      x += c.textWidth(Font::Small, "Sort") + 10;
      for (int s = 0; s < static_cast<int>(Sort::Count); s++) {
        const Sort so = static_cast<Sort>(s);
        if (so == Sort::DateRead && v().filter != Filter::Read) continue;
        const char* label = sortLabel(so);
        drawChip(c, x, cy, label, so == v().sort);
        if (sortChipCount_ < 8) {
          sortChipX_[sortChipCount_] = x;
          sortChipW_[sortChipCount_] = chipWidth(c, label);
          sortChipSort_[sortChipCount_++] = s;
        }
        x += chipWidth(c, label) + 6;
      }
      break;
    }
    case R_NAME: {
      const bool counts = v().screen != Screen::LookKinds;
      int rx = W - M - 4;
      if (counts && r.sub) {
        const int tw = c.textWidth(Font::Body, r.sub);
        c.text(Font::Body, rx - tw, y + (h - body) / 2, r.sub);
        rx -= tw + 12;
      }
      if (counts) {
        std::string t = fit(c, Font::BodyBold, r.text, rx - M - 6);
        c.text(Font::BodyBold, M + 6, y + (h - body) / 2, t.c_str());
      } else {
        c.text(Font::BodyBold, M + 6, y + 10, r.text);
        c.text(Font::Small, M + 6, y + 10 + body, r.sub);
        const int cy = y + h / 2;
        c.line(W - M - 11, cy - 7, W - M - 4, cy, 2);
        c.line(W - M - 4, cy, W - M - 11, cy + 7, 2);
      }
      break;
    }
    case R_TIERHEAD: {
      const int th = c.lineHeight(Font::TitleBold);
      const int box = th + 8;
      c.roundFill(M, y + 6, box + 8, box, 6, Shade::Black);
      const int tw = c.textWidth(Font::TitleBold, r.text);
      c.text(Font::TitleBold, M + (box + 8 - tw) / 2, y + 10, r.text, false);
      const std::string range = tierRange(r.tier);
      c.text(Font::Body, M + box + 20, y + 6 + (box - body) / 2, range.c_str());
      const int cw = c.textWidth(Font::Small, r.sub);
      c.text(Font::Small, W - M - cw, y + 6 + (box - small) / 2, r.sub);
      c.fill(M + box + 20, y + h - 3, W - 2 * M - box - 20, 1, Shade::Dark);
      break;
    }
    case R_TOGGLE: {
      if (r.value == 0) {
        c.text(Font::Small, M + 6, y + (h - small) / 2, "Rank");
        int x = M + 6 + c.textWidth(Font::Small, "Rank") + 12;
        drawChip(c, x, y + (h - small - 4) / 2, "Books", !tierAuthors_);
        x += chipWidth(c, "Books") + 6;
        drawChip(c, x, y + (h - small - 4) / 2, "Authors", tierAuthors_);
      } else {
        c.text(Font::Small, M + 6, y + (h - small) / 2, "Series");
        const int x = M + 6 + c.textWidth(Font::Small, "Series") + 12;
        std::string s = fit(c, Font::BodyBold, tierSeries_ ? tierSeries_ : "All series", W - M - x - 30);
        c.text(Font::BodyBold, x, y + (h - body) / 2, s.c_str());
        const int cy = y + h / 2;
        c.line(W - M - 11, cy - 7, W - M - 4, cy, 2);
        c.line(W - M - 4, cy, W - M - 11, cy + 7, 2);
      }
      break;
    }
    case R_PREF: {
      c.text(Font::BodyBold, M + 6, y + (h - body) / 2, r.text);
      const bool on = r.tier == 0 ? prefs_.covers : r.tier == 1 ? prefs_.startTbr : false;
      const int offW = chipWidth(c, "Off"), onW = chipWidth(c, "On");
      const int cy = y + (h - small - 4) / 2;
      drawChip(c, W - M - 4 - offW, cy, "Off", !on);
      drawChip(c, W - M - 10 - offW - onW, cy, "On", on);
      break;
    }
    case R_RATE: {
      c.text(Font::BodyBold, M + 6, y + (h - body) / 2, r.text);
      const int cy = y + h / 2;
      int rx = W - M - 4;
      if (r.value) {
        char sc[12];
        scoreText(static_cast<uint16_t>(r.value), sc, sizeof sc);
        const int tw = c.textWidth(Font::Body, sc);
        c.text(Font::Body, rx - tw, y + (h - body) / 2, sc);
        rx -= tw + 12;
        for (int i = 4; i >= 0; i--) drawStar(c, rx - 9 - (4 - i) * 20, cy, 8, r.value >= (i + 1) * 100 - 12);
      } else {
        const int tw = c.textWidth(Font::Small, "not rated");
        c.text(Font::Small, rx - tw, y + (h - small) / 2, "not rated");
      }
      break;
    }
    case R_PICK: {
      const int cy = y + h / 2;
      if (!r.value) {
        c.text(Font::BodyBold, M + 6, y + (h - body) / 2, r.text);
        break;
      }
      // whole stars filled; the number shows the quarters
      for (int i = 0; i < 5; i++) drawStar(c, M + 18 + i * 30, cy, 11, r.value >= (i + 1) * 100);
      char sc[12];
      scoreText(static_cast<uint16_t>(r.value), sc, sizeof sc);
      c.text(Font::BodyBold, M + 18 + 5 * 30, y + (h - body) / 2, sc);
      break;
    }
    case R_NOTE:
      if (r.text[0]) c.text(Font::Small, M + 6, y + 6, fit(c, Font::Small, r.text, W - 2 * M - 12).c_str());
      if (r.sub) c.text(Font::BodyBold, M + 6, y + 4 + small, fit(c, Font::BodyBold, r.sub, W - 2 * M - 12).c_str());
      break;
    case R_AUTHOR: {
      drawScore(c, W - M - 4, y + 10, static_cast<uint16_t>(r.value));
      std::string t = fit(c, Font::BodyBold, r.text, W - 2 * M - 90);
      c.text(Font::BodyBold, M + 6, y + 10, t.c_str());
      c.text(Font::Small, M + 6, y + 10 + body, r.sub);
      break;
    }
  }
}

void Ui::drawBookRow(Canvas& c, const Book& b, int y, int h, bool selected, bool showSeries, int16_t tierIdx) {
  (void)selected;
  (void)h;
  (void)tierIdx;
  const int W = c.width();
  const int body = c.lineHeight(Font::Body);
  int x = M + 6;
  if (coversOn()) {
    drawCover(c, b, x, y + 7);
    x += covers_->coverWidth() + 12;
    // centre the two text lines beside the cover
    const bool bar = v().screen == Screen::Home || (v().screen == Screen::List && v().filter == Filter::Tbr && b.status == 'r');
    y += (h - (body + c.lineHeight(Font::Small) + 20)) / 2 - (bar ? 4 : 0);
  }
  int right = W - M - 4;
  // right side: rating, or reading progress
  if (b.score && !b.nonfiction()) {
    drawScore(c, right, y + 10, b.score);
    right -= 78;
  } else if (b.status == 'r') {
    char pct[8];
    std::snprintf(pct, sizeof pct, "%d%%", b.percent);
    const int tw = c.textWidth(Font::BodyBold, pct);
    c.text(Font::BodyBold, right - tw, y + 10, pct);
    right -= 68;
  }
  std::string title = fit(c, Font::BodyBold, b.title, right - x);
  c.text(Font::BodyBold, x, y + 10, title.c_str());

  // second line: #n · Series · Author, then chips
  std::string line2;
  if (b.series[0] && b.index > 0) {
    char n[16];
    if (b.index == static_cast<int>(b.index)) std::snprintf(n, sizeof n, "#%d", static_cast<int>(b.index));
    else std::snprintf(n, sizeof n, "#%g", static_cast<double>(b.index));
    line2 = showSeries ? n : std::string("Book ") + (n + 1);
    if (showSeries) {
      line2 += " ";
      line2 += b.series;
    }
  }
  // the series heading above already names the author
  const bool authorInHeading = !showSeries && b.series[0];
  if (b.author[0] && !authorInHeading) {
    if (!line2.empty()) line2 += "  \xC2\xB7  ";
    line2 += b.author;
  }
  if (line2.empty() && b.genre[0]) line2 = b.genre;
  // chips on the right of line 2
  const char* chips[2] = {nullptr, nullptr};
  int nchips = 0;
  const Screen sc = v().screen;
  const bool statusShown = sc == Screen::List && (v().filter == Filter::All || v().filter == Filter::Shelf ||
                                                  v().filter == Filter::Series || v().filter == Filter::Author ||
                                                  v().filter == Filter::Genre || v().filter == Filter::OnCard);
  if (statusShown && statusLabel(b.status) && b.status != 'r') chips[nchips++] = statusLabel(b.status);
  const bool tbrList = sc == Screen::List && v().filter == Filter::Tbr;
  if (!b.onCard() && sc != Screen::Tiers && !tbrList) chips[nchips++] = (b.flags & FLAG_NOT_OWNED) ? "Don't have" : "PC only";
  int cx = W - M - 4;
  const int y2 = y + 12 + body;
  for (int i = nchips - 1; i >= 0; i--) {
    cx -= chipWidth(c, chips[i]);
    drawChip(c, cx, y2 - 2, chips[i], false);
    cx -= 6;
  }
  std::string l2 = fit(c, Font::Small, line2.c_str(), cx - x - 8);
  c.text(Font::Small, x, y2, l2.c_str());

  if (b.status == 'r' && (sc == Screen::Home || tbrList)) {
    // progress bar under the text
    const int bw = W - M - 6 - x;
    const int by = y + 18 + body + c.lineHeight(Font::Small);
    c.roundRect(x, by, bw, 6, 3, 1);
    c.roundFill(x, by, std::max(6, bw * b.percent / 100), 6, 3, Shade::Black);
  }
}

// ---------------------------------------------------------------- book page

void Ui::drawBookPage(Canvas& c) {
  const auto& books = lib_.books();
  const Book& b = books[v().book];
  const int W = c.width();
  char right[24] = "";
  auto it = std::find(listBooks_.begin(), listBooks_.end(), static_cast<int16_t>(v().book));
  if (it != listBooks_.end())
    std::snprintf(right, sizeof right, "%d of %d", static_cast<int>(it - listBooks_.begin()) + 1, static_cast<int>(listBooks_.size()));
  int y = drawHeader(c, "Book", right) + 14;
  const int x = M + 4, cw = W - 2 * M - 8;

  // title, wrapped up to 3 lines
  {
    std::string rest = b.title;
    for (int line = 0; line < 3 && !rest.empty(); line++) {
      std::string cut;
      if (c.textWidth(Font::TitleBold, rest.c_str()) <= cw) {
        cut = rest;
        rest.clear();
      } else {
        size_t best = 0;
        for (size_t i = 0; i < rest.size(); i++)
          if (rest[i] == ' ' && c.textWidth(Font::TitleBold, rest.substr(0, i).c_str()) <= cw) best = i;
        if (best == 0 || line == 2) {
          cut = fit(c, Font::TitleBold, rest.c_str(), cw);
          rest.clear();
        } else {
          cut = rest.substr(0, best);
          rest = rest.substr(best + 1);
        }
      }
      c.text(Font::TitleBold, x, y, cut.c_str());
      y += c.lineHeight(Font::TitleBold);
    }
  }
  y += 2;
  c.text(Font::Body, x, y, fit(c, Font::Body, b.author, cw).c_str());
  y += c.lineHeight(Font::Body) + 2;
  if (b.series[0]) {
    char s[160];
    if (b.index > 0) std::snprintf(s, sizeof s, "%s, book %g", b.series, static_cast<double>(b.index));
    else std::snprintf(s, sizeof s, "%s", b.series);
    c.text(Font::Small, x, y, fit(c, Font::Small, s, cw).c_str());
    y += c.lineHeight(Font::Small) + 2;
  }
  y += 8;
  // chips: status, genre, pages, on reader
  {
    int cx = x;
    auto chip = [&](const char* t, bool dark) {
      if (!t || !t[0]) return;
      const int w = chipWidth(c, t);
      if (cx + w > x + cw) {
        cx = x;
        y += c.lineHeight(Font::Small) + 10;
      }
      drawChip(c, cx, y, t, dark);
      cx += w + 6;
    };
    const char* st = b.status == 'r' ? "Reading" : b.status == 'f' ? "Read" : b.status == 'd' ? "Did not finish" : b.status == 'w' ? "Want to read" : "Not started";
    chip(st, true);
    char pct[24];
    if (b.status == 'r') {
      std::snprintf(pct, sizeof pct, "%d%% read", b.percent);
      chip(pct, false);
    }
    chip(b.genre, false);
    char pages[24];
    if (b.pages) {
      std::snprintf(pages, sizeof pages, "%d pages", b.pages);
      chip(pages, false);
    }
    if (b.dateRead[0]) {
      char d[32];
      std::snprintf(d, sizeof d, "Read %s", b.dateRead);
      chip(d, false);
    }
    y += c.lineHeight(Font::Small) + 22;
  }

  readX_ = -1;
  rateX_ = -1;
  if (touch_) {
    // buttons to tap, at the bottom: Read (dark) and Rate
    const int bh = c.lineHeight(Font::BodyBold) + 18;
    const int by = c.height() - c.bottomReserved() - bh - 10;
    const bool canRead = b.onCard(), canRate = !b.nonfiction();
    const int gap = 10, full = W - 2 * M;
    const int rw = canRead && canRate ? (full - gap) / 2 : full;
    int bx = M;
    if (canRead) {
      readX_ = bx, readY_ = by, readW_ = rw, readH_ = bh;
      c.roundFill(readX_, readY_, readW_, readH_, 10, Shade::Black);
      const int tw = c.textWidth(Font::BodyBold, "Read");
      c.text(Font::BodyBold, readX_ + (readW_ - tw) / 2, readY_ + 9, "Read", false);
      bx += rw + gap;
    }
    if (canRate) {
      rateX_ = bx, rateY_ = by, rateW_ = canRead ? full - rw - gap : full, rateH_ = bh;
      c.roundRect(rateX_, rateY_, rateW_, rateH_, 10, 2);
      const int tw = c.textWidth(Font::BodyBold, "Rate");
      c.text(Font::BodyBold, rateX_ + (rateW_ - tw) / 2, rateY_ + 9, "Rate");
    }
  }
  if (b.nonfiction()) {
    c.text(Font::Small, x, y, "Nonfiction isn't rated.");
    return;
  }
  if (!b.score) {
    c.text(Font::Small, x, y, touch_ ? "Not rated yet. Tap Rate to rate it." : "Not rated yet. Press Options to rate it.");
    return;
  }
  // overall score and tier
  c.fill(x, y - 8, cw, 1, Shade::Dark);
  y += 6;
  {
    const int t = lib_.tierFor(b.score);
    const int th = c.lineHeight(Font::TitleBold);
    const int box = th + 10;
    c.roundFill(x, y, box + 10, box, 7, Shade::Black);
    const int tw = c.textWidth(Font::TitleBold, lib_.tiers()[t].name);
    c.text(Font::TitleBold, x + (box + 10 - tw) / 2, y + 5, lib_.tiers()[t].name, false);
    char sc[12];
    scoreText(b.score, sc, sizeof sc);
    int sx = x + box + 24;
    c.text(Font::TitleBold, sx, y + 5, sc);
    sx += c.textWidth(Font::TitleBold, sc) + 14;
    for (int i = 0; i < 5; i++) {
      const int filled = b.score >= (i + 1) * 100 - 25;  // quarter star rounding
      drawStar(c, sx + 10 + i * 24, y + box / 2, 10, filled);
    }
    y += box + 16;
  }
  // the five parts
  static const char* names[5] = {"Emotional impact", "Characters", "Plot", "Dialogue / prose", "Worldbuilding / magic"};
  const int labelW = c.textWidth(Font::Small, "Worldbuilding / magic") + 14;
  const int barX = x + labelW, barW = cw - labelW - 50;
  for (int i = 0; i < 5; i++) {
    const int lh = c.lineHeight(Font::Small);
    c.text(Font::Small, x, y, names[i]);
    if (b.parts[i]) {
      c.roundRect(barX, y + lh / 2 - 6, barW, 12, 6, 1);
      c.roundFill(barX, y + lh / 2 - 6, std::max(12, barW * b.parts[i] / 500), 12, 6, Shade::Black);
      char v2[12];
      scoreText(b.parts[i], v2, sizeof v2);
      c.text(Font::Small, x + cw - c.textWidth(Font::Small, v2), y, v2);
    } else {
      c.text(Font::Small, barX, y, "not rated");
    }
    y += lh + 12;
  }
}

// ---------------------------------------------------------------- stats

void Ui::drawStats(Canvas& c) {
  const auto& books = lib_.books();
  const int W = c.width();
  char right[24];
  std::snprintf(right, sizeof right, "%ld", lib_.stat("year") ? lib_.stat("year") : 0L);
  const int top = drawHeader(c, "Reading stats", right);
  const int bottom = c.height() - c.bottomReserved() - 4;
  const int x = M + 4, cw = W - 2 * M - 8;
  // The page is taller than the screen: scroll by thirds of a screen.
  const int step = (bottom - top) / 3;
  int y = top + 14 - v().scroll * step;
  auto visible = [&](int yy, int h) { return yy >= top && yy + h <= bottom; };

  auto section = [&](const char* t) {
    if (visible(y, 30)) {
      std::string up;
      for (const char* p = t; *p; p++) up += static_cast<char>(std::toupper(static_cast<unsigned char>(*p)));
      c.text(Font::Small, x, y, up.c_str());
      const int tw = c.textWidth(Font::Small, up.c_str());
      c.fill(x + tw + 10, y + c.lineHeight(Font::Small) / 2, cw - tw - 10, 1, Shade::Dark);
    }
    y += c.lineHeight(Font::Small) + 10;
  };
  // a grid of big numbers, two per row
  auto tiles = [&](const char* const* labels, const long* values, int n) {
    const int tw = (cw - 10) / 2;
    const int th = c.lineHeight(Font::TitleBold) + c.lineHeight(Font::Small) + 18;
    for (int i = 0; i < n; i++) {
      const int tx = x + (i % 2) * (tw + 10);
      const int ty = y + (i / 2) * (th + 10);
      if (visible(ty, th)) {
        c.roundRect(tx, ty, tw, th, 10, 2);
        char buf[24];
        fmtThousands(values[i], buf, sizeof buf);
        c.text(Font::TitleBold, tx + 12, ty + 8, buf);
        c.text(Font::Small, tx + 12, ty + 10 + c.lineHeight(Font::TitleBold), labels[i]);
      }
    }
    y += ((n + 1) / 2) * (th + 10) + 6;
  };

  // this year
  section("This year");
  {
    const char* labels[] = {"pages read", "books finished", "hours reading", "day streak", "longest streak", "days you read"};
    const long values[] = {lib_.stat("yearPages"), lib_.stat("finishedThisYear"), (lib_.stat("yearMinutes") + 30) / 60,
                           lib_.stat("streak"), lib_.stat("longestStreak"), lib_.stat("activeDays")};
    tiles(labels, values, 6);
  }
  // pages per month
  section("Pages per month");
  {
    const auto& ms = lib_.months();
    const int chartH = 120;
    if (!ms.empty()) {
      uint32_t mx = 1;
      for (const auto& m : ms) mx = std::max(mx, m.pages);
      const int n = static_cast<int>(ms.size());
      const int gap = 6, bw = (cw - gap * (n - 1)) / n;
      const int lh = c.lineHeight(Font::Small);
      if (visible(y, chartH + lh + 4)) {
        c.fill(x, y + chartH, cw, 1, Shade::Black);
        static const char* mon = "JFMAMJJASOND";
        for (int i = 0; i < n; i++) {
          const int bx = x + i * (bw + gap);
          const int bh = static_cast<int>(static_cast<long>(chartH - 18) * ms[i].pages / mx);
          if (ms[i].pages) c.fill(bx, y + chartH - bh, bw, bh, Shade::Black);
          if (ms[i].pages) {
            char v2[12];
            std::snprintf(v2, sizeof v2, "%u", static_cast<unsigned>(ms[i].pages));
            const int vw = c.textWidth(Font::Small, v2);
            if (vw <= bw + gap) c.text(Font::Small, bx + (bw - vw) / 2, y + chartH - bh - lh, v2);
          }
          const int mi = std::atoi(ms[i].key + 5) - 1;
          const char l[2] = {mi >= 0 && mi < 12 ? mon[mi] : '?', 0};
          c.text(Font::Small, bx + (bw - c.textWidth(Font::Small, l)) / 2, y + chartH + 4, l);
        }
      }
      y += chartH + lh + 18;
    }
  }
  // the library
  section("Your library");
  {
    long total = 0, read = 0, rated = 0, reading = 0, want = 0, sum = 0, pagesRead = 0;
    for (const auto& b : books) {
      total++;
      if (b.status == 'f') {
        read++;
        pagesRead += b.pages;
      }
      if (b.status == 'w') want++;
      if (b.status == 'r') reading++;
      if (b.score && !b.nonfiction()) {
        rated++;
        sum += b.score;
      }
    }
    const char* labels[] = {"books", "read", "want to read", "reading now", "pages in books read", "rated"};
    const long values[] = {total, read, want, reading, pagesRead, rated};
    tiles(labels, values, 6);
    if (rated) {
      char avg[48], s2[12];
      scoreText(static_cast<uint16_t>(sum / rated), s2, sizeof s2);
      std::snprintf(avg, sizeof avg, "Average rating %s", s2);
      if (visible(y, 30)) {
        c.text(Font::BodyBold, x, y, avg);
        drawStar(c, x + c.textWidth(Font::BodyBold, avg) + 16, y + c.lineHeight(Font::BodyBold) / 2, 9, true);
      }
      y += c.lineHeight(Font::BodyBold) + 14;
    }
  }
  // books per tier
  section("Books per tier");
  {
    const auto& tiers = lib_.tiers();
    std::vector<int> per(tiers.size(), 0);
    int mx = 1;
    for (const auto& b : books)
      if (b.score && !b.nonfiction() && b.status == 'f') mx = std::max(mx, ++per[lib_.tierFor(b.score)]);
    const int lh = c.lineHeight(Font::BodyBold);
    for (size_t t = 0; t < tiers.size(); t++) {
      if (visible(y, lh + 6)) {
        c.roundFill(x, y, 34, lh + 2, 5, Shade::Black);
        const int tw = c.textWidth(Font::BodyBold, tiers[t].name);
        c.text(Font::BodyBold, x + (34 - tw) / 2, y + 1, tiers[t].name, false);
        const int bw = (cw - 90) * per[t] / mx;
        if (per[t]) c.fill(x + 44, y + 5, bw, lh - 8, Shade::Dark);
        char n[8];
        std::snprintf(n, sizeof n, "%d", per[t]);
        c.text(Font::Body, x + 50 + bw, y, n);
      }
      y += lh + 8;
    }
    y += 8;
  }
  // top genres and authors among books read
  auto topList = [&](const char* title, bool authors) {
    section(title);
    std::map<std::string, int> cnt;
    for (const auto& b : books)
      if (b.status == 'f') {
        const char* k = authors ? b.author : b.genre;
        if (k[0]) cnt[k]++;
      }
    std::vector<std::pair<int, std::string>> v2;
    for (const auto& kv : cnt) v2.push_back({-kv.second, kv.first});
    std::sort(v2.begin(), v2.end());
    const int lh = c.lineHeight(Font::Body);
    for (size_t i = 0; i < v2.size() && i < 5; i++) {
      if (visible(y, lh)) {
        char n[16];
        std::snprintf(n, sizeof n, "%d", -v2[i].first);
        const int nw = c.textWidth(Font::BodyBold, n);
        c.text(Font::BodyBold, x + cw - nw, y, n);
        c.text(Font::Body, x, y, fit(c, Font::Body, v2[i].second.c_str(), cw - nw - 16).c_str());
      }
      y += lh + 6;
    }
    y += 10;
  };
  topList("Genres you read most", false);
  topList("Authors you read most", true);

  // can't scroll past the end
  if (y < bottom - step && v().scroll > 0) v().scroll--;
  if (lib_.written()[0] && visible(y, 30)) {
    char w[80];
    std::snprintf(w, sizeof w, "From Inkshelf, %s", lib_.written());
    c.text(Font::Small, x, y, w);
  }
}

// ---------------------------------------------------------------- covers

void Ui::drawCover(Canvas& c, const Book& b, int x, int y) {
  const int cw = covers_->coverWidth(), ch = covers_->coverHeight();
  coverBuf_.resize(static_cast<size_t>((cw + 7) / 8) * ch);
  if (b.cover >= 0 && covers_->read(b.cover, coverBuf_.data())) {
    c.bits(x, y, cw, ch, coverBuf_.data());
    c.rect(x, y, cw, ch, 1);
    return;
  }
  // no cover: a plain card with the title's first letter
  c.roundFill(x, y, cw, ch, 4, Shade::Light);
  c.roundRect(x, y, cw, ch, 4, 1);
  const char* t = b.title;
  if (strncasecmp(t, "the ", 4) == 0) t += 4;
  char l[2] = {static_cast<char>(std::toupper(static_cast<unsigned char>(t[0]))), 0};
  if (static_cast<unsigned char>(l[0]) >= 0x80) l[0] = '?';
  const int tw = c.textWidth(Font::TitleBold, l);
  c.fill(x + (cw - tw) / 2 - 4, y + (ch - c.lineHeight(Font::TitleBold)) / 2 - 2, tw + 8,
         c.lineHeight(Font::TitleBold) + 4, Shade::White);
  c.text(Font::TitleBold, x + (cw - tw) / 2, y + (ch - c.lineHeight(Font::TitleBold)) / 2, l);
}

// ---------------------------------------------------------------- touch

Action Ui::tap(int x, int y) {
  actionPath_ = "";
  if (backX_ >= 0 && x < backX_ + backW_ && y < backY_ + backH_) return key(Key::Back);
  View& w = v();
  if (w.screen == Screen::Book) {
    if (readX_ >= 0 && x >= readX_ && x < readX_ + readW_ && y >= readY_ && y < readY_ + readH_) {
      actionPath_ = lib_.books()[w.book].path;
      return Action::OpenBook;
    }
    if (rateX_ >= 0 && x >= rateX_ && x < rateX_ + rateW_ && y >= rateY_ && y < rateY_ + rateH_) return key(Key::Confirm);
    if (x < canvasW_ / 3) return key(Key::Prev);
    if (x > canvasW_ * 2 / 3) return key(Key::Next);
    return Action::None;
  }
  if (w.screen == Screen::Stats) return key(y < canvasH_ / 2 ? Key::Prev : Key::Next);
  for (const Hit& hit : hits_) {
    if (y < hit.y || y >= hit.y + hit.h) continue;
    const Row& r = rows_[hit.row];
    if (r.kind == R_SORT) {
      for (int i = 0; i < sortChipCount_; i++)
        if (x >= sortChipX_[i] - 3 && x < sortChipX_[i] + sortChipW_[i] + 3) {
          w.sort = static_cast<Sort>(sortChipSort_[i]);
          w.sel = 0;
          w.top = 0;
          bigChange_ = true;
          rebuild();
        }
      return Action::None;
    }
    if (r.kind == R_TOGGLE && r.value == 0) {
      // Books / Authors chips: the right half is Authors
      const bool authors = x > canvasW_ / 3;
      if (authors != tierAuthors_) {
        tierAuthors_ = authors;
        bigChange_ = true;
        rebuild();
      }
      return Action::None;
    }
    if (!selectable(hit.row)) return Action::None;
    w.sel = hit.row;
    return activate();
  }
  return Action::None;
}

// ---------------------------------------------------------------- render

void Ui::render(Canvas& c) {
  measure_ = &c;
  canvasW_ = c.width();
  canvasH_ = c.height();
  const View& w = v();
  switch (w.screen) {
    case Screen::Home: {
      char right[48] = "";
      if (lib_.readerName()[0]) std::snprintf(right, sizeof right, "%s", lib_.readerName());
      const int y = drawHeader(c, "Inkshelf", right);
      drawRows(c, y);
      break;
    }
    case Screen::List: {
      char right[16];
      int n = 0;
      for (const auto& r : rows_)
        n += r.kind == R_BOOK && !(w.filter == Filter::Tbr && lib_.books()[r.book].status == 'r');
      std::snprintf(right, sizeof right, w.filter == Filter::Tbr ? "%d to read" : n == 1 ? "%d book" : "%d books", n);
      const int y = drawHeader(c, listTitle(), right);
      drawRows(c, y);
      break;
    }
    case Screen::LookKinds: drawRows(c, drawHeader(c, "Look up", "")); break;
    case Screen::LookNames: {
      const char* t = w.look == LookKind::Shelves ? "Shelves" : w.look == LookKind::Series ? "Series" : w.look == LookKind::Authors ? "Authors" : "Genres";
      char right[16];
      int names = 0;
      for (const auto& r : rows_) names += r.kind == R_NAME;
      std::snprintf(right, sizeof right, "%d", names);
      drawRows(c, drawHeader(c, t, w.look == LookKind::Shelves ? "" : right));
      break;
    }
    case Screen::Tiers: drawRows(c, drawHeader(c, "Tier list", tierAuthors_ ? "authors" : "fiction only")); break;
    case Screen::TierSeries: drawRows(c, drawHeader(c, "Pick a series", "")); break;
    case Screen::Book: drawBookPage(c); break;
    case Screen::Settings: drawRows(c, drawHeader(c, "Inkshelf settings", "")); break;
    case Screen::BookMenu: {
      const std::string t = fit(c, Font::TitleBold, lib_.books()[w.book].title, c.width() * 3 / 4);
      drawRows(c, drawHeader(c, t.c_str(), ""));
      break;
    }
    case Screen::RatePick: drawRows(c, drawHeader(c, partName(w.part), "")); break;
    case Screen::Stats: drawStats(c); break;
  }
}

}  // namespace ink
