// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// Host tests for the search's other boards as numbers (lib/core
// SearchLayout): the phone keys, the smart keys and QWERTY (slide to
// type), and the key ids every board shares with ui/SearchPage. For each
// board: every pixel of every key is that key on a calibrated panel; the
// splits; each key's centre on a panel with no correction saved (the
// lab's, which reads right; one that reads x + skew(x), the model the
// splits move by; a true one) and its margins there (QWERTY's on the
// lab's: its key or the next one, which the slide corrects; and what its
// right half gives up, m's right 13 px to delete); the band's edges and
// readings clamped at the right edge. The phone's faces against the
// letters its keys find (librarysearch); the smart keys at every count
// from 0 to 28; QWERTY's reach, its rows and its bubble. (The letter
// grid's own are test_ui_library's.)
// Run: pio test -e native -f test_search_keys
#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <initializer_list>

#include "LibrarySearch.h"
#include "SearchLayout.h"
#include "TouchCalibration.h"

void setUp() {}
void tearDown() {}

namespace {

namespace sl = searchlayout;

// What a panel reads for a finger at true x: the lab's uncorrected one (it
// reads right: TouchCalibration::labFitX(), saturating at 0 and at 319, the
// edge's flag there: test_ui_library's), one that reads x + skew(x), or a
// true one.
struct Reading {
  int x;
  bool edge;
};
Reading labReading(int x) {
  const long r = std::lround(TouchCalibration::labFitX().unmap(static_cast<float>(x)));
  return r >= 319 ? Reading{319, true} : r <= 0 ? Reading{0, false} : Reading{static_cast<int>(r), false};
}
Reading skewReading(int x) {
  const int r = x + filtergrid::skew(x);
  return r >= 319 ? Reading{319, true} : Reading{r, false};
}
Reading trueReading(int x) { return Reading{x, x >= 319}; }

constexpr int kPanels = 3;
const char* panelName(int panel) { return panel == 0 ? "lab" : panel == 1 ? "x + skew(x)" : "true"; }
Reading readingOn(int panel, int x) {
  return panel == 0 ? labReading(x) : panel == 1 ? skewReading(x) : trueReading(x);
}

// How far a reading at x can move along its row and still be the same key
// (`hit(x)`, an id or -1): the nearer side's pixels; a side that stays the
// same key to the screen's edge doesn't count (1000: neither changes).
template <class Hit>
int marginAt(const Hit& hit, int x) {
  const int k = hit(x);
  int left = 1000, right = 1000;
  for (int d = 1; x - d >= 0; ++d) {
    if (hit(x - d) != k) {
      left = d - 1;
      break;
    }
  }
  for (int d = 1; x + d < sl::kScreenW; ++d) {
    if (hit(x + d) != k) {
      right = d - 1;
      break;
    }
  }
  return std::min(left, right);
}

// A small deterministic generator for the smart keys' letter sets.
struct Rng {
  uint32_t s;
  uint32_t next() {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
  }
  int below(int n) { return static_cast<int>(next() % static_cast<uint32_t>(n)); }
};

// `count` distinct letters' live bits: the first, the last, every other
// one from 'b' (as many as there are), or random ones (`kind` 0-3).
uint32_t letterSet(int count, int kind, Rng& rng) {
  uint32_t bits = 0;
  if (kind == 0) {
    for (int c = 0; c < count; ++c) bits |= sl::keyBit(c);
  } else if (kind == 1) {
    for (int c = 0; c < count; ++c) bits |= sl::keyBit(25 - c);
  } else if (kind == 2) {
    int n = 0;
    for (int c = 1; c < 26 && n < count; c += 2, ++n) bits |= sl::keyBit(c);
    for (int c = 0; c < 26 && n < count; c += 2, ++n) bits |= sl::keyBit(c);
  } else {
    int n = 0;
    while (n < count) {
      const int c = rng.below(26);
      if (bits & sl::keyBit(c)) continue;
      bits |= sl::keyBit(c);
      ++n;
    }
  }
  return bits;
}

}  // namespace

// ---- the ids ----

// The ids every board shares with ui/SearchPage's down_ and its queue: the
// letter grid's 0-27 (the letters, the space, delete), the page's 28 and 29
// (the pill and "‹", ui/Pages.h), the phone's keys '2'-'9' 30-37 and its
// Clear 38, a result row above the keys 40-42; all apart, each in an int8.
// A phone key or a row has no live bit and types no letter.
void test_the_keys_ids() {
  for (char d = '2'; d <= '9'; ++d) {
    const int k = sl::groupKey(d);
    TEST_ASSERT_EQUAL_INT(30 + (d - '2'), k);
    TEST_ASSERT_EQUAL_CHAR(d, sl::groupDigit(k));
  }
  for (char c : {'0', '1', ':', '/', 'a', 'z', ' ', '\0'}) TEST_ASSERT_EQUAL_INT(-1, sl::groupKey(c));
  for (int k : {-1, 0, 25, 26, 27, 28, 29, 38, 39, 40, 42, 127}) TEST_ASSERT_EQUAL_CHAR(0, sl::groupDigit(k));
  TEST_ASSERT_EQUAL_INT(30, sl::kGroupKey0);
  TEST_ASSERT_EQUAL_INT(8, sl::kGroups);
  TEST_ASSERT_EQUAL_INT(38, sl::kClearKey);
  TEST_ASSERT_EQUAL_INT(40, sl::kRowKey0);
  TEST_ASSERT_EQUAL_INT(3, sl::kRowKeys);
  int ids[48];
  int n = 0;
  for (int k = 0; k < sl::kKeys; ++k) ids[n++] = k;
  ids[n++] = 28;  // the page's pill (SearchPage::kDownPill)
  ids[n++] = 29;  // and "‹" (kDownBack)
  for (int g = 0; g < sl::kGroups; ++g) ids[n++] = sl::kGroupKey0 + g;
  ids[n++] = sl::kClearKey;
  for (int r = 0; r < sl::kRowKeys; ++r) ids[n++] = sl::kRowKey0 + r;
  for (int i = 0; i < n; ++i) {
    TEST_ASSERT_TRUE(ids[i] >= 0 && ids[i] <= 127);
    TEST_ASSERT_EQUAL_INT(ids[i], static_cast<int8_t>(ids[i]));
    for (int j = i + 1; j < n; ++j) TEST_ASSERT_TRUE(ids[i] != ids[j]);
  }
  // The live bits stay the letter grid's; nothing past delete has one or
  // types a letter (keyChar), so a stray id is a dead key, never a shift
  // past the word's width.
  for (int k = 0; k < sl::kKeys; ++k) TEST_ASSERT_EQUAL_UINT32(1u << k, sl::keyBit(k));
  for (int k = sl::kKeys; k < 64; ++k) {
    TEST_ASSERT_EQUAL_UINT32(0, sl::keyBit(k));
    TEST_ASSERT_EQUAL_CHAR(0, sl::keyChar(k));
  }
  TEST_ASSERT_EQUAL_UINT32(0, sl::keyBit(-1));
}

// ---- the phone keys ----

