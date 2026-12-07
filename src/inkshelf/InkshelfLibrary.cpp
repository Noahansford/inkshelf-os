#include "InkshelfLibrary.h"

#include <strings.h>

#include <cctype>
#include <cstdlib>
#include <cstring>

namespace ink {

namespace {

// Splits line (already NUL-terminated) on tabs in place.
int splitTabs(char* line, char** out, int max) {
  int n = 0;
  char* p = line;
  while (n < max) {
    out[n++] = p;
    char* tab = std::strchr(p, '\t');
    if (!tab) break;
    *tab = '\0';
    p = tab + 1;
  }
  return n;
}

uint16_t num16(const char* s) {
  const long v = std::strtol(s, nullptr, 10);
  return v < 0 ? 0 : (v > 65535 ? 65535 : static_cast<uint16_t>(v));
}

const char* skipArticle(const char* s) {
  if (strncasecmp(s, "the ", 4) == 0) return s + 4;
  if (strncasecmp(s, "an ", 3) == 0) return s + 3;
  if (strncasecmp(s, "a ", 2) == 0) return s + 2;
  return s;
}

}  // namespace

int compareNoCase(const char* a, const char* b) {
  // skip leading punctuation such as quotes so 'Salem's Lot sorts under S
  while (*a && !std::isalnum(static_cast<unsigned char>(*a)) && static_cast<unsigned char>(*a) < 0x80) a++;
  while (*b && !std::isalnum(static_cast<unsigned char>(*b)) && static_cast<unsigned char>(*b) < 0x80) b++;
  return strcasecmp(a, b);
}

void Library::setRating(size_t i, const uint16_t parts[5]) {
  if (i >= books_.size()) return;
  Book& b = books_[i];
  unsigned sum = 0, n = 0;
  for (int k = 0; k < 5; k++) {
    b.parts[k] = parts[k];
    if (parts[k]) {
      sum += parts[k];
      n++;
    }
  }
  b.score = n ? static_cast<uint16_t>((sum + n / 2) / n) : 0;
}

int Library::applyRatings(const std::string& text) {
  int n = 0;
  size_t pos = 0;
  while (pos < text.size()) {
    size_t end = text.find('\n', pos);
    if (end == std::string::npos) end = text.size();
    std::string line = text.substr(pos, end - pos);
    pos = end + 1;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    // R path e c p pr w
    std::vector<std::string> f;
    size_t a = 0;
    while (true) {
      const size_t t = line.find('\t', a);
      f.push_back(line.substr(a, t == std::string::npos ? std::string::npos : t - a));
      if (t == std::string::npos) break;
      a = t + 1;
    }
    if (f.size() < 7 || f[0] != "R" || f[1].empty()) continue;
    uint16_t parts[5];
    for (int k = 0; k < 5; k++) {
      const long v = std::strtol(f[2 + k].c_str(), nullptr, 10);
      parts[k] = static_cast<uint16_t>(v < 0 ? 0 : v > 500 ? 500 : v);
    }
    for (size_t i = 0; i < books_.size(); i++)
      if (std::strcmp(books_[i].path, f[1].c_str()) == 0) {
        setRating(i, parts);
        n++;
        break;
      }
  }
  return n;
}

int compareTitles(const char* a, const char* b) { return compareNoCase(skipArticle(a), skipArticle(b)); }

bool Book::onShelf(const char* name) const {
  const size_t n = std::strlen(name);
  const char* p = shelves;
  while (p && *p) {
    const char* bar = std::strchr(p, '|');
    const size_t len = bar ? static_cast<size_t>(bar - p) : std::strlen(p);
    if (len == n && strncasecmp(p, name, n) == 0) return true;
    p = bar ? bar + 1 : nullptr;
  }
  return false;
}

bool Library::load(std::string&& text) {
  text_ = std::move(text);
  books_.clear();
  tiers_.clear();
  months_.clear();
  stats_.clear();
  shelves_.clear();
  error_.clear();

  // count lines first so the vectors are allocated once
  size_t lines = 0;
  for (char c : text_) lines += (c == '\n');
  books_.reserve(lines);

  char* p = &text_[0];
  char* end = p + text_.size();
  bool sawHeader = false;
  char* f[24];
  while (p < end) {
    char* nl = static_cast<char*>(std::memchr(p, '\n', static_cast<size_t>(end - p)));
    if (!nl) nl = end;
    *nl = '\0';
    if (nl > p && nl[-1] == '\r') nl[-1] = '\0';
    char* line = p;
    p = nl + 1;
    if (!*line) continue;
    const int n = splitTabs(line, f, 24);
    const char* kind = f[0];
    if (std::strcmp(kind, "#INKSHELF") == 0) {
      sawHeader = true;
      if (n > 2) written_ = f[2];
      if (n > 3) reader_ = f[3];
      if (n > 4) covers_ = f[4];
    } else if (std::strcmp(kind, "T") == 0 && n >= 3) {
      tiers_.push_back({f[1], num16(f[2])});
    } else if (std::strcmp(kind, "S") == 0 && n >= 3) {
      stats_.push_back({f[1], f[2]});
    } else if (std::strcmp(kind, "M") == 0 && n >= 4) {
      months_.push_back({f[1], static_cast<uint32_t>(std::strtoul(f[2], nullptr, 10)),
                         static_cast<uint32_t>(std::strtoul(f[3], nullptr, 10))});
    } else if (std::strcmp(kind, "H") == 0 && n >= 2) {
      shelves_.push_back(f[1]);
    } else if (std::strcmp(kind, "B") == 0 && n >= 20) {
      Book b{};
      b.path = f[1];
      b.title = f[2];
      b.author = f[3];
      b.authorSort = f[4][0] ? f[4] : f[3];
      b.series = f[5];
      b.index = f[6][0] ? static_cast<float>(std::atof(f[6])) : 0.0f;
      b.status = f[7][0] ? f[7][0] : 'u';
      b.shelves = f[8];
      b.score = num16(f[9]);
      for (int i = 0; i < 5; i++) b.parts[i] = num16(f[10 + i]);
      b.dateRead = f[15];
      b.pages = num16(f[16]);
      b.genre = f[17];
      for (const char* c = f[18]; *c; c++) {
        if (*c == 'n') b.flags |= FLAG_NONFICTION;
        if (*c == 'o') b.flags |= FLAG_NOT_OWNED;
        if (*c == 'p') b.flags |= FLAG_PAPER;
      }
      const long pct = std::strtol(f[19], nullptr, 10);
      b.percent = static_cast<uint8_t>(pct < 0 ? 0 : (pct > 100 ? 100 : pct));
      b.cover = (n > 20 && f[20][0]) ? static_cast<int16_t>(std::strtol(f[20], nullptr, 10)) : -1;
      b.tbr = n > 21 ? num16(f[21]) : 0;
      // only books on this reader's card are shown on it
      if (b.onCard()) books_.push_back(b);
    }
  }
  if (!sawHeader) {
    books_.clear();
    error_ = "This isn't an Inkshelf library file.";
    return false;
  }
  if (tiers_.empty()) {
    static const char* names[] = {"S", "A", "B", "C", "D", "F"};
    static const uint16_t mins[] = {475, 400, 325, 250, 175, 0};
    for (int i = 0; i < 6; i++) tiers_.push_back({names[i], mins[i]});
  }
  return true;
}

long Library::stat(const char* key) const {
  for (const auto& s : stats_)
    if (std::strcmp(s.key, key) == 0) return std::strtol(s.value, nullptr, 10);
  return 0;
}

int Library::tierFor(uint16_t score) const {
  for (size_t i = 0; i < tiers_.size(); i++)
    if (score >= tiers_[i].min) return static_cast<int>(i);
  return static_cast<int>(tiers_.size()) - 1;
}

}  // namespace ink
