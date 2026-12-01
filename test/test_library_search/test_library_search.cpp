// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// Host tests for the Library's search (librarysearch::Search, the search
// keys' engine, lib/core/LibrarySearch.h): its words on hand-made names
// (accents, NFD, ß and Æ, "The ...", ’ and ' apostrophes, hyphens, digits,
// empty names, a compilation and a song's own artists from tag records), the
// live keys, the limits and refusals, rank()'s order and cap, rank(max),
// highlight()'s ranges (on the hand library's names and on exotic ones), the
// phone's keys (setPhone(), the keypad, matching and highlight() by key, a
// digit no key's, the limits) and spell(), the one block from the hooks; and a
// brute-force oracle (the header's rule written plainly, a typed word a
// sequence of letter sets: a letter itself alone, a phone key its letters;
// sharing nothing with the engine but textfold's replacement() and decode()
// and librarytext's artist lines) over synthetic libraries, untagged and
// tagged, in the builder's album order and interleaved, and over a small
// library of exotic names (buildExotic()): counts by kind, the results and
// their order, the leads, every key (each live one leaves a result, each dead
// letter none; on the phone's keys each key too, live exactly when the query
// with it finds something), highlight()'s exact range on the first rows'
// names (on every name in the exotic library) and spell() at every step of
// random walks through the live keys and of queries typed toward real words,
// in letters and on the phone's keys, under any step() budget. MEASURED-HOST
// timings at 20k tracks are printed for information. Run: pio test -e native
// -f test_library_search
#include <unity.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "LibraryIndex.h"
#include "LibrarySearch.h"
#include "LibrarySynth.h"
#include "LibraryText.h"
#include "TextFold.h"
#include "UiStrings.h"

using librarysearch::Kind;
using librarysearch::Search;
using librarysearch::kKeyDelete;
using librarysearch::kKeyLetters;
using librarysearch::kKeySpace;
using librarysearch::kMaxQuery;
using librarysearch::kMaxRanked;
using librarysearch::kMaxWords;

void setUp() { uistr::setLang(uistr::Lang::En); }  // "Various Artists" in English
void tearDown() { uistr::setLang(uistr::Lang::En); }

namespace {

constexpr uint32_t kAll = 0xFFFFFFFFu;  // step()'s budget: everything

// ---- a counting heap (test_library_index's) ----

struct Heap {
  static size_t live;
  static size_t peak;
  static size_t allocs;
  static size_t limit;  // fail allocations once live would pass this
  static std::vector<std::pair<void*, size_t>>& blocks() {
    static std::vector<std::pair<void*, size_t>> b;
    return b;
  }
  static void reset() {
    live = peak = allocs = 0;
    limit = SIZE_MAX;
    blocks().clear();
  }
  static void* alloc(size_t n) {
    if (live + n > limit) return nullptr;
    void* p = std::malloc(n ? n : 1);
    std::memset(p, 0xA5, n);  // not zeroed: a word the engine reads, it wrote
    blocks().push_back({p, n});
    live += n;
    if (live > peak) peak = live;
    ++allocs;
    return p;
  }
  static void release(void* p) {
    for (size_t i = 0; i < blocks().size(); ++i) {
      if (blocks()[i].first == p) {
        live -= blocks()[i].second;
        blocks().erase(blocks().begin() + static_cast<long>(i));
        std::free(p);
        return;
      }
    }
    TEST_FAIL_MESSAGE("freed a block the engine didn't allocate");
  }
};
size_t Heap::live = 0;
size_t Heap::peak = 0;
size_t Heap::allocs = 0;
size_t Heap::limit = SIZE_MAX;

// ---- building libraries ----

// A record's view with the fields a test gives (the rest absent): the View
// builder of test_ui_library.
struct View {
  LibraryIndex::TagView v;
  View& title(const char* s) { return set(&v.title, &v.titleLen, s); }
  View& artist(const char* s) { return set(&v.artist, &v.artistLen, s); }
  View& album(const char* s) { return set(&v.album, &v.albumLen, s); }
  View& albumArtist(const char* s) { return set(&v.albumArtist, &v.albumArtistLen, s); }
  View& artistSort(const char* s) { return set(&v.artistSort, &v.artistSortLen, s); }
  View& albumSort(const char* s) { return set(&v.albumSort, &v.albumSortLen, s); }
  View& year(uint16_t y) {
    v.year = y;
    return *this;
  }
  View& track(uint16_t t) {
    v.track = t;
    return *this;
  }
  View& disc(uint16_t d) {
    v.disc = d;
    return *this;
  }
  View& compilation() {
    v.compilation = 1;
    return *this;
  }
  View& set(const char** p, size_t* n, const char* s) {
    *p = s;
    *n = strlen(s);
    return *this;
  }
};

// The hand-made library of these tests: made-up names (no real library's).
//   Sefa Ilmar/Glass Harbour/   Glass Tide, Harbour Lights, Glassworks; and a loose track (album "")
//   Silver Tides/Reflections/   Mirror ("s m" finds it, "s" doesn't), Shattered Glass
//   The Lantern Choir/First Light/  Dawn (an article: the artist leads for "l")
//   Theory/Notes/               Theme ("the" with no article)
//   Pénélope/Café Society/      Déjà Vu (NFC accents)
//   Pénélope Two/Nocturnes/     Nuit (NFD: e + U+0301)
//   Straße/Æther/               Can’t Stop (U+2019), Don't Go (ASCII ')
//   T‐Pain Tribute/Hyphen‐Bound/  AC-DC Cover (U+2010 and ASCII hyphens)
//   R2D2/1999/                  10 Lanterns (digits)
//   Long Words/Alphabet/        a 34-letter word, then seven words
//   01 - Root Song.mp3          the root's own file (artist "", album "")
// and from tag records: Various/Summer Mix, a compilation (its line "Various
// Artists"), Wave by Ola Brenmark and Tide by Pim Vossaert; Mara Quill/Duets,
// Dusk by Mara Quill and Zed Yarrow (its own artist), Dawn Chorus by Mara
// Quill (the album's line), Daybreak by Mara Quill and Yann Hart (another
// own artist in the same album). No own word starts with j, k, o, u, x, y or
// z: o (Ola), y and z (Zed Yarrow, Yann Hart) start secondary words only.
const char* const kNfdPenelope = "Pe\xCC\x81ne\xCC\x81lope Two";
void buildHand(LibraryIndex& idx) {
  TEST_ASSERT_TRUE(idx.begin("/music"));
  const char* const files[] = {
      "/music/Sefa Ilmar/Glass Harbour/01 - Glass Tide.mp3",
      "/music/Sefa Ilmar/Glass Harbour/02 - Harbour Lights.mp3",
      "/music/Sefa Ilmar/Glass Harbour/03 - Glassworks.mp3",
      "/music/Sefa Ilmar/04 - Loose Ends.mp3",
      "/music/Silver Tides/Reflections/01 - Mirror.mp3",
      "/music/Silver Tides/Reflections/02 - Shattered Glass.mp3",
      "/music/The Lantern Choir/First Light/01 - Dawn.mp3",
      "/music/Theory/Notes/01 - Theme.mp3",
      "/music/P\xC3\xA9n\xC3\xA9lope/Caf\xC3\xA9 Society/01 - D\xC3\xA9j\xC3\xA0 Vu.mp3",
      "/music/Pe\xCC\x81ne\xCC\x81lope Two/Nocturnes/01 - Nuit.mp3",
      "/music/Stra\xC3\x9F" "e/\xC3\x86ther/01 - Can\xE2\x80\x99t Stop.mp3",
      "/music/Stra\xC3\x9F" "e/\xC3\x86ther/02 - Don't Go.mp3",
      "/music/T\xE2\x80\x90Pain Tribute/Hyphen\xE2\x80\x90" "Bound/01 - AC-DC Cover.mp3",
      "/music/R2D2/1999/01 - 10 Lanterns.mp3",
      "/music/Long Words/Alphabet/01 - Supercalifragilisticexpialidocious.mp3",
      "/music/Long Words/Alphabet/02 - Aa Bb Cc Dd Ee Ff Gg.mp3",
      "/music/01 - Root Song.mp3",
  };
  for (const char* f : files) TEST_ASSERT_EQUAL_MESSAGE(LibraryIndex::Add::Added, idx.addFile(f), f);
  auto record = [&](const char* path, const View& v) {
    TEST_ASSERT_EQUAL_MESSAGE(LibraryIndex::Add::Added, idx.addRecord(path, v.v), path);
  };
  record("/music/Various/Summer Mix/01 - Wave.mp3",
         View().title("Wave").artist("Ola Brenmark").album("Summer Mix").year(2015).track(1).compilation());
  record("/music/Various/Summer Mix/02 - Tide.mp3",
         View().title("Tide").artist("Pim Vossaert").album("Summer Mix").year(2015).track(2).compilation());
  record("/music/Mara Quill/Duets/01 - Dusk.mp3",
         View().title("Dusk").artist("Mara Quill\x1FZed Yarrow").album("Duets").albumArtist("Mara Quill").track(1));
  record("/music/Mara Quill/Duets/02 - Dawn Chorus.mp3",
         View().title("Dawn Chorus").artist("Mara Quill").album("Duets").albumArtist("Mara Quill").track(2));
  record("/music/Mara Quill/Duets/03 - Daybreak.mp3",
         View().title("Daybreak").artist("Mara Quill\x1FYann Hart").album("Duets").albumArtist("Mara Quill").track(3));
  TEST_ASSERT_TRUE(idx.finish());
}

// A title of `n` bytes of words, a space its last byte, then `tail`.
std::string padded(size_t n, const char* tail) {
  static const char* const kFill[] = {"Wander", "Lantern", "Echoes", "Velvet", "Harbor", "Nights"};
  std::string t;
  for (size_t k = 0;; ++k) {
    const std::string w = std::string(kFill[k % 6]) + ' ';
    if (t.size() + w.size() > n) break;
    t += w;
  }
  t.append(n - t.size(), ' ');
  return t + tail;
}
// Titles the index cuts. A file name's title keeps its first 255 bytes,
// whatever they cut: é's first byte is the 255th of the first ("Caf" and
// half an é), a zero-width space's first two the 254th and 255th of the
// second. A tag record's title is cut at a character: the third's at 254
// bytes, before a combining acute (and kept as a slice of its file name,
// which goes on with that acute).
const std::string kCutCafe = padded(251, "Caf\xC3\xA9s Forever");
const std::string kCutZero = padded(249, "Zero\xE2\x80\x8BHour Glass");
const std::string kCutRecord = padded(252, "Ab\xCC\x81X Final");

// The exotic library, for the oracle's walks and highlight()'s exact ranges
// (made-up names; buildHand()'s counts and keys are asserted elsewhere, so
// these live here):
//   apostrophes that fold to ' : ´ (U+00B4), ʼ (U+02BC), U+0092 (cp1252's
//     ’), and ’ and ´ at a word's ends; a soft hyphen and a zero-width space
//     inside words and at their ends (they fold to nothing: they join);
//   letters Full folding can't spell ("?": they split): Кино, a Cyrillic
//     word alone (no words at all), Группа Kino, SoЮnd of Ωmega, 東京 Tokyo,
//     서울 Seoul, The Кино Band;
//   the articles: Los (two spaces after it; Los 3 Amigos, a digit word
//     next), Las, Les and LES, La, El and EL, Le, The (The The, The ’Burbs);
//     none in The alone, La-La or Le + NBSP;
//   words longer than 25 folded units: Pneumono... (45), Antidis... (28),
//     Großstadtstraßenbahnhaltestelle (33 units of 31 letters), an NFD
//     Ünbelievably... (40);
//   NFD marks on several letters: Négresses, Björk Gudmundsdóttir, Crème
//     Brûlée, Zoë Ångström, Việt (two marks on one e), Ǽther (Æ + U+0301),
//     ß with a dot below, a mark before any letter; ¨ (U+00A8, nothing too);
//   © and ® ("(c)" and "(R)": a word inside one code point), with a mark
//     after them (the one place highlight() leaves a mark out: the oracle's
//     highlight()) and without; fullwidth letters, U+008A (Š), ǅ (Dz);
//   the cut titles above, and a record's title "Cafe" kept as a slice of
//     its file name's "Cafe" + U+0301 + " Society": what follows each slice
//     would change its words or its range if it were read;
//   from tag records: a compilation (its line "Various Artists"), its songs'
//     own artists (Кино and Viktor Tsoi; Gangstaʼs Choir), an own artist
//     AC/DC Tribute and an album artist Les Tagged.
void buildExotic(LibraryIndex& idx) {
  TEST_ASSERT_TRUE(idx.begin("/music"));
  const std::string files[] = {
      "/music/Los  Lobos/La Bamba/01 - El Canto de la Noche.mp3",
      "/music/Los  Lobos/La Bamba/02 - Las Ma\xC3\xB1" "anitas.mp3",
      "/music/Los  Lobos/Los 3 Amigos/01 - The \xE2\x80\x99" "Burbs.mp3",
      "/music/Les Ne\xCC\x81gresses Vertes/Le Bal/01 - Le\xC2\xA0Mans.mp3",
      "/music/Les Ne\xCC\x81gresses Vertes/Le Bal/02 - LES Yeux Ouverts.mp3",
      "/music/The The/Soul Mining/01 - The.mp3",
      "/music/The The/Soul Mining/02 - The Twilight Hour.mp3",
      "/music/La La Land Trio/La La/01 - La.mp3",
      "/music/La La Land Trio/La La/02 - La-La Means I Love You.mp3",
      "/music/EL Ritmo/El  Sol/01 - El Sol de Mi Vida.mp3",
      "/music/Gangsta\xCA\xBCs Choir/Rock \xC2\xB4n\xC2\xB4 Roll/01 - Don\xC2\x92t Look Back.mp3",
      "/music/Gangsta\xCA\xBCs Choir/Rock \xC2\xB4n\xC2\xB4 Roll/02 - \xE2\x80\x99Til \xC2\xB4Tomorrow\xC2\xB4.mp3",
      "/music/Wunder\xC2\xAD" "bar/Ex\xC2\xADtra\xC2\xADor\xC2\xAD" "di\xC2\xADnary/01 - Zero\xE2\x80\x8BWidth.mp3",
      "/music/Wunder\xC2\xAD" "bar/Ex\xC2\xADtra\xC2\xADor\xC2\xAD" "di\xC2\xADnary/02 - Space\xE2\x80\x8B Age "
      "\xE2\x80\x8BLounge.mp3",
      "/music/\xD0\x9A\xD0\xB8\xD0\xBD\xD0\xBE/\xD0\x93\xD1\x80\xD1\x83\xD0\xBF\xD0\xBF\xD0\xB0 Kino/01 - "
      "So\xD0\xAEnd of \xCE\xA9mega.mp3",
      "/music/\xD0\x9A\xD0\xB8\xD0\xBD\xD0\xBE/\xD0\x93\xD1\x80\xD1\x83\xD0\xBF\xD0\xBF\xD0\xB0 Kino/02 - "
      "\xE6\x9D\xB1\xE4\xBA\xAC Tokyo.mp3",
      "/music/\xD0\x9A\xD0\xB8\xD0\xBD\xD0\xBE/The \xD0\x9A\xD0\xB8\xD0\xBD\xD0\xBE Band/01 - \xEC\x84\x9C\xEC\x9A\xB8 "
      "Seoul.mp3",
      "/music/Pneumonoultramicroscopicsilicovolcanoconiosis/Gro\xC3\x9Fstadtstra\xC3\x9F" "enbahnhaltestelle/01 - "
      "Antidisestablishmentarianism.mp3",
      "/music/Pneumonoultramicroscopicsilicovolcanoconiosis/Gro\xC3\x9Fstadtstra\xC3\x9F" "enbahnhaltestelle/02 - "
      "U\xCC\x88nbelievablyunforgettablyunpronounceable.mp3",
      "/music/Bjo\xCC\x88rk Gudmundsdo\xCC\x81ttir/Cre\xCC\x80me Bru\xCC\x82le\xCC\x81" "e/01 - Zo\xCC\x88"
      "e\xCC\x88 A\xCC\x8Angstro\xCC\x88m.mp3",
      "/music/Bjo\xCC\x88rk Gudmundsdo\xCC\x81ttir/Cre\xCC\x80me Bru\xCC\x82le\xCC\x81" "e/02 - "
      "Vie\xCC\x82\xCC\x81t Nam.mp3",
      "/music/\xC2\xA9\xCC\x81 Records/Studio\xC2\xAE\xCC\x80 Sessions/01 - \xC2\xA9 Copyright.mp3",
      "/music/\xC2\xA9\xCC\x81 Records/Studio\xC2\xAE\xCC\x80 Sessions/02 - Live\xC2\xAE\xCC\x81.mp3",
      "/music/\xEF\xBC\xA6\xEF\xBD\x95\xEF\xBD\x8C\xEF\xBD\x8C Moon/\xC2\x8Akoda Blues/01 - \xC7\x85" "emal.mp3",
      "/music/Stra\xC3\x9F\xCC\xA3" "e Kids/\xC3\x86\xCC\x81ther Waves/01 - \xC2\xA8Umlaut\xC2\xA8 Spacing.mp3",
      "/music/Echo Echoes/Mirror Mirror/01 - 4Ever Night Nights.mp3",
      "/music/Echo Echoes/Mirror Mirror/02 - \xCC\x81" "Accent First.mp3",
      "/music/!!!/Myth Takes/01 - ???.mp3",
      "/music/Long Titles/Cut/01 - " + kCutCafe + ".mp3",
      "/music/Long Titles/Cut/02 - " + kCutZero + ".mp3",
  };
  for (const std::string& f : files) {
    TEST_ASSERT_EQUAL_MESSAGE(LibraryIndex::Add::Added, idx.addFile(f.c_str()), f.c_str());
  }
  auto record = [&](const std::string& path, const View& v) {
    TEST_ASSERT_EQUAL_MESSAGE(LibraryIndex::Add::Added, idx.addRecord(path.c_str(), v.v), path.c_str());
  };
  record("/music/Various/Ostalgie/01 - Kukushka.mp3", View()
                                                          .title("Kukushka")
                                                          .artist("\xD0\x9A\xD0\xB8\xD0\xBD\xD0\xBE\x1FViktor Tsoi")
                                                          .album("Ostalgie")
                                                          .year(1990)
                                                          .track(1)
                                                          .compilation());
  record("/music/Various/Ostalgie/02 - Peremen.mp3",
         View().title("Peremen\xE2\x80\x99").artist("Gangsta\xCA\xBCs Choir").album("Ostalgie").track(2).compilation());
  record("/music/Tagged/Slices/01 - Cafe\xCC\x81 Society.mp3",
         View().title("Cafe").artist("AC/DC Tribute").album("Slices").albumArtist("Les Tagged").track(1));
  record("/music/Tagged/Slices/02 - " + kCutRecord + ".mp3",
         View().title(kCutRecord.c_str()).artist("Les Tagged").album("Slices").albumArtist("Les Tagged").track(2));
  TEST_ASSERT_TRUE(idx.finish());
}

// A synthetic library: paths only (synth::addTracks' order: consecutive
// tracks in other albums), or in album order (each album's tracks one run of
// ids, as the builder's canonical order gives the real card).
void buildSynth(LibraryIndex& idx, const synth::Spec& spec, bool albumOrder) {
  TEST_ASSERT_TRUE(idx.begin(spec.root, spec.tracks));
  if (!albumOrder) {
    TEST_ASSERT_EQUAL_UINT32(spec.tracks, synth::addTracks(idx, spec));
  } else {
    char path[320];
    for (uint32_t b = 0; b < spec.albums; ++b) {
      for (uint32_t i = b; i < spec.tracks; i += spec.albums) {
        TEST_ASSERT_TRUE(synth::trackPath(spec, i, path, sizeof(path)));
        TEST_ASSERT_EQUAL(LibraryIndex::Add::Added, idx.addFile(path));
      }
    }
  }
  TEST_ASSERT_TRUE(idx.finish());
}

// The tagged synthetic library (test_ui_library's 3k build), in either order.
void buildTagged(LibraryIndex& idx, const synth::Spec& spec, bool albumOrder) {
  TEST_ASSERT_TRUE(idx.begin(spec.root, spec.tracks));
  synth::Tagged t;
  auto add = [&](uint32_t i) {
    TEST_ASSERT_TRUE(synth::tagged(spec, i, &t));
    if (t.noTags) {
      idx.addFile(t.path);
      return;
    }
    View v;
    v.title(t.title).artist(t.artist).album(t.album).albumArtist(t.albumArtist);
    v.year(t.year).track(t.track).disc(t.disc);
    v.artistSort(t.artistSort).albumSort(t.albumSort);
    v.set(&v.v.albumArtistSort, &v.v.albumArtistSortLen, t.albumArtistSort);
    if (t.compilation == 1) v.compilation();
    TEST_ASSERT_EQUAL(LibraryIndex::Add::Added, idx.addRecord(t.path, v.v));
  };
  if (!albumOrder) {
    for (uint32_t i = 0; i < spec.tracks; ++i) add(i);
  } else {
    for (uint32_t b = 0; b < spec.albums; ++b) {
      for (uint32_t i = b; i < spec.tracks; i += spec.albums) add(i);
    }
  }
  TEST_ASSERT_TRUE(idx.finish());
}

// ---- the oracle: the header's rule, plainly ----

namespace oracle {

// A text's words: a code point at a time, ASCII as itself and the rest as
// its Full replacement, lower-cased; letters and digits make words, an
// apostrophe joins, anything else ends one.
std::vector<std::string> words(const char* s, const char* end) {
  std::vector<std::string> out;
  std::string cur;
  while (s < end && *s) {
    std::string rep;
    if (static_cast<unsigned char>(*s) < 0x80) {
      rep.assign(1, *s);
      ++s;
    } else {
      rep = textfold::replacement(textfold::decode(s, end), textfold::Mode::Full);
    }
    for (char c : rep) {
      if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
      if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
        cur += c;
      } else if (c != '\'') {
        if (!cur.empty()) out.push_back(cur);
        cur.clear();
      }
    }
  }
  if (!cur.empty()) out.push_back(cur);
  return out;
}
std::vector<std::string> words(const char* s) { return words(s, s + std::strlen(s)); }

struct Item {
  Kind kind;
  uint32_t id;
  std::vector<std::string> own, sec;
  bool article = false;  // textfold::sortName() skips its first word
  std::string name;      // its own name (the text a row draws, raw)
  // The same bytes in the index (a song's title: a slice of its file name,
  // not NUL-terminated there).
  const char* text = nullptr;
};

struct Library {
  const LibraryIndex* idx = nullptr;
  std::vector<Item> items;  // artists, albums, songs: the engine's order
  uint32_t nA = 0, nB = 0;
  // expectOracle() checks highlight() on the first rows' names; with this,
  // on every row's and every item's own name (a small library's).
  bool everyName = false;