// 4 x 3 keys of 76 x 38 (radius 8) at x 2 + 80 col, y 116 + 42 row: '2' ABC,
// '3' DEF, '4' GHI, delete; '5' JKL, '6' MNO, '7' PQRS, Clear; '8' TUV, '9'
// WXYZ and the space over columns 2-3; the result row above them, y 72-113.
// The faces: the digit's line from (x + 7, y + 3), a group key's letters
// centred across on y + 24, Clear and the icons on the key's centre.
void test_phone_cells() {
  namespace ph = sl::phone;
  const int keys[11] = {30, 31, 32, sl::kDeleteKey, 33, 34, 35, sl::kClearKey, 36, 37, sl::kSpaceKey};
  const char* const faces[11] = {"ABC", "DEF", "GHI", "", "JKL", "MNO", "PQRS", "", "TUV", "WXYZ", ""};
  TEST_ASSERT_EQUAL_INT(11, ph::kCells);
  for (int c = 0; c < ph::kCells; ++c) {
    TEST_ASSERT_EQUAL_INT(keys[c], ph::cellKey(c));
    TEST_ASSERT_EQUAL_INT(c, ph::keyCell(keys[c]));
    TEST_ASSERT_EQUAL_INT(2 + 80 * (c % 4), ph::keyX(c));
    TEST_ASSERT_EQUAL_INT(116 + 42 * (c / 4), ph::keyY(c));
    TEST_ASSERT_EQUAL_INT(c == 10 ? 156 : 76, ph::keyW(c));
    TEST_ASSERT_EQUAL_STRING(faces[c], ph::letters(keys[c]));
    TEST_ASSERT_EQUAL_INT(ph::keyX(c) + ph::keyW(c) / 2, ph::centreX(c));
    TEST_ASSERT_EQUAL_INT(ph::keyY(c) + 19, ph::centreY(c));
  }
  TEST_ASSERT_EQUAL_INT(76, ph::kKeyW);
  TEST_ASSERT_EQUAL_INT(38, ph::kKeyH);
  TEST_ASSERT_EQUAL_INT(8, ph::kKeyR);
  TEST_ASSERT_EQUAL_INT(7, ph::kDigitX);
  TEST_ASSERT_EQUAL_INT(3, ph::kDigitY);
  TEST_ASSERT_EQUAL_INT(24, ph::kLettersY);
  // The digit on each group key is the one it types.
  for (int g = 0; g < sl::kGroups; ++g) {
    const int c = ph::keyCell(sl::kGroupKey0 + g);
    TEST_ASSERT_TRUE(c >= 0);
    TEST_ASSERT_EQUAL_CHAR('2' + g, sl::groupDigit(ph::cellKey(c)));
  }
  // A phone's letters: every letter once, in order over '2' to '9'.
  int at = 0;
  for (int g = 0; g < sl::kGroups; ++g) {
    for (const char* p = ph::letters(sl::kGroupKey0 + g); *p; ++p) TEST_ASSERT_EQUAL_CHAR('A' + at++, *p);
  }
  TEST_ASSERT_EQUAL_INT(26, at);
  // And a face's letters are the ones its key finds (librarysearch's phone
  // mode): it shows none the key doesn't match and leaves out none it does.
  for (int g = 0; g < sl::kGroups; ++g) {
    const int key = sl::kGroupKey0 + g;
    uint32_t face = 0;
    for (const char* p = ph::letters(key); *p; ++p) face |= 1u << (*p - 'A');
    char msg[48];
    snprintf(msg, sizeof(msg), "key '%c', its face %s", sl::groupDigit(key), ph::letters(key));
    TEST_ASSERT_EQUAL_HEX32_MESSAGE(librarysearch::phoneLetters(sl::groupDigit(key)), face, msg);
  }
  // Nothing else is a phone key.
  for (int k : {-1, 0, 25, 28, 29, 39, 40, 41, 42}) TEST_ASSERT_EQUAL_INT(-1, ph::keyCell(k));
  TEST_ASSERT_EQUAL_INT(-1, ph::cellKey(-1));
  TEST_ASSERT_EQUAL_INT(-1, ph::cellKey(11));
  // The keys: x 2-317, y 116-237, 2 px in from the sides and the bottom;
  // the space from column 2's left to column 3's right; 4 px gaps.
  TEST_ASSERT_EQUAL_INT(2, ph::keyX(0));
  TEST_ASSERT_EQUAL_INT(sl::kScreenW - 2, ph::keyX(3) + ph::keyW(3));
  TEST_ASSERT_EQUAL_INT(sl::kScreenH - 2, ph::keyY(10) + ph::kKeyH);
  TEST_ASSERT_EQUAL_INT(ph::keyX(2), ph::keyX(10));
  TEST_ASSERT_EQUAL_INT(ph::keyX(3) + ph::keyW(3), ph::keyX(10) + ph::keyW(10));
  TEST_ASSERT_EQUAL_INT(4, ph::keyX(1) - (ph::keyX(0) + ph::kKeyW));
  TEST_ASSERT_EQUAL_INT(4, ph::keyY(4) - (ph::keyY(0) + ph::kKeyH));
  // The result row: one list row, then 2 px to the first key row.
  TEST_ASSERT_EQUAL_INT(72, ph::kRowY);
  TEST_ASSERT_EQUAL_INT(42, ph::kRowH);
  TEST_ASSERT_EQUAL_INT(114, ph::kKeysTop);
  TEST_ASSERT_EQUAL_INT(ph::kKeysTop + 2, ph::keyY(0));
}

// Calibrated (true readings): every pixel of every key is that key; the
// gaps split at their middles (x 80, 160, 240; y 156, 198); every point
// from y 114 is a key, the columns in order along a row; above it nothing,
// the result row (y 72-113) its own zone.
void test_phone_hits_calibrated() {
  namespace ph = sl::phone;
  for (int c = 0; c < ph::kCells; ++c) {
    for (int y = ph::keyY(c); y < ph::keyY(c) + ph::kKeyH; ++y) {
      for (int x = ph::keyX(c); x < ph::keyX(c) + ph::keyW(c); ++x) {
        const Reading r = trueReading(x);
        const int k = ph::keyAt(r.x, y, r.edge, false);
        if (k == ph::cellKey(c)) continue;
        char msg[96];
        snprintf(msg, sizeof(msg), "calibrated: cell %d at x %d, y %d reads key %d", c, x, y, k);
        TEST_FAIL_MESSAGE(msg);
      }
    }
  }
  const int cols[3] = {80, 160, 240};
  for (int k = 1; k <= 3; ++k) TEST_ASSERT_EQUAL_INT(cols[k - 1], ph::colSplit(k, false));
  TEST_ASSERT_EQUAL_INT(156, ph::rowSplit(1));
  TEST_ASSERT_EQUAL_INT(198, ph::rowSplit(2));
  // The gaps go to the nearer key.
  TEST_ASSERT_EQUAL_INT(30, ph::keyAt(79, 130, false, false));
  TEST_ASSERT_EQUAL_INT(31, ph::keyAt(80, 130, false, false));
  TEST_ASSERT_EQUAL_INT(31, ph::keyAt(159, 130, false, false));
  TEST_ASSERT_EQUAL_INT(32, ph::keyAt(160, 130, false, false));
  TEST_ASSERT_EQUAL_INT(32, ph::keyAt(239, 130, false, false));
  TEST_ASSERT_EQUAL_INT(sl::kDeleteKey, ph::keyAt(240, 130, false, false));
  TEST_ASSERT_EQUAL_INT(30, ph::keyAt(40, 155, false, false));
  TEST_ASSERT_EQUAL_INT(33, ph::keyAt(40, 156, false, false));
  TEST_ASSERT_EQUAL_INT(33, ph::keyAt(40, 197, false, false));
  TEST_ASSERT_EQUAL_INT(36, ph::keyAt(40, 198, false, false));
  int least = 1000;
  for (int y = 0; y < sl::kScreenH; ++y) {
    TEST_ASSERT_EQUAL(y >= 72 && y < 114, ph::inRow(y));
    int last = -1;
    for (int x = 0; x < sl::kScreenW; ++x) {
      const int k = ph::keyAt(x, y, false, false);
      if (y < ph::kKeysTop) {
        TEST_ASSERT_EQUAL_INT(-1, k);
        continue;
      }
      const int c = ph::keyCell(k);
      TEST_ASSERT_TRUE(c >= 0);
      TEST_ASSERT_TRUE(c >= last);
      last = c;
    }
  }
  for (int c = 0; c < ph::kCells; ++c) {
    const int cy = ph::centreY(c);
    least = std::min(least, marginAt([cy](int x) { return sl::phone::keyAt(x, cy, false, false); }, ph::centreX(c)));
  }
  printf("the phone keys: the least margin at a key's centre is %d px calibrated\n", least);
  TEST_ASSERT_TRUE(least >= 38);
}

