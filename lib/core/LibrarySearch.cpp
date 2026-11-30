// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#include "LibrarySearch.h"

#include <cstdlib>
#include <cstring>
#include <new>

#include "LibraryText.h"
#include "TextFold.h"

namespace librarysearch {

namespace {

void* defaultAlloc(size_t n) { return std::malloc(n); }
void defaultFree(void* p) { std::free(p); }

// ---- the words (the header's "Words") ----

// What a byte of folded text is to a word (a code point's Full replacement
// is such bytes too, all ASCII): its unit, 'a'-'z' (A-Z lowered) or
// '0'-'9'; kJoin for the apostrophe, which joins what is on either side
// ("Can't" is "cant"); kSplit for everything else (NUL, spaces,
// punctuation, the '?' of a letter Full folding can't spell, and the bytes
// from 0x80 a replacement never has), which ends a word.
constexpr uint8_t kSplit = 0;
constexpr uint8_t kJoin = 1;
struct UnitTable {
  uint8_t of[256];
  constexpr UnitTable() : of{} {
    for (int c = 0; c < 256; ++c) {
      uint8_t u = kSplit;
      if (c >= 'a' && c <= 'z') u = static_cast<uint8_t>(c);
      if (c >= 'A' && c <= 'Z') u = static_cast<uint8_t>(c - 'A' + 'a');
      if (c >= '0' && c <= '9') u = static_cast<uint8_t>(c);
      if (c == '\'') u = kJoin;
      of[c] = u;
    }
  }
};
constexpr UnitTable kUnits{};

// The phone's keys (the header's "Phone keys"): a letter unit's key, '2'-'9'
// (phoneLetters()'s), and 0 for a digit unit (no key types one). On the
// phone's keys a typed word's byte is compared with this, in letters with
// the unit itself.
struct KeyTable {
  uint8_t of[128];  // a unit (below 0x80) to its key
  constexpr KeyTable() : of{} {
    for (char k = '2'; k <= '9'; ++k) {
      for (int l = 0; l < 26; ++l) {
        if (phoneLetters(k) >> l & 1u) of['a' + l] = static_cast<uint8_t>(k);
      }
    }
  }
};
constexpr KeyTable kKeys{};
static_assert(kKeys.of['a'] == '2' && kKeys.of['s'] == '7' && kKeys.of['z'] == '9' && kKeys.of['0'] == 0 &&
                  kKeys.of['9'] == 0,
              "a letter's key; no key for a digit");

// Units are 'a'-'z' or '0'-'9' (the digits sort below 'a'): only a letter
// has a key, a kKey bit.
inline bool isLetter(uint8_t u) { return u >= 'a'; }
inline uint32_t letterBit(uint8_t u) { return 1u << (u - 'a'); }
// The byte a typed word has where it matches the unit `u`: the unit itself,
// or on the phone's keys its key (0, which no typed byte is, for a digit).
inline uint8_t byteFor(uint8_t u, bool phone) { return phone ? kKeys.of[u] : u; }
inline uint32_t lowest(uint32_t m) { return static_cast<uint32_t>(__builtin_ctz(m)); }
// Bits `bit` and up of a word (none when bit is 32).
inline uint32_t from(uint32_t bit) { return bit < 32 ? ~((1u << bit) - 1) : 0u; }

// Walks the words of [s, end) (end nullptr: up to the NUL; a title's slice
// is never read past `end`) a unit at a time: v.first(u) at each word's
// first unit says whether the visitor wants the rest of it, v.next(u) gives
// each further unit while it does (and says whether it still does), v.last()
// ends a word it still wanted. A code point past ASCII is its Full
// replacement's bytes; "" adds nothing, so it joins (a combining mark, a soft
// hyphen). Inlined into each visitor: the loop every name read runs.
template <typename V>
inline void walk(const char* s, const char* end, V& v) {
  const char* rep = nullptr;  // what is left of a code point's replacement
  bool in = false, want = false;
  for (;;) {
    uint8_t b;
    if (rep) {
      b = static_cast<uint8_t>(*rep);
      if (!b) {
        rep = nullptr;
        continue;
      }
      ++rep;
    } else {
      if (in && !want) {
        // The rest of a word the visitor is done with, its ASCII at a byte a
        // step (most of a name's words: no typed word starts them).
        while (s != end) {
          const uint8_t c = static_cast<uint8_t>(*s);
          if (c == 0 || c >= 0x80 || kUnits.of[c] == kSplit) break;
          ++s;
        }
      }
      if (s == end) break;
      b = static_cast<uint8_t>(*s);
      if (!b) break;
      if (b >= 0x80) {
        rep = textfold::replacement(textfold::decode(s, end), textfold::Mode::Full);
        if (!rep) rep = "?";  // (Full mode has one for every code point past ASCII)
        continue;
      }
      ++s;
    }
    const uint8_t u = kUnits.of[b];
    if (u == kJoin) continue;
    if (u == kSplit) {
      if (in && want) v.last();
      in = false;
      continue;
    }
    if (!in) {
      in = true;
      want = v.first(u);
    } else if (want) {
      want = v.next(u);
    }
  }
  if (in && want) v.last();
}

// textfold::sortName()'s articles and its rule, over a slice: one of them
// (its ASCII letters in any case) at the very start, a space, and more text
// after the spaces. Then a name's second word leads too (the header's
// "Order": "The Lantern Choir" leads for "l").
constexpr const char* kArticles[] = {"the", "el", "la", "los", "las", "le", "les"};

char lowerAscii(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

bool hasArticle(const char* s, const char* end) {
  for (const char* a : kArticles) {
    size_t i = 0;
    while (a[i] && (!end || s + i < end) && lowerAscii(s[i]) == a[i]) ++i;
    if (a[i]) continue;
    const char* p = s + i;
    if ((end && p >= end) || *p != ' ') continue;
    while ((!end || p < end) && *p == ' ') ++p;
    return (!end || p < end) && *p != 0;
  }
  return false;
}

// A query's typed words (the header's "Matching"), NUL-padded: a word's NUL
// ends a comparison at its length, so a name's word is compared on its
// first kMaxQuery + 1 units at most. On the phone's keys a typed word's
// bytes are keys: a name's unit matches one by its key (byteFor()).
struct Typed {
  char w[kMaxWords][kMaxQuery + 1];
  uint32_t initial[kMaxWords];  // the letters each one's first byte stands for (kKey bits: a key's 3 or 4)
  uint32_t n;                   // how many (a trailing space starts none)
  uint32_t all;                 // word j is bit j
  uint32_t last;                // the last one's bit
  uint32_t initials;            // their first letters, together
  uint32_t longs;               // the ones of two bytes or more
  // A one-byte first word's letters, letter l as bit l + 1 (against the
  // masks' lead fields: a letter + 1, 0 none); 0 otherwise.
  uint32_t lead;
  bool trailing;  // the query ends with a space
  bool phone;     // its bytes are the phone's keys

  // Whether every typed word's first byte stands for the first letter of
  // one of the words in `m` (an item's masks: its words' first letters).
  // A key is several letters: each word on its own, as their union isn't
  // all of them.
  bool fits(uint32_t m) const {
    if (!phone) return (initials & ~m) == 0;
    for (uint32_t j = 0; j < n; ++j) {
      if (!(initial[j] & m)) return false;
    }
    return true;
  }

  void parse(const char* q, uint32_t len, bool keys) {
    std::memset(w, 0, sizeof(w));
    phone = keys;
    n = all = last = initials = longs = lead = 0;
    uint32_t k = 0;  // the bytes of the word being read
    for (uint32_t i = 0; i < len; ++i) {
      if (q[i] == ' ') {
        if (k && n < static_cast<uint32_t>(kMaxWords)) ++n;
        k = 0;
      } else if (n < static_cast<uint32_t>(kMaxWords) && k < static_cast<uint32_t>(kMaxQuery)) {
        w[n][k++] = q[i];
      }
    }
    if (k && n < static_cast<uint32_t>(kMaxWords)) ++n;
    trailing = len > 0 && q[len - 1] == ' ';
    for (uint32_t j = 0; j < n; ++j) {
      const char c = w[j][0];
      initial[j] = phone ? phoneLetters(c) : letterBit(static_cast<uint8_t>(c));
      initials |= initial[j];
      if (w[j][1]) longs |= 1u << j;
    }
    all = (1u << n) - 1;
    last = n ? 1u << (n - 1) : 0;
    if (n && !w[0][1]) lead = initial[0] << 1;
  }
};

// One text's words against the typed words: which typed words start one of
// them (hits), the letters that follow the last typed word where it starts
// one (after: the next keys), and whether the first typed word starts the
// text's first word, or its second after an article (lead).
struct Match {
  const Typed& t;
  const bool article;
  const bool phone;  // t.phone (read once a name)
  uint32_t hits = 0, after = 0;
  bool lead = false;
  int word = -1;       // the word being read
  uint32_t alive = 0;  // the typed words its units have matched so far
  uint32_t pos = 0;    // its units so far

  Match(const Typed& typed, bool art) : t(typed), article(art), phone(typed.phone) {}
  void done(uint32_t complete, uint8_t next) {
    hits |= complete;
    if ((complete & 1u) && (word == 0 || (word == 1 && article))) lead = true;
    if ((complete & t.last) && isLetter(next)) after |= letterBit(next);
  }
  bool step(uint8_t u) {
    const uint8_t b = byteFor(u, phone);
    uint32_t keep = 0, complete = 0;
    for (uint32_t m = alive; m; m &= m - 1) {
      const uint32_t j = lowest(m);
      const uint8_t c = static_cast<uint8_t>(t.w[j][pos]);
      if (!c) {
        complete |= 1u << j;  // typed word j ended before this unit: it starts the word
      } else if (c == b) {
        keep |= 1u << j;
      }
    }
    if (complete) done(complete, u);
    alive = keep;
    ++pos;
    return keep != 0;
  }
  bool first(uint8_t u) {
    ++word;
    if (!isLetter(u) || !(t.initials & letterBit(u))) return false;
    alive = t.all;
    pos = 0;
    return step(u);
  }
  bool next(uint8_t u) { return step(u); }
  void last() {
    uint32_t complete = 0;
    for (uint32_t m = alive; m; m &= m - 1) {
      const uint32_t j = lowest(m);
      if (!t.w[j][pos]) complete |= 1u << j;
    }
    if (complete) done(complete, 0);
  }
};

// A text's words for the masks: their first letters, the first word's and
// (after an article) the second's; for an own name, the letter pairs its
// words start with too (the bigram: a one-letter query's next keys).
struct Initials {
  uint32_t* const bigram;  // nullptr: a secondary text's (no pairs)
  const bool article;
  uint32_t letters = 0;
  uint32_t lead = 0, lead2 = 0;  // a letter + 1; 0: none (no word, or a digit first)
  int word = -1;
  uint8_t at = 0;  // the word's first letter

  Initials(uint32_t* pairs, bool art) : bigram(pairs), article(art) {}
  bool first(uint8_t u) {
    ++word;
    if (!isLetter(u)) return false;  // a digit: no key types it
    letters |= letterBit(u);
    if (word == 0) lead = static_cast<uint32_t>(u - 'a') + 1;
    if (word == 1 && article) lead2 = static_cast<uint32_t>(u - 'a') + 1;
    at = u;
    return bigram != nullptr;
  }
  bool next(uint8_t u) {
    if (isLetter(u)) bigram[at - 'a'] |= letterBit(u);
    return false;
  }
  void last() {}
};

// spell()'s: a text's words against the typed words not spelled yet (each
// compared as Match compares), each one written over its bytes in `out`
// (from its first byte, at[j]) as the first units of the first word it
// starts: as many as it has bytes, letters all (a key matches no digit).
struct Spell {
  const Typed& t;
  const bool phone;
  char* const out;
  const uint32_t* const at;
  const size_t room;  // out's bytes before its NUL (the cut)
  uint32_t pending;   // the typed words not spelled yet
  uint32_t alive = 0, pos = 0;
  char units[kMaxQuery];  // the word's units so far (no typed word is longer)

  Spell(const Typed& typed, char* buf, const uint32_t* starts, size_t bytes)
      : t(typed), phone(typed.phone), out(buf), at(starts), room(bytes), pending(typed.all) {}
  // Typed words `done` end here: the units so far are theirs.
  void spelled(uint32_t done) {
    for (uint32_t m = done; m; m &= m - 1) {
      const uint32_t j = lowest(m);
      for (uint32_t k = 0; k < pos && at[j] + k < room; ++k) out[at[j] + k] = units[k];
    }
    pending &= ~done;
  }
  bool step(uint8_t u) {
    const uint8_t b = byteFor(u, phone);
    uint32_t keep = 0, done = 0;
    for (uint32_t m = alive; m; m &= m - 1) {
      const uint32_t j = lowest(m);
      const uint8_t c = static_cast<uint8_t>(t.w[j][pos]);
      if (!c) {
        done |= 1u << j;
      } else if (c == b) {
        keep |= 1u << j;
      }
    }
    if (done) spelled(done);
    alive = keep;
    if (pos < static_cast<uint32_t>(kMaxQuery)) units[pos] = static_cast<char>(u);
    ++pos;
    return keep != 0;
  }
  bool first(uint8_t u) {
    if (!pending) return false;
    alive = pending;
    pos = 0;
    return step(u);
  }
  bool next(uint8_t u) { return step(u); }
  void last() {
    uint32_t done = 0;
    for (uint32_t m = alive; m; m &= m - 1) {
      const uint32_t j = lowest(m);
      if (!t.w[j][pos]) done |= 1u << j;
    }
    if (done) spelled(done);
  }
};

}  // namespace

// The engine's state, at the front of its block (Search::open() carves the
// rest after it). Items: artists [0, nA), albums [nA, songs), songs [songs,
// n), an item's bit in a bitmap at [i >> 5] >> (i & 31).
struct Search::State {
  // An item's two masks: kKey bits 0-25, and in bits 27-31 a lead letter + 1
  // (0: none).
  struct Masks {
    uint32_t own;  // its own words' first letters; its first word's letter
    uint32_t sec;  // its secondary words' first letters; its second word's after an article
  };
  static constexpr int kLeadShift = 27;
  // Whether a mask's lead letter (its lead field) is one of a typed lead's
  // letters (Typed::lead: letter l as bit l + 1, so a field of 0, none, is
  // never one).
  static bool leads(uint32_t lead, uint32_t mask) { return lead >> (mask >> kLeadShift) & 1u; }
  enum class Phase : uint8_t {
    Idle,
    Fold,    // the precompute: every item's names folded once, into its masks
    Match,   // a query's results, from the candidates (the relaxed set of a prefix, or every item)
    Spaced,  // a space typed: the results stay, the keys come from the masks
  };

