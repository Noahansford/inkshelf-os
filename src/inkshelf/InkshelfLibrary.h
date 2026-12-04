#pragma once

#include <cstdint>
#include <string>
#include <vector>

// The library Inkshelf (the PC app) writes to the card: /.inkshelf-library.txt.
// One record per line, fields separated by tabs (see osexport.go in Inkshelf).
// The whole file is kept in one buffer and parsed in place; records point into
// it, so a 300-book library costs about 35 KB of text plus 60 bytes a book.

namespace ink {

constexpr const char* LIBRARY_PATH = "/.inkshelf-library.txt";
constexpr size_t LIBRARY_MAX_BYTES = 192 * 1024;

enum BookFlag : uint8_t { FLAG_NONFICTION = 1, FLAG_NOT_OWNED = 2, FLAG_PAPER = 4 };

struct Book {
  const char* path;        // on this card, "" if it isn't on it
  const char* title;
  const char* author;
  const char* authorSort;  // last name
  const char* series;
  const char* shelves;     // "a|b"
  const char* dateRead;    // YYYY-MM-DD or ""
  const char* genre;
  float index;             // place in the series, 0 = none
  uint16_t score;          // overall rating ×100 (0..500), 0 = not rated
  uint16_t parts[5];       // emotion, characters, plot, prose, world ×100
  uint16_t pages;
  uint8_t percent;
  char status;             // r reading, f finished, d dnf, w want, u unread
  uint8_t flags;

  bool onCard() const { return path && path[0]; }
  bool nonfiction() const { return flags & FLAG_NONFICTION; }
  bool onShelf(const char* name) const;
};

struct Tier {
  const char* name;
  uint16_t min;  // ×100
};

struct Month {
  const char* key;  // YYYY-MM
  uint32_t pages;
  uint32_t minutes;
};

struct Stat {
  const char* key;
  const char* value;
};

class Library {
 public:
  // Takes the file's text (moved in) and parses it. Returns false with error()
  // set when it isn't an Inkshelf library file.
  bool load(std::string&& text);
  const char* error() const { return error_.c_str(); }

  const std::vector<Book>& books() const { return books_; }
  const std::vector<Tier>& tiers() const { return tiers_; }
  const std::vector<Month>& months() const { return months_; }
  const std::vector<const char*>& shelves() const { return shelves_; }
  const char* written() const { return written_; }
  const char* readerName() const { return reader_; }
  // A stats number from Inkshelf (0 when missing).
  long stat(const char* key) const;
  // Tier index for a score ×100 (tiers are best first).
  int tierFor(uint16_t score) const;

 private:
  std::string text_;
  std::vector<Book> books_;
  std::vector<Tier> tiers_;
  std::vector<Month> months_;
  std::vector<Stat> stats_;
  std::vector<const char*> shelves_;
  const char* written_ = "";
  const char* reader_ = "";
  std::string error_;
};

// Case-insensitive compare that skips a leading "The "/"A "/"An " (for sorting titles and series).
int compareTitles(const char* a, const char* b);
int compareNoCase(const char* a, const char* b);

}  // namespace ink