// No correction saved (`skewed`): the column splits move right by
// filtergrid::skew() (80, 166, 253), so every key's centre is that key on
// the lab's uncorrected panel, on one that reads x + skew(x) and on a true
// one. A reading clamped at the right edge is the last column (delete,
// Clear, the space); x 0 the first; the rows reach the screen's bottom.
void test_phone_hits_skewed() {
  namespace ph = sl::phone;
  TEST_ASSERT_EQUAL_INT(80, ph::colSplit(1, true));
  TEST_ASSERT_EQUAL_INT(166, ph::colSplit(2, true));
  TEST_ASSERT_EQUAL_INT(253, ph::colSplit(3, true));
  int least[kPanels] = {1000, 1000, 1000};
  for (int panel = 0; panel < kPanels; ++panel) {
    for (int c = 0; c < ph::kCells; ++c) {
      const int cx = ph::centreX(c), cy = ph::centreY(c);
      const Reading r = readingOn(panel, cx);
      char msg[96];
      snprintf(msg, sizeof(msg), "%s: cell %d's centre %d reads %d%s", panelName(panel), c, cx, r.x,
               r.edge ? " (edge)" : "");
      TEST_ASSERT_EQUAL_INT_MESSAGE(ph::cellKey(c), ph::keyAt(r.x, cy, r.edge, true), msg);
      if (!r.edge) {
        least[panel] = std::min(
            least[panel], marginAt([cy](int x) { return sl::phone::keyAt(x, cy, false, true); }, r.x));
      }
    }
  }
  printf("the phone keys: the least margin at a key's centre with no correction is %d px (lab), %d (x + skew(x)), "
         "%d (true)\n",
         least[0], least[1], least[2]);
  for (int panel = 0; panel < kPanels; ++panel) TEST_ASSERT_TRUE(least[panel] >= 25);
  for (int mode = 0; mode < 2; ++mode) {
    const bool sk = mode == 1;
    TEST_ASSERT_EQUAL_INT(-1, ph::keyAt(100, 71, false, sk));
    TEST_ASSERT_EQUAL_INT(-1, ph::keyAt(100, 113, false, sk));
    TEST_ASSERT_EQUAL_INT(-1, ph::keyAt(319, 113, true, sk));
    TEST_ASSERT_EQUAL_INT(31, ph::keyAt(100, 114, false, sk));
    TEST_ASSERT_EQUAL_INT(37, ph::keyAt(100, 239, false, sk));
    TEST_ASSERT_EQUAL_INT(30, ph::keyAt(0, 114, false, sk));
    TEST_ASSERT_EQUAL_INT(36, ph::keyAt(0, 239, false, sk));
    TEST_ASSERT_EQUAL_INT(sl::kDeleteKey, ph::keyAt(319, 120, false, sk));
    TEST_ASSERT_EQUAL_INT(sl::kDeleteKey, ph::keyAt(20, 120, true, sk));
    TEST_ASSERT_EQUAL_INT(sl::kClearKey, ph::keyAt(20, 170, true, sk));
    TEST_ASSERT_EQUAL_INT(sl::kSpaceKey, ph::keyAt(20, 220, true, sk));
    TEST_ASSERT_EQUAL_INT(sl::kSpaceKey, ph::keyAt(319, 239, false, sk));
    // Row 2's columns 2 and 3 are the space.
    for (int x = ph::colSplit(2, sk); x < sl::kScreenW; ++x) {
      TEST_ASSERT_EQUAL_INT(sl::kSpaceKey, ph::keyAt(x, 220, false, sk));
    }
    TEST_ASSERT_EQUAL_INT(37, ph::keyAt(ph::colSplit(2, sk) - 1, 220, false, sk));
  }
  // The space against '9' and delete against '4': on a calibrated panel the
  // gaps' middles; with no correction, 6 and 13 px right of them.
  TEST_ASSERT_EQUAL_INT(37, ph::keyAt(159, 220, false, false));
  TEST_ASSERT_EQUAL_INT(sl::kSpaceKey, ph::keyAt(160, 220, false, false));
  TEST_ASSERT_EQUAL_INT(37, ph::keyAt(165, 220, false, true));
  TEST_ASSERT_EQUAL_INT(sl::kSpaceKey, ph::keyAt(166, 220, false, true));
  TEST_ASSERT_EQUAL_INT(32, ph::keyAt(252, 130, false, true));
  TEST_ASSERT_EQUAL_INT(sl::kDeleteKey, ph::keyAt(253, 130, false, true));
}

// ---- the smart keys ----

// Every count of keys from 0 to 28, each made of letters and a tail (none,
// the space, delete, both), the letters picked several ways: the shape by
// the count (n <= 4: 1 x 4 of 80 x 42; <= 8: 2 x 4; <= 14: 2 x 7 of 44 x 42;
// <= 21: 3 x 7; else 4 x 7 of 44 x 41), at the band's bottom (four rows
// from y 74), centred across; the letters from the first cell in order, the
// tail in the last cells (the space, then delete), the cells between empty;
// 4 - rows result rows of 42 px from y 72 down to the keys.
void test_smart_layouts_at_every_count() {
  namespace sm = sl::smart;
  Rng rng{0x5EA7C4u};
  int layouts = 0;
  bool seen[29] = {};
  for (int letters = 0; letters <= 26; ++letters) {
    for (int tail = 0; tail < 4; ++tail) {
      const bool space = (tail & 1) != 0, del = (tail & 2) != 0;
      for (int kind = 0; kind < 6; ++kind) {
        const uint32_t set = letterSet(letters, kind < 3 ? kind : 3, rng);
        // Delete's own bit says nothing: delete is there with a query.
        const uint32_t live = set | (space ? sl::keyBit(sl::kSpaceKey) : 0u) | (kind == 4 ? sl::keyBit(27) : 0u);
        const sm::Layout l = sm::layoutFor(live, del);
        const int n = letters + (space ? 1 : 0) + (del ? 1 : 0);
        seen[n] = true;
        ++layouts;
        char msg[128];
        snprintf(msg, sizeof(msg), "%d letters (%07lx)%s%s", letters, static_cast<unsigned long>(set),
                 space ? ", the space" : "", del ? ", delete" : "");
        TEST_ASSERT_EQUAL_INT_MESSAGE(n, l.n, msg);
        const int rows = n <= 4 ? 1 : n <= 8 ? 2 : n <= 14 ? 2 : n <= 21 ? 3 : 4;
        const int cols = n <= 8 ? 4 : 7;
        const int cw = n <= 8 ? 80 : 44, ch = n <= 21 ? 42 : 41;
        TEST_ASSERT_EQUAL_INT_MESSAGE(rows, l.rows, msg);
        TEST_ASSERT_EQUAL_INT_MESSAGE(cols, l.cols, msg);
        TEST_ASSERT_EQUAL_INT_MESSAGE(cw, l.cw, msg);
        TEST_ASSERT_EQUAL_INT_MESSAGE(ch, l.ch, msg);
        TEST_ASSERT_EQUAL_INT_MESSAGE(cols == 4 ? 0 : 6, l.x0, msg);
        TEST_ASSERT_EQUAL_INT_MESSAGE(rows == 4 ? 74 : 240 - rows * ch, l.y0, msg);
        TEST_ASSERT_EQUAL_INT_MESSAGE(320, 2 * l.x0 + l.cols * l.cw, msg);
        // The cells: the letters in order, then empty ones, the tail last.
        const int cells = rows * cols;
        TEST_ASSERT_TRUE_MESSAGE(n <= cells, msg);
        int expect[sm::kCells];
        for (int c = 0; c < sm::kCells; ++c) expect[c] = -1;
        int at = 0;
        for (int c = 0; c < 26; ++c) {
          if (set & sl::keyBit(c)) expect[at++] = c;
        }
        if (del) expect[cells - 1] = sl::kDeleteKey;
        if (space) expect[cells - (del ? 2 : 1)] = sl::kSpaceKey;
        for (int c = 0; c < sm::kCells; ++c) TEST_ASSERT_EQUAL_INT_MESSAGE(expect[c], l.key[c], msg);
        // Each key's cell, its box (the cell 2 px in), the result rows.
        for (int c = 0; c < cells; ++c) {
          const sl::Box b = sm::cellBox(l, c);
          TEST_ASSERT_EQUAL_INT_MESSAGE(l.x0 + cw * (c % cols) + 2, b.x, msg);
          TEST_ASSERT_EQUAL_INT_MESSAGE(l.y0 + ch * (c / cols) + 2, b.y, msg);
          TEST_ASSERT_EQUAL_INT_MESSAGE(cw - 4, b.w, msg);
          TEST_ASSERT_EQUAL_INT_MESSAGE(ch - 4, b.h, msg);
          if (l.key[c] >= 0) TEST_ASSERT_EQUAL_INT_MESSAGE(c, sm::cellOf(l, l.key[c]), msg);
        }
        TEST_ASSERT_EQUAL_INT_MESSAGE(0, sm::cellBox(l, cells).w, msg);
        TEST_ASSERT_EQUAL_INT_MESSAGE(0, sm::cellBox(l, -1).w, msg);
        for (int k = 0; k < sl::kKeys; ++k) {
          const bool shown = k < 26 ? (set & sl::keyBit(k)) != 0 : k == sl::kSpaceKey ? space : del;
          TEST_ASSERT_EQUAL_INT_MESSAGE(shown, sm::cellOf(l, k) >= 0, msg);
        }
        // No key (-1: keyAt()'s for an empty cell, the page's for no
        // finger) has no cell, though the empty cells hold -1; nor has
        // another board's id.
        for (int k : {-1, 28, 29, sl::kGroupKey0, sl::kClearKey, sl::kRowKey0, 127}) {
          TEST_ASSERT_EQUAL_INT_MESSAGE(-1, sm::cellOf(l, k), msg);
        }
        TEST_ASSERT_EQUAL_INT_MESSAGE(4 - rows, sm::resultRows(l), msg);
        TEST_ASSERT_EQUAL_INT_MESSAGE(rows == 4 ? 72 : l.y0, sm::keysTop(l), msg);
        for (int r = 0; r < sm::resultRows(l); ++r) TEST_ASSERT_EQUAL_INT_MESSAGE(72 + 42 * r, sm::rowY(r), msg);
        if (rows < 4) TEST_ASSERT_EQUAL_INT_MESSAGE(l.y0, sm::rowY(sm::resultRows(l)), msg);
        // The last row of cells ends 2 px above the screen's bottom (the
        // 4-row layout's) or at it.
        TEST_ASSERT_EQUAL_INT_MESSAGE(rows == 4 ? 238 : 240, l.y0 + rows * ch, msg);
        for (int y = 0; y < sl::kScreenH; ++y) {
          const int want = y >= 72 && y < sm::keysTop(l) ? (y - 72) / 42 : -1;
          TEST_ASSERT_EQUAL_INT_MESSAGE(want, sm::rowAt(l, y), msg);
          if (want >= 0) TEST_ASSERT_TRUE_MESSAGE(want < sm::resultRows(l), msg);
        }
      }
    }
  }
  for (int n = 0; n <= 28; ++n) TEST_ASSERT_TRUE(seen[n]);
  printf("the smart keys: %d layouts, every count from 0 to 28\n", layouts);
  // A default Layout has no cells: no key, no result row.
  const sm::Layout none{};
  TEST_ASSERT_EQUAL_INT(-1, sm::keyAt(none, 100, 200, false, false));
  TEST_ASSERT_EQUAL_INT(-1, sm::rowAt(none, 100));
  TEST_ASSERT_EQUAL_INT(0, sm::cellBox(none, 0).w);
  TEST_ASSERT_EQUAL_INT(-1, sm::cellOf(none, 0));
  TEST_ASSERT_EQUAL_INT(-1, sm::cellOf(none, -1));
  TEST_ASSERT_EQUAL_INT(0, sm::resultRows(none));
}