  const LibraryIndex* index = nullptr;
  uint64_t stamp = 0;
  uint32_t nA = 0, nB = 0, nT = 0;
  uint32_t songs = 0, n = 0;
  uint32_t words = 0;  // a bitmap's u32s
  size_t bytes = 0;    // the block's

  // The block's parts.
  Masks* masks = nullptr;
  // The relaxed sets (every typed word starts a word): relaxed[cur] is the
  // query's once its work ends, the other the candidates' it came from.
  uint32_t* relaxed[2] = {nullptr, nullptr};
  int32_t relaxedOf[2] = {-1, -1};  // the query prefix's length each is the relaxed set of; -1: none
  uint32_t cur = 0;
  uint32_t* results = nullptr;  // S
  // L: the results whose first word (after an article, its second) the
  // first typed word starts.
  uint32_t* leading = nullptr;
  uint32_t* rows = nullptr;     // rank()'s: kind << 30 | id

  // The precompute's.
  uint32_t ownLetters = 0;  // every own word's first letter: the empty query's keys
  uint32_t anyLetters = 0;  // and every secondary word's: the most a trailing space's keys can be
  uint32_t bigram[26] = {};

  // The query.
  char query[kMaxQuery + 1] = {};
  bool phone = false;  // its bytes are the phone's keys (setPhone())
  uint32_t len = 0;
  Typed typed = {};
  uint32_t generation = 0;

