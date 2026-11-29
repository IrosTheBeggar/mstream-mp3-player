// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstddef>
#include <cstdint>

#include "LibraryIndex.h"

// The Library's search, the letter grid's engine (docs/ARCHITECTURE.md,
// "Search"): what a typed query finds among a LibraryIndex's artists,
// albums and songs, which keys still find something, and the results in
// the list's order.
//
// Words. An item's own words are its name's (an artist's artistName(), an
// album's albumName(), a song's title slice: trackTitle(), never read past
// its length), folded a code point at a time: textfold::replacement(cp,
// Full), ASCII lower-cased; a "" replacement (a combining mark, a soft
// hyphen) and an apostrophe (' and what folds to it: ’ ʼ ´) join; every
// other unit that isn't a-z or 0-9 ("?" included: a letter Full folding
// can't spell) splits. Its secondary words: an album's artist
// (librarytext::albumArtist()), a song's artist (librarytext::trackArtist())
// and its album's name; an artist has none. Empty names (the root's own
// files' artist, loose tracks' album) have no words.
//
// Matching. A query is words of 'a'-'z' split by single spaces (a trailing
// space starts a word not typed yet: it adds nothing). An item is a result
// when every typed word starts one of its own or secondary words and at
// least one starts an own word: "sefa glass" finds Sefa Ilmar's album Glass
// Harbour and their songs called Glass..., while "glass" alone doesn't list
// every song of that album. Two typed words may start the same word.
//
// Live keys. After every change, the letters, the space and delete that
// leave at least one result (live()): the grid draws the others faint and
// type() refuses them, so a search never ends with nothing found. Delete
// is live when the query isn't empty; the space when it doesn't end in one,
// has fewer than kMaxWords words, room for itself and a letter after it,
// and results; a letter while there is room for it.
//
// Order (rank()). Artists, then albums, then songs; within each, first those
// whose first own word starts with the first typed word (the second word
// when the first is an article textfold::sortName() skips: the, el, la,
// los, las, le, les), then the rest; each part in its kind's own order:
// artistsAZ(), albumsAZ(), allTracks() (artist, album, track). At most
// kMaxRanked rows: count() says how many there are.
//
// Work. open() starts a pass that folds every name once (two masks an item:
// the first letters of its own and of its secondary words, and its leading
// letters; a song's secondary words read once a run of songs that share
// them), so the empty query, a first letter, and one-letter words before
// a space typed after them, answer from the masks alone (one-letter words
// with a word after them find their items by the masks too, but the keys
// after the last one come from reading names). A longer query reads the
// names of the items its masks let through, and only of those in the
// relaxed set of the longest prefix of it held (every typed word starts
// some word: it only narrows as a query grows; the result set itself can
// widen at a new word, the song "Mirror" by Silver Tides is found by "s m"
// and not by "s"): the query a key extends, and after an erase the query
// before that key when it was typed; else every item's masks. A space typed
// changes no result, so its keys come from the masks of the relaxed set
// alone, and erasing the last space typed gives back the keys before it,
// with no work (an earlier space, erased after a later one was typed, is
// worked out again from the relaxed set). Everything is resumable: step()
// does a slice and the page calls it each loop pass, so a pass stays short.
//
// Memory: one block from allocator hooks (the firmware points them at
// PSRAM), carved by open() and kept until close() or the next open(): two
// u32 masks per item, four bitmaps of a bit per item, the ranked rows (a u32
// each) and the state (584 B on the ESP32): 188,656 B at 21,889 items (705
// artists, 1,741 albums, 19,443 songs).
// A rebuilt index's ids mean other items: its owner closes it (the library
// update's fence, a rebuild, the console's synthetic library). Portable,
// host-tested (test_library_search). Loop task only.
namespace librarysearch {

enum class Kind : uint8_t { Artist, Album, Song };

inline constexpr int kMaxQuery = 24;  // bytes: 'a'-'z' and ' '
inline constexpr int kMaxWords = 6;   // typed words
// live()'s bits: 'a' + k is bit k; then the space and delete (the grid's
// cells 26 and 27 have the same numbers).
inline constexpr uint32_t kKeyLetters = (1u << 26) - 1;
inline constexpr uint32_t kKeySpace = 1u << 26;
inline constexpr uint32_t kKeyDelete = 1u << 27;
inline constexpr uint32_t kMaxRanked = 500;  // the results list's rows at most

class Search {
public:
  using AllocFn = void* (*)(size_t bytes);
  using FreeFn = void (*)(void* p);