// Calibrated (true readings), each shape over the counts: every pixel of
// every key is that key; every point of the keys' area is its tile's cell
// (the columns split at the cells' edges, the first from x 0, the last to
// the edge; the rows from the keys' top to the screen's bottom), an empty
// cell nothing; above the keys, nothing.
void test_smart_hits_calibrated() {
  namespace sm = sl::smart;
  Rng rng{0xC0FFEEu};
  int least[5] = {1000, 1000, 1000, 1000, 1000};
  for (int letters = 0; letters <= 26; ++letters) {
    for (int tail = 0; tail < 4; ++tail) {
      const bool space = (tail & 1) != 0, del = (tail & 2) != 0;
      for (int kind = 0; kind < 2; ++kind) {
        const uint32_t set = letterSet(letters, kind == 0 ? 0 : 3, rng);
        const sm::Layout l = sm::layoutFor(set | (space ? sl::keyBit(sl::kSpaceKey) : 0u), del);
        const int cells = l.rows * l.cols;
        for (int c = 0; c < cells; ++c) {
          if (l.key[c] < 0) continue;
          const sl::Box b = sm::cellBox(l, c);
          for (int y = b.y; y < b.y + b.h; ++y) {
            for (int x = b.x; x < b.x + b.w; ++x) {
              const Reading r = trueReading(x);
              const int k = sm::keyAt(l, r.x, y, r.edge, false);
              if (k == l.key[c]) continue;
              char msg[128];
              snprintf(msg, sizeof(msg), "calibrated, n %d: cell %d (key %d) at x %d, y %d reads key %d", l.n, c,
                       l.key[c], x, y, k);
              TEST_FAIL_MESSAGE(msg);
            }
          }
          const int cy = b.y + b.h / 2;
          const int shape = l.rows == 1 ? 0 : l.cols == 4 ? 1 : l.rows == 2 ? 2 : l.rows == 3 ? 3 : 4;
          least[shape] = std::min(
              least[shape], marginAt([&l, cy](int x) { return sl::smart::keyAt(l, x, cy, false, false); }, b.x + b.w / 2));
        }
        for (int y = 0; y < sl::kScreenH; ++y) {
          for (int x = 0; x < sl::kScreenW; ++x) {
            int want = -1;
            if (y >= sm::keysTop(l)) {
              const int col = x < l.x0 ? 0 : std::min((x - l.x0) / l.cw, l.cols - 1);
              const int row = y < l.y0 ? 0 : std::min((y - l.y0) / l.ch, l.rows - 1);
              want = l.key[row * l.cols + col];
            }
            const int k = sm::keyAt(l, x, y, false, false);
            if (k == want) continue;
            char msg[128];
            snprintf(msg, sizeof(msg), "calibrated, n %d: x %d, y %d reads key %d, not %d", l.n, x, y, k, want);
            TEST_FAIL_MESSAGE(msg);
          }
        }
      }
    }
  }
  printf("the smart keys: the least margin at a key's centre calibrated is %d px (1 x 4), %d (2 x 4), %d (2 x 7), "
         "%d (3 x 7), %d (4 x 7)\n",
         least[0], least[1], least[2], least[3], least[4]);
  TEST_ASSERT_TRUE(least[0] >= 38 && least[1] >= 38);
  for (int s = 2; s < 5; ++s) TEST_ASSERT_TRUE(least[s] >= 19);
}