  // The work.
  Phase phase = Phase::Idle;
  uint32_t at = 0;   // Fold: the next item; Match, Spaced: the bitmap word
  uint32_t bit = 0;  // Match, Spaced: the next bit of it
  const uint32_t* candidates = nullptr;  // Match: nullptr, every item
  uint32_t into = 0;                     // Match: the relaxed set written
  uint32_t accR = 0, accS = 0, accL = 0;  // Match: the word's bits so far
  bool nextKeys = false;  // Match: the keys from the letters after the last typed word (else the masks or the bigram)
  uint32_t workKeys = 0;
  uint32_t workCounts[3] = {}, workLeads[3] = {};
  uint32_t workItems = 0, workNames = 0;
  // Runs of items that share their secondary words, read once a run: a
  // song's while its album and own artist stay the same, an album's while
  // its artist line does. Fold: A the words' letters; Match: A the hits, B
  // the letters after the last typed word.
  bool songRun = false, lineRun = false;
  uint32_t runAlbum = 0, runArtist = 0;
  const char* runLine = nullptr;
  uint32_t songA = 0, songB = 0, lineA = 0, lineB = 0;

  // The answers: the last finished work's.
  uint32_t keys = 0;
  uint32_t counts[3] = {}, leadCounts[3] = {};
  uint32_t lastItems = 0, lastNames = 0;
  uint32_t ranked = 0;
  // The keys before the last space typed, and the length it was typed at
  // (-1: none): erasing that space gives them back, no work.
  uint32_t spaceKeys = 0;
  int32_t spaceAt = -1;

