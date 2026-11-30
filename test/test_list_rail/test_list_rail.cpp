// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// Host tests for the A-Z rail's three buttons (lib/core/ListRail.h): where
// they are in the column and which one a finger is on, what each does with
// the list where it stands, where an arrow's page takes it, and when a held
// arrow's next page is due. (What a touch on them comes to: test_list_touch.)
// Run: pio test -e native -f test_list_rail
#include <unity.h>

#include <cstdint>

#include "ListLayout.h"
#include "ListRail.h"

using namespace listrail;

void setUp() {}
void tearDown() {}

namespace {

constexpr int kBand = 168;  // the list's band: four rows
constexpr int kPitch = ListLayout::kPitch;

}  // namespace

// The column is the screen's last 36 px; in the band's 168 lines each button
// has 56, and a plate of 30 x 52 in them.
void test_the_buttons_in_the_column() {
  TEST_ASSERT_EQUAL_INT(36, kColumnW);
  TEST_ASSERT_EQUAL_INT(3, kButtons);
  const Rect up = plate(kUp, kBand), letters = plate(kLetters, kBand), down = plate(kDown, kBand);
  TEST_ASSERT_EQUAL_INT(2, up.y);
  TEST_ASSERT_EQUAL_INT(52, up.h);
  TEST_ASSERT_EQUAL_INT(58, letters.y);
  TEST_ASSERT_EQUAL_INT(52, letters.h);
  TEST_ASSERT_EQUAL_INT(114, down.y);
  TEST_ASSERT_EQUAL_INT(52, down.h);
  for (int b = 0; b < kButtons; ++b) {
    const Rect r = plate(b, kBand);
    TEST_ASSERT_EQUAL_INT(4, r.x);
    TEST_ASSERT_EQUAL_INT(30, r.w);
    TEST_ASSERT_TRUE(r.x + r.w <= kColumnW);
  }
  // Every line of the band is some button's, in order, a third each.
  int lines[kButtons] = {0, 0, 0};
  int last = kUp;
  for (int y = 0; y < kBand; ++y) {
    const int b = buttonAt(y, kBand);
    TEST_ASSERT_TRUE(b >= last && b < kButtons);
    last = b;
    ++lines[b];
  }
  TEST_ASSERT_EQUAL_INT(56, lines[kUp]);
  TEST_ASSERT_EQUAL_INT(56, lines[kLetters]);
  TEST_ASSERT_EQUAL_INT(56, lines[kDown]);
  // A reading past either end is the end's button.
  TEST_ASSERT_EQUAL_INT(kUp, buttonAt(-5, kBand));
  TEST_ASSERT_EQUAL_INT(kDown, buttonAt(kBand, kBand));
  TEST_ASSERT_EQUAL_INT(kDown, buttonAt(500, kBand));
  TEST_ASSERT_EQUAL_INT(kUp, buttonAt(10, 0));
}

// In a band of any height (the Queue's edit bar leaves 126 lines; a row at
// the least): the plates lie in the band, each in its button's lines, apart
// from one another.
void test_the_buttons_in_a_shorter_band() {
  for (int h = kPitch; h <= kBand; ++h) {
    int foot = 0;
    for (int b = 0; b < kButtons; ++b) {
      const Rect r = plate(b, h);
      TEST_ASSERT_TRUE(r.h > 0);
      TEST_ASSERT_TRUE(r.y >= foot);
      TEST_ASSERT_TRUE(r.y + r.h <= h);
      TEST_ASSERT_EQUAL_INT(b, buttonAt(r.y, h));
      TEST_ASSERT_EQUAL_INT(b, buttonAt(r.y + r.h - 1, h));
      if (b > 0) TEST_ASSERT_TRUE(r.y >= foot + kGap);
      foot = r.y + r.h;
    }
    TEST_ASSERT_TRUE(h - foot >= kEndGap);
    TEST_ASSERT_TRUE(plate(kUp, h).y >= kEndGap);
  }
  TEST_ASSERT_EQUAL_INT(38, plate(kLetters, 126).h);
}

// An arrow does something while there is list its way; the letters' button
// while its grid has somewhere to open.
void test_what_each_button_does() {
  const int32_t max = 196 * kPitch;
  TEST_ASSERT_EQUAL_INT(-1, dirOf(kUp));
  TEST_ASSERT_EQUAL_INT(1, dirOf(kDown));
  TEST_ASSERT_EQUAL_INT(0, dirOf(kLetters));
  TEST_ASSERT_EQUAL_INT(0, dirOf(-1));
  TEST_ASSERT_EQUAL_INT(kUp, arrowOf(-1));
  TEST_ASSERT_EQUAL_INT(kDown, arrowOf(1));
  // At the list's head: no way up.
  TEST_ASSERT_FALSE(acts(kUp, 0, max, true));
  TEST_ASSERT_TRUE(acts(kDown, 0, max, true));
  // In the middle: both.
  TEST_ASSERT_TRUE(acts(kUp, 840, max, true));
  TEST_ASSERT_TRUE(acts(kDown, 840, max, true));
  // At its end: no way down.
  TEST_ASSERT_TRUE(acts(kUp, max, max, true));
  TEST_ASSERT_FALSE(acts(kDown, max, max, true));
  // The letters: wherever the list is, with a grid to open.
  TEST_ASSERT_TRUE(acts(kLetters, 0, max, true));
  TEST_ASSERT_TRUE(acts(kLetters, max, max, true));
  TEST_ASSERT_FALSE(acts(kLetters, 840, max, false));
  // (The arrows don't mind.)
  TEST_ASSERT_TRUE(acts(kDown, 840, max, false));
  // No button, none.
  TEST_ASSERT_FALSE(acts(-1, 840, max, true));
  TEST_ASSERT_FALSE(acts(kButtons, 840, max, true));
}