// The splits: 4 columns at x 80, 160, 240 (the phone's; with no correction
// 80, 166, 253), 7 at the letter grid's (50, 94, 138, 182, 226, 270; with
// none 50, 94, 138, 188, 239, 283); the rows at the cells' edges from y0.
// With no correction saved, every key's centre is that key on the lab's
// panel, on one that reads x + skew(x) and on a true one; a clamped reading
// is the last column; x 0 the first.
void test_smart_hits_skewed() {
  namespace sm = sl::smart;
  const uint32_t all = ~0u;
  // One layout of each shape: 3, 6, 12, 18 and 26 keys.
  const sm::Layout shapes[5] = {
      sm::layoutFor(sl::keyBit(0) | sl::keyBit(1) | sl::keyBit(2), false),
      sm::layoutFor(0x3Fu, false),
      sm::layoutFor(0xFFFu, false),
      sm::layoutFor(0x3FFFFu, false),
      sm::layoutFor(all & ~sl::keyBit(sl::kSpaceKey), false),
  };
  const int four[3] = {80, 160, 240}, fourSkewed[3] = {80, 166, 253};
  const int seven[6] = {50, 94, 138, 182, 226, 270}, sevenSkewed[6] = {50, 94, 138, 188, 239, 283};
  for (int s = 0; s < 5; ++s) {
    const sm::Layout& l = shapes[s];
    TEST_ASSERT_EQUAL_INT(s == 0 ? 1 : s == 1 ? 2 : s == 2 ? 2 : s == 3 ? 3 : 4, l.rows);
    for (int k = 1; k < l.cols; ++k) {
      TEST_ASSERT_EQUAL_INT(l.cols == 4 ? four[k - 1] : seven[k - 1], sm::colSplit(l, k, false));
      TEST_ASSERT_EQUAL_INT(l.cols == 4 ? fourSkewed[k - 1] : sevenSkewed[k - 1], sm::colSplit(l, k, true));
      if (l.cols == 7) {
        TEST_ASSERT_EQUAL_INT(sl::colSplit(k, false), sm::colSplit(l, k, false));
        TEST_ASSERT_EQUAL_INT(sl::colSplit(k, true), sm::colSplit(l, k, true));
      } else {
        TEST_ASSERT_EQUAL_INT(sl::phone::colSplit(k, false), sm::colSplit(l, k, false));
        TEST_ASSERT_EQUAL_INT(sl::phone::colSplit(k, true), sm::colSplit(l, k, true));
      }
    }
    for (int k = 1; k < l.rows; ++k) TEST_ASSERT_EQUAL_INT(l.y0 + l.ch * k, sm::rowSplit(l, k));
  }
  // The rows: 1 x 4 from y 198; 2 x 4 and 2 x 7 from 156, split at 198;
  // 3 x 7 from 114, split at 156 and 198; 4 x 7 from y 72, split at the
  // letter grid's 115, 156, 197.
  TEST_ASSERT_EQUAL_INT(198, sm::keysTop(shapes[0]));
  TEST_ASSERT_EQUAL_INT(156, sm::keysTop(shapes[1]));
  TEST_ASSERT_EQUAL_INT(198, sm::rowSplit(shapes[1], 1));
  TEST_ASSERT_EQUAL_INT(156, sm::keysTop(shapes[2]));
  TEST_ASSERT_EQUAL_INT(114, sm::keysTop(shapes[3]));
  TEST_ASSERT_EQUAL_INT(156, sm::rowSplit(shapes[3], 1));
  TEST_ASSERT_EQUAL_INT(198, sm::rowSplit(shapes[3], 2));
  TEST_ASSERT_EQUAL_INT(72, sm::keysTop(shapes[4]));
  for (int k = 1; k <= 3; ++k) TEST_ASSERT_EQUAL_INT(sl::rowSplit(k), sm::rowSplit(shapes[4], k));
  // Every key's centre with no correction.
  int least[kPanels] = {1000, 1000, 1000};
  for (int s = 0; s < 5; ++s) {
    const sm::Layout& l = shapes[s];
    for (int panel = 0; panel < kPanels; ++panel) {
      for (int c = 0; c < l.rows * l.cols; ++c) {
        if (l.key[c] < 0) continue;
        const sl::Box b = sm::cellBox(l, c);
        const int cx = b.x + b.w / 2, cy = b.y + b.h / 2;
        const Reading r = readingOn(panel, cx);
        char msg[112];
        snprintf(msg, sizeof(msg), "%s, %d x %d: cell %d's centre %d reads %d%s", panelName(panel), l.rows, l.cols, c,
                 cx, r.x, r.edge ? " (edge)" : "");
        TEST_ASSERT_EQUAL_INT_MESSAGE(l.key[c], sm::keyAt(l, r.x, cy, r.edge, true), msg);
        if (!r.edge) {
          least[panel] =
              std::min(least[panel], marginAt([&l, cy](int x) { return sl::smart::keyAt(l, x, cy, false, true); }, r.x));
        }
      }
    }
  }
  printf("the smart keys: the least margin at a key's centre with no correction is %d px (lab), %d (x + skew(x)), "
         "%d (true)\n",
         least[0], least[1], least[2]);
  for (int panel = 0; panel < kPanels; ++panel) TEST_ASSERT_TRUE(least[panel] >= 7);
  // The edges: a clamped reading is the last column, x 0 the first, in
  // both modes; above the keys nothing.
  for (int mode = 0; mode < 2; ++mode) {
    const bool sk = mode == 1;
    for (int s = 0; s < 5; ++s) {
      const sm::Layout& l = shapes[s];
      for (int row = 0; row < l.rows; ++row) {
        const int y = row == 0 ? sm::keysTop(l) : sm::rowSplit(l, row);
        TEST_ASSERT_EQUAL_INT(l.key[row * l.cols], sm::keyAt(l, 0, y, false, sk));
        TEST_ASSERT_EQUAL_INT(l.key[row * l.cols + l.cols - 1], sm::keyAt(l, 319, y, false, sk));
        TEST_ASSERT_EQUAL_INT(l.key[row * l.cols + l.cols - 1], sm::keyAt(l, 10, y, true, sk));
      }
      TEST_ASSERT_EQUAL_INT(-1, sm::keyAt(l, 160, sm::keysTop(l) - 1, false, sk));
      TEST_ASSERT_EQUAL_INT(-1, sm::keyAt(l, 319, sm::keysTop(l) - 1, true, sk));
      TEST_ASSERT_EQUAL_INT(l.key[(l.rows - 1) * l.cols], sm::keyAt(l, 0, 239, false, sk));
    }
  }
}

// Every key live: the smart keys are the letter grid, its keys' boxes and
// its hits at every point of the band in both modes; with a few dead (22
// to 27 keys: still 4 x 7), the same cells (the live letters close up,
// the empty cells before the tail). And the 4-column layouts' keys are
// the phone's bottom rows' (76 x 38 at x 2 + 80 c, y 158 and 200), their
// hits the phone's columns.
void test_smart_keys_are_the_others() {
  namespace sm = sl::smart;
  const sm::Layout full = sm::layoutFor(~0u, true);
  TEST_ASSERT_EQUAL_INT(28, full.n);
  for (int c = 0; c < sl::kKeys; ++c) {
    TEST_ASSERT_EQUAL_INT(c, full.key[c]);
    const sl::Box b = sm::cellBox(full, c);
    TEST_ASSERT_EQUAL_INT(sl::keyX(c), b.x);
    TEST_ASSERT_EQUAL_INT(sl::keyY(c), b.y);
    TEST_ASSERT_EQUAL_INT(sl::kKeyW, b.w);
    TEST_ASSERT_EQUAL_INT(sl::kKeyH, b.h);
  }
  TEST_ASSERT_EQUAL_INT(sl::kKeyR, sm::kKeyR);
  Rng rng{0xFACADEu};
  for (int round = 0; round < 40; ++round) {
    // 22 to 28 keys: a few letters dead, the tail as it comes.
    uint32_t live = sl::keyBit(sl::kSpaceKey) | (sl::keyBit(26) - 1);
    const bool del = rng.below(2) == 0;
    if (rng.below(2) == 0) live &= ~sl::keyBit(sl::kSpaceKey);
    const int dead = round == 0 ? 0 : rng.below(5);
    for (int d = 0; d < dead; ++d) live &= ~sl::keyBit(rng.below(26));
    const sm::Layout l = sm::layoutFor(live, del);
    if (l.n < 22) continue;
    TEST_ASSERT_EQUAL_INT(4, l.rows);
    for (int mode = 0; mode < 2; ++mode) {
      const bool sk = mode == 1;
      for (int y = 0; y < sl::kScreenH; ++y) {
        for (int x = 0; x < sl::kScreenW; ++x) {
          const int grid = sl::keyAt(x, y, false, sk);
          const int want = grid < 0 ? -1 : l.key[grid];
          const int k = sm::keyAt(l, x, y, false, sk);
          if (k == want) continue;
          char msg[112];
          snprintf(msg, sizeof(msg), "n %d, %s: x %d, y %d reads key %d, the letter grid's cell %d holds %d", l.n,
                   sk ? "skewed" : "calibrated", x, y, k, grid, want);
          TEST_FAIL_MESSAGE(msg);
        }
      }
      TEST_ASSERT_EQUAL_INT(l.key[sl::keyAt(150, 239, true, sk)], sm::keyAt(l, 150, 239, true, sk));
    }
  }
  // The 4-column layouts: the phone's keys' boxes and its columns.
  for (int n = 0; n <= 8; ++n) {
    const sm::Layout l = sm::layoutFor(n == 0 ? 0u : sl::keyBit(n) - 1, false);
    TEST_ASSERT_EQUAL_INT(4, l.cols);
    for (int c = 0; c < l.rows * l.cols; ++c) {
      const sl::Box b = sm::cellBox(l, c);
      const int row = sl::phone::kRows - l.rows + c / 4;  // the phone's key row in the same place
      TEST_ASSERT_EQUAL_INT(sl::phone::keyX(c % 4), b.x);
      TEST_ASSERT_EQUAL_INT(sl::phone::keyY(row * sl::phone::kCols), b.y);
      TEST_ASSERT_EQUAL_INT(sl::phone::kKeyW, b.w);
      TEST_ASSERT_EQUAL_INT(sl::phone::kKeyH, b.h);
    }
    // Their hits: the phone's columns, both modes.
    for (int mode = 0; mode < 2; ++mode) {
      for (int k = 1; k < 4; ++k) TEST_ASSERT_EQUAL_INT(sl::phone::colSplit(k, mode == 1), sm::colSplit(l, k, mode == 1));
    }
  }
}

// ---- QWERTY, slide to type ----