  void build(const LibraryIndex& ix) {
    idx = &ix;
    items.clear();
    nA = ix.artistCount();
    nB = ix.albumCount();
    auto own = [](Item& it, const char* text, size_t len) {
      it.text = text;
      it.name.assign(text, len);
      it.own = words(it.name.c_str());
      it.article = std::strcmp(textfold::sortName(it.name.c_str()), it.name.c_str()) != 0;
    };
    for (uint32_t a = 0; a < nA; ++a) {
      Item it;
      it.kind = Kind::Artist;
      it.id = a;
      own(it, ix.artistName(a), std::strlen(ix.artistName(a)));
      items.push_back(it);
    }
    for (uint32_t b = 0; b < nB; ++b) {
      Item it;
      it.kind = Kind::Album;
      it.id = b;
      own(it, ix.albumName(b), std::strlen(ix.albumName(b)));
      it.sec = words(librarytext::albumArtist(ix, b));
      items.push_back(it);
    }
    for (uint32_t t = 0; t < ix.trackCount(); ++t) {
      Item it;
      it.kind = Kind::Song;
      it.id = t;
      uint8_t len = 0;
      const char* title = ix.trackTitle(t, &len);
      own(it, title, len);
      it.sec = words(librarytext::trackArtist(ix, t));
      for (const std::string& w : words(ix.albumName(ix.track(t).album))) it.sec.push_back(w);
      items.push_back(it);
    }
  }
  uint32_t base(Kind k) const { return k == Kind::Artist ? 0 : k == Kind::Album ? nA : nA + nB; }
  const Item& of(Kind k, uint32_t id) const { return items[base(k) + id]; }
};

// A typed word: the letters each of its places takes (kKey bits). A letter
// typed takes itself alone; a phone key ('2'-'9') its letters, from the
// keypad here (the engine's phoneLetters() is held to it in
// test_phone_letters_are_the_keypads). A text may mix them: a phone query
// with a letter after it is that query with that letter, exactly, appended.
using Typed = std::vector<uint32_t>;
const char* const kKeypad[8] = {"abc", "def", "ghi", "jkl", "mno", "pqrs", "tuv", "wxyz"};  // '2'-'9'
uint32_t lettersOf(char c) {
  uint32_t m = 0;
  if (c >= 'a' && c <= 'z') m = 1u << (c - 'a');
  if (c >= '2' && c <= '9') {
    for (const char* l = kKeypad[c - '2']; *l; ++l) m |= 1u << (*l - 'a');
  }
  return m;
}
// The phone key a letter is on.
char keyFor(char letter) {
  for (int k = 0; k < 8; ++k) {
    if (std::strchr(kKeypad[k], letter)) return static_cast<char>('2' + k);
  }
  return 0;
}

// A word starts with a typed word when each of its first letters is one
// its place takes (a digit is none: no key types one).
bool starts(const std::string& word, const Typed& typed) {
  if (word.size() < typed.size()) return false;
  for (size_t k = 0; k < typed.size(); ++k) {
    const char c = word[k];
    if (c < 'a' || c > 'z' || !(typed[k] >> (c - 'a') & 1u)) return false;
  }
  return true;
}
bool anyStarts(const std::vector<std::string>& ws, const Typed& typed) {
  for (const std::string& w : ws) {
    if (starts(w, typed)) return true;
  }
  return false;
}

// ---- highlight()'s range, the header's rule plainly ----

// A text's code points as words() reads them: each one's bytes and its
// units (ASCII as itself, the rest as its Full replacement; lower-cased).
// "" for one that folds to nothing (a combining mark, a soft hyphen).
struct Point {
  size_t from = 0, to = 0;
  std::string units;
};
std::vector<Point> points(const char* s, const char* end) {
  std::vector<Point> out;
  const char* const text = s;
  while (s < end && *s) {
    Point p;
    p.from = static_cast<size_t>(s - text);
    if (static_cast<unsigned char>(*s) < 0x80) {
      p.units.assign(1, *s);
      ++s;
    } else {
      p.units = textfold::replacement(textfold::decode(s, end), textfold::Mode::Full);
    }
    p.to = static_cast<size_t>(s - text);
    for (char& c : p.units) {
      if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    out.push_back(p);
  }
  return out;
}

// A word among those points: its letters and digits (a word words() gives),
// the point each of them comes from, and the point whose unit ended it.
struct Word {
  std::string text;
  std::vector<size_t> at;
  size_t endedBy = SIZE_MAX;  // SIZE_MAX: the text's end
};
std::vector<Word> spans(const std::vector<Point>& pts) {
  std::vector<Word> out;
  Word cur;
  for (size_t i = 0; i < pts.size(); ++i) {
    for (char c : pts[i].units) {
      if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
        cur.text += c;
        cur.at.push_back(i);
      } else if (c != '\'') {  // an apostrophe joins; anything else ends a word
        if (!cur.text.empty()) {
          cur.endedBy = i;
          out.push_back(cur);
        }
        cur = Word();
      }
    }
  }
  if (!cur.text.empty()) out.push_back(cur);
  return out;
}

// The first of the name's words that a typed word starts: from the first
// byte of the point its first letter comes from to the end of the point
// the longest such typed word ends in, and the points right after it that
// fold to nothing (an NFD accent stays with its letter) when the word goes
// on past that point. © folds to "(c)", a word that ends inside it, and
// highlight() leaves a mark after it out: the header's words would take it
// in, and the oracle follows the engine there (the exotic library has such
// names).
bool highlight(const std::string& name, const std::vector<Typed>& typed, size_t* from, size_t* to) {
  const std::vector<Point> pts = points(name.data(), name.data() + name.size());
  for (const Word& w : spans(pts)) {
    size_t longest = 0;
    for (const Typed& t : typed) {
      if (starts(w.text, t)) longest = std::max(longest, t.size());
    }
    if (longest == 0) continue;
    const size_t last = w.at[longest - 1];
    *from = pts[w.at[0]].from;
    *to = pts[last].to;
    if (w.endedBy != last) {
      for (size_t k = last + 1; k < pts.size() && pts[k].units.empty(); ++k) *to = pts[k].to;
    }
    return true;
  }
  return false;
}

struct Query {
  std::string text;
  std::vector<Typed> typed;
  bool trailing = false;
};
Query parse(const std::string& q) {
  Query r;
  r.text = q;
  Typed w;
  for (char c : q) {
    if (c == ' ') {
      if (!w.empty()) r.typed.push_back(w);
      w.clear();
    } else {
      w.push_back(lettersOf(c));
    }
  }
  if (!w.empty()) r.typed.push_back(w);
  r.trailing = !q.empty() && q.back() == ' ';
  return r;
}

struct Verdict {
  bool relaxed = false, result = false, lead = false;
};
Verdict judge(const Item& it, const Query& q) {
  Verdict v;
  if (q.typed.empty()) return v;
  bool all = true, anyOwn = false;
  for (const Typed& w : q.typed) {
    const bool o = anyStarts(it.own, w);
    const bool s = anyStarts(it.sec, w);
    all = all && (o || s);
    anyOwn = anyOwn || o;
  }
  v.relaxed = all;
  v.result = all && anyOwn;
  const Typed& first = q.typed[0];
  v.lead = v.result && !it.own.empty() &&
           (starts(it.own[0], first) || (it.article && it.own.size() > 1 && starts(it.own[1], first)));
  return v;
}

struct Answer {
  uint32_t count[3] = {};
  uint32_t live = 0;
  uint32_t keys = 0;  // with `phone`: the phone keys live, '2' + g as bit g
  std::vector<uint32_t> ranked;  // kind << 30 | id
  std::vector<uint32_t> results;  // the items (their places in items) that are results
};

// `phone`: the keys too, each worked out on its own (not from the letters).
Answer answer(const Library& lib, const std::string& text, bool phone = false) {
  Answer a;
  const Query q = parse(text);
  std::vector<uint32_t> relaxedSet;
  std::vector<Verdict> verdicts(lib.items.size());
  for (uint32_t i = 0; i < lib.items.size(); ++i) {
    verdicts[i] = judge(lib.items[i], q);
    // (the empty query: every item, no typed word to start)
    if (verdicts[i].relaxed || text.empty()) relaxedSet.push_back(i);
    if (verdicts[i].result) {
      a.count[static_cast<int>(lib.items[i].kind)]++;
      a.results.push_back(i);
    }
  }
  const uint32_t total = a.count[0] + a.count[1] + a.count[2];
  // A letter is live when the query with it (that letter exactly, after a
  // phone query's keys too) has a result, a phone key when the query with
  // that key has one (and there is room): only R's items can (R only
  // narrows as a query grows). The empty query's letters: own words'
  // initials.
  if (text.size() + 1 <= static_cast<size_t>(kMaxQuery)) {
    for (int c = 0; c < 26 + (phone ? 8 : 0); ++c) {
      const char key = c < 26 ? static_cast<char>('a' + c) : static_cast<char>('2' + (c - 26));
      const Query next = parse(text + key);
      for (uint32_t i : relaxedSet) {
        if (judge(lib.items[i], next).result) {
          if (c < 26) {
            a.live |= 1u << c;
          } else {
            a.keys |= 1u << (c - 26);
          }
          break;
        }
      }
    }
  }
  if (text.empty()) return a;
  if (!q.trailing && q.typed.size() < static_cast<size_t>(kMaxWords) &&
      text.size() + 2 <= static_cast<size_t>(kMaxQuery) && total > 0) {
    a.live |= kKeySpace;
  }
  a.live |= kKeyDelete;
  // The order: artists, albums, songs; leads first; each in its view's order.
  const LibraryIndex& ix = *lib.idx;
  for (int k = 0; k < 3 && a.ranked.size() < kMaxRanked; ++k) {
    const Kind kind = static_cast<Kind>(k);
    const LibraryIndex::Span view = k == 0 ? ix.artistsAZ() : k == 1 ? ix.albumsAZ() : ix.allTracks();
    for (int pass = 0; pass < 2; ++pass) {
      for (uint32_t r = 0; r < view.count && a.ranked.size() < kMaxRanked; ++r) {
        const Verdict& v = verdicts[lib.base(kind) + view[r]];
        if (v.result && v.lead == (pass == 0)) a.ranked.push_back(static_cast<uint32_t>(k) << 30 | view[r]);
      }
    }
  }
  return a;
}

// spell()'s rule: each typed word of `text` as the first letters (as many
// as it has places) of the first of the item's words it starts, its own
// words in order and then its secondary ones; one none starts as typed;
// the spaces as typed.
std::string spellWord(const Item& it, const std::string& word) {
  const Typed t = parse(word).typed[0];
  for (const std::string& w : it.own) {
    if (starts(w, t)) return w.substr(0, t.size());
  }
  for (const std::string& w : it.sec) {
    if (starts(w, t)) return w.substr(0, t.size());
  }
  return word;
}
std::string spell(const Item& it, const std::string& text) {
  std::string out, word;
  for (char c : text) {
    if (c != ' ') {
      word += c;
      continue;
    }
    if (!word.empty()) out += spellWord(it, word);
    word.clear();
    out += ' ';
  }
  if (!word.empty()) out += spellWord(it, word);
  return out;
}

}  // namespace oracle

// ---- driving the engine ----

// Finishes the work in slices of `budget` items (step() must end it).
void finish(Search& s, uint32_t budget = kAll) {
  for (uint32_t guard = 0; !s.step(budget); ++guard) {
    TEST_ASSERT_TRUE_MESSAGE(guard < 100000000u, "step() never ends");
  }
}

void openOver(Search& s, const LibraryIndex& idx, uint32_t budget = kAll) {
  TEST_ASSERT_EQUAL(Search::Open::Ok, s.open(idx));
  finish(s, budget);
}

// Types `keys` ('<' erases), each one's work finished.
void typeAll(Search& s, const char* keys, uint32_t budget = kAll) {
  for (const char* k = keys; *k; ++k) {
    char msg[96];
    snprintf(msg, sizeof(msg), "key '%c' after \"%s\"", *k, s.query());
    TEST_ASSERT_TRUE_MESSAGE(*k == '<' ? s.erase() : s.type(*k), msg);
    finish(s, budget);
  }
}

void retype(Search& s, const char* keys) {
  s.clear();
  typeAll(s, keys);
}

bool hasRow(Search& s, Kind kind, uint32_t id) {
  s.rank();
  for (uint32_t r = 0; r < s.ranked(); ++r) {
    const Search::Item it = s.at(r);
    if (it.kind == kind && it.id == id) return true;
  }
  return false;
}