// A page is the rows the band shows whole: the row after the last one read
// is the first of the next page.
void test_a_page() {
  const int32_t max = 196 * kPitch;  // 200 rows in a band of four
  TEST_ASSERT_EQUAL_INT32(168, pagePx(kBand, kPitch));
  TEST_ASSERT_EQUAL_INT32(126, pagePx(126, kPitch));
  TEST_ASSERT_EQUAL_INT32(126, pagePx(150, kPitch));  // (three whole rows and a part of one)
  TEST_ASSERT_EQUAL_INT32(42, pagePx(30, kPitch));    // (one at the least)
  TEST_ASSERT_EQUAL_INT32(168, page(0, 1, max, kBand, kPitch));
  TEST_ASSERT_EQUAL_INT32(336, page(168, 1, max, kBand, kPitch));
  TEST_ASSERT_EQUAL_INT32(0, page(168, -1, max, kBand, kPitch));
  // The list's ends: as far as it goes, and then where it is.
  TEST_ASSERT_EQUAL_INT32(0, page(84, -1, max, kBand, kPitch));
  TEST_ASSERT_EQUAL_INT32(0, page(0, -1, max, kBand, kPitch));
  TEST_ASSERT_EQUAL_INT32(max, page(max - 84, 1, max, kBand, kPitch));
  TEST_ASSERT_EQUAL_INT32(max, page(max, 1, max, kBand, kPitch));
  TEST_ASSERT_EQUAL_INT32(max - 168, page(max, -1, max, kBand, kPitch));
  // A list that isn't on a row (it always rests on one: for the rule's
  // sake) lands on one.
  TEST_ASSERT_EQUAL_INT32(252, page(100, 1, max, kBand, kPitch));
  TEST_ASSERT_EQUAL_INT32(0, page(100, -1, max, kBand, kPitch));
  TEST_ASSERT_EQUAL_INT32(294, page(460, -1, max, kBand, kPitch));
  // No way, no move.
  TEST_ASSERT_EQUAL_INT32(840, page(840, 0, max, kBand, kPitch));
  TEST_ASSERT_EQUAL_INT32(840, page(840, 1, max, kBand, 0));
  // A list shorter than the band stays.
  TEST_ASSERT_EQUAL_INT32(0, page(0, 1, 0, kBand, kPitch));
  TEST_ASSERT_EQUAL_INT32(0, page(0, -1, 0, kBand, kPitch));
}

// Paged from its head to its end and back, a list shows every row: a page
// never passes over one, every page moves it, and it ends at its ends. In
// the band of four rows, the Queue's of three, and one that shows a part of
// a row (its end isn't on a row then: the list still stops there).
void test_a_list_paged_end_to_end() {
  const int bands[] = {168, 126, 150, 42};
  const uint32_t rows[] = {5, 31, 200, 1761};
  for (int band : bands) {
    for (uint32_t n : rows) {
      ListLayout l;
      l.set(n, false);
      const int32_t max = l.maxOffset(band);
      if (max == 0) continue;
      const int32_t step = pagePx(band, kPitch);
      int32_t off = 0;
      int pages = 0;
      while (acts(kDown, off, max, true)) {
        const int32_t to = page(off, 1, max, band, kPitch);
        TEST_ASSERT_TRUE(to > off);
        TEST_ASSERT_TRUE(to - off <= step);
        TEST_ASSERT_TRUE(to == max || to % kPitch == 0);
        off = to;
        TEST_ASSERT_TRUE(++pages < 2000);
      }
      TEST_ASSERT_EQUAL_INT32(max, off);
      TEST_ASSERT_EQUAL_INT((max + step - 1) / step, pages);
      while (acts(kUp, off, max, true)) {
        const int32_t to = page(off, -1, max, band, kPitch);
        TEST_ASSERT_TRUE(to < off);
        TEST_ASSERT_TRUE(off - to <= step + kPitch / 2);  // (from an end off a row: to the row nearest a page up)
        TEST_ASSERT_TRUE(to % kPitch == 0);
        off = to;
        TEST_ASSERT_TRUE(--pages > -2000);
      }
      TEST_ASSERT_EQUAL_INT32(0, off);
    }
  }
}

// An arrow held pages again every kRepeatMs; a page asked later in a pass
// than the pass's own time isn't due at once, nor is the clock's wrap a
// reason.
void test_an_arrow_helds_next_page() {
  TEST_ASSERT_EQUAL_UINT32(300, kRepeatMs);
  TEST_ASSERT_FALSE(repeatDue(1000, 1000));
  TEST_ASSERT_FALSE(repeatDue(1299, 1000));
  TEST_ASSERT_TRUE(repeatDue(1300, 1000));
  TEST_ASSERT_TRUE(repeatDue(5000, 1000));
  // The page was asked 3 ms into the pass that began at 1000.
  TEST_ASSERT_FALSE(repeatDue(1000, 1003));
  TEST_ASSERT_FALSE(repeatDue(1302, 1003));
  TEST_ASSERT_TRUE(repeatDue(1303, 1003));
  // Across the wrap of the clock's 32 bits.
  TEST_ASSERT_FALSE(repeatDue(5u, 0xFFFFFFF0u));
  TEST_ASSERT_TRUE(repeatDue(284u, 0xFFFFFFF0u));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_the_buttons_in_the_column);
  RUN_TEST(test_the_buttons_in_a_shorter_band);
  RUN_TEST(test_what_each_button_does);
  RUN_TEST(test_a_page);
  RUN_TEST(test_a_list_paged_end_to_end);
  RUN_TEST(test_an_arrow_helds_next_page);
  return UNITY_END();
}