// The table: row 0 "qwertyuiop" in 32 px cells from x 0, row 1 "asdfghjkl"
// from 16, row 2 "zxcvbnm" from 48 and delete at 272 (48 wide), row 3 the
// space at 48 (224 wide); four 36 px rows from y 96. Each letter once; a
// key drawn 2 px inside its cell (a letter 28 x 32).
void test_qwerty_keys() {
  namespace qw = sl::qwerty;
  const char* const rows[3] = {"qwertyuiop", "asdfghjkl", "zxcvbnm"};
  const int x0[3] = {0, 16, 48};
  int seen[sl::kKeys] = {};
  for (int r = 0; r < 3; ++r) {
    int i = 0;
    for (const char* p = rows[r]; *p; ++p, ++i) {
      const int k = *p - 'a';
      ++seen[k];
      TEST_ASSERT_EQUAL_INT(k, qw::rowKey(r, i));
      TEST_ASSERT_EQUAL_INT(r, qw::rowOf(k));
      TEST_ASSERT_EQUAL_INT(i, qw::placeOf(k));
      const sl::Box c = qw::cellOf(k);
      TEST_ASSERT_EQUAL_INT(x0[r] + 32 * i, c.x);
      TEST_ASSERT_EQUAL_INT(96 + 36 * r, c.y);
      TEST_ASSERT_EQUAL_INT(32, c.w);
      TEST_ASSERT_EQUAL_INT(36, c.h);
      const sl::Box b = qw::keyBox(k);
      TEST_ASSERT_EQUAL_INT(c.x + 2, b.x);
      TEST_ASSERT_EQUAL_INT(c.y + 2, b.y);
      TEST_ASSERT_EQUAL_INT(28, b.w);
      TEST_ASSERT_EQUAL_INT(32, b.h);
    }
    TEST_ASSERT_EQUAL_INT(i + (r == 2 ? 1 : 0), qw::rowKeys(r));
  }
  for (int k = 0; k < 26; ++k) TEST_ASSERT_EQUAL_INT(1, seen[k]);
  TEST_ASSERT_EQUAL_INT(sl::kDeleteKey, qw::rowKey(2, 7));
  TEST_ASSERT_EQUAL_INT(sl::kSpaceKey, qw::rowKey(3, 0));
  TEST_ASSERT_EQUAL_INT(1, qw::rowKeys(3));
  TEST_ASSERT_EQUAL_INT(0, qw::rowKeys(4));
  TEST_ASSERT_EQUAL_INT(0, qw::rowKeys(-1));
  TEST_ASSERT_EQUAL_INT(-1, qw::rowKey(0, 10));
  TEST_ASSERT_EQUAL_INT(-1, qw::rowKey(3, 1));
  const sl::Box del = qw::cellOf(sl::kDeleteKey), sp = qw::cellOf(sl::kSpaceKey);
  TEST_ASSERT_EQUAL_INT(272, del.x);
  TEST_ASSERT_EQUAL_INT(48, del.w);
  TEST_ASSERT_EQUAL_INT(168, del.y);
  TEST_ASSERT_EQUAL_INT(48, sp.x);
  TEST_ASSERT_EQUAL_INT(224, sp.w);
  TEST_ASSERT_EQUAL_INT(204, sp.y);
  TEST_ASSERT_EQUAL_INT(44, qw::keyBox(sl::kDeleteKey).w);
  TEST_ASSERT_EQUAL_INT(220, qw::keyBox(sl::kSpaceKey).w);
  TEST_ASSERT_EQUAL_INT(5, qw::kKeyR);
  // Rows 0 and 2 reach the right edge; the space spans z to m.
  TEST_ASSERT_EQUAL_INT(320, qw::cellOf('p' - 'a').x + 32);
  TEST_ASSERT_EQUAL_INT(320, del.x + del.w);
  TEST_ASSERT_EQUAL_INT(qw::cellOf('z' - 'a').x, sp.x);
  TEST_ASSERT_EQUAL_INT(qw::cellOf('m' - 'a').x + 32, sp.x + sp.w);
  // The last row ends at the screen's bottom; the line and its rule above.
  TEST_ASSERT_EQUAL_INT(240, sp.y + sp.h);
  TEST_ASSERT_EQUAL_INT(72, qw::kLineY);
  TEST_ASSERT_EQUAL_INT(95, qw::kLineY + qw::kLineH);
  TEST_ASSERT_EQUAL_INT(95, qw::kLineRuleY);
  TEST_ASSERT_EQUAL_INT(96, qw::kBoardY);
  // A Down on the line (y 72-94) is its row; on the rule, or anywhere else,
  // not (a slide reads y 46-95 as row 0: rowAt()).
  for (int y = 0; y < sl::kScreenH; ++y) TEST_ASSERT_EQUAL(y >= 72 && y < 95, qw::inLine(y));
  // Each key's box by its place is its box by its id.
  for (int r = 0; r < qw::kRows; ++r) {
    for (int i = 0; i < qw::rowKeys(r); ++i) {
      const sl::Box a = qw::keyBoxIn(r, i), b = qw::keyBox(qw::rowKey(r, i));
      TEST_ASSERT_TRUE(a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h);
    }
  }
  TEST_ASSERT_EQUAL_INT(0, qw::keyBoxIn(0, 10).w);
  // Nothing else is a key.
  for (int k : {-1, 28, 29, 30, 38, 40}) {
    TEST_ASSERT_EQUAL_INT(-1, qw::rowOf(k));
    TEST_ASSERT_EQUAL_INT(0, qw::cellOf(k).w);
    TEST_ASSERT_EQUAL_INT(0, qw::keyBox(k).w);
  }
}