std::string keyNames(uint32_t keys) {
  std::string s;
  for (int c = 0; c < 26; ++c) {
    if (keys >> c & 1) s += static_cast<char>('a' + c);
  }
  if (keys & kKeySpace) s += '_';
  if (keys & kKeyDelete) s += '<';
  return s;
}

// How many states the oracle checked, and in how many every result was a
// ranked row (S compared item by item; past the cap, its first rows).
struct Checked {
  uint32_t states = 0, whole = 0;
  void print(const char* what) {
    printf("[search] oracle, %s: %u states compared, %u with every result ranked\n", what,
           static_cast<unsigned>(states), static_cast<unsigned>(whole));
    states = whole = 0;
  }
};
Checked checked;

// highlight() on an item's own name, read in place (the index's bytes: a
// song's title is a slice of its file name, never read past), against the
// oracle's: the same answer, and the same range exactly. `result`: there is
// one (a result's own word starts with a typed word). A range found starts
// a word that folds to a typed word's start (the oracle's rule says so too).
void expectHighlight(const Search& s, const std::vector<oracle::Typed>& typed, const oracle::Item& o, bool result,
                     const char* what) {
  size_t wantFrom = 0, wantTo = 0, from = 99, to = 99;
  const bool want = oracle::highlight(o.name, typed, &wantFrom, &wantTo);
  const bool got = s.highlight(o.text, o.name.size(), &from, &to);
  char msg[480];
  snprintf(msg, sizeof(msg), "%s: highlight() in \"%s\" %s [%u, %u), the oracle's %s [%u, %u)", what,
           o.name.c_str(), got ? "found" : "none", static_cast<unsigned>(from), static_cast<unsigned>(to),
           want ? "found" : "none", static_cast<unsigned>(wantFrom), static_cast<unsigned>(wantTo));
  TEST_ASSERT_TRUE_MESSAGE(want == got, msg);
  if (result) TEST_ASSERT_TRUE_MESSAGE(got, msg);
  if (!got) return;
  TEST_ASSERT_EQUAL_size_t_MESSAGE(wantFrom, from, msg);
  TEST_ASSERT_EQUAL_size_t_MESSAGE(wantTo, to, msg);
  TEST_ASSERT_TRUE_MESSAGE(from < to && to <= o.name.size(), msg);
  const std::vector<std::string> cut = oracle::words(o.name.c_str() + from, o.name.c_str() + to);
  TEST_ASSERT_FALSE_MESSAGE(cut.empty(), msg);
  bool shown = false;
  for (const oracle::Typed& w : typed) shown = shown || oracle::starts(cut[0], w);
  TEST_ASSERT_TRUE_MESSAGE(shown, msg);
}

// spell() into a buffer with room for any query, its return checked.
std::string spelled(const Search& s) {
  char out[kMaxQuery + 1];
  std::memset(out, '#', sizeof(out));
  const size_t n = s.spell(out, sizeof(out));
  TEST_ASSERT_EQUAL_size_t(std::strlen(out), n);
  return out;
}