  explicit Search(AllocFn alloc = nullptr, FreeFn release = nullptr);
  ~Search();
  Search(const Search&) = delete;
  Search& operator=(const Search&) = delete;

  enum class Open : uint8_t {
    Ok,        // held: the precompute runs (busy() until step() ends it), the query is ""
    NoMemory,  // no block: nothing held (isOpen() false)
  };
  // Carves the block for `index` (held by pointer: it must outlive the
  // search or be closed first) and starts the precompute. Anything held is
  // let go first. An index that isn't ready() has no items: no keys.
  Open open(const LibraryIndex& index);
  // Lets go of the block: nothing held, the query "".
  void close();
  bool isOpen() const;
  // Open over this index: the same object, counts and buildStamp().
  bool over(const LibraryIndex& index) const;
  // The block's size: 0 when nothing is held.
  size_t bytes() const;

  // Does about `items` items' work (an item: an artist, an album or a song
  // looked at; 0 counts as 1) and returns true when nothing is left: the
  // answers below are the query's. Nothing held: true. An index that
  // changed under it (not ready, or other counts or buildStamp(): its owner
  // should have closed the search first) stops it here and in rank(): no
  // keys, no results, no name read by a stale id.
  bool step(uint32_t items);
  bool busy() const;

  // The query: 'a'-'z' and ' ', at most kMaxQuery bytes, NUL-terminated.
  const char* query() const;
  int length() const;
  // Appends `c` ('a'-'z' or ' ') when it is live now (not busy, and its bit
  // in live()) and starts the work. False: refused, nothing changed.
  bool type(char c);
  // Drops the last byte and starts the work (from a prefix's relaxed set
  // when one is held, else the masks; the last space typed, erased, gives
  // back the keys before it, no work: busy() stays false). False: empty or
  // busy.
  bool erase();
  // To "": its answers are the precompute's (no work, once that is done).
  // A work running is dropped.
  void clear();
  // Changes whenever the query changes or open() carves again: a results
  // page keeps it in its ref and shows nothing when it differs. 0 when
  // nothing is open; an open() starts it at one past the replaced block's
  // (1 with none), so it repeats only across a close(), which the owner
  // makes with no results page left.
  uint32_t generation() const;

  // The answers: the query's once !busy() (before that, the last finished
  // query's; nothing open: 0).
  uint32_t live() const;   // kKey* bits
  uint32_t count() const;  // results (the empty query: 0)
  uint32_t count(Kind k) const;

  // Puts the results in the list's order (above), at most kMaxRanked. False
  // (nothing ranked): busy, or no results. A few ms: two passes over each
  // kind's view with a bitmap test each.
  bool rank();
  uint32_t ranked() const;  // rows rank() made (0 until then; a change of the query drops them)
  struct Item {
    Kind kind;
    uint32_t id;  // the artist's, album's or track's id in the index
  };
  Item at(uint32_t row) const;  // row < ranked() (else {Artist, LibraryIndex::kNone})

  // Where the query shows in `name` (`len` bytes of UTF-8, the text a row
  // draws; never read past them or a NUL): the byte range [*from, *to) of
  // the first of its words whose folded form starts with one of the typed
  // words, from the first byte of the code point its first letter comes
  // from to the end of the last code point the longest such typed word
  // covers (and any code points after it that fold to nothing: an NFD accent
  // stays with its letter; "s" in "Straße" covers the S, "stras" the whole ß
  // its last s is half of, "strasse" through the e). False: no word of it
  // starts with a typed word (or the query is empty).
  bool highlight(const char* name, size_t len, size_t* from, size_t* to) const;

  // For the console: the last finished work's items looked at and names
  // read (a song's name: its title; its secondary names: once per run of
  // songs that share them).
  uint32_t lastItems() const;
  uint32_t lastNames() const;

private:
  // The engine's own: defined by LibrarySearch.cpp (members may be added;
  // the public API above is what the UI codes against).
  struct State;
  AllocFn allocFn_;
  FreeFn freeFn_;
  State* s_ = nullptr;  // the engine's state, in the block from allocFn_ (nullptr: nothing open)
};

}  // namespace librarysearch