// Calibrated (true readings): every pixel of every cell is its key (so
// every pixel of a key as drawn); the rows: none above y 46, row 0 from
// there (y 46-95 over the line and the header's bottom: row 0), then the
// 36 px rows to the screen's bottom, clamped there; in a row the nearest
// key within 20 px (row 1's ends from the screen's edges, the z's and the
// space's 20 px out, none past them); a clamped reading the row's last key.
void test_qwerty_hits_calibrated() {
  namespace qw = sl::qwerty;
  for (int key = 0; key < sl::kKeys; ++key) {
    const sl::Box c = qw::cellOf(key);
    for (int y = c.y; y < c.y + c.h; ++y) {
      for (int x = c.x; x < c.x + c.w; ++x) {
        const Reading r = trueReading(x);
        const int k = qw::keyAt(r.x, y, r.edge, false);
        if (k == key) continue;
        char msg[96];
        snprintf(msg, sizeof(msg), "calibrated: key %d at x %d, y %d reads key %d", key, x, y, k);
        TEST_FAIL_MESSAGE(msg);
      }
    }
  }
  // The rows.
  TEST_ASSERT_EQUAL_INT(-1, qw::rowAt(45));
  TEST_ASSERT_EQUAL_INT(-1, qw::rowAt(0));
  for (int y = 46; y < 132; ++y) TEST_ASSERT_EQUAL_INT(0, qw::rowAt(y));
  for (int y = 132; y < 168; ++y) TEST_ASSERT_EQUAL_INT(1, qw::rowAt(y));
  for (int y = 168; y < 204; ++y) TEST_ASSERT_EQUAL_INT(2, qw::rowAt(y));
  for (int y = 204; y < 240; ++y) TEST_ASSERT_EQUAL_INT(3, qw::rowAt(y));
  TEST_ASSERT_EQUAL_INT(3, qw::rowAt(260));  // (the button strip's: clamped to the last row)
  for (int mode = 0; mode < 2; ++mode) {
    const bool sk = mode == 1;
    TEST_ASSERT_EQUAL_INT(-1, qw::keyAt(100, 45, false, sk));
    TEST_ASSERT_EQUAL_INT(-1, qw::keyAt(100, 45, true, sk));
    TEST_ASSERT_EQUAL_INT('r' - 'a', qw::keyAt(100, 46, false, sk));
    TEST_ASSERT_EQUAL_INT('r' - 'a', qw::keyAt(100, 80, false, sk));  // the line
    TEST_ASSERT_EQUAL_INT('r' - 'a', qw::keyAt(100, 95, false, sk));  // its rule
    TEST_ASSERT_EQUAL_INT('r' - 'a', qw::keyAt(100, 131, false, sk));
    TEST_ASSERT_EQUAL_INT('d' - 'a', qw::keyAt(100, 132, false, sk));
    TEST_ASSERT_EQUAL_INT('v' - 'a', qw::keyAt(150, 168, false, sk));
    TEST_ASSERT_EQUAL_INT(sl::kSpaceKey, qw::keyAt(150, 204, false, sk));
    TEST_ASSERT_EQUAL_INT(sl::kSpaceKey, qw::keyAt(150, 239, false, sk));
    // A clamped reading: the row's last key, wherever it was.
    TEST_ASSERT_EQUAL_INT('p' - 'a', qw::keyAt(0, 50, true, sk));
    TEST_ASSERT_EQUAL_INT('l' - 'a', qw::keyAt(0, 150, true, sk));
    TEST_ASSERT_EQUAL_INT(sl::kDeleteKey, qw::keyAt(0, 180, true, sk));
    TEST_ASSERT_EQUAL_INT(sl::kSpaceKey, qw::keyAt(0, 220, true, sk));
    // The left ends: q and a reach x 0; z and the space 20 px left of their
    // cell (x 28), none further.
    TEST_ASSERT_EQUAL_INT('q' - 'a', qw::keyAt(0, 110, false, sk));
    TEST_ASSERT_EQUAL_INT('a' - 'a', qw::keyAt(0, 150, false, sk));
    TEST_ASSERT_EQUAL_INT('z' - 'a', qw::keyAt(28, 180, false, sk));
    TEST_ASSERT_EQUAL_INT(-1, qw::keyAt(27, 180, false, sk));
    TEST_ASSERT_EQUAL_INT(-1, qw::keyAt(0, 180, false, sk));
    TEST_ASSERT_EQUAL_INT(sl::kSpaceKey, qw::keyAt(28, 220, false, sk));
    TEST_ASSERT_EQUAL_INT(-1, qw::keyAt(27, 220, false, sk));
    // The right ends: p, l and delete reach the edge.
    TEST_ASSERT_EQUAL_INT('p' - 'a', qw::keyAt(319, 110, false, sk));
    TEST_ASSERT_EQUAL_INT('l' - 'a', qw::keyAt(319, 150, false, sk));
    TEST_ASSERT_EQUAL_INT(sl::kDeleteKey, qw::keyAt(319, 180, false, sk));
  }
  // The space's right end, 20 px past its cell (x 271): calibrated to
  // x 291; with no correction its end moves to 285, so to 304.
  TEST_ASSERT_EQUAL_INT(sl::kSpaceKey, qw::keyAt(291, 220, false, false));
  TEST_ASSERT_EQUAL_INT(-1, qw::keyAt(292, 220, false, false));
  TEST_ASSERT_EQUAL_INT(sl::kSpaceKey, qw::keyAt(304, 220, false, true));
  TEST_ASSERT_EQUAL_INT(-1, qw::keyAt(305, 220, false, true));
  TEST_ASSERT_EQUAL_INT(-1, qw::keyAt(319, 220, false, false));
  // The reach, every pixel out from z's cell (x 48-79) and the space's
  // (48-271).
  for (int x = 0; x < 80; ++x) {
    const int dz = x < 48 ? 48 - x : 0;
    TEST_ASSERT_EQUAL_INT(dz <= 20 ? 'z' - 'a' : -1, qw::keyAt(x, 180, false, false));
  }
  for (int x = 0; x < sl::kScreenW; ++x) {
    const int ds = x < 48 ? 48 - x : x > 271 ? x - 271 : 0;
    TEST_ASSERT_EQUAL_INT(ds <= 20 ? sl::kSpaceKey : -1, qw::keyAt(x, 220, false, false));
  }
  // Along each row the keys come in order, a key's run unbroken.
  for (int mode = 0; mode < 2; ++mode) {
    for (int row = 0; row < qw::kRows; ++row) {
      const int y = qw::kBoardY + qw::kRowH * row + 18;
      int place = -1;
      for (int x = 0; x < sl::kScreenW; ++x) {
        const int k = qw::keyAt(x, y, false, mode == 1);
        if (k < 0) continue;
        const int i = qw::placeOf(k);
        TEST_ASSERT_TRUE(i >= place);
        place = i;
      }
      TEST_ASSERT_EQUAL_INT(qw::rowKeys(row) - 1, place);
    }
  }
  // The least margin at a key's centre, calibrated: half a letter's cell.
  int least = 1000;
  for (int key = 0; key < sl::kKeys; ++key) {
    const sl::Box c = qw::cellOf(key);
    const int cy = c.y + c.h / 2;
    least = std::min(least, marginAt([cy](int x) { return sl::qwerty::keyAt(x, cy, false, false); }, c.x + c.w / 2));
  }
  printf("QWERTY: the least margin at a key's centre is %d px calibrated\n", least);
  TEST_ASSERT_EQUAL_INT(15, least);
}

// No correction saved (`skewed`): each cell's edges move right by skew()
// there (row 0: t from 128 to 165, y from 166 to 204, u from 205 to 236),
// so every key's centre is that key on a panel that reads x + skew(x) and
// on a true one. The lab's panel reads further right than skew() moves
// (+34 px at o's centre, x 272): there a centre may read as the key right
// of it (o's shows p in the bubble), never further, and every key reads
// as itself somewhere on its own drawn key, the slide's correction a few
// px to the left. (The tap boards can't take that: the phone's and the
// smart keys' centres are their own on the lab's panel, above.) What the
// right half gives up, pinned: on a true panel the left 11 px of u to p,
// j to l, n, m and delete are the key left of them; on the lab's the
// right 13 px of m's key are delete (a quick tap there deletes a letter
// instead of typing m), and of k's, l.
void test_qwerty_hits_skewed() {
  namespace qw = sl::qwerty;
  // The edges: t's cell (128-159) straddles 150, y's (160-191) 190.
  TEST_ASSERT_EQUAL_INT('r' - 'a', qw::keyAt(127, 110, false, true));
  TEST_ASSERT_EQUAL_INT('t' - 'a', qw::keyAt(128, 110, false, true));
  TEST_ASSERT_EQUAL_INT('t' - 'a', qw::keyAt(165, 110, false, true));
  TEST_ASSERT_EQUAL_INT('y' - 'a', qw::keyAt(166, 110, false, true));
  TEST_ASSERT_EQUAL_INT('y' - 'a', qw::keyAt(204, 110, false, true));
  TEST_ASSERT_EQUAL_INT('u' - 'a', qw::keyAt(205, 110, false, true));
  TEST_ASSERT_EQUAL_INT('u' - 'a', qw::keyAt(236, 110, false, true));
  TEST_ASSERT_EQUAL_INT('i' - 'a', qw::keyAt(237, 110, false, true));
  // Calibrated, the cells as drawn.
  TEST_ASSERT_EQUAL_INT('t' - 'a', qw::keyAt(159, 110, false, false));
  TEST_ASSERT_EQUAL_INT('y' - 'a', qw::keyAt(160, 110, false, false));
  // m against delete, the pair a stray lift costs most: calibrated at
  // delete's cell (x 272); with no correction 13 px right of it.
  TEST_ASSERT_EQUAL_INT('m' - 'a', qw::keyAt(271, 180, false, false));
  TEST_ASSERT_EQUAL_INT(sl::kDeleteKey, qw::keyAt(272, 180, false, false));
  TEST_ASSERT_EQUAL_INT('m' - 'a', qw::keyAt(284, 180, false, true));
  TEST_ASSERT_EQUAL_INT(sl::kDeleteKey, qw::keyAt(285, 180, false, true));
  // The panels the splits are made for.
  int least[kPanels] = {1000, 1000, 1000};
  for (int panel = 1; panel < kPanels; ++panel) {
    for (int key = 0; key < sl::kKeys; ++key) {
      const sl::Box c = qw::cellOf(key);
      const int cx = c.x + c.w / 2, cy = c.y + c.h / 2;
      const Reading r = readingOn(panel, cx);
      char msg[96];
      snprintf(msg, sizeof(msg), "%s: key %d's centre %d reads %d%s", panelName(panel), key, cx, r.x,
               r.edge ? " (edge)" : "");
      TEST_ASSERT_EQUAL_INT_MESSAGE(key, qw::keyAt(r.x, cy, r.edge, true), msg);
      if (!r.edge) {
        least[panel] =
            std::min(least[panel], marginAt([cy](int x) { return sl::qwerty::keyAt(x, cy, false, true); }, r.x));
      }
    }
  }
  // The lab's: a centre reads as its key or the one right of it, and each
  // key as itself somewhere on its drawn key; how far left of the centre
  // the finger slides for it at most.
  int misses = 0, slide = 0;
  for (int key = 0; key < sl::kKeys; ++key) {
    const sl::Box c = qw::cellOf(key), b = qw::keyBox(key);
    const int cx = c.x + c.w / 2, cy = c.y + c.h / 2;
    const Reading r = labReading(cx);
    const int k = qw::keyAt(r.x, cy, r.edge, true);
    char msg[96];
    snprintf(msg, sizeof(msg), "lab: key %d's centre %d reads %d%s: key %d", key, cx, r.x, r.edge ? " (edge)" : "",
             k);
    const bool right = k >= 0 && qw::rowOf(k) == qw::rowOf(key) && qw::placeOf(k) == qw::placeOf(key) + 1;
    TEST_ASSERT_TRUE_MESSAGE(k == key || right, msg);
    if (k == key) {
      if (!r.edge) {
        least[0] =
            std::min(least[0], marginAt([cy](int x) { return sl::qwerty::keyAt(x, cy, false, true); }, r.x));
      }
      continue;
    }
    ++misses;
    int x = cx;
    while (x > b.x) {
      const Reading t = labReading(--x);
      if (qw::keyAt(t.x, cy, t.edge, true) == key) break;
    }
    const Reading t = labReading(x);
    TEST_ASSERT_EQUAL_INT_MESSAGE(key, qw::keyAt(t.x, cy, t.edge, true), msg);
    slide = std::max(slide, cx - x);
    printf("QWERTY on the lab's panel: key '%c' (centre %d) reads %d, '%c'; %d px to its left it reads as itself\n",
           'a' + key, cx, r.x, 'a' + k, cx - x);
  }
  printf("QWERTY: the least margin at a key's centre with no correction is %d px (lab, %d of 28 centres reading as "
         "the key right of them, a slide of %d px), %d (x + skew(x)), %d (true)\n",
         least[0], misses, slide, least[1], least[2]);
  TEST_ASSERT_TRUE(least[1] >= 15);
  TEST_ASSERT_TRUE(least[2] >= 3);
  TEST_ASSERT_TRUE(slide <= 8);
  // What the right half gives up, pinned. A true panel: the left 11 px of
  // u to p, j to l, n, m and delete are the key left of them (y's, h's and
  // b's left 4 px, skew()'s first step), the rest of each key its own.
  int lostLeft[sl::kKeys] = {};
  for (char ch : {'u', 'i', 'o', 'p', 'j', 'k', 'l', 'n', 'm'}) lostLeft[ch - 'a'] = 11;
  for (char ch : {'y', 'h', 'b'}) lostLeft[ch - 'a'] = 4;
  lostLeft[sl::kDeleteKey] = 11;
  for (int key = 0; key < sl::kKeys; ++key) {
    const sl::Box b = qw::keyBox(key);
    const int before = qw::rowKey(qw::rowOf(key), qw::placeOf(key) - 1);
    for (int x = b.x; x < b.x + b.w; ++x) {
      const Reading r = trueReading(x);
      const int k = qw::keyAt(r.x, b.y + b.h / 2, r.edge, true);
      if (k == (x < b.x + lostLeft[key] ? before : key)) continue;
      char msg[96];
      snprintf(msg, sizeof(msg), "true, no correction: key %d at x %d reads key %d", key, x, k);
      TEST_FAIL_MESSAGE(msg);
    }
  }
  // The lab's: m's key is m to x 256 (its centre) and delete from 257 to
  // its end (269), so a quick tap on its right half deletes a letter
  // instead of typing m; k's the same, l.
  int toDelete = 0;
  for (char ch : {'k', 'm'}) {
    const int key = ch - 'a', next = qw::rowKey(qw::rowOf(key), qw::placeOf(key) + 1);
    const sl::Box b = qw::keyBox(key);
    for (int x = b.x; x < b.x + b.w; ++x) {
      const Reading r = labReading(x);
      const int k = qw::keyAt(r.x, b.y + b.h / 2, r.edge, true);
      if (k == sl::kDeleteKey) ++toDelete;
      if (k == (x <= 256 ? key : next)) continue;
      char msg[96];
      snprintf(msg, sizeof(msg), "lab, no correction: key '%c' at x %d reads %d: key %d", ch, x, r.x, k);
      TEST_FAIL_MESSAGE(msg);
    }
  }
  printf("QWERTY with no correction: a true panel gives the left 11 px of u to p, j to l, n, m and delete to the key "
         "left of them; the lab's reads the right %d px of m's key as delete\n",
         toDelete);
}