  uint32_t total() const { return counts[0] + counts[1] + counts[2]; }
  // The index is still the one the block was carved for (its owner closes
  // the search before it clears or rebuilds it; if it didn't, the ids would
  // be out of range).
  bool valid() const {
    const LibraryIndex& ix = *index;
    return n == 0 || (ix.ready() && ix.artistCount() == nA && ix.albumCount() == nB && ix.trackCount() == nT &&
                      ix.buildStamp() == stamp);
  }
  // Stops at an index that changed under it: no keys, no results.
  void lost();
  uint32_t keysFor(uint32_t letters) const;
  uint32_t pairsAfter(uint32_t letters) const;
  void changed();
  void toEmpty();
  void restart();
  void startFold();
  void fold(uint32_t& budget);
  void startMatch();
  void match(uint32_t& budget);
  void look(uint32_t i, uint32_t mbit);
  void ownWords(const char* s, const char* end, const Masks& mk, uint32_t* hits, uint32_t* after, bool* lead);
  void lineWords(const char* line, uint32_t* hits, uint32_t* after);
  void songWords(uint32_t t, const LibraryIndex::Track& tr, uint32_t* hits, uint32_t* after);
  void startSpaced();
  void spaced(uint32_t& budget);
};

// The keys for `letters` (those the work found) under the header's rules:
// a letter while there is room for it; the space when the query has a word
// and doesn't end in a space, has fewer than kMaxWords words, room for the
// space and a letter after it, and results; delete when it isn't empty.
uint32_t Search::State::keysFor(uint32_t letters) const {
  const uint32_t maxLen = static_cast<uint32_t>(kMaxQuery);
  uint32_t k = len + 1 <= maxLen ? letters & kKeyLetters : 0;
  if (len > 0 && !typed.trailing && typed.n < static_cast<uint32_t>(kMaxWords) && len + 2 <= maxLen && total() > 0) {
    k |= kKeySpace;
  }
  if (len > 0) k |= kKeyDelete;
  return k;
}

// The letters that follow any of `letters` at the start of an own word (the
// bigram's rows together): the next keys of a query of one letter, or of
// one phone key (its letters).
uint32_t Search::State::pairsAfter(uint32_t letters) const {
  uint32_t k = 0;
  for (uint32_t m = letters & kKeyLetters; m; m &= m - 1) k |= bigram[lowest(m)];
  return k;
}

// The query changed: its rows go, its answers are owed (the old ones stand
// until its work ends).
void Search::State::changed() {
  if (++generation == 0) generation = 1;
  ranked = 0;
  typed.parse(query, len, phone);
}

void Search::State::lost() {
  phase = Phase::Idle;
  n = words = 0;  // nothing read again (valid() holds: no items)
  ownLetters = anyLetters = 0;  // and no key after a clear() either
  std::memset(bigram, 0, sizeof(bigram));
  keys = 0;
  for (int k = 0; k < 3; ++k) counts[k] = leadCounts[k] = 0;
  ranked = 0;
  relaxedOf[0] = relaxedOf[1] = -1;
  spaceAt = -1;
}

// The empty query's answers, the precompute's: its letters, no results.
void Search::State::toEmpty() {
  phase = Phase::Idle;
  for (int k = 0; k < 3; ++k) counts[k] = leadCounts[k] = 0;
  keys = keysFor(ownLetters);
  lastItems = lastNames = 0;
}

// To "" (clear(), setPhone()): no relaxed set or space held, the generation
// moved, a work running dropped and the precompute's answers; the
// precompute itself, if it still runs, carries on (its end gives them).
void Search::State::restart() {
  relaxedOf[0] = relaxedOf[1] = -1;
  spaceAt = -1;
  len = 0;
  query[0] = 0;
  changed();
  if (phase != Phase::Fold) toEmpty();
}

void Search::State::startFold() {
  phase = Phase::Fold;
  at = 0;
  workItems = workNames = 0;
  songRun = lineRun = false;
  ownLetters = anyLetters = 0;
  std::memset(bigram, 0, sizeof(bigram));
}

void Search::State::fold(uint32_t& budget) {
  const LibraryIndex& ix = *index;
  while (at < n) {
    if (!budget) return;
    --budget;
    const uint32_t i = at++;
    ++workItems;
    const char* s;
    const char* end = nullptr;
    if (i < nA) {
      s = ix.artistName(i);
    } else if (i < songs) {
      s = ix.albumName(i - nA);
    } else {
      const LibraryIndex::Track& tr = ix.track(i - songs);
      s = ix.str(tr.title);
      end = s + tr.titleLen;
    }
    Initials own(bigram, hasArticle(s, end));
    walk(s, end, own);
    ++workNames;
    uint32_t sec = 0;
    if (i >= nA && i < songs) {
      const char* line = librarytext::albumArtist(ix, i - nA);
      if (!lineRun || line != runLine) {
        Initials of(nullptr, false);
        walk(line, nullptr, of);
        ++workNames;
        lineRun = true;
        runLine = line;
        lineA = of.letters;
      }
      sec = lineA;
    } else if (i >= songs) {
      const uint32_t t = i - songs;
      const LibraryIndex::Track& tr = ix.track(t);
      if (!songRun || tr.album != runAlbum || tr.trackArtist != runArtist) {
        Initials of(nullptr, false);
        walk(librarytext::trackArtist(ix, t), nullptr, of);
        walk(ix.albumName(tr.album), nullptr, of);
        workNames += 2;
        songRun = true;
        runAlbum = tr.album;
        runArtist = tr.trackArtist;
        songA = of.letters;
      }
      sec = songA;
    }
    masks[i].own = own.letters | own.lead << kLeadShift;
    masks[i].sec = sec | own.lead2 << kLeadShift;
    ownLetters |= own.letters;
    anyLetters |= own.letters | sec;
  }
  // Done: the query is "" (type() waits for this; clear() leaves "" as it is).
  phase = Phase::Idle;
  keys = keysFor(ownLetters);
  lastItems = workItems;
  lastNames = workNames;
}

void Search::State::startMatch() {
  // The candidates: the relaxed set of the longest prefix held (a query only
  // narrows it as it grows), else every item.
  int src = -1;
  for (int k = 0; k < 2; ++k) {
    if (relaxedOf[k] > 0 && static_cast<uint32_t>(relaxedOf[k]) <= len && (src < 0 || relaxedOf[k] > relaxedOf[src])) {
      src = k;
    }
  }
  candidates = src >= 0 ? relaxed[src] : nullptr;
  into = src >= 0 ? static_cast<uint32_t>(1 - src) : cur ^ 1u;
  relaxedOf[into] = -1;
  phase = Phase::Match;
  at = bit = 0;
  accR = accS = accL = 0;
  // One letter alone: the bigram has its next keys; a trailing space's come
  // from the masks.
  nextKeys = !typed.trailing && !(typed.n == 1 && typed.longs == 0);
  workKeys = 0;
  for (int k = 0; k < 3; ++k) workCounts[k] = workLeads[k] = 0;
  workItems = workNames = 0;
  songRun = lineRun = false;
}

void Search::State::match(uint32_t& budget) {
  uint32_t* const r = relaxed[into];
  const uint32_t tail = n & 31u;
  // Typed words of one byte each and no letters to look for after them (a
  // first letter or key, or a trailing space): the masks say everything, in
  // a loop of its own (every search's first key runs it over every item).
  const bool masksOnly = !nextKeys && typed.longs == 0;
  const uint32_t initials = typed.initials, lead = typed.lead;
  while (at < words) {
    const uint32_t every = (at + 1 == words && tail) ? (1u << tail) - 1 : ~0u;
    uint32_t cand = (candidates ? candidates[at] : every) & from(bit);
    if (masksOnly) {
      const Masks* const mw = masks + at * 32;
      while (cand) {
        if (!budget) return;
        --budget;
        const uint32_t b = lowest(cand);
        cand &= cand - 1;
        bit = b + 1;
        ++workItems;
        const Masks mk = mw[b];
        if (!typed.fits(mk.own | mk.sec)) continue;
        const uint32_t mbit = 1u << b;
        accR |= mbit;
        const bool hit = (mk.own & initials) != 0;  // (one byte a word: the union says whether one starts an own word)
        if (hit) {
          accS |= mbit;
          const uint32_t i = at * 32 + b;
          const uint32_t kind = i < nA ? 0 : i < songs ? 1 : 2;
          ++workCounts[kind];
          if (leads(lead, mk.own) || leads(lead, mk.sec)) {
            accL |= mbit;
            ++workLeads[kind];
          }
        }
        if (typed.trailing) workKeys |= hit ? mk.own | mk.sec : mk.own;
      }
    }
    while (cand) {
      if (!budget) return;
      --budget;
      const uint32_t b = lowest(cand);
      cand &= cand - 1;
      bit = b + 1;
      look(at * 32 + b, 1u << b);
    }
    r[at] = accR;
    results[at] = accS;
    leading[at] = accL;
    accR = accS = accL = 0;
    ++at;
    bit = 0;
  }
  relaxedOf[into] = static_cast<int32_t>(len);
  cur = into;
  for (int k = 0; k < 3; ++k) {
    counts[k] = workCounts[k];
    leadCounts[k] = workLeads[k];
  }
  const bool alone = !nextKeys && !typed.trailing;  // one letter or key: the bigram
  keys = keysFor(alone ? pairsAfter(typed.initial[0]) : workKeys);
  lastItems = workItems;
  lastNames = workNames;
  phase = Phase::Idle;
}

// Item i against the query: its R, S and L bits into the word's, its kind's
// counts, its next keys. The masks first (a typed word whose first letter
// (on the phone's keys: every letter of its first key) starts none of its
// words rules it out; a one-byte typed word's hits are the masks'); the
// names only where they can't say.
void Search::State::look(uint32_t i, uint32_t mbit) {
  ++workItems;
  const Masks mk = masks[i];
  if (!typed.fits(mk.own | mk.sec)) return;
  // The typed words whose first letter (on the phone's keys: a letter of its
  // first key) starts an own (a secondary) word.
  uint32_t ownCan = 0, secCan = 0;
  for (uint32_t j = 0; j < typed.n; ++j) {
    if (mk.own & typed.initial[j]) ownCan |= 1u << j;
    if (mk.sec & typed.initial[j]) secCan |= 1u << j;
  }
  // The secondary words' next keys count only when another typed word may
  // start an own word.
  const bool readOwn = (ownCan & typed.longs) || (nextKeys && (ownCan & typed.last));
  const bool readSec = (secCan & typed.longs) || (nextKeys && (secCan & typed.last) && (ownCan & ~typed.last));
  uint32_t oh = ownCan & ~typed.longs, oa = 0, sh = secCan & ~typed.longs, sa = 0;
  bool lead = leads(typed.lead, mk.own) || leads(typed.lead, mk.sec);
  const LibraryIndex& ix = *index;
  uint32_t kind;
  if (i < nA) {
    kind = 0;
    if (readOwn) ownWords(ix.artistName(i), nullptr, mk, &oh, &oa, &lead);
  } else if (i < songs) {
    kind = 1;
    const uint32_t b = i - nA;
    if (readOwn) ownWords(ix.albumName(b), nullptr, mk, &oh, &oa, &lead);
    if (readSec) lineWords(librarytext::albumArtist(ix, b), &sh, &sa);
  } else {
    kind = 2;
    const uint32_t t = i - songs;
    const LibraryIndex::Track& tr = ix.track(t);
    if (readOwn) {
      const char* s = ix.str(tr.title);
      ownWords(s, s + tr.titleLen, mk, &oh, &oa, &lead);
    }
    if (readSec) songWords(t, tr, &sh, &sa);
  }
  // Not in R: nor are its next keys any (they need every typed word to start a word).
  if ((oh | sh) != typed.all) return;
  accR |= mbit;
  if (oh) {
    accS |= mbit;
    ++workCounts[kind];
    if (lead) {
      accL |= mbit;
      ++workLeads[kind];
    }
  }
  if (nextKeys) {
    workKeys |= oa;
    if (oh & ~typed.last) workKeys |= sa;
  } else if (typed.trailing) {
    workKeys |= mk.own & kKeyLetters;
    if (oh) workKeys |= mk.sec & kKeyLetters;
  }
}

void Search::State::ownWords(const char* s, const char* end, const Masks& mk, uint32_t* hits, uint32_t* after,
                             bool* lead) {
  Match m(typed, (mk.sec >> kLeadShift) != 0);  // a second word's lead letter: an article first
  walk(s, end, m);
  ++workNames;
  *hits = m.hits;
  *after = m.after;
  *lead = m.lead;
}

void Search::State::lineWords(const char* line, uint32_t* hits, uint32_t* after) {
  if (!lineRun || line != runLine) {
    Match m(typed, false);
    walk(line, nullptr, m);
    ++workNames;
    lineRun = true;
    runLine = line;
    lineA = m.hits;
    lineB = m.after;
  }
  *hits = lineA;
  *after = lineB;
}

void Search::State::songWords(uint32_t t, const LibraryIndex::Track& tr, uint32_t* hits, uint32_t* after) {
  if (!songRun || tr.album != runAlbum || tr.trackArtist != runArtist) {
    Match m(typed, false);
    walk(librarytext::trackArtist(*index, t), nullptr, m);
    walk(index->albumName(tr.album), nullptr, m);
    workNames += 2;
    songRun = true;
    runAlbum = tr.album;
    runArtist = tr.trackArtist;
    songA = m.hits;
    songB = m.after;
  }
  *hits = songA;
  *after = songB;
}

void Search::State::startSpaced() {
  phase = Phase::Spaced;
  at = bit = 0;
  workKeys = 0;
  workItems = workNames = 0;
}

// A space typed: R, S, L and the counts are the query's already; the keys
// are the first letters of R's own words and of S's secondary ones, from
// the masks, until they are every letter there is.
void Search::State::spaced(uint32_t& budget) {
  const uint32_t* const r = relaxed[cur];
  const uint32_t every = anyLetters & kKeyLetters;
  while (at < words) {
    if (bit == 0 && (workKeys & every) == every) break;  // (at a word's start, so any budget stops alike)
    uint32_t cand = r[at] & from(bit);
    const uint32_t s = results[at];
    while (cand) {
      if (!budget) return;
      --budget;
      const uint32_t b = lowest(cand);
      cand &= cand - 1;
      bit = b + 1;
      ++workItems;
      const Masks mk = masks[at * 32 + b];
      workKeys |= mk.own;
      if (s >> b & 1u) workKeys |= mk.sec;
    }
    ++at;
    bit = 0;
  }
  keys = keysFor(workKeys);
  lastItems = workItems;
  lastNames = 0;
  phase = Phase::Idle;
}

// ---- Search ----

Search::Search(AllocFn alloc, FreeFn release)
    : allocFn_(alloc ? alloc : defaultAlloc), freeFn_(release ? release : defaultFree) {}

Search::~Search() { close(); }

Search::Open Search::open(const LibraryIndex& index) {
  const uint32_t carried = s_ ? s_->generation : 0;
  close();
  const bool ready = index.ready();
  const uint32_t nA = ready ? index.artistCount() : 0;
  const uint32_t nB = ready ? index.albumCount() : 0;
  const uint32_t nT = ready ? index.trackCount() : 0;
  const uint64_t items = static_cast<uint64_t>(nA) + nB + nT;
  if (items >= (1u << 30)) return Open::NoMemory;  // (an id is 30 bits in a ranked row)
  const uint32_t n = static_cast<uint32_t>(items);
  const uint32_t words = (n + 31) / 32;
  const uint64_t head = (sizeof(State) + 7) & ~static_cast<uint64_t>(7);
  const uint64_t bytes = head + static_cast<uint64_t>(n) * sizeof(State::Masks) +
                         static_cast<uint64_t>(words) * 4 * sizeof(uint32_t) + kMaxRanked * sizeof(uint32_t);
  if (bytes > static_cast<uint64_t>(static_cast<size_t>(-1))) return Open::NoMemory;
  void* block = allocFn_(static_cast<size_t>(bytes));
  if (!block) return Open::NoMemory;
  State* st = new (block) State();
  st->index = &index;
  st->stamp = index.buildStamp();
  st->nA = nA;
  st->nB = nB;
  st->nT = nT;
  st->songs = nA + nB;
  st->n = n;
  st->words = words;
  st->bytes = static_cast<size_t>(bytes);
  char* p = static_cast<char*>(block) + head;
  st->masks = reinterpret_cast<State::Masks*>(p);
  p += static_cast<size_t>(n) * sizeof(State::Masks);
  st->relaxed[0] = reinterpret_cast<uint32_t*>(p);
  st->relaxed[1] = st->relaxed[0] + words;
  st->results = st->relaxed[1] + words;
  st->leading = st->results + words;
  st->rows = st->leading + words;
  // One past the block it replaces (a results page's ref of that one
  // never matches), from 1; never 0, nothing open's.
  st->generation = carried + 1 == 0 ? 1 : carried + 1;
  st->startFold();
  s_ = st;
  return Open::Ok;
}

void Search::close() {
  State* st = s_;
  if (!st) return;
  s_ = nullptr;
  st->~State();
  freeFn_(st);
}

bool Search::isOpen() const { return s_ != nullptr; }

bool Search::over(const LibraryIndex& index) const {
  const State* st = s_;
  return st && st->index == &index && st->nA == index.artistCount() && st->nB == index.albumCount() &&
         st->nT == index.trackCount() && st->stamp == index.buildStamp();
}

size_t Search::bytes() const { return s_ ? s_->bytes : 0; }

bool Search::step(uint32_t items) {
  State* st = s_;
  if (!st) return true;
  if (st->phase != State::Phase::Idle && !st->valid()) st->lost();
  uint32_t budget = items ? items : 1;
  switch (st->phase) {
    case State::Phase::Fold: st->fold(budget); break;
    case State::Phase::Match: st->match(budget); break;
    case State::Phase::Spaced: st->spaced(budget); break;
    case State::Phase::Idle: break;
  }
  return st->phase == State::Phase::Idle;
}

bool Search::busy() const { return s_ && s_->phase != State::Phase::Idle; }

const char* Search::query() const { return s_ ? s_->query : ""; }

int Search::length() const { return s_ ? static_cast<int>(s_->len) : 0; }

bool Search::type(char c) {
  State* st = s_;
  if (!st || st->phase != State::Phase::Idle) return false;
  uint32_t key = 0;
  if (st->phone) {
    key = phoneLetters(c);  // live when one of its letters is
  } else if (c >= 'a' && c <= 'z') {
    key = 1u << (c - 'a');
  }
  if (c == ' ') key = kKeySpace;
  if (!key || !(st->keys & key)) return false;  // (the keys hold the room and the words' rules too)
  const uint32_t before = st->keys;
  st->query[st->len++] = c;
  st->query[st->len] = 0;
  st->changed();
  if (c == ' ') {
    st->spaceKeys = before;
    st->spaceAt = static_cast<int32_t>(st->len - 1);
    st->startSpaced();
  } else {
    st->startMatch();
  }
  return true;
}

bool Search::erase() {
  State* st = s_;
  if (!st || st->phase != State::Phase::Idle || st->len == 0) return false;
  const char gone = st->query[--st->len];
  st->query[st->len] = 0;
  const int32_t len = static_cast<int32_t>(st->len);
  for (int k = 0; k < 2; ++k) {
    // A longer query's relaxed set is of no use now, but a trailing space's
    // is the query's own (a space adds nothing).
    if (st->relaxedOf[k] > len) st->relaxedOf[k] = gone == ' ' && st->relaxedOf[k] == len + 1 ? len : -1;
  }
  const bool restore = gone == ' ' && st->spaceAt == len;
  if (st->spaceAt >= len) st->spaceAt = -1;
  st->changed();
  if (st->len == 0) {
    st->toEmpty();
  } else if (restore) {
    st->keys = st->spaceKeys;  // the results are the query's already: a space changes none
    st->lastItems = st->lastNames = 0;
  } else {
    st->startMatch();
  }
  return true;
}

void Search::clear() {
  State* st = s_;
  if (!st || st->len == 0) return;  // "" already (the precompute's answers, or owed by it)
  st->restart();
}

void Search::setPhone(bool on) {
  State* st = s_;
  if (!st || st->phone == on) return;
  st->phone = on;  // (before restart(): its parse reads it)
  st->restart();   // (a relaxed set of the other keys' query is no prefix of this one's)
}

bool Search::phone() const { return s_ && s_->phone; }

uint32_t Search::generation() const { return s_ ? s_->generation : 0; }

uint32_t Search::live() const { return s_ ? s_->keys : 0; }

uint32_t Search::count() const { return s_ ? s_->total() : 0; }

uint32_t Search::count(Kind k) const { return s_ ? s_->counts[static_cast<int>(k)] : 0; }

bool Search::rank(uint32_t max) {
  State* st = s_;
  if (!st || st->phase != State::Phase::Idle || st->total() == 0) return false;
  if (!st->valid()) {
    st->lost();
    return false;
  }
  const LibraryIndex& ix = *st->index;
  const uint32_t cap = max < kMaxRanked ? max : kMaxRanked;  // (the rows' room)
  uint32_t made = 0;
  for (uint32_t kind = 0; kind < 3 && made < cap; ++kind) {
    if (!st->counts[kind]) continue;
    const LibraryIndex::Span view = kind == 0 ? ix.artistsAZ() : kind == 1 ? ix.albumsAZ() : ix.allTracks();
    const uint32_t base = kind == 0 ? 0 : kind == 1 ? st->nA : st->songs;
    // The leads in the view's order, then the rest: each pass stops at its
    // count (or the cap).
    for (int pass = 0; pass < 2 && made < cap; ++pass) {
      uint32_t left = pass == 0 ? st->leadCounts[kind] : st->counts[kind] - st->leadCounts[kind];
      for (uint32_t k = 0; k < view.count && left && made < cap; ++k) {
        const uint32_t id = view[k];
        const uint32_t i = base + id;
        const uint32_t w = pass == 0 ? st->leading[i >> 5] : st->results[i >> 5] & ~st->leading[i >> 5];
        if (!(w >> (i & 31) & 1u)) continue;
        st->rows[made++] = kind << 30 | id;
        --left;
      }
    }
  }
  st->ranked = made;
  return made > 0;
}

uint32_t Search::ranked() const { return s_ ? s_->ranked : 0; }

Search::Item Search::at(uint32_t row) const {
  const State* st = s_;
  if (!st || row >= st->ranked) return {Kind::Artist, LibraryIndex::kNone};
  const uint32_t r = st->rows[row];
  return {static_cast<Kind>(r >> 30), r & 0x3FFFFFFFu};
}

bool Search::highlight(const char* name, size_t len, size_t* from, size_t* to) const {
  const State* st = s_;
  if (!st || !name || st->typed.n == 0) return false;
  const Typed& t = st->typed;
  const bool phone = t.phone;
  const char* s = name;
  const char* const end = name + len;
  bool in = false;      // inside a word
  bool hit = false;     // a typed word starts it
  bool extend = false;  // the code points after the last one covered that fold to nothing join the cover
  size_t start = 0, cover = 0;
  uint32_t alive = 0, pos = 0;
  while (s < end && *s) {
    const char* const cp = s;
    char one[2] = {*s, 0};
    const char* rep = one;
    if (static_cast<uint8_t>(*s) < 0x80) {
      ++s;
    } else {
      rep = textfold::replacement(textfold::decode(s, end), textfold::Mode::Full);
      if (!rep) rep = "?";
    }
    const size_t cpEnd = static_cast<size_t>(s - name);
    if (!*rep) {  // folds to nothing: stays with what it follows (an NFD accent with its letter)
      if (extend) cover = cpEnd;
      continue;
    }
    extend = false;
    for (const char* r = rep; *r; ++r) {
      const uint8_t u = kUnits.of[static_cast<uint8_t>(*r)];
      if (u == kJoin) continue;
      if (u == kSplit) {
        if (in && hit) {
          if (from) *from = start;
          if (to) *to = cover;
          return true;
        }
        in = false;
        continue;
      }
      if (!in) {
        in = true;
        hit = false;
        pos = 0;
        start = static_cast<size_t>(cp - name);
        alive = isLetter(u) && (t.initials & letterBit(u)) ? t.all : 0;
      }
      if (!alive) continue;
      const uint8_t b = byteFor(u, phone);  // (an alive word has a byte here, never 0: a digit's 0 drops it)
      uint32_t keep = 0;
      for (uint32_t m = alive; m; m &= m - 1) {
        const uint32_t j = lowest(m);
        if (static_cast<uint8_t>(t.w[j][pos]) != b) continue;
        if (t.w[j][pos + 1]) {
          keep |= 1u << j;
        } else {
          hit = true;  // typed word j ends at this unit: the cover reaches this code point's end
          cover = cpEnd;
          extend = true;
        }
      }
      alive = keep;
      ++pos;
    }
  }
  if (!(in && hit)) return false;
  if (from) *from = start;
  if (to) *to = cover;
  return true;
}

size_t Search::spell(char* out, size_t size) const {
  if (!out || size == 0) return 0;
  const State* st = s_;
  const char* const q = st ? st->query : "";
  size_t n = 0;
  while (q[n] && n + 1 < size) {
    out[n] = q[n];  // as typed, the cut's bytes
    ++n;
  }
  out[n] = 0;
  if (!st || !st->phone || st->ranked == 0 || !st->valid()) return n;
  // Each typed word's first byte in the query (no space leads it, none
  // doubles: the words in order, as Typed::parse numbers them).
  const Typed& t = st->typed;
  uint32_t at[kMaxWords] = {};
  for (uint32_t i = 0, j = 0; i < st->len && j < t.n; ++i) {
    if (st->query[i] != ' ' && (i == 0 || st->query[i - 1] == ' ')) at[j++] = i;
  }
  Spell sp(t, out, at, n);
  const LibraryIndex& ix = *st->index;
  const uint32_t row = st->rows[0];
  const uint32_t id = row & 0x3FFFFFFFu;
  switch (static_cast<Kind>(row >> 30)) {
    case Kind::Artist: walk(ix.artistName(id), nullptr, sp); break;
    case Kind::Album:
      walk(ix.albumName(id), nullptr, sp);
      if (sp.pending) walk(librarytext::albumArtist(ix, id), nullptr, sp);
      break;
    case Kind::Song: {
      const LibraryIndex::Track& tr = ix.track(id);
      const char* s = ix.str(tr.title);
      walk(s, s + tr.titleLen, sp);
      if (sp.pending) walk(librarytext::trackArtist(ix, id), nullptr, sp);
      if (sp.pending) walk(ix.albumName(tr.album), nullptr, sp);
      break;
    }
  }
  return n;
}

uint32_t Search::lastItems() const { return s_ ? s_->lastItems : 0; }

uint32_t Search::lastNames() const { return s_ ? s_->lastNames : 0; }

}  // namespace librarysearch