// The engine's answers for its query against the oracle's: the keys (on the
// phone's keys, each key too: live exactly when the query with it finds
// something), the counts, the ranked rows (S and L through the order, and
// all of S when it fits the cap), highlight()'s exact range on the first
// rows' own names (lib.everyName: on every row's, and on every item's
// whether a result or not), and spell() (the first row's letters on the
// phone's keys; the query itself in letters, or with no row).
void expectOracle(Search& s, const oracle::Library& lib, const char* what) {
  TEST_ASSERT_FALSE(s.busy());
  ++checked.states;
  if (s.count() <= kMaxRanked) ++checked.whole;
  const bool phone = s.phone();
  const oracle::Answer a = oracle::answer(lib, s.query(), phone);
  char msg[200];
  snprintf(msg, sizeof(msg), "%s: \"%s\" keys %s, the oracle's %s", what, s.query(), keyNames(s.live()).c_str(),
           keyNames(a.live).c_str());
  TEST_ASSERT_EQUAL_HEX32_MESSAGE(a.live, s.live(), msg);
  if (phone) {
    for (char k = '2'; k <= '9'; ++k) {
      char kmsg[240];
      snprintf(kmsg, sizeof(kmsg), "%s: key %c", msg, k);
      TEST_ASSERT_EQUAL_MESSAGE((a.keys >> (k - '2') & 1u) != 0, (s.live() & oracle::lettersOf(k)) != 0, kmsg);
    }
  }
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(a.count[0], s.count(Kind::Artist), msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(a.count[1], s.count(Kind::Album), msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(a.count[2], s.count(Kind::Song), msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(a.count[0] + a.count[1] + a.count[2], s.count(), msg);
  const std::vector<oracle::Typed> typed = oracle::parse(s.query()).typed;
  if (lib.everyName) {
    for (const oracle::Item& o : lib.items) expectHighlight(s, typed, o, false, msg);
  }
  if (s.count() == 0) {
    TEST_ASSERT_FALSE_MESSAGE(s.rank(), msg);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, s.ranked(), msg);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(s.query(), spelled(s).c_str(), msg);
    return;
  }
  if (s.ranked() == 0) TEST_ASSERT_EQUAL_STRING_MESSAGE(s.query(), spelled(s).c_str(), msg);  // no row: as typed
  TEST_ASSERT_TRUE_MESSAGE(s.rank(), msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(a.ranked.size(), s.ranked(), msg);
  for (uint32_t r = 0; r < s.ranked(); ++r) {
    const Search::Item it = s.at(r);
    TEST_ASSERT_EQUAL_HEX32_MESSAGE(a.ranked[r], static_cast<uint32_t>(it.kind) << 30 | it.id, msg);
    // A result's own name shows the query: the oracle's range.
    if (r < 24 || lib.everyName) expectHighlight(s, typed, lib.of(it.kind, it.id), true, msg);
  }
  const Search::Item best = s.at(0);
  const std::string spell = phone ? oracle::spell(lib.of(best.kind, best.id), s.query()) : std::string(s.query());
  TEST_ASSERT_EQUAL_STRING_MESSAGE(spell.c_str(), spelled(s).c_str(), msg);
  if (phone) {
    // Every word spelled: a result's typed words each start one of its words.
    for (const char* c = spell.c_str(); *c; ++c) TEST_ASSERT_TRUE_MESSAGE(*c == ' ' || (*c >= 'a' && *c <= 'z'), msg);
  }
}

// A deterministic generator (xorshift64*).
struct Rng {
  uint64_t s;
  explicit Rng(uint64_t seed) : s(seed * 0x9E3779B97F4A7C15ull + 0x2545F4914F6CDD1Dull) {}
  uint32_t next() {
    s ^= s >> 12;
    s ^= s << 25;
    s ^= s >> 27;
    return static_cast<uint32_t>((s * 0x2545F4914F6CDD1Dull) >> 32);
  }
  uint32_t below(uint32_t n) { return n ? next() % n : 0; }
};

constexpr uint32_t kBudgets[] = {1, 7, 256, 1000, kAll};

// The keys a query takes, the live ones and the dead: letters, or the
// phone's keys (live when one of their letters is), in order.
void keysOf(const Search& s, std::vector<char>* live, std::vector<char>* dead) {
  const uint32_t bits = s.live();
  if (s.phone()) {
    for (char d = '2'; d <= '9'; ++d) (bits & oracle::lettersOf(d) ? live : dead)->push_back(d);
  } else {
    for (int c = 0; c < 26; ++c) (bits >> c & 1 ? live : dead)->push_back(static_cast<char>('a' + c));
  }
}

// Random walks through the live keys (letters, or the phone's keys), each
// state checked against the oracle; a dead key tried now and then is
// refused and changes nothing, as is a key of the other kind.
void walkLive(Search& s, const oracle::Library& lib, uint64_t seed, int walks, int steps, const char* what) {
  Rng rng(seed);
  for (int w = 0; w < walks; ++w) {
    s.clear();
    TEST_ASSERT_FALSE(s.busy());
    for (int k = 0; k < steps; ++k) {
      const uint32_t live = s.live();
      std::vector<char> keys, dead;
      keysOf(s, &keys, &dead);
      const char other = s.phone() ? static_cast<char>('a' + k % 26) : static_cast<char>('2' + k % 8);
      TEST_ASSERT_FALSE(s.type(other));
      if (!dead.empty() && rng.below(4) == 0) {
        const char x = dead[rng.below(static_cast<uint32_t>(dead.size()))];
        const std::string q = s.query();
        const uint32_t g = s.generation(), n = s.count();
        TEST_ASSERT_FALSE(s.type(x));
        TEST_ASSERT_EQUAL_STRING(q.c_str(), s.query());
        TEST_ASSERT_EQUAL_UINT32(g, s.generation());
        TEST_ASSERT_EQUAL_UINT32(n, s.count());
        TEST_ASSERT_EQUAL_HEX32(live, s.live());
      }
      const uint32_t r = rng.below(100);
      char key = 0;
      if ((live & kKeyDelete) && (r < 14 || (keys.empty() && !(live & kKeySpace)))) {
        key = '<';
      } else if ((live & kKeySpace) && (r < 30 || keys.empty())) {
        key = ' ';
      } else if (!keys.empty()) {
        key = keys[rng.below(static_cast<uint32_t>(keys.size()))];
      } else {
        break;  // nothing live (an empty library)
      }
      const uint32_t g = s.generation();
      TEST_ASSERT_TRUE(key == '<' ? s.erase() : s.type(key));
      TEST_ASSERT_NOT_EQUAL(g, s.generation());
      TEST_ASSERT_EQUAL_UINT32(0, s.ranked());
      finish(s, kBudgets[rng.below(5)]);
      expectOracle(s, lib, what);
    }
  }
}

// Queries a listener types toward an item: a prefix of one of its own words
// first (so every key on the way leaves it a result, every key is live),
// then prefixes of its other words, own or secondary (on the phone's keys,
// each letter's key); a few dead letters (keys) tried at the end (refused:
// the oracle's results for them are none).
void walkToward(Search& s, const oracle::Library& lib, uint64_t seed, int trials, const char* what) {
  Rng rng(seed);
  const bool phone = s.phone();
  auto letters = [](const std::string& w) {
    size_t n = 0;
    while (n < w.size() && w[n] >= 'a') ++n;
    return w.substr(0, n);
  };
  int typed = 0;
  for (int t = 0; t < trials; ++t) {
    const uint32_t i = rng.below(static_cast<uint32_t>(lib.items.size()));
    const oracle::Item& it = lib.items[i];
    std::vector<std::string> own, any;
    for (const std::string& w : it.own) {
      if (!letters(w).empty()) own.push_back(letters(w));
    }
    if (own.empty()) continue;
    any = own;
    for (const std::string& w : it.sec) {
      if (!letters(w).empty()) any.push_back(letters(w));
    }
    const std::string& w0 = own[rng.below(static_cast<uint32_t>(own.size()))];
    std::string q = w0.substr(0, 1 + rng.below(static_cast<uint32_t>(std::min<size_t>(w0.size(), kMaxQuery))));
    const uint32_t more = rng.below(4);
    for (uint32_t m = 0; m < more && q.size() + 2 <= static_cast<size_t>(kMaxQuery); ++m) {
      const std::string& wm = any[rng.below(static_cast<uint32_t>(any.size()))];
      const size_t room = kMaxQuery - q.size() - 1;
      q += ' ';
      q += wm.substr(0, 1 + rng.below(static_cast<uint32_t>(std::min(wm.size(), room))));
    }
    if (phone) {
      for (char& c : q) c = c == ' ' ? c : oracle::keyFor(c);
    }
    s.clear();
    for (char c : q) {
      const uint32_t key = c == ' ' ? kKeySpace : oracle::lettersOf(c);
      char msg[160];
      snprintf(msg, sizeof(msg), "%s: '%c' after \"%s\" toward \"%s\" (keys %s)", what, c, s.query(), it.name.c_str(),
               keyNames(s.live()).c_str());
      TEST_ASSERT_TRUE_MESSAGE(s.live() & key, msg);
      TEST_ASSERT_TRUE_MESSAGE(s.type(c), msg);
      finish(s, kBudgets[rng.below(5)]);
    }
    ++typed;
    TEST_ASSERT_TRUE(oracle::judge(it, oracle::parse(q)).result);
    expectOracle(s, lib, what);
    if (s.count() <= kMaxRanked) TEST_ASSERT_TRUE(hasRow(s, it.kind, it.id));
    // Dead ends: a letter (a phone key) the keys refuse has no results.
    for (int d = 0; d < 3; ++d) {
      const char x = phone ? static_cast<char>('2' + rng.below(8)) : static_cast<char>('a' + rng.below(26));
      if (s.live() & oracle::lettersOf(x)) continue;
      TEST_ASSERT_FALSE(s.type(x));
      if (q.size() < static_cast<size_t>(kMaxQuery)) {
        const oracle::Answer a = oracle::answer(lib, q + x);
        TEST_ASSERT_EQUAL_UINT32(0, a.count[0] + a.count[1] + a.count[2]);
      }
    }
  }
  TEST_ASSERT_TRUE(typed > trials / 2);
}

uint32_t artistNamed(const LibraryIndex& idx, const char* name) {
  for (uint32_t a = 0; a < idx.artistCount(); ++a) {
    if (strcmp(idx.artistName(a), name) == 0) return a;
  }
  TEST_FAIL_MESSAGE(name);
  return LibraryIndex::kNone;
}

uint32_t albumNamed(const LibraryIndex& idx, const char* name) {
  for (uint32_t b = 0; b < idx.albumCount(); ++b) {
    if (strcmp(idx.albumName(b), name) == 0) return b;
  }
  TEST_FAIL_MESSAGE(name);
  return LibraryIndex::kNone;
}

uint32_t trackAt(const LibraryIndex& idx, const char* path) {
  const uint32_t t = idx.findTrack(path);
  TEST_ASSERT_NOT_EQUAL_MESSAGE(LibraryIndex::kNone, t, path);
  return t;
}

// A track by its file name, looked for one by one (findTrack() takes no
// file name of 256 bytes or more, and the cut titles' are longer).
uint32_t trackNamed(const LibraryIndex& idx, const std::string& leaf) {
  for (uint32_t t = 0; t < idx.trackCount(); ++t) {
    if (leaf == idx.trackFileName(t)) return t;
  }
  TEST_FAIL_MESSAGE(leaf.c_str());
  return LibraryIndex::kNone;
}

// A key's live() bits: a letter's, a phone key's letters, the space's.
uint32_t keyOf(char c) { return c == ' ' ? kKeySpace : oracle::lettersOf(c); }

}  // namespace

// ---- the words, on hand-made names ----

void test_the_empty_query_offers_every_own_initial() {
  LibraryIndex idx;
  buildHand(idx);
  Search s;
  TEST_ASSERT_EQUAL(Search::Open::Ok, s.open(idx));
  TEST_ASSERT_TRUE(s.busy());
  TEST_ASSERT_EQUAL_UINT32(0, s.live());  // nothing answered before the precompute ends
  finish(s);
  TEST_ASSERT_FALSE(s.busy());
  TEST_ASSERT_EQUAL_STRING("", s.query());
  TEST_ASSERT_EQUAL_INT(0, s.length());
  TEST_ASSERT_EQUAL_UINT32(0, s.count());
  // Own words' initials only: o (Ola), y and z (Zed Yarrow) start secondary
  // words alone; no space or delete on an empty query.
  TEST_ASSERT_EQUAL_STRING("abcdefghilmnpqrstvw", keyNames(s.live()).c_str());
  oracle::Library lib;
  lib.build(idx);
  expectOracle(s, lib, "hand");
  // The precompute looked at every item and read every own name once, the
  // songs' secondary names once a run.
  TEST_ASSERT_EQUAL_UINT32(idx.artistCount() + idx.albumCount() + idx.trackCount(), s.lastItems());
  TEST_ASSERT_TRUE(s.lastNames() >= s.lastItems());
}

void test_accents_nfd_and_ligatures_fold_to_their_letters() {
  LibraryIndex idx;
  buildHand(idx);
  Search s;
  openOver(s, idx);
  const uint32_t nfc = artistNamed(idx, "P\xC3\xA9n\xC3\xA9lope"), nfd = artistNamed(idx, kNfdPenelope);
  for (const char* q : {"pen", "penelope"}) {
    retype(s, q);
    TEST_ASSERT_EQUAL_UINT32(2, s.count(Kind::Artist));
    TEST_ASSERT_TRUE(hasRow(s, Kind::Artist, nfc));
    TEST_ASSERT_TRUE(hasRow(s, Kind::Artist, nfd));
  }
  // The NFD name's second word, typed after its first.
  retype(s, "penelope t");
  TEST_ASSERT_EQUAL_UINT32(1, s.count());
  TEST_ASSERT_TRUE(hasRow(s, Kind::Artist, nfd));
  // ß as ss, Æ as ae, é as e: typed through.
  retype(s, "strasse");
  TEST_ASSERT_TRUE(hasRow(s, Kind::Artist, artistNamed(idx, "Stra\xC3\x9F" "e")));
  retype(s, "stras");
  TEST_ASSERT_EQUAL_UINT32(1u << ('s' - 'a') | kKeySpace | kKeyDelete, s.live());  // the second s of ß next
  retype(s, "aether");
  TEST_ASSERT_TRUE(hasRow(s, Kind::Album, albumNamed(idx, "\xC3\x86ther")));
  retype(s, "deja v");
  const uint32_t deja =
      trackAt(idx, "/music/P\xC3\xA9n\xC3\xA9lope/Caf\xC3\xA9 Society/01 - D\xC3\xA9j\xC3\xA0 Vu.mp3");
  TEST_ASSERT_TRUE(hasRow(s, Kind::Song, deja));
  retype(s, "cafe");
  TEST_ASSERT_TRUE(hasRow(s, Kind::Album, albumNamed(idx, "Caf\xC3\xA9 Society")));
}

void test_apostrophes_join_and_hyphens_split() {
  LibraryIndex idx;
  buildHand(idx);
  Search s;
  openOver(s, idx);
  const uint32_t cant = trackAt(idx, "/music/Stra\xC3\x9F" "e/\xC3\x86ther/01 - Can\xE2\x80\x99t Stop.mp3");
  const uint32_t dont = trackAt(idx, "/music/Stra\xC3\x9F" "e/\xC3\x86ther/02 - Don't Go.mp3");
  retype(s, "can");
  TEST_ASSERT_EQUAL_UINT32(1u << ('t' - 'a') | kKeySpace | kKeyDelete, s.live());  // ’ joins: "cant"
  typeAll(s, "t");
  TEST_ASSERT_TRUE(hasRow(s, Kind::Song, cant));
  retype(s, "dont");
  TEST_ASSERT_TRUE(hasRow(s, Kind::Song, dont));
  // After "can " no t: the apostrophe started no word.
  retype(s, "can ");
  TEST_ASSERT_FALSE(s.live() & 1u << ('t' - 'a'));
  TEST_ASSERT_FALSE(s.type('t'));
  // U+2010 and '-' split: "t pain", "hyphen bound", "ac dc", never "tpain".
  const uint32_t tribute = artistNamed(idx, "T\xE2\x80\x90Pain Tribute");
  retype(s, "pain");
  TEST_ASSERT_TRUE(hasRow(s, Kind::Artist, tribute));
  retype(s, "t");
  TEST_ASSERT_FALSE(s.live() & 1u << ('p' - 'a'));
  typeAll(s, " p");
  TEST_ASSERT_TRUE(hasRow(s, Kind::Artist, tribute));
  retype(s, "hyphen");
  TEST_ASSERT_FALSE(s.live() & 1u << ('b' - 'a'));
  typeAll(s, " b");
  TEST_ASSERT_TRUE(hasRow(s, Kind::Album, albumNamed(idx, "Hyphen\xE2\x80\x90" "Bound")));
  const uint32_t acdc =
      trackAt(idx, "/music/T\xE2\x80\x90Pain Tribute/Hyphen\xE2\x80\x90" "Bound/01 - AC-DC Cover.mp3");
  retype(s, "dc");
  TEST_ASSERT_TRUE(hasRow(s, Kind::Song, acdc));
  retype(s, "ac");
  TEST_ASSERT_FALSE(s.live() & 1u << ('d' - 'a'));
}

void test_digits_are_words_no_key_types() {
  LibraryIndex idx;
  buildHand(idx);
  Search s;
  openOver(s, idx);
  // R2D2 is one word: r finds it, its '2' is no key (e: Reflections; o: Root).
  retype(s, "r");
  TEST_ASSERT_TRUE(hasRow(s, Kind::Artist, artistNamed(idx, "R2D2")));
  TEST_ASSERT_EQUAL_UINT32(1u << ('e' - 'a') | 1u << ('o' - 'a') | kKeySpace | kKeyDelete, s.live());
  // "10 Lanterns": its second word is found, but it doesn't lead (its first
  // word is "10"); The Lantern Choir leads (an article first).
  retype(s, "lan");
  const uint32_t choir = artistNamed(idx, "The Lantern Choir");
  const uint32_t ten = trackAt(idx, "/music/R2D2/1999/01 - 10 Lanterns.mp3");
  TEST_ASSERT_TRUE(s.rank());
  TEST_ASSERT_EQUAL_UINT32(2, s.ranked());
  TEST_ASSERT_TRUE(s.at(0).kind == Kind::Artist && s.at(0).id == choir);
  TEST_ASSERT_TRUE(s.at(1).kind == Kind::Song && s.at(1).id == ten);
}

void test_an_article_leads_with_the_word_after_it() {
  LibraryIndex idx;
  buildHand(idx);
  Search s;
  openOver(s, idx);
  const uint32_t choir = artistNamed(idx, "The Lantern Choir"), theory = artistNamed(idx, "Theory");
  // "the": both artists lead by their first word (Theory has no article),
  // in artistsAZ()'s order: The Lantern Choir under L, before Theory.
  retype(s, "the");
  TEST_ASSERT_EQUAL_UINT32(2, s.count(Kind::Artist));
  TEST_ASSERT_TRUE(s.rank());
  TEST_ASSERT_TRUE(s.at(0).kind == Kind::Artist && s.at(0).id == choir);
  TEST_ASSERT_TRUE(s.at(1).kind == Kind::Artist && s.at(1).id == theory);
  // "cho": a result, not a lead (its third word); "l": a lead.
  oracle::Library lib;
  lib.build(idx);
  retype(s, "cho");
  expectOracle(s, lib, "cho");
  TEST_ASSERT_FALSE(oracle::judge(lib.of(Kind::Artist, choir), oracle::parse("cho")).lead);
  TEST_ASSERT_TRUE(oracle::judge(lib.of(Kind::Artist, choir), oracle::parse("l")).lead);
  retype(s, "l");
  expectOracle(s, lib, "l");
}

void test_secondary_words_find_only_with_an_own_word() {
  LibraryIndex idx;
  buildHand(idx);
  Search s;
  openOver(s, idx);
  oracle::Library lib;
  lib.build(idx);
  const uint32_t sefa = artistNamed(idx, "Sefa Ilmar"), harbour = albumNamed(idx, "Glass Harbour");
  const uint32_t tide = trackAt(idx, "/music/Sefa Ilmar/Glass Harbour/01 - Glass Tide.mp3");
  const uint32_t works = trackAt(idx, "/music/Sefa Ilmar/Glass Harbour/03 - Glassworks.mp3");
  const uint32_t lights = trackAt(idx, "/music/Sefa Ilmar/Glass Harbour/02 - Harbour Lights.mp3");
  // "sefa": the artist alone (its album and songs have it as a secondary word).
  retype(s, "sefa");
  TEST_ASSERT_EQUAL_UINT32(1, s.count());
  TEST_ASSERT_TRUE(hasRow(s, Kind::Artist, sefa));
  // "sefa glass": the album and its songs called Glass...; not Harbour Lights,
  // whose only "glass" is its album's name.
  typeAll(s, " glass");
  TEST_ASSERT_EQUAL_UINT32(0, s.count(Kind::Artist));
  TEST_ASSERT_EQUAL_UINT32(1, s.count(Kind::Album));
  TEST_ASSERT_EQUAL_UINT32(2, s.count(Kind::Song));
  TEST_ASSERT_TRUE(hasRow(s, Kind::Album, harbour));
  TEST_ASSERT_TRUE(hasRow(s, Kind::Song, tide));
  TEST_ASSERT_TRUE(hasRow(s, Kind::Song, works));
  TEST_ASSERT_FALSE(hasRow(s, Kind::Song, lights));
  expectOracle(s, lib, "sefa glass");
  // "glass" alone doesn't list Harbour Lights either.
  retype(s, "glass");
  TEST_ASSERT_FALSE(hasRow(s, Kind::Song, lights));
  expectOracle(s, lib, "glass");
}

void test_a_new_word_can_widen_the_results() {
  // The song "Mirror" by Silver Tides: "s" doesn't list it (no own word of
  // it starts with s), "s m" does.
  LibraryIndex idx;
  buildHand(idx);
  Search s;
  openOver(s, idx);
  oracle::Library lib;
  lib.build(idx);
  const uint32_t mirror = trackAt(idx, "/music/Silver Tides/Reflections/01 - Mirror.mp3");
  retype(s, "s");
  TEST_ASSERT_FALSE(hasRow(s, Kind::Song, mirror));
  expectOracle(s, lib, "s");
  typeAll(s, " ");
  expectOracle(s, lib, "s ");
  TEST_ASSERT_TRUE(s.live() & 1u << ('m' - 'a'));
  typeAll(s, "m");
  TEST_ASSERT_TRUE(hasRow(s, Kind::Song, mirror));
  expectOracle(s, lib, "s m");
  // And back: erasing the m, then the space, gives the same answers as typed.
  typeAll(s, "<");
  expectOracle(s, lib, "s m<");
  typeAll(s, "<");
  expectOracle(s, lib, "s m<<");
  TEST_ASSERT_FALSE(hasRow(s, Kind::Song, mirror));
}

void test_two_typed_words_may_start_one_word() {
  LibraryIndex idx;
  buildHand(idx);
  Search s;
  openOver(s, idx);
  oracle::Library lib;
  lib.build(idx);
  const uint32_t harbour = albumNamed(idx, "Glass Harbour");
  for (const char* q : {"glass gla", "gla gla", "g g", "glass glass"}) {
    retype(s, q);
    TEST_ASSERT_TRUE_MESSAGE(hasRow(s, Kind::Album, harbour), q);
    expectOracle(s, lib, q);
  }
}

void test_empty_names_have_no_words() {
  LibraryIndex idx;
  buildHand(idx);
  Search s;
  openOver(s, idx);
  oracle::Library lib;
  lib.build(idx);
  // The root's own file: artist "" and album "", never results; the song by its title.
  const uint32_t root = trackAt(idx, "/music/01 - Root Song.mp3");
  const uint32_t noArtist = idx.track(root).artist, loose = idx.track(root).album;
  TEST_ASSERT_EQUAL_STRING("", idx.artistName(noArtist));
  TEST_ASSERT_EQUAL_STRING("", idx.albumName(loose));
  TEST_ASSERT_TRUE(lib.of(Kind::Artist, noArtist).own.empty());
  TEST_ASSERT_TRUE(lib.of(Kind::Album, loose).own.empty());
  retype(s, "root");
  TEST_ASSERT_EQUAL_UINT32(1, s.count());
  TEST_ASSERT_TRUE(hasRow(s, Kind::Song, root));
  // An artist's loose track: album "", its secondary words the artist's alone.
  const uint32_t ends = trackAt(idx, "/music/Sefa Ilmar/04 - Loose Ends.mp3");
  TEST_ASSERT_EQUAL_STRING("", idx.albumName(idx.track(ends).album));
  retype(s, "loose");
  TEST_ASSERT_EQUAL_UINT32(1, s.count());
  TEST_ASSERT_TRUE(hasRow(s, Kind::Song, ends));
  typeAll(s, " s");
  TEST_ASSERT_TRUE(hasRow(s, Kind::Song, ends));
  expectOracle(s, lib, "loose s");
}

void test_tag_records_a_compilation_and_own_artists() {
  LibraryIndex idx;
  buildHand(idx);
  Search s;
  openOver(s, idx);
  oracle::Library lib;
  lib.build(idx);
  // The compilation's line, "Various Artists" (the UI's words): the album's
  // secondary words; its songs' are their own artists.
  const uint32_t mix = albumNamed(idx, "Summer Mix");
  TEST_ASSERT_EQUAL_STRING("Various Artists", librarytext::albumArtist(idx, mix));
  retype(s, "summer var");
  TEST_ASSERT_EQUAL_UINT32(1, s.count());
  TEST_ASSERT_TRUE(hasRow(s, Kind::Album, mix));
  const uint32_t wave = trackAt(idx, "/music/Various/Summer Mix/01 - Wave.mp3");
  retype(s, "wave o");  // Ola Brenmark
  TEST_ASSERT_TRUE(hasRow(s, Kind::Song, wave));
  expectOracle(s, lib, "wave o");
  // Dusk's own artist ("Mara Quill, Zed Yarrow", not the album's line): z
  // after "dusk ", not after "dawn " (Dawn Chorus has the album's line).
  const uint32_t dusk = trackAt(idx, "/music/Mara Quill/Duets/01 - Dusk.mp3");
  retype(s, "dusk ");
  TEST_ASSERT_TRUE(s.live() & 1u << ('z' - 'a'));
  typeAll(s, "ze");
  TEST_ASSERT_TRUE(hasRow(s, Kind::Song, dusk));
  expectOracle(s, lib, "dusk ze");
  retype(s, "dawn ");
  TEST_ASSERT_FALSE(s.live() & 1u << ('z' - 'a'));
  TEST_ASSERT_TRUE(s.live() & 1u << ('q' - 'a'));  // Quill: Dawn Chorus's line
  expectOracle(s, lib, "dawn ");
  // Dusk, Dawn Chorus and Daybreak share their album, not their artists
  // (each song's secondary words are its own): "d y" finds Dusk (Yarrow) and
  // Daybreak (Yann), not Dawn Chorus; after "d ya" both an r and an n.
  const uint32_t chorus = trackAt(idx, "/music/Mara Quill/Duets/02 - Dawn Chorus.mp3");
  const uint32_t daybreak = trackAt(idx, "/music/Mara Quill/Duets/03 - Daybreak.mp3");
  retype(s, "d y");
  TEST_ASSERT_TRUE(hasRow(s, Kind::Song, dusk));
  TEST_ASSERT_TRUE(hasRow(s, Kind::Song, daybreak));
  TEST_ASSERT_FALSE(hasRow(s, Kind::Song, chorus));
  expectOracle(s, lib, "d y");
  typeAll(s, "a");
  TEST_ASSERT_TRUE(s.live() & 1u << ('r' - 'a'));
  TEST_ASSERT_TRUE(s.live() & 1u << ('n' - 'a'));
  expectOracle(s, lib, "d ya");
  typeAll(s, "n");
  TEST_ASSERT_EQUAL_UINT32(1, s.count());
  TEST_ASSERT_TRUE(hasRow(s, Kind::Song, daybreak));
  // One typed word's next keys come from own words alone: after "har" a b
  // (Harbour), no t though Hart (Daybreak's artist, a secondary word) has one.
  retype(s, "har");
  TEST_ASSERT_EQUAL_UINT32(1u << ('b' - 'a') | kKeySpace | kKeyDelete, s.live());
  expectOracle(s, lib, "har");
}

void test_limits_of_length_and_words() {
  LibraryIndex idx;
  buildHand(idx);
  Search s;
  openOver(s, idx);
  oracle::Library lib;
  lib.build(idx);
  // 24 letters of a 34-letter word: no room for a 25th, nor a space.
  retype(s, "supercalifragilisticexpi");
  TEST_ASSERT_EQUAL_INT(kMaxQuery, s.length());
  TEST_ASSERT_EQUAL_UINT32(1, s.count());
  TEST_ASSERT_EQUAL_UINT32(kKeyDelete, s.live());
  TEST_ASSERT_FALSE(s.type('a'));
  TEST_ASSERT_FALSE(s.type(' '));
  expectOracle(s, lib, "24 letters");
  // 23: the 24th letter only (a space would leave no room for a letter).
  typeAll(s, "<");
  TEST_ASSERT_EQUAL_UINT32(1u << ('i' - 'a') | kKeyDelete, s.live());
  expectOracle(s, lib, "23 letters");
  // Six words: no seventh.
  retype(s, "a b c d e f");
  TEST_ASSERT_EQUAL_UINT32(1, s.count());
  TEST_ASSERT_FALSE(s.live() & kKeySpace);
  TEST_ASSERT_TRUE(s.live() & 1u << ('f' - 'a'));  // "ff"
  TEST_ASSERT_FALSE(s.type(' '));
  expectOracle(s, lib, "six words");
  typeAll(s, "<");
  TEST_ASSERT_FALSE(s.live() & kKeySpace);  // a trailing space: none twice
  TEST_ASSERT_TRUE(s.live() & 1u << ('g' - 'a'));
  expectOracle(s, lib, "five words and a space");
  // The query's bytes: 'a'-'z' and ' ', NUL-terminated.
  TEST_ASSERT_EQUAL_STRING("a b c d e ", s.query());
  // On the phone's keys, the same limits. The word's first 24 keys: no
  // room for a 25th key, nor a space; its 24 letters spelled, and
  // highlighted to the 24th.
  s.setPhone(true);
  retype(s, "787372254372445478423974");  // supercalifragilisticexpi
  TEST_ASSERT_EQUAL_INT(kMaxQuery, s.length());
  TEST_ASSERT_EQUAL_UINT32(1, s.count());
  TEST_ASSERT_EQUAL_UINT32(kKeyDelete, s.live());
  for (char k = '2'; k <= '9'; ++k) TEST_ASSERT_FALSE(s.type(k));
  TEST_ASSERT_FALSE(s.type(' '));
  expectOracle(s, lib, "24 keys");
  TEST_ASSERT_EQUAL_STRING("supercalifragilisticexpi", spelled(s).c_str());
  size_t from = 99, to = 99;
  TEST_ASSERT_TRUE(s.highlight("Supercalifragilisticexpialidocious", 34, &from, &to));
  TEST_ASSERT_EQUAL_size_t(0, from);
  TEST_ASSERT_EQUAL_size_t(24, to);
  // 23: the 24th letter's key only (live() has its i; a space would leave
  // no room for a key).
  typeAll(s, "<");
  TEST_ASSERT_EQUAL_UINT32(1u << ('i' - 'a') | kKeyDelete, s.live());
  expectOracle(s, lib, "23 keys");
  // Six words: no seventh. a b c d e f on the keys, 2 2 2 3 3 3, finds 7
  // (two typed words may start one word): the first row, the album First
  // Light, spells each 2 by its artist's Choir and each 3 by its First.
  retype(s, "2 2 2 3 3 3");
  TEST_ASSERT_EQUAL_UINT32(7, s.count());
  TEST_ASSERT_FALSE(s.live() & kKeySpace);
  TEST_ASSERT_TRUE(s.live() & oracle::lettersOf('3'));  // the sixth word goes on
  TEST_ASSERT_FALSE(s.type(' '));
  expectOracle(s, lib, "six words on the keys");
  TEST_ASSERT_TRUE(s.rank(1));
  TEST_ASSERT_TRUE(s.at(0).kind == Kind::Album && s.at(0).id == albumNamed(idx, "First Light"));
  TEST_ASSERT_EQUAL_STRING("c c c f f f", spelled(s).c_str());
  typeAll(s, "<");
  TEST_ASSERT_FALSE(s.live() & kKeySpace);  // a trailing space: none twice
  TEST_ASSERT_TRUE(s.live() & oracle::lettersOf('4'));
  expectOracle(s, lib, "five words and a space, on the keys");
  // The query's bytes: '2'-'9' and ' ', NUL-terminated.
  TEST_ASSERT_EQUAL_STRING("2 2 2 3 3 ", s.query());
}

void test_type_refuses_what_isnt_live() {
  LibraryIndex idx;
  buildHand(idx);
  Search s;
  TEST_ASSERT_FALSE(s.type('a'));  // nothing open
  TEST_ASSERT_FALSE(s.erase());
  TEST_ASSERT_EQUAL(Search::Open::Ok, s.open(idx));
  TEST_ASSERT_FALSE(s.type('g'));  // busy: the precompute
  s.step(3);
  TEST_ASSERT_TRUE(s.busy());
  TEST_ASSERT_FALSE(s.type('g'));
  finish(s);
  TEST_ASSERT_FALSE(s.type(' '));  // a leading space
  TEST_ASSERT_FALSE(s.erase());    // nothing to erase
  TEST_ASSERT_FALSE(s.type('z'));  // dead: no own word starts with z
  TEST_ASSERT_FALSE(s.type('G'));  // 'a'-'z' only
  TEST_ASSERT_FALSE(s.type('1'));
  TEST_ASSERT_FALSE(s.type('-'));
  TEST_ASSERT_FALSE(s.type(0));
  TEST_ASSERT_EQUAL_STRING("", s.query());
  TEST_ASSERT_TRUE(s.type('g'));
  TEST_ASSERT_TRUE(s.busy());  // a slice to run
  TEST_ASSERT_FALSE(s.type('l'));
  TEST_ASSERT_FALSE(s.erase());
  TEST_ASSERT_FALSE(s.rank());
  finish(s, 1);
  TEST_ASSERT_TRUE(s.type(' '));
  finish(s);
  TEST_ASSERT_FALSE(s.type(' '));  // a double space
  TEST_ASSERT_EQUAL_STRING("g ", s.query());
  TEST_ASSERT_TRUE(s.erase());
  TEST_ASSERT_TRUE(s.erase());
  TEST_ASSERT_FALSE(s.busy());
  TEST_ASSERT_FALSE(s.erase());
}

void test_erase_and_clear_and_the_generation() {
  LibraryIndex idx;
  buildHand(idx);
  Search s;
  TEST_ASSERT_EQUAL_UINT32(0, s.generation());
  openOver(s, idx);
  oracle::Library lib;
  lib.build(idx);
  uint32_t g = s.generation();
  TEST_ASSERT_NOT_EQUAL(0, g);
  // Every change of the query changes it, the moment it changes.
  for (const char* k : {"g", "l", "a", "<", " ", "h", "<", "<"}) {
    TEST_ASSERT_TRUE(*k == '<' ? s.erase() : s.type(*k));
    TEST_ASSERT_NOT_EQUAL(g, s.generation());
    g = s.generation();
    finish(s, 7);
    expectOracle(s, lib, k);
  }
  // A space erased gives back the keys before it, with no work.
  TEST_ASSERT_EQUAL_STRING("gl", s.query());
  const uint32_t before = s.live();
  typeAll(s, " ");
  TEST_ASSERT_TRUE(s.erase());
  TEST_ASSERT_FALSE(s.busy());
  TEST_ASSERT_EQUAL_HEX32(before, s.live());
  TEST_ASSERT_EQUAL_UINT32(0, s.lastItems());
  expectOracle(s, lib, "gl_<");
  // clear() in the middle of a work: "" at once, the precompute's answers.
  typeAll(s, "a");
  TEST_ASSERT_TRUE(s.type('s'));
  TEST_ASSERT_TRUE(s.busy());
  g = s.generation();
  s.clear();
  TEST_ASSERT_FALSE(s.busy());
  TEST_ASSERT_NOT_EQUAL(g, s.generation());
  TEST_ASSERT_EQUAL_STRING("", s.query());
  expectOracle(s, lib, "cleared");
  g = s.generation();
  s.clear();  // "" already: no change
  TEST_ASSERT_EQUAL_UINT32(g, s.generation());
  // Erasing to "" is the empty query too.
  typeAll(s, "s<");
  TEST_ASSERT_FALSE(s.busy());
  expectOracle(s, lib, "s<");
  // open() again: a generation the old block never had; close(): 0.
  g = s.generation();
  TEST_ASSERT_EQUAL(Search::Open::Ok, s.open(idx));
  TEST_ASSERT_NOT_EQUAL(g, s.generation());
  finish(s);
  s.close();
  TEST_ASSERT_EQUAL_UINT32(0, s.generation());
  TEST_ASSERT_EQUAL_UINT32(0, s.live());
  TEST_ASSERT_EQUAL_STRING("", s.query());
  TEST_ASSERT_TRUE(s.step(10));
}

void test_rank_orders_kinds_then_leads_then_the_views() {
  LibraryIndex idx;
  buildHand(idx);
  Search s;
  openOver(s, idx);
  // "gla": the album Glass Harbour, then the songs: the leads Glass Tide and
  // Glassworks in allTracks()'s order (artist, album, track), then
  // Shattered Glass.
  retype(s, "gla");
  TEST_ASSERT_TRUE(s.rank());
  TEST_ASSERT_EQUAL_UINT32(4, s.ranked());
  TEST_ASSERT_EQUAL_UINT32(4, s.count());
  const Search::Item want[] = {
      {Kind::Album, albumNamed(idx, "Glass Harbour")},
      {Kind::Song, trackAt(idx, "/music/Sefa Ilmar/Glass Harbour/01 - Glass Tide.mp3")},
      {Kind::Song, trackAt(idx, "/music/Sefa Ilmar/Glass Harbour/03 - Glassworks.mp3")},
      {Kind::Song, trackAt(idx, "/music/Silver Tides/Reflections/02 - Shattered Glass.mp3")},
  };
  for (uint32_t r = 0; r < 4; ++r) {
    TEST_ASSERT_TRUE(s.at(r).kind == want[r].kind);
    TEST_ASSERT_EQUAL_UINT32(want[r].id, s.at(r).id);
  }
  TEST_ASSERT_EQUAL_UINT32(LibraryIndex::kNone, s.at(4).id);  // past the rows
  // A change of the query drops the rows.
  typeAll(s, "s");
  TEST_ASSERT_EQUAL_UINT32(0, s.ranked());
}

void test_rank_stops_at_the_cap() {
  LibraryIndex idx;
  buildSynth(idx, synth::specFor(5000), false);
  oracle::Library lib;
  lib.build(idx);
  Search s;
  openOver(s, idx);
  // The commonest initial: far more results than rows.
  uint32_t best = 0, most = 0;
  const uint32_t initials = s.live();
  for (int c = 0; c < 26; ++c) {
    if (!(initials >> c & 1)) continue;
    retype(s, std::string(1, static_cast<char>('a' + c)).c_str());
    if (s.count() > most) {
      most = s.count();
      best = static_cast<uint32_t>(c);
    }
  }
  TEST_ASSERT_TRUE(most > kMaxRanked);
  retype(s, std::string(1, static_cast<char>('a' + best)).c_str());
  TEST_ASSERT_TRUE(s.rank());
  TEST_ASSERT_EQUAL_UINT32(kMaxRanked, s.ranked());
  TEST_ASSERT_EQUAL_UINT32(most, s.count());
  expectOracle(s, lib, "the cap");
}

void test_highlight_ranges() {
  LibraryIndex idx;
  buildHand(idx);
  Search s;
  size_t from = 0, to = 0;
  TEST_ASSERT_FALSE(s.highlight("Glass", 5, &from, &to));  // nothing open
  openOver(s, idx);
  TEST_ASSERT_FALSE(s.highlight("Glass", 5, &from, &to));  // the empty query
  struct Case {
    const char* query;
    const char* name;
    bool found;
    size_t from, to;
  };
  const Case cases[] = {
      {"gla", "Glass Harbour", true, 0, 3},
      {"gla", "Shattered Glass", true, 10, 13},
      {"gla", "Mirror", false, 0, 0},
      {"glass har", "Glass Harbour", true, 0, 5},  // the first word a typed word starts
      {"har gla", "Glass Harbour", true, 0, 3},
      {"g g", "Glass Harbour", true, 0, 1},
      // Two typed words of different lengths starting the same word: the
      // longer one's cover, whichever comes first.
      {"s sil", "Silver Tides", true, 0, 3},
      {"gla g", "Glass Harbour", true, 0, 3},
      {"stras", "Stra\xC3\x9F" "e", true, 0, 6},  // a part of ß's "ss": the whole ß
      {"strasse", "Stra\xC3\x9F" "e", true, 0, 7},
      {"s", "Stra\xC3\x9F" "e", true, 0, 1},
      {"pe", kNfdPenelope, true, 0, 4},  // the NFD accent stays with its e
      {"pen", kNfdPenelope, true, 0, 5},
      {"penelope", kNfdPenelope, true, 0, 12},
      {"pe", "P\xC3\xA9n\xC3\xA9lope", true, 0, 3},
      {"a", "\xC3\x86ther", true, 0, 2},  // Æ is "ae": a covers it whole
      {"aet", "\xC3\x86ther", true, 0, 3},
      {"can", "Can\xE2\x80\x99t Stop", true, 0, 3},
      {"cant", "Can\xE2\x80\x99t Stop", true, 0, 7},  // through the ’
      {"st", "Can\xE2\x80\x99t Stop", true, 8, 10},
      {"lan", "10 Lanterns", true, 3, 6},
      {"ro", "'Round Midnight", true, 1, 3},  // a leading apostrophe isn't the word's
      {"deja", "D\xC3\xA9j\xC3\xA0 Vu", true, 0, 6},
      {"pain", "T\xE2\x80\x90Pain Tribute", true, 4, 8},
  };
  for (const Case& c : cases) {
    retype(s, c.query);
    from = to = 99;
    const bool found = s.highlight(c.name, std::strlen(c.name), &from, &to);
    char msg[96];
    snprintf(msg, sizeof(msg), "\"%s\" in \"%s\"", c.query, c.name);
    TEST_ASSERT_EQUAL_MESSAGE(c.found, found, msg);
    // The oracle's rule (the walks hold the engine to it) gives each too.
    size_t oracleFrom = 99, oracleTo = 99;
    TEST_ASSERT_EQUAL_MESSAGE(c.found, oracle::highlight(c.name, oracle::parse(c.query).typed, &oracleFrom, &oracleTo),
                              msg);
    if (!c.found) continue;
    TEST_ASSERT_EQUAL_size_t_MESSAGE(c.from, from, msg);
    TEST_ASSERT_EQUAL_size_t_MESSAGE(c.to, to, msg);
    TEST_ASSERT_EQUAL_size_t_MESSAGE(c.from, oracleFrom, msg);
    TEST_ASSERT_EQUAL_size_t_MESSAGE(c.to, oracleTo, msg);
  }
  // A slice: never read past its length.
  retype(s, "gla");
  TEST_ASSERT_TRUE(s.highlight("Glass", 3, &from, &to));
  TEST_ASSERT_EQUAL_size_t(3, to);
  TEST_ASSERT_FALSE(s.highlight("Glass", 2, &from, &to));
  TEST_ASSERT_FALSE(s.highlight(nullptr, 0, &from, &to));
}

namespace {

// highlight() of the query typed, in [name, name + len), the engine's and
// the oracle's: `found`, and when found [from, to).
void expectRange(const Search& s, const char* name, size_t len, bool found, size_t from, size_t to) {
  char msg[400];
  snprintf(msg, sizeof(msg), "\"%s\" in \"%.*s\"", s.query(), static_cast<int>(len), name);
  size_t f = 99, t = 99;
  TEST_ASSERT_EQUAL_MESSAGE(found, s.highlight(name, len, &f, &t), msg);
  if (found) {
    TEST_ASSERT_EQUAL_size_t_MESSAGE(from, f, msg);
    TEST_ASSERT_EQUAL_size_t_MESSAGE(to, t, msg);
  }
  f = t = 99;
  TEST_ASSERT_EQUAL_MESSAGE(found, oracle::highlight(std::string(name, len), oracle::parse(s.query()).typed, &f, &t),
                            msg);
  if (found) {
    TEST_ASSERT_EQUAL_size_t_MESSAGE(from, f, msg);
    TEST_ASSERT_EQUAL_size_t_MESSAGE(to, t, msg);
  }
}

}  // namespace

// highlight()'s ranges on the exotic library's names, worked out by hand
// from the header's rule (the oracle's rule gives each one too), and the
// titles the index cut or sliced, read in place.
void test_highlight_ranges_on_exotic_names() {
  LibraryIndex idx;
  buildExotic(idx);
  Search s;
  openOver(s, idx);
  struct Case {
    const char* query;
    const char* name;
    bool found;
    size_t from, to;
  };
  const Case cases[] = {
      // © is "(c)" and ® "(R)": a word inside one code point, from its first
      // byte; a mark after it isn't covered (the header's words would cover
      // it: the engine's way, which the oracle follows).
      {"c", "\xC2\xA9\xCC\x81 Records", true, 0, 2},
      {"rec", "\xC2\xA9\xCC\x81 Records", true, 5, 8},
      {"r", "Studio\xC2\xAE\xCC\x80 Sessions", true, 6, 8},
      {"se", "Studio\xC2\xAE\xCC\x80 Sessions", true, 11, 13},
      {"live", "Live\xC2\xAE\xCC\x81", true, 0, 4},
      {"r", "Live\xC2\xAE\xCC\x81", true, 4, 6},
      {"co", "\xC2\xA9 Copyright", true, 3, 5},
      {"c co", "\xC2\xA9 Copyright", true, 0, 2},  // the first word a typed word starts: "c"
      // Apostrophes join: U+0092, ʼ and ´ are covered when a typed word goes
      // on past them, and never at a word's ends.
      {"dont", "Don\xC2\x92t Look Back", true, 0, 6},
      {"don", "Don\xC2\x92t Look Back", true, 0, 3},
      {"l", "Don\xC2\x92t Look Back", true, 7, 8},
      {"n", "Rock \xC2\xB4n\xC2\xB4 Roll", true, 7, 8},
      {"rol", "Rock \xC2\xB4n\xC2\xB4 Roll", true, 11, 14},
      {"gangstas", "Gangsta\xCA\xBCs Choir", true, 0, 10},
      {"gangsta", "Gangsta\xCA\xBCs Choir", true, 0, 7},
      {"til", "\xE2\x80\x99Til \xC2\xB4Tomorrow\xC2\xB4", true, 3, 6},
      {"tomorrow", "\xE2\x80\x99Til \xC2\xB4Tomorrow\xC2\xB4", true, 9, 17},
      // A soft hyphen and a zero-width space join and fold to nothing: one
      // right after the cover is the cover's.
      {"wunder", "Wunder\xC2\xAD" "bar", true, 0, 8},
      {"wunderb", "Wunder\xC2\xAD" "bar", true, 0, 9},
      {"ex", "Ex\xC2\xADtra\xC2\xADor\xC2\xAD" "di\xC2\xADnary", true, 0, 4},
      {"extra", "Ex\xC2\xADtra\xC2\xADor\xC2\xAD" "di\xC2\xADnary", true, 0, 9},
      {"extraordinary", "Ex\xC2\xADtra\xC2\xADor\xC2\xAD" "di\xC2\xADnary", true, 0, 21},
      {"zero", "Zero\xE2\x80\x8BWidth", true, 0, 7},
      {"zerow", "Zero\xE2\x80\x8BWidth", true, 0, 8},
      {"space", "Space\xE2\x80\x8B Age \xE2\x80\x8BLounge", true, 0, 8},
      {"lo", "Space\xE2\x80\x8B Age \xE2\x80\x8BLounge", true, 16, 18},
      // What Full folding can't spell splits; a Cyrillic word alone is no word.
      {"nd", "So\xD0\xAEnd of \xCE\xA9mega", true, 4, 6},
      {"m", "So\xD0\xAEnd of \xCE\xA9mega", true, 12, 13},
      {"kino", "\xD0\x93\xD1\x80\xD1\x83\xD0\xBF\xD0\xBF\xD0\xB0 Kino", true, 13, 17},
      {"kino", "\xD0\x9A\xD0\xB8\xD0\xBD\xD0\xBE", false, 0, 0},
      {"tokyo", "\xE6\x9D\xB1\xE4\xBA\xAC Tokyo", true, 7, 12},
      {"b", "The \xD0\x9A\xD0\xB8\xD0\xBD\xD0\xBE Band", true, 13, 14},
      {"seo", "\xEC\x84\x9C\xEC\x9A\xB8 Seoul", true, 7, 10},
      // Letters of other sizes: fullwidth (3 bytes), U+008A as Š, ǅ as "Dz".
      {"fu", "\xEF\xBC\xA6\xEF\xBD\x95\xEF\xBD\x8C\xEF\xBD\x8C Moon", true, 0, 6},
      {"moo", "\xEF\xBC\xA6\xEF\xBD\x95\xEF\xBD\x8C\xEF\xBD\x8C Moon", true, 13, 16},
      {"skoda", "\xC2\x8Akoda Blues", true, 0, 6},
      {"d", "\xC7\x85" "emal", true, 0, 2},
      {"dze", "\xC7\x85" "emal", true, 0, 3},
      // A typed word that ends inside ß's "ss" or Æ's "ae" covers it whole,
      // and the mark after it.
      {"stra", "Stra\xC3\x9F\xCC\xA3" "e Kids", true, 0, 4},
      {"stras", "Stra\xC3\x9F\xCC\xA3" "e Kids", true, 0, 8},
      {"strasse", "Stra\xC3\x9F\xCC\xA3" "e Kids", true, 0, 9},
      {"a", "\xC3\x86\xCC\x81ther Waves", true, 0, 4},
      {"aet", "\xC3\x86\xCC\x81ther Waves", true, 0, 5},
      {"umlaut", "\xC2\xA8Umlaut\xC2\xA8 Spacing", true, 2, 10},
      // NFD: each mark stays with its letter (two on one e); a mark before
      // any letter is no word's.
      {"a", "\xCC\x81" "Accent First", true, 2, 3},
      {"vi", "Vie\xCC\x82\xCC\x81t Nam", true, 0, 2},
      {"vie", "Vie\xCC\x82\xCC\x81t Nam", true, 0, 7},
      {"zo", "Zo\xCC\x88" "e\xCC\x88 A\xCC\x8Angstro\xCC\x88m", true, 0, 4},
      {"zoe", "Zo\xCC\x88" "e\xCC\x88 A\xCC\x8Angstro\xCC\x88m", true, 0, 7},
      {"angstro", "Zo\xCC\x88" "e\xCC\x88 A\xCC\x8Angstro\xCC\x88m", true, 8, 19},
      {"angstrom", "Zo\xCC\x88" "e\xCC\x88 A\xCC\x8Angstro\xCC\x88m", true, 8, 20},
      {"gudmundsdo", "Bjo\xCC\x88rk Gudmundsdo\xCC\x81ttir", true, 8, 20},
      {"brule", "Cre\xCC\x80me Bru\xCC\x82le\xCC\x81" "e", true, 8, 17},
      // Two words a typed word starts: the first.
      {"echo", "Echo Echoes", true, 0, 4},
      {"echoe", "Echo Echoes", true, 5, 10},
      {"echo echoe", "Echo Echoes", true, 0, 4},
      {"e", "4Ever Night Nights", false, 0, 0},  // a digit starts its first word
      {"nights", "4Ever Night Nights", true, 12, 18},
      // Long words: 24 typed letters of 45; units past a ß; an NFD Ü.
      {"pneumonoultramicroscopic", "Pneumonoultramicroscopicsilicovolcanoconiosis", true, 0, 24},
      {"gros", "Gro\xC3\x9Fstadtstra\xC3\x9F" "enbahnhaltestelle", true, 0, 5},
      {"grossstadtstras", "Gro\xC3\x9Fstadtstra\xC3\x9F" "enbahnhaltestelle", true, 0, 16},
      {"unbelievablyunforgettabl", "U\xCC\x88nbelievablyunforgettablyunpronounceable", true, 0, 26},
      // An article changes no range.
      {"lob", "Los  Lobos", true, 5, 8},
      {"lan", "La La Land Trio", true, 6, 9},
      {"m", "Le\xC2\xA0Mans", true, 4, 5},
  };
  for (const Case& c : cases) {
    retype(s, c.query);
    expectRange(s, c.name, std::strlen(c.name), c.found, c.from, c.to);
  }
  // The titles the index cut or sliced, read in place: what follows each in
  // its file name would change its range or its words if it were read.
  struct Slice {
    std::string file;
    const char* query;
    uint8_t len;  // the title's bytes in the index
    bool found;
    size_t from, to;
  };
  const Slice slices[] = {
      {"01 - " + kCutCafe + ".mp3", "caf", 255, true, 251, 254},
      {"01 - " + kCutCafe + ".mp3", "cafe", 255, false, 0, 0},  // its é cut
      {"02 - " + kCutZero + ".mp3", "zero", 255, true, 249, 253},  // nor the space cut
      {"02 - " + kCutRecord + ".mp3", "ab", 254, true, 252, 254},  // nor the acute after it
      {"01 - Cafe\xCC\x81 Society.mp3", "cafe", 4, true, 0, 4},  // nor this one
  };
  for (const Slice& c : slices) {
    retype(s, c.query);
    uint8_t len = 0;
    const char* title = idx.trackTitle(trackNamed(idx, c.file), &len);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(c.len, len, c.file.c_str());
    expectRange(s, title, len, c.found, c.from, c.to);
  }
}

void test_one_block_from_the_hooks_and_every_byte_back() {
  LibraryIndex idx;
  buildHand(idx);
  Heap::reset();
  {
    Search s(Heap::alloc, Heap::release);
    TEST_ASSERT_FALSE(s.isOpen());
    TEST_ASSERT_EQUAL_size_t(0, s.bytes());
    TEST_ASSERT_EQUAL(Search::Open::Ok, s.open(idx));
    TEST_ASSERT_TRUE(s.isOpen());
    TEST_ASSERT_TRUE(s.over(idx));
    TEST_ASSERT_EQUAL_size_t(1, Heap::allocs);
    TEST_ASSERT_EQUAL_size_t(Heap::live, s.bytes());
    // Its parts: two masks an item, four bitmaps, the rows, the state.
    const size_t items = idx.artistCount() + idx.albumCount() + idx.trackCount();
    const size_t words = (items + 31) / 32;
    const size_t parts = items * 8 + words * 16 + kMaxRanked * 4;
    TEST_ASSERT_TRUE(s.bytes() > parts && s.bytes() < parts + 1024);
    // No allocation after open(): a whole session of keys, ranks and highlights.
    finish(s);
    typeAll(s, "gla<<lass g<ha");
    s.rank();
    size_t from = 0, to = 0;
    s.highlight("Glass Harbour", 13, &from, &to);
    typeAll(s, "<<<");
    s.clear();
    TEST_ASSERT_EQUAL_size_t(1, Heap::allocs);
    s.close();
    TEST_ASSERT_EQUAL_size_t(0, Heap::live);
    TEST_ASSERT_FALSE(s.isOpen());
    TEST_ASSERT_FALSE(s.over(idx));
    // Opened again and left open: the destructor gives it back.
    TEST_ASSERT_EQUAL(Search::Open::Ok, s.open(idx));
    TEST_ASSERT_EQUAL(Search::Open::Ok, s.open(idx));  // over the old one: let go first
    TEST_ASSERT_EQUAL_size_t(s.bytes(), Heap::live);
  }
  TEST_ASSERT_EQUAL_size_t(0, Heap::live);
  // No memory: nothing held, and what was held let go.
  {
    Search s(Heap::alloc, Heap::release);
    TEST_ASSERT_EQUAL(Search::Open::Ok, s.open(idx));
    const size_t bytes = s.bytes();
    Heap::limit = bytes - 1;
    TEST_ASSERT_EQUAL(Search::Open::NoMemory, s.open(idx));
    TEST_ASSERT_FALSE(s.isOpen());
    TEST_ASSERT_EQUAL_size_t(0, s.bytes());
    TEST_ASSERT_EQUAL_size_t(0, Heap::live);
    TEST_ASSERT_TRUE(s.step(100));
    TEST_ASSERT_FALSE(s.busy());
    TEST_ASSERT_EQUAL_UINT32(0, s.live());
    TEST_ASSERT_EQUAL_UINT32(0, s.count());
    TEST_ASSERT_FALSE(s.type('g'));
    TEST_ASSERT_FALSE(s.rank());
    Heap::limit = bytes;
    TEST_ASSERT_EQUAL(Search::Open::Ok, s.open(idx));
  }
  TEST_ASSERT_EQUAL_size_t(0, Heap::live);
  Heap::reset();
}

void test_over_names_the_index_it_was_opened_on() {
  LibraryIndex a, b;
  buildHand(a);
  buildHand(b);
  Search s;
  openOver(s, a);
  TEST_ASSERT_TRUE(s.over(a));
  TEST_ASSERT_FALSE(s.over(b));  // another object, the same names
  // A rebuild: other counts and stamp.
  TEST_ASSERT_TRUE(a.begin("/music"));
  TEST_ASSERT_EQUAL(LibraryIndex::Add::Added, a.addFile("/music/Sefa Ilmar/Glass Harbour/01 - Glass Tide.mp3"));
  TEST_ASSERT_TRUE(a.finish());
  TEST_ASSERT_FALSE(s.over(a));
  s.close();
  // The index rebuilt under an open search (its owner should have closed
  // it): the work stops at the next step, no keys, no results, no rows, and
  // no key after a clear() either.
  LibraryIndex c;
  buildHand(c);
  openOver(s, c);
  typeAll(s, "gl");
  TEST_ASSERT_TRUE(s.type('a'));
  TEST_ASSERT_TRUE(c.begin("/music"));
  TEST_ASSERT_EQUAL(LibraryIndex::Add::Added, c.addFile("/music/Sefa Ilmar/Glass Harbour/01 - Glass Tide.mp3"));
  TEST_ASSERT_TRUE(c.finish());
  TEST_ASSERT_TRUE(s.step(1));
  TEST_ASSERT_FALSE(s.busy());
  TEST_ASSERT_EQUAL_UINT32(0, s.live());
  TEST_ASSERT_EQUAL_UINT32(0, s.count());
  TEST_ASSERT_FALSE(s.rank());
  TEST_ASSERT_FALSE(s.type('s'));
  s.clear();
  TEST_ASSERT_EQUAL_UINT32(0, s.live());
  TEST_ASSERT_FALSE(s.over(c));
  // Idle when it changed: rank() finds it.
  openOver(s, c);
  typeAll(s, "gl");
  c.clear();
  TEST_ASSERT_FALSE(s.rank());
  TEST_ASSERT_EQUAL_UINT32(0, s.count());
  s.close();
  // An index that isn't built yet: an empty search, no keys.
  LibraryIndex none;
  openOver(s, none);
  TEST_ASSERT_EQUAL_UINT32(0, s.live());
  TEST_ASSERT_EQUAL_UINT32(0, s.count());
  TEST_ASSERT_FALSE(s.type('a'));
}

void test_the_work_counts_its_items_and_names() {
  LibraryIndex idx;
  buildHand(idx);
  Search s;
  openOver(s, idx);
  const uint32_t items = idx.artistCount() + idx.albumCount() + idx.trackCount();
  TEST_ASSERT_EQUAL_UINT32(items, s.lastItems());
  // One letter: the masks alone, every item looked at, no name read.
  retype(s, "g");
  TEST_ASSERT_EQUAL_UINT32(items, s.lastItems());
  TEST_ASSERT_EQUAL_UINT32(0, s.lastNames());
  // The next letter: only the first letter's relaxed set, names read.
  const uint32_t relaxed = s.count();  // (here every g-word item is a result)
  typeAll(s, "l");
  TEST_ASSERT_TRUE(s.lastItems() >= relaxed && s.lastItems() < items);
  TEST_ASSERT_TRUE(s.lastNames() > 0);
  // A space: the masks of the results alone.
  typeAll(s, " ");
  TEST_ASSERT_TRUE(s.lastItems() > 0 && s.lastItems() < items);
  TEST_ASSERT_EQUAL_UINT32(0, s.lastNames());
  // Erasing "gl " back to "gl" then "g": from a held relaxed set, not every item.
  typeAll(s, "<<");
  TEST_ASSERT_TRUE(s.lastItems() < items);
}

// ---- the phone's keys, rank(max) and spell() ----

void test_phone_letters_are_the_keypads() {
  // The keypad's letters (the oracle's own table): every letter on one key,
  // nothing on any other byte.
  uint32_t all = 0;
  for (char k = '2'; k <= '9'; ++k) {
    TEST_ASSERT_EQUAL_HEX32(oracle::lettersOf(k), librarysearch::phoneLetters(k));
    TEST_ASSERT_EQUAL_HEX32(0, all & librarysearch::phoneLetters(k));
    all |= librarysearch::phoneLetters(k);
  }
  TEST_ASSERT_EQUAL_HEX32(kKeyLetters, all);
  for (int c = 0; c < 256; ++c) {
    if (c < '2' || c > '9') TEST_ASSERT_EQUAL_HEX32(0, librarysearch::phoneLetters(static_cast<char>(c)));
  }
  TEST_ASSERT_EQUAL_HEX32(1u << ('p' - 'a') | 1u << ('q' - 'a') | 1u << ('r' - 'a') | 1u << ('s' - 'a'),
                          librarysearch::phoneLetters('7'));
  for (char l = 'a'; l <= 'z'; ++l) TEST_ASSERT_TRUE(librarysearch::phoneLetters(oracle::keyFor(l)) >> (l - 'a') & 1u);
}

void test_phone_keys_find_by_key() {
  LibraryIndex idx;
  buildHand(idx);
  Search s;
  openOver(s, idx);
  oracle::Library lib;
  lib.build(idx);
  // "gla" in letters and 4 5 2 on the phone's keys: the same rows in the
  // same order (no other word starts with g h or i, then j k or l, then a b
  // or c); the query as typed.
  retype(s, "gla");
  TEST_ASSERT_TRUE(s.rank());
  std::vector<uint32_t> gla;
  for (uint32_t r = 0; r < s.ranked(); ++r) gla.push_back(static_cast<uint32_t>(s.at(r).kind) << 30 | s.at(r).id);
  s.setPhone(true);
  TEST_ASSERT_TRUE(s.phone());
  typeAll(s, "452");
  TEST_ASSERT_EQUAL_STRING("452", s.query());
  TEST_ASSERT_EQUAL_INT(3, s.length());
  TEST_ASSERT_EQUAL_UINT32(4, s.count());
  TEST_ASSERT_TRUE(s.rank());
  TEST_ASSERT_EQUAL_UINT32(gla.size(), s.ranked());
  for (uint32_t r = 0; r < s.ranked(); ++r) {
    TEST_ASSERT_EQUAL_HEX32(gla[r], static_cast<uint32_t>(s.at(r).kind) << 30 | s.at(r).id);
  }
  // live() is letters: Glass's s, the space, delete; so 7 alone of the keys.
  TEST_ASSERT_EQUAL_STRING("s_<", keyNames(s.live()).c_str());
  for (char k = '2'; k <= '9'; ++k) {
    if (k != '7') TEST_ASSERT_FALSE(s.type(k));
  }
  // Letters, and the digits no key has, are refused on the phone's keys.
  for (char c : {'s', 'g', 'S', '0', '1', '*', '#', '-'}) TEST_ASSERT_FALSE(s.type(c));
  TEST_ASSERT_EQUAL_STRING("452", s.query());
  expectOracle(s, lib, "452");
  typeAll(s, "7");
  expectOracle(s, lib, "4527");
  // A digit is no key's: 7 finds R2D2 (its r), no two keys do (its 2).
  const uint32_t r2d2 = artistNamed(idx, "R2D2");
  retype(s, "7");
  TEST_ASSERT_TRUE(hasRow(s, Kind::Artist, r2d2));
  expectOracle(s, lib, "7");
  int seconds = 0;
  for (char k = '2'; k <= '9'; ++k) {
    if (!(s.live() & oracle::lettersOf(k))) continue;
    const char two[] = {k, 0};
    typeAll(s, two);
    TEST_ASSERT_FALSE(hasRow(s, Kind::Artist, r2d2));
    expectOracle(s, lib, "7, a second key");
    typeAll(s, "<");
    ++seconds;
  }
  TEST_ASSERT_TRUE(seconds >= 4);
  // A key is live exactly when one of its letters is: after 4, the letters
  // after g, h and i at the start of own words.
  retype(s, "4");
  expectOracle(s, lib, "4");
  TEST_ASSERT_TRUE(s.live() & 1u << ('l' - 'a'));  // Glass, Ilmar
  TEST_ASSERT_TRUE(s.live() & 1u << ('a' - 'a'));  // Harbour
  // Two words, a trailing space, an erase back: the oracle's answers.
  for (const char* k : {" ", "4", "2", "7", "<", "<", "<", "<"}) {
    typeAll(s, k);
    expectOracle(s, lib, k);
  }
  // Keys of one byte each and a space after them, worked out again from
  // every item's masks (two keys typed after the space and erased: no
  // relaxed set of a prefix is held then): each typed word on its own, as
  // an item with a word starting with g, h or i and none with j, k or l is
  // no result of "4 5"; the trailing space adds nothing.
  retype(s, "4 5");
  const uint32_t both[3] = {s.count(Kind::Artist), s.count(Kind::Album), s.count(Kind::Song)};
  typeAll(s, " ");
  for (int k = 0; k < 2; ++k) {
    std::vector<char> keys, dead;
    keysOf(s, &keys, &dead);
    TEST_ASSERT_FALSE(keys.empty());
    const char one[] = {keys[0], 0};
    typeAll(s, one);
  }
  typeAll(s, "<<");
  TEST_ASSERT_EQUAL_STRING("4 5 ", s.query());
  TEST_ASSERT_EQUAL_UINT32(idx.artistCount() + idx.albumCount() + idx.trackCount(), s.lastItems());
  TEST_ASSERT_EQUAL_UINT32(both[0], s.count(Kind::Artist));
  TEST_ASSERT_EQUAL_UINT32(both[1], s.count(Kind::Album));
  TEST_ASSERT_EQUAL_UINT32(both[2], s.count(Kind::Song));
  expectOracle(s, lib, "4 5 , from every item's masks");
  // highlight() by key, its ranges as the letters' (an NFD accent with its
  // letter, the whole ß, through an apostrophe).
  struct Case {
    const char* query;
    const char* name;
    bool found;
    size_t from, to;
  };
  const Case cases[] = {
      {"452", "Glass Harbour", true, 0, 3},
      {"452", "Shattered Glass", true, 10, 13},
      {"452 427", "Glass Harbour", true, 0, 3},  // the first word one starts
      {"427 452", "Glass Harbour", true, 0, 3},
      {"4 452", "Glass Harbour", true, 0, 3},  // two that start it: the longer
      {"7", "R2D2", true, 0, 1},
      {"72", "R2D2", false, 0, 0},  // a digit is no key's
      {"78727", "Stra\xC3\x9F" "e", true, 0, 6},
      {"7872773", "Stra\xC3\x9F" "e", true, 0, 7},
      {"736", kNfdPenelope, true, 0, 5},
      {"2268", "Can\xE2\x80\x99t Stop", true, 0, 7},
      {"526", "10 Lanterns", true, 3, 6},
      {"76", "'Round Midnight", true, 1, 3},
  };
  for (const Case& c : cases) {
    retype(s, c.query);
    expectRange(s, c.name, std::strlen(c.name), c.found, c.from, c.to);
  }
}

void test_set_phone_empties_the_query_and_keeps_the_fold() {
  LibraryIndex idx;
  buildHand(idx);
  oracle::Library lib;
  lib.build(idx);
  const uint32_t items = idx.artistCount() + idx.albumCount() + idx.trackCount();
  Heap::reset();
  {
    Search s(Heap::alloc, Heap::release);
    s.setPhone(true);  // nothing open: nothing to set
    TEST_ASSERT_FALSE(s.phone());
    TEST_ASSERT_EQUAL(Search::Open::Ok, s.open(idx));
    TEST_ASSERT_FALSE(s.phone());  // open() starts with letters
    // During the precompute: the keys change, the fold carries on from the
    // item it was at (every item once: as many one-item slices after the
    // change as there were items left; a fold begun again would take them
    // all), and its answers at its end.
    for (int k = 0; k < 10; ++k) TEST_ASSERT_FALSE(s.step(1));
    uint32_t g = s.generation();
    s.setPhone(true);
    TEST_ASSERT_TRUE(s.phone());
    TEST_ASSERT_TRUE(s.busy());
    TEST_ASSERT_NOT_EQUAL(g, s.generation());
    TEST_ASSERT_FALSE(s.type('4'));  // (busy)
    uint32_t slices = 1;
    while (!s.step(1)) ++slices;
    TEST_ASSERT_EQUAL_UINT32(items - 10, slices);
    TEST_ASSERT_EQUAL_UINT32(items, s.lastItems());
    TEST_ASSERT_EQUAL_STRING("abcdefghilmnpqrstvw", keyNames(s.live()).c_str());  // letters either way
    expectOracle(s, lib, "phone keys, the fold done");
    TEST_ASSERT_FALSE(s.type('g'));
    typeAll(s, "452");
    // The same keys again: no change, the query and its rows kept.
    TEST_ASSERT_TRUE(s.rank());
    g = s.generation();
    s.setPhone(true);
    TEST_ASSERT_EQUAL_STRING("452", s.query());
    TEST_ASSERT_EQUAL_UINT32(g, s.generation());
    TEST_ASSERT_EQUAL_UINT32(4, s.ranked());
    // Back to letters: the query emptied, its rows gone, the generation
    // moved, no work (the precompute's answers: nothing folded again).
    s.setPhone(false);
    TEST_ASSERT_FALSE(s.phone());
    TEST_ASSERT_FALSE(s.busy());
    TEST_ASSERT_EQUAL_STRING("", s.query());
    TEST_ASSERT_NOT_EQUAL(g, s.generation());
    TEST_ASSERT_EQUAL_UINT32(0, s.ranked());
    TEST_ASSERT_EQUAL_UINT32(0, s.count());
    TEST_ASSERT_EQUAL_UINT32(0, s.lastItems());
    TEST_ASSERT_EQUAL_STRING("abcdefghilmnpqrstvw", keyNames(s.live()).c_str());
    expectOracle(s, lib, "letters again");
    TEST_ASSERT_FALSE(s.type('4'));
    // The empty query too: the generation moves (nothing else to drop).
    g = s.generation();
    s.setPhone(true);
    TEST_ASSERT_NOT_EQUAL(g, s.generation());
    TEST_ASSERT_FALSE(s.busy());
    s.setPhone(false);
    // A work running is dropped.
    typeAll(s, "gl");
    TEST_ASSERT_TRUE(s.type('a'));
    TEST_ASSERT_TRUE(s.busy());
    s.setPhone(true);
    TEST_ASSERT_FALSE(s.busy());
    TEST_ASSERT_EQUAL_STRING("", s.query());
    // No relaxed set of one kind's query serves the other's: "g" in letters
    // holds g's (the prefix of length 1 a 4 would start from), and 4 finds
    // h and i words too (Hyphen‐Bound has no g word at all).
    s.setPhone(false);
    typeAll(s, "g");
    s.setPhone(true);
    for (const char* k : {"4", "5", "2", "<", "<", "<"}) {
      typeAll(s, k);
      expectOracle(s, lib, k);
    }
    // And back: letters after the phone's keys (their sets, all wider than
    // the letters', would only cost work).
    typeAll(s, "45");
    s.setPhone(false);
    for (const char* k : {"g", "l", "<", "<", "h", "a"}) {
      typeAll(s, k);
      expectOracle(s, lib, k);
    }
    // No allocation for any of it; open() again starts with letters.
    TEST_ASSERT_EQUAL_size_t(1, Heap::allocs);
    s.setPhone(true);
    TEST_ASSERT_EQUAL(Search::Open::Ok, s.open(idx));
    TEST_ASSERT_FALSE(s.phone());
    finish(s);
    s.close();
    TEST_ASSERT_FALSE(s.phone());
  }
  TEST_ASSERT_EQUAL_size_t(0, Heap::live);
  Heap::reset();
}

namespace {

// Types the live key (a letter, or a phone key) that finds the most.
void typeCommonest(Search& s) {
  std::vector<char> keys, dead;
  keysOf(s, &keys, &dead);
  char best = 0;
  uint32_t most = 0;
  for (char k : keys) {
    TEST_ASSERT_TRUE(s.type(k));
    finish(s);
    if (s.count() > most) {
      most = s.count();
      best = k;
    }
    TEST_ASSERT_TRUE(s.erase());
    finish(s);
  }
  TEST_ASSERT_TRUE(best != 0);
  TEST_ASSERT_TRUE(s.type(best));
  finish(s);
}

}  // namespace

void test_rank_max_gives_the_full_ranks_first_rows() {
  LibraryIndex idx;
  buildSynth(idx, synth::specFor(5000), false);
  Search s;
  TEST_ASSERT_FALSE(s.rank(1));  // nothing open
  openOver(s, idx);
  const uint32_t maxes[] = {0, 1, 2, 3, 7, 100, kMaxRanked - 1, kMaxRanked, kMaxRanked + 1, 0xFFFFFFFFu};
  for (int phone = 0; phone < 2; ++phone) {
    s.setPhone(phone == 1);
    // The commonest first key (more results than rows), the commonest second
    // one, a space, and the commonest key after it.
    for (int k = 0; k < 4; ++k) {
      if (k == 2) {
        TEST_ASSERT_TRUE(s.type(' '));
        finish(s);
      } else {
        typeCommonest(s);
      }
      char msg[64];
      snprintf(msg, sizeof(msg), "\"%s\", %u results", s.query(), static_cast<unsigned>(s.count()));
      TEST_ASSERT_TRUE_MESSAGE(s.rank(), msg);
      if (k == 0) TEST_ASSERT_TRUE_MESSAGE(s.count() > kMaxRanked, msg);
      std::vector<Search::Item> full;
      for (uint32_t r = 0; r < s.ranked(); ++r) full.push_back(s.at(r));
      // Each max in turn: the full rank's first rows, each rank() replacing
      // the last one's under the same generation (fewer for a smaller max).
      const uint32_t g = s.generation();
      for (uint32_t max : maxes) {
        const uint32_t want = std::min<uint32_t>(max, static_cast<uint32_t>(full.size()));
        TEST_ASSERT_EQUAL_MESSAGE(want > 0, s.rank(max), msg);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(want, s.ranked(), msg);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(g, s.generation(), msg);
        for (uint32_t r = 0; r < want; ++r) {
          TEST_ASSERT_TRUE_MESSAGE(s.at(r).kind == full[r].kind && s.at(r).id == full[r].id, msg);
        }
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(LibraryIndex::kNone, s.at(want).id, msg);  // past the rows
      }
    }
    // Busy: none, whatever max.
    TEST_ASSERT_TRUE(s.erase());
    TEST_ASSERT_TRUE(s.busy());
    TEST_ASSERT_FALSE(s.rank(1));
    TEST_ASSERT_EQUAL_UINT32(0, s.ranked());
    finish(s);
    s.clear();
  }
}

void test_spell_gives_the_first_rows_letters() {
  LibraryIndex idx;
  buildHand(idx);
  Search s;
  char out[kMaxQuery + 1] = {'#', 0};
  TEST_ASSERT_EQUAL_size_t(0, s.spell(out, sizeof(out)));  // nothing open: ""
  TEST_ASSERT_EQUAL_STRING("", out);
  openOver(s, idx);
  oracle::Library lib;
  lib.build(idx);
  const uint32_t harbour = albumNamed(idx, "Glass Harbour");
  auto best = [&](Kind kind, uint32_t id) {
    TEST_ASSERT_TRUE(s.rank(1));
    TEST_ASSERT_EQUAL_UINT32(1, s.ranked());
    TEST_ASSERT_TRUE(s.at(0).kind == kind);
    TEST_ASSERT_EQUAL_UINT32(id, s.at(0).id);
  };
  // Letters: the query itself, ranked or not.
  retype(s, "gla");
  TEST_ASSERT_EQUAL_STRING("gla", spelled(s).c_str());
  best(Kind::Album, harbour);
  TEST_ASSERT_EQUAL_STRING("gla", spelled(s).c_str());
  s.setPhone(true);
  // No row yet: the keys as typed. The first row (the album Glass Harbour)
  // spells them.
  typeAll(s, "452");
  TEST_ASSERT_EQUAL_STRING("452", spelled(s).c_str());
  best(Kind::Album, harbour);
  TEST_ASSERT_EQUAL_STRING("gla", spelled(s).c_str());
  // Each typed word from the first word it starts; two may start one word;
  // a secondary word spells one no own word starts (the album's artist).
  const struct {
    const char* query;
    const char* spell;
  } cases[] = {
      {"452 427", "gla har"},
      {"427 452", "har gla"},
      {"4 452", "g gla"},
      {"7332 45277", "sefa glass"},
      {"452 ", "gla "},  // a trailing space as typed
  };
  for (const auto& c : cases) {
    retype(s, c.query);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(c.query, spelled(s).c_str(), c.query);  // no row yet
    best(Kind::Album, harbour);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(c.spell, spelled(s).c_str(), c.query);
    expectOracle(s, lib, c.query);
  }
  // The cut: at size - 1 bytes, NUL-terminated; nothing written at size 0.
  retype(s, "452 427");
  best(Kind::Album, harbour);
  char six[6];
  TEST_ASSERT_EQUAL_size_t(5, s.spell(six, sizeof(six)));
  TEST_ASSERT_EQUAL_STRING("gla h", six);
  char three[3];
  TEST_ASSERT_EQUAL_size_t(2, s.spell(three, sizeof(three)));
  TEST_ASSERT_EQUAL_STRING("gl", three);
  char one[1] = {'#'};
  TEST_ASSERT_EQUAL_size_t(0, s.spell(one, sizeof(one)));
  TEST_ASSERT_EQUAL_CHAR(0, one[0]);
  one[0] = '#';
  TEST_ASSERT_EQUAL_size_t(0, s.spell(one, 0));
  TEST_ASSERT_EQUAL_CHAR('#', one[0]);
  TEST_ASSERT_EQUAL_size_t(0, s.spell(nullptr, 8));
  // A word no word of the row starts stays as typed: here the UI's words
  // changed under the rows (a compilation's line is the UI's "Various
  // Artists"; the page closes the search when a language is picked).
  const uint32_t mix = albumNamed(idx, "Summer Mix");
  retype(s, "786637 827");
  TEST_ASSERT_EQUAL_UINT32(1, s.count());
  best(Kind::Album, mix);
  TEST_ASSERT_EQUAL_STRING("summer var", spelled(s).c_str());
  uistr::setLang(uistr::Lang::De);  // "Verschiedene Künstler": no v, a or b, ...
  TEST_ASSERT_EQUAL_STRING("summer 827", spelled(s).c_str());
  uistr::setLang(uistr::Lang::En);
  // The index changed under it: no name read, the query as typed.
  LibraryIndex c;
  buildHand(c);
  Search t;
  openOver(t, c);
  t.setPhone(true);
  typeAll(t, "452");
  TEST_ASSERT_TRUE(t.rank(1));
  TEST_ASSERT_EQUAL_STRING("gla", spelled(t).c_str());
  TEST_ASSERT_TRUE(c.begin("/music"));
  TEST_ASSERT_EQUAL(LibraryIndex::Add::Added, c.addFile("/music/Sefa Ilmar/Glass Harbour/01 - Glass Tide.mp3"));
  TEST_ASSERT_TRUE(c.finish());
  TEST_ASSERT_EQUAL_STRING("452", spelled(t).c_str());
}

// ---- the oracle, over synthetic libraries ----

void test_oracle_hand_library_random_walks() {
  LibraryIndex idx;
  buildHand(idx);
  oracle::Library lib;
  lib.build(idx);
  Search s;
  openOver(s, idx, 5);
  walkLive(s, lib, 11, 60, 14, "hand walks");
  walkToward(s, lib, 12, 120, "hand toward");
  checked.print("the hand library");
  s.setPhone(true);
  walkLive(s, lib, 13, 60, 14, "hand walks, phone");
  walkToward(s, lib, 14, 120, "hand toward, phone");
  checked.print("the hand library, on the phone's keys");
}

void test_oracle_untagged_interleaved() {
  LibraryIndex idx;
  buildSynth(idx, synth::specFor(2000), false);
  oracle::Library lib;
  lib.build(idx);
  Search s;
  openOver(s, idx, 1000);
  expectOracle(s, lib, "specFor(2000)");
  walkLive(s, lib, 21, 40, 12, "specFor(2000) walks");
  walkToward(s, lib, 22, 120, "specFor(2000) toward");
  checked.print("specFor(2000), interleaved");
  s.setPhone(true);
  expectOracle(s, lib, "specFor(2000), phone");
  walkLive(s, lib, 23, 40, 12, "specFor(2000) walks, phone");
  walkToward(s, lib, 24, 120, "specFor(2000) toward, phone");
  checked.print("specFor(2000), interleaved, on the phone's keys");
}

void test_oracle_user_shape_in_album_order() {
  LibraryIndex idx;
  buildSynth(idx, synth::userShape(5000), true);
  oracle::Library lib;
  lib.build(idx);
  Search s;
  openOver(s, idx, 256);
  expectOracle(s, lib, "userShape(5000)");
  walkLive(s, lib, 31, 30, 12, "userShape(5000) walks");
  walkToward(s, lib, 32, 100, "userShape(5000) toward");
  checked.print("userShape(5000), album order");
  s.setPhone(true);
  walkLive(s, lib, 33, 30, 12, "userShape(5000) walks, phone");
  walkToward(s, lib, 34, 100, "userShape(5000) toward, phone");
  checked.print("userShape(5000), album order, on the phone's keys");
}

void test_oracle_tagged_in_album_order() {
  LibraryIndex idx;
  buildTagged(idx, synth::specFor(3000), true);
  oracle::Library lib;
  lib.build(idx);
  Search s;
  openOver(s, idx, 7);
  expectOracle(s, lib, "tagged specFor(3000)");
  walkLive(s, lib, 41, 30, 12, "tagged walks");
  walkToward(s, lib, 42, 120, "tagged toward");
  checked.print("tagged specFor(3000), album order");
  s.setPhone(true);
  walkLive(s, lib, 43, 30, 12, "tagged walks, phone");
  walkToward(s, lib, 44, 120, "tagged toward, phone");
  checked.print("tagged specFor(3000), album order, on the phone's keys");
}

void test_oracle_tagged_user_shape_interleaved() {
  LibraryIndex idx;
  buildTagged(idx, synth::userShape(2500), false);
  oracle::Library lib;
  lib.build(idx);
  Search s;
  openOver(s, idx);
  walkLive(s, lib, 51, 30, 12, "tagged userShape walks");
  walkToward(s, lib, 52, 100, "tagged userShape toward");
  checked.print("tagged userShape(2500), interleaved");
  s.setPhone(true);
  walkLive(s, lib, 53, 30, 12, "tagged userShape walks, phone");
  walkToward(s, lib, 54, 100, "tagged userShape toward, phone");
  checked.print("tagged userShape(2500), interleaved, on the phone's keys");
}

void test_oracle_exotic_library() {
  LibraryIndex idx;
  buildExotic(idx);
  TEST_ASSERT_EQUAL_UINT32(18, idx.artistCount());
  TEST_ASSERT_EQUAL_UINT32(20, idx.albumCount());
  TEST_ASSERT_EQUAL_UINT32(34, idx.trackCount());
  oracle::Library lib;
  lib.build(idx);
  lib.everyName = true;
  // Two readings of the oracle's one rule agree: its words, and the words
  // its highlight() finds the code points of.
  for (const oracle::Item& o : lib.items) {
    const std::vector<oracle::Word> ws = oracle::spans(oracle::points(o.name.data(), o.name.data() + o.name.size()));
    TEST_ASSERT_EQUAL_size_t_MESSAGE(o.own.size(), ws.size(), o.name.c_str());
    for (size_t k = 0; k < ws.size(); ++k) {
      TEST_ASSERT_EQUAL_STRING_MESSAGE(o.own[k].c_str(), ws[k].text.c_str(), o.name.c_str());
    }
  }
  Search s;
  openOver(s, idx, 3);
  expectOracle(s, lib, "exotic");
  walkLive(s, lib, 81, 80, 14, "exotic walks");
  walkToward(s, lib, 82, 200, "exotic toward");
  checked.print("the exotic library");
  s.setPhone(true);
  expectOracle(s, lib, "exotic, phone");
  walkLive(s, lib, 83, 80, 14, "exotic walks, phone");
  walkToward(s, lib, 84, 200, "exotic toward, phone");
  checked.print("the exotic library, on the phone's keys");
}

// ---- slicing and narrowing ----

void test_every_budget_gives_the_same_answers() {
  LibraryIndex idx;
  buildTagged(idx, synth::specFor(2000), true);
  constexpr int kEngines = 5;
  Search s[kEngines];
  for (int e = 0; e < kEngines; ++e) openOver(s[e], idx, kBudgets[e]);
  // The same keys for each (chosen by the first engine's live keys), every
  // answer compared, the work's items and names too; in letters, then on
  // the phone's keys.
  Rng rng(61);
  for (int phone = 0; phone < 2; ++phone) {
    for (Search& e : s) e.setPhone(phone == 1);
    for (int walk = 0; walk < 25; ++walk) {
      for (Search& e : s) e.clear();
      for (int k = 0; k < 12; ++k) {
        const uint32_t live = s[0].live();
        std::vector<char> keys, dead;
        keysOf(s[0], &keys, &dead);
        if (live & kKeySpace) keys.push_back(' ');
        if ((live & kKeyDelete) && rng.below(6) == 0) keys.assign(1, '<');
        if (keys.empty()) break;
        const char key = keys[rng.below(static_cast<uint32_t>(keys.size()))];
        for (int e = 0; e < kEngines; ++e) {
          TEST_ASSERT_TRUE(key == '<' ? s[e].erase() : s[e].type(key));
          uint32_t steps = 0;
          while (!s[e].step(kBudgets[e])) ++steps;
          if (kBudgets[e] == 1) TEST_ASSERT_TRUE(steps + 1 >= s[e].lastItems());  // a slice of one item
        }
        s[0].rank();
        for (int e = 1; e < kEngines; ++e) {
          char msg[64];
          snprintf(msg, sizeof(msg), "\"%s\" budget %u", s[0].query(), static_cast<unsigned>(kBudgets[e]));
          TEST_ASSERT_EQUAL_STRING_MESSAGE(s[0].query(), s[e].query(), msg);
          TEST_ASSERT_EQUAL_HEX32_MESSAGE(s[0].live(), s[e].live(), msg);
          for (Kind kind : {Kind::Artist, Kind::Album, Kind::Song}) {
            TEST_ASSERT_EQUAL_UINT32_MESSAGE(s[0].count(kind), s[e].count(kind), msg);
          }
          TEST_ASSERT_EQUAL_UINT32_MESSAGE(s[0].lastItems(), s[e].lastItems(), msg);
          TEST_ASSERT_EQUAL_UINT32_MESSAGE(s[0].lastNames(), s[e].lastNames(), msg);
          s[e].rank();
          TEST_ASSERT_EQUAL_UINT32_MESSAGE(s[0].ranked(), s[e].ranked(), msg);
          for (uint32_t r = 0; r < s[0].ranked(); ++r) {
            TEST_ASSERT_TRUE_MESSAGE(s[0].at(r).kind == s[e].at(r).kind && s[0].at(r).id == s[e].at(r).id, msg);
          }
        }
      }
    }
  }
}

void test_step_keeps_to_its_budget() {
  LibraryIndex idx;
  buildSynth(idx, synth::specFor(2000), false);
  Search s;
  TEST_ASSERT_EQUAL(Search::Open::Ok, s.open(idx));
  const uint32_t items = idx.artistCount() + idx.albumCount() + idx.trackCount();
  // The precompute: exactly `budget` items a slice.
  uint32_t slices = 0;
  while (!s.step(100)) ++slices;
  TEST_ASSERT_EQUAL_UINT32((items + 99) / 100 - 1, slices);
  TEST_ASSERT_EQUAL_UINT32(items, s.lastItems());
  // A query: at most `budget` items a slice, so slices >= items / budget.
  TEST_ASSERT_TRUE(s.type('s'));
  slices = 0;
  while (!s.step(64)) ++slices;
  TEST_ASSERT_EQUAL_UINT32(items, s.lastItems());
  TEST_ASSERT_TRUE(slices + 1 >= items / 64);
  TEST_ASSERT_TRUE(s.type('i'));
  slices = 0;
  while (!s.step(16)) ++slices;
  TEST_ASSERT_TRUE(slices + 1 >= s.lastItems() / 16);
  // step(0) still moves (as one item).
  TEST_ASSERT_TRUE(s.type('l'));
  uint32_t zero = 0;
  while (!s.step(0)) ++zero;
  TEST_ASSERT_EQUAL_UINT32(s.lastItems(), zero + 1);
}

// Each way a work starts, named, the oracle's answers after every key: a key
// narrowing the last query's relaxed set; an erase from the set the query
// before the last key had (exact); two erases (no set held: every item's
// masks); a space typed (the masks of R) and erased (its keys given back);
// a letter after a space erased (a trailing space's work); a space erased
// whose keys aren't held (a later space took their place: from R). In
// letters, then on the phone's keys (each letter's key: a key finds what
// its letters find, so every key of them is live).
void test_each_way_a_work_starts_matches_the_oracle() {
  // "the lan<< l<<..." erases the second space (its keys given back), then
  // "the " is a trailing space's work and erasing that space has no keys
  // held (the second space took their place).
  const char* const sequences[] = {"gla<<<",       "s m<<<", "s m <<<<", "the lan<< l<<<<<<<", "s s s<<<s<<<",
                                   "sil mir<<<<<<<"};
  for (int phone = 0; phone < 2; ++phone) {
    for (int library = 0; library < 2; ++library) {
      LibraryIndex idx;
      if (library == 0) {
        buildHand(idx);
      } else {
        buildSynth(idx, synth::userShape(4000), true);
      }
      oracle::Library lib;
      lib.build(idx);
      Search s;
      openOver(s, idx);
      s.setPhone(phone == 1);
      for (const char* letters : sequences) {
        std::string keys = letters;
        if (phone) {
          for (char& c : keys) c = c >= 'a' && c <= 'z' ? oracle::keyFor(c) : c;
        }
        s.clear();
        for (size_t k = 0; k < keys.size(); ++k) {
          char msg[80];
          snprintf(msg, sizeof(msg), "library %d, \"%s\" at key %d", library, keys.c_str(), static_cast<int>(k));
          TEST_ASSERT_TRUE_MESSAGE(keys[k] == '<' ? s.erase() : s.type(keys[k]), msg);
          finish(s, 3);
          expectOracle(s, lib, msg);
        }
        TEST_ASSERT_EQUAL_STRING("", s.query());
      }
    }
    checked.print(phone ? "each way a work starts, on the phone's keys" : "each way a work starts");
  }
}

void test_narrowing_equals_from_scratch() {
  LibraryIndex idx;
  buildSynth(idx, synth::userShape(3000), true);
  oracle::Library lib;
  lib.build(idx);
  // The same queries reached straight, through detours (keys typed and
  // erased: the relaxed sets the engine holds then), and after clear(): the
  // same answers, the oracle's. In letters, then on the phone's keys.
  Search straight, detour;
  openOver(straight, idx);
  openOver(detour, idx);
  // The keys typeable now: the live letters (phone keys), then the space.
  auto typeable = [](const Search& e) {
    std::vector<char> keys, dead;
    keysOf(e, &keys, &dead);
    if (e.live() & kKeySpace) keys.push_back(' ');
    return keys;
  };
  Rng rng(71);
  for (int phone = 0; phone < 2; ++phone) {
    straight.setPhone(phone == 1);
    detour.setPhone(phone == 1);
    int compared = 0;
    for (int t = 0; t < 60; ++t) {
      // A query the keys allow, straight.
      straight.clear();
      std::string q;
      for (int k = 0; k < 8; ++k) {
        const std::vector<char> keys = typeable(straight);
        if (keys.empty()) break;
        const char c = keys[rng.below(static_cast<uint32_t>(keys.size()))];
        TEST_ASSERT_TRUE(straight.type(c));
        finish(straight);
        q += c;
      }
      if (q.empty()) continue;
      // The detour: each key, then (at random) a live key typed and erased,
      // or two keys erased and retyped.
      detour.clear();
      for (size_t i = 0; i < q.size(); ++i) {
        TEST_ASSERT_TRUE(detour.type(q[i]));
        finish(detour, 7);
        const uint32_t r = rng.below(3);
        if (r == 0) {
          const std::vector<char> keys = typeable(detour);
          if (!keys.empty()) {
            TEST_ASSERT_TRUE(detour.type(keys[0]));
            finish(detour, 7);
            TEST_ASSERT_TRUE(detour.erase());
            finish(detour, 7);
          }
        } else if (r == 1 && i >= 1) {
          TEST_ASSERT_TRUE(detour.erase());
          finish(detour, 7);
          TEST_ASSERT_TRUE(detour.erase());
          finish(detour, 7);
          TEST_ASSERT_TRUE(detour.type(q[i - 1]));
          finish(detour, 7);
          TEST_ASSERT_TRUE(detour.type(q[i]));
          finish(detour, 7);
        }
        TEST_ASSERT_EQUAL_STRING(q.substr(0, i + 1).c_str(), detour.query());
      }
      TEST_ASSERT_EQUAL_STRING(q.c_str(), detour.query());
      TEST_ASSERT_EQUAL_HEX32(straight.live(), detour.live());
      TEST_ASSERT_EQUAL_UINT32(straight.count(), detour.count());
      expectOracle(straight, lib, "straight");
      expectOracle(detour, lib, "detour");
      // Erased back to each prefix: the oracle's answers for it.
      while (detour.length() > 0) {
        TEST_ASSERT_TRUE(detour.erase());
        finish(detour, 1000);
        expectOracle(detour, lib, "erased");
      }
      ++compared;
    }
    TEST_ASSERT_TRUE(compared > 40);
    checked.print(phone ? "narrowing against from scratch, on the phone's keys" : "narrowing against from scratch");
  }
}

// ---- MEASURED-HOST timings (for information: the device is far slower) ----

namespace {

using Clock = std::chrono::steady_clock;
double usSince(Clock::time_point t0) {
  return std::chrono::duration<double, std::micro>(Clock::now() - t0).count();
}

// Each key's work, timed: µs, items looked at, names read, results.
void timeKeys(Search& s, const char* keys) {
  s.clear();
  printf("[search]   \"%s\":", keys);
  for (const char* k = keys; *k; ++k) {
    if (!(s.live() & keyOf(*k))) {
      printf(" '%c' dead", *k);
      break;
    }
    const Clock::time_point t0 = Clock::now();
    TEST_ASSERT_TRUE(s.type(*k));
    finish(s);
    printf(" %c %.0f us (%u items, %u names, %u)", *k == ' ' ? '_' : *k, usSince(t0),
           static_cast<unsigned>(s.lastItems()), static_cast<unsigned>(s.lastNames()),
           static_cast<unsigned>(s.count()));
  }
  printf("\n");
}

}  // namespace

void test_measured_host_20k_user_shape() {
  for (int order = 0; order < 2; ++order) {
    LibraryIndex idx;
    const synth::Spec spec = synth::userShape(20000);
    buildSynth(idx, spec, order == 1);
    Search s;
    const Clock::time_point t0 = Clock::now();
    TEST_ASSERT_EQUAL(Search::Open::Ok, s.open(idx));
    double worst = 0;
    for (;;) {
      const Clock::time_point t1 = Clock::now();
      const bool done = s.step(1024);
      worst = std::max(worst, usSince(t1));
      if (done) break;
    }
    const double open = usSince(t0);
    const uint32_t items = idx.artistCount() + idx.albumCount() + idx.trackCount();
    printf("[search] MEASURED-HOST userShape(20000) %s: %u artists, %u albums, %u songs; block %u B; "
           "open + precompute %.0f us (%u names; slowest step(1024) %.0f us)\n",
           order ? "in album order" : "interleaved (synth::addTracks)", static_cast<unsigned>(idx.artistCount()),
           static_cast<unsigned>(idx.albumCount()), static_cast<unsigned>(idx.trackCount()),
           static_cast<unsigned>(s.bytes()), open, static_cast<unsigned>(s.lastNames()), worst);
    TEST_ASSERT_EQUAL_UINT32(items, s.lastItems());
    for (const char* q : {"s", "m", "gl", "gla", "glas", "mid", "midn", "silv", "s m", "sil mir", "the lan",
                          "golden h", "neon tides"}) {
      timeKeys(s, q);
    }
    // rank(): the most results there are (the commonest letter).
    retype(s, "s");
    Clock::time_point t2 = Clock::now();
    TEST_ASSERT_TRUE(s.rank());
    const double rankOne = usSince(t2);
    const uint32_t many = s.count();
    retype(s, "midn");
    t2 = Clock::now();
    const bool any = s.rank();
    printf("[search]   rank(): \"s\" %u results, %u rows in %.0f us; \"midn\" %u results in %.0f us\n",
           static_cast<unsigned>(many), static_cast<unsigned>(s.ranked()), rankOne,
           static_cast<unsigned>(s.count()), any ? usSince(t2) : 0.0);
    // The slowest slice of the heaviest keys (the second letter after a
    // common first one; the first word after a space) at the page's budgets.
    for (uint32_t budget : {256u, 1024u}) {
      double slowest = 0;
      for (const char* q : {"si", "s m"}) {
        s.clear();
        for (const char* k = q; *k; ++k) {
          TEST_ASSERT_TRUE(s.type(*k));
          for (;;) {
            const Clock::time_point t3 = Clock::now();
            const bool done = s.step(budget);
            slowest = std::max(slowest, usSince(t3));
            if (done) break;
          }
        }
      }
      printf("[search]   slowest step(%u) over \"si\" and \"s m\": %.0f us\n", static_cast<unsigned>(budget),
             slowest);
    }
    // On the phone's keys: the same words' keys ("sil mir" is 745 647), the
    // keys page's rank(1), the heaviest slices.
    s.setPhone(true);
    printf("[search]   on the phone's keys:\n");
    for (const char* q : {"7", "6", "45", "452", "4527", "643", "6436", "7458", "7 6", "745 647", "843 526", "465336 4",
                          "6366 84337"}) {
      timeKeys(s, q);
    }
    retype(s, "7");
    t2 = Clock::now();
    TEST_ASSERT_TRUE(s.rank(1));
    const double rankFirst = usSince(t2);
    t2 = Clock::now();
    TEST_ASSERT_TRUE(s.rank());
    printf("[search]   rank(1): \"7\" %u results, the first row in %.0f us (rank(): %u rows in %.0f us)\n",
           static_cast<unsigned>(s.count()), rankFirst, static_cast<unsigned>(s.ranked()), usSince(t2));
    for (uint32_t budget : {256u, 1024u}) {
      double slowest = 0;
      for (const char* q : {"74", "7 6"}) {
        s.clear();
        for (const char* k = q; *k; ++k) {
          TEST_ASSERT_TRUE(s.type(*k));
          for (;;) {
            const Clock::time_point t3 = Clock::now();
            const bool done = s.step(budget);
            slowest = std::max(slowest, usSince(t3));
            if (done) break;
          }
        }
      }
      printf("[search]   slowest step(%u) over \"74\" and \"7 6\": %.0f us\n", static_cast<unsigned>(budget),
             slowest);
    }
    s.setPhone(false);
  }
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_the_empty_query_offers_every_own_initial);
  RUN_TEST(test_accents_nfd_and_ligatures_fold_to_their_letters);
  RUN_TEST(test_apostrophes_join_and_hyphens_split);
  RUN_TEST(test_digits_are_words_no_key_types);
  RUN_TEST(test_an_article_leads_with_the_word_after_it);
  RUN_TEST(test_secondary_words_find_only_with_an_own_word);
  RUN_TEST(test_a_new_word_can_widen_the_results);
  RUN_TEST(test_two_typed_words_may_start_one_word);
  RUN_TEST(test_empty_names_have_no_words);
  RUN_TEST(test_tag_records_a_compilation_and_own_artists);
  RUN_TEST(test_limits_of_length_and_words);
  RUN_TEST(test_type_refuses_what_isnt_live);
  RUN_TEST(test_erase_and_clear_and_the_generation);
  RUN_TEST(test_rank_orders_kinds_then_leads_then_the_views);
  RUN_TEST(test_rank_stops_at_the_cap);
  RUN_TEST(test_highlight_ranges);
  RUN_TEST(test_highlight_ranges_on_exotic_names);
  RUN_TEST(test_one_block_from_the_hooks_and_every_byte_back);
  RUN_TEST(test_over_names_the_index_it_was_opened_on);
  RUN_TEST(test_the_work_counts_its_items_and_names);
  RUN_TEST(test_phone_letters_are_the_keypads);
  RUN_TEST(test_phone_keys_find_by_key);
  RUN_TEST(test_set_phone_empties_the_query_and_keeps_the_fold);
  RUN_TEST(test_rank_max_gives_the_full_ranks_first_rows);
  RUN_TEST(test_spell_gives_the_first_rows_letters);
  RUN_TEST(test_oracle_hand_library_random_walks);
  RUN_TEST(test_oracle_untagged_interleaved);
  RUN_TEST(test_oracle_user_shape_in_album_order);
  RUN_TEST(test_oracle_tagged_in_album_order);
  RUN_TEST(test_oracle_tagged_user_shape_interleaved);
  RUN_TEST(test_oracle_exotic_library);
  RUN_TEST(test_every_budget_gives_the_same_answers);
  RUN_TEST(test_step_keeps_to_its_budget);
  RUN_TEST(test_each_way_a_work_starts_matches_the_oracle);
  RUN_TEST(test_narrowing_equals_from_scratch);
  RUN_TEST(test_measured_host_20k_user_shape);
  return UNITY_END();
}