// The bubble over a letter: 52 x 56 (radius 10), centred on the key but
// held 2 px inside the screen (x 2-266: q's and p's), its top the key
// row's less 59 (row 0's at y 37, over the header, under the tab bar); its
// tip 12 x 7, centred on the key (x 6-302 holds every letter's), its top
// the row's less 4: the tip's base on the bubble's last row, its point on
// the key's top. None over the space, delete or anything else.
void test_qwerty_bubble() {
  namespace qw = sl::qwerty;
  for (int key = 0; key < 26; ++key) {
    const sl::Box c = qw::cellOf(key), k = qw::keyBox(key);
    const qw::Bubble b = qw::bubbleFor(key);
    const int kx = c.x + 16, top = c.y;
    TEST_ASSERT_EQUAL_INT(std::clamp(kx - 26, 2, 266), b.body.x);
    TEST_ASSERT_EQUAL_INT(top - 59, b.body.y);
    TEST_ASSERT_EQUAL_INT(52, b.body.w);
    TEST_ASSERT_EQUAL_INT(56, b.body.h);
    TEST_ASSERT_EQUAL_INT(std::clamp(kx - 6, 6, 302), b.tip.x);
    TEST_ASSERT_EQUAL_INT(top - 4, b.tip.y);
    TEST_ASSERT_EQUAL_INT(12, b.tip.w);
    TEST_ASSERT_EQUAL_INT(7, b.tip.h);
    // The tip on its key, under the bubble.
    TEST_ASSERT_EQUAL_INT(kx, b.tip.x + b.tip.w / 2);
    TEST_ASSERT_EQUAL_INT(b.body.y + b.body.h - 1, b.tip.y);
    TEST_ASSERT_EQUAL_INT(k.y, b.tip.y + b.tip.h - 1);
    TEST_ASSERT_TRUE(b.tip.x >= b.body.x && b.tip.x + b.tip.w <= b.body.x + b.body.w);
    // On the screen, under the tab bar.
    TEST_ASSERT_TRUE(b.body.x >= 2 && b.body.x + b.body.w <= 318);
    TEST_ASSERT_TRUE(b.body.y >= 36);
  }
  TEST_ASSERT_EQUAL_INT(37, qw::bubbleFor('q' - 'a').body.y);
  TEST_ASSERT_EQUAL_INT(73, qw::bubbleFor('a' - 'a').body.y);
  TEST_ASSERT_EQUAL_INT(109, qw::bubbleFor('z' - 'a').body.y);
  // Held on the screen: q's (its centre 16 would put it at -10) and p's
  // (304: 278); the others as centred, a's and l's (row 1) the nearest the
  // edges, then w's and o's.
  TEST_ASSERT_EQUAL_INT(2, qw::bubbleFor('q' - 'a').body.x);
  TEST_ASSERT_EQUAL_INT(266, qw::bubbleFor('p' - 'a').body.x);
  TEST_ASSERT_EQUAL_INT(48 - 26, qw::bubbleFor('w' - 'a').body.x);
  TEST_ASSERT_EQUAL_INT(272 - 26, qw::bubbleFor('o' - 'a').body.x);
  TEST_ASSERT_EQUAL_INT(32 - 26, qw::bubbleFor('a' - 'a').body.x);
  TEST_ASSERT_EQUAL_INT(288 - 26, qw::bubbleFor('l' - 'a').body.x);
  TEST_ASSERT_EQUAL_INT(10, qw::bubbleFor('q' - 'a').tip.x);
  TEST_ASSERT_EQUAL_INT(298, qw::bubbleFor('p' - 'a').tip.x);
  for (int k : {sl::kSpaceKey, sl::kDeleteKey, -1, 28, 30, 38, 40}) {
    const qw::Bubble b = qw::bubbleFor(k);
    TEST_ASSERT_EQUAL_INT(0, b.body.w);
    TEST_ASSERT_EQUAL_INT(0, b.tip.w);
  }
  TEST_ASSERT_EQUAL_INT(10, qw::kBubbleR);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_the_keys_ids);
  RUN_TEST(test_phone_cells);
  RUN_TEST(test_phone_hits_calibrated);
  RUN_TEST(test_phone_hits_skewed);
  RUN_TEST(test_smart_layouts_at_every_count);
  RUN_TEST(test_smart_hits_calibrated);
  RUN_TEST(test_smart_hits_skewed);
  RUN_TEST(test_smart_keys_are_the_others);
  RUN_TEST(test_qwerty_keys);
  RUN_TEST(test_qwerty_hits_calibrated);
  RUN_TEST(test_qwerty_hits_skewed);
  RUN_TEST(test_qwerty_bubble);
  return UNITY_END();
}
