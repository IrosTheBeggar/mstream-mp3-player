// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// Host tests for a scrub's letter over a list (lib/core/ScrubLetter.h, which
// ui/ListView carries out): where the card, the rows around it and the
// spinner lie; the letter's state from the finger's first move on the rail
// to the band's return, pass by pass; a touch on the rows under it; what a
// new letter changes on the card; where a lift lands whose finger rolled as
// it left.
// Run: pio test -e native -f test_scrub_letter
#include <unity.h>

#include <cstdint>
#include <vector>

#include "ScrubLetter.h"

using namespace scrubletter;

void setUp() {}
void tearDown() {}

namespace {

// The Core2's band beside an A-Z rail: 284 px of rows, 168 lines (four
// rows), or 148 while the card's walk has its line under the header.
constexpr int kWidth = 284;

bool same(const pixelzoom::Box& a, const pixelzoom::Box& b) {
  return a.x0 == b.x0 && a.y0 == b.y0 && a.x1 == b.x1 && a.y1 == b.y1;
}

// The finger's passes on the rail from a state: the card drawn, then a
// piece a pass.
uint8_t cardAndPieces(uint8_t bits) {
  bits = cardDrawn(bits);
  while (nextPiece(bits) >= 0) bits = pieceFilled(bits);
  return bits;
}

}  // namespace

// The card in the band's middle, the spinner under it, and room for both.
void test_where_the_card_and_the_spinner_lie() {
  TEST_ASSERT_TRUE(fits(168));
  TEST_ASSERT_TRUE(fits(148));
  TEST_ASSERT_FALSE(fits(147));
  TEST_ASSERT_EQUAL_INT(98, cardLeft(kWidth));
  TEST_ASSERT_EQUAL_INT(40, cardTop(168));
  const Rect s = spinner(kWidth, 168);
  TEST_ASSERT_EQUAL_INT((kWidth - kSpinBox) / 2, s.x);
  TEST_ASSERT_EQUAL_INT(40 + kCardPx + kSpinGap, s.y);
  TEST_ASSERT_EQUAL_INT(kSpinBox, s.w);
  TEST_ASSERT_EQUAL_INT(kSpinBox, s.h);
  // At the least height the spinner's box still ends inside the band, and
  // lies in the piece under the card.
  for (const int h : {148, 168, 240}) {
    const Rect sp = spinner(kWidth, h), under = piece(3, kWidth, h);
    TEST_ASSERT_TRUE(sp.y + sp.h <= h);
    TEST_ASSERT_TRUE(sp.y >= under.y && sp.x >= under.x && sp.x + sp.w <= under.x + under.w);
  }
  // The letter's box inside the card.
  TEST_ASSERT_EQUAL_INT(5, kInset);
  TEST_ASSERT_TRUE(onCard(kGlyphBox));
  TEST_ASSERT_EQUAL_INT(kCardPx - kInset, kGlyphBox.x1);
}

// The card and the four pieces around it are the band: every pixel once.
void test_the_pieces_and_the_card_are_the_band() {
  const int sizes[][2] = {{284, 168}, {284, 148}, {320, 168}, {89, 148}, {200, 201}};
  for (const auto& z : sizes) {
    const int w = z[0], h = z[1];
    std::vector<uint8_t> hit(static_cast<size_t>(w) * h, 0);
    const auto mark = [&](const Rect& r) {
      TEST_ASSERT_TRUE(r.x >= 0 && r.y >= 0 && r.w >= 0 && r.h >= 0 && r.x + r.w <= w && r.y + r.h <= h);
      for (int y = r.y; y < r.y + r.h; ++y) {
        for (int x = r.x; x < r.x + r.w; ++x) ++hit[static_cast<size_t>(y) * w + x];
      }
    };
    mark(Rect{cardLeft(w), cardTop(h), kCardPx, kCardPx});
    for (int n = 0; n < kPieces; ++n) mark(piece(n, w, h));
    for (const uint8_t n : hit) TEST_ASSERT_EQUAL_UINT8(1, n);
  }
}

// The finger's first move takes the band; its passes put the card up, then
// the rows around it go a piece a pass, the card first.
void test_the_letter_takes_the_band() {
  // Off (uirl0): take() still says "took" of a list whose letter is off;
  // the list doesn't ask (ListView::letterFits()). On:
  Take t = take(kOn);
  TEST_ASSERT_TRUE(t.took);
  TEST_ASSERT_FALSE(t.spinnerGoes);
  TEST_ASSERT_EQUAL_HEX8(kOn | kUp, t.bits);
  TEST_ASSERT_FALSE(carded(t.bits));
  TEST_ASSERT_EQUAL_INT(-1, nextPiece(t.bits));  // the card first
  // Its next moves change nothing.
  Take again = take(t.bits);
  TEST_ASSERT_FALSE(again.took);
  TEST_ASSERT_EQUAL_HEX8(t.bits, again.bits);
  // The card, then the pieces in turn.
  uint8_t b = cardDrawn(t.bits);
  TEST_ASSERT_TRUE(carded(b));
  for (int n = 0; n < kPieces; ++n) {
    TEST_ASSERT_EQUAL_INT(n, nextPiece(b));
    again = take(b);  // (a move between two pieces)
    TEST_ASSERT_EQUAL_HEX8(b, again.bits);
    b = pieceFilled(b);
  }
  TEST_ASSERT_EQUAL_INT(-1, nextPiece(b));
  TEST_ASSERT_EQUAL_UINT8(kPieces, steps(b));
  TEST_ASSERT_TRUE(carded(b));
  // A touch swallowed meanwhile stays swallowed through a take.
  TEST_ASSERT_EQUAL_HEX8(kOn | kUp | kSwallow, take(kOn | kSwallow).bits);
}

// The lift of a finger that rested: its rows wait for nothing, and are
// shown in the pass a frame may be drawn in.
void test_rows_that_are_ready_come_at_the_lift() {
  const uint8_t up = cardAndPieces(take(kOn).bits);
  LiftIn in;
  in.bits = up;
  in.loading = false;
  in.frameDue = false;
  LiftOut o = lift(in);
  TEST_ASSERT_TRUE(o.act == Lift::Hold);  // no frame may be drawn: the governor's word holds here too
  TEST_ASSERT_EQUAL_HEX8(up, o.bits);
  in.frameDue = true;
  o = lift(in);
  TEST_ASSERT_TRUE(o.act == Lift::Reveal);
  TEST_ASSERT_EQUAL_HEX8(kOn, o.bits);
  // The same with the rows around the card not all filled yet: the band is
  // drawn over them, no piece first.
  in.bits = pieceFilled(cardDrawn(take(kOn).bits));
  o = lift(in);
  TEST_ASSERT_TRUE(o.act == Lift::Reveal);
  TEST_ASSERT_EQUAL_HEX8(kOn, o.bits);
}

// A lift before the card ever came up: no letter to wait under.
void test_a_lift_before_the_card() {
  LiftIn in;
  in.bits = take(kOn | kSwallow).bits;
  in.loading = true;
  in.frameDue = true;
  const LiftOut o = lift(in);
  TEST_ASSERT_TRUE(o.act == Lift::Drop);
  TEST_ASSERT_EQUAL_HEX8(kOn, o.bits);
}

// Rows that wait for their covers: the letter stays, a spinner from the
// second step, the band at their arrival or at the wait's cap.
void test_the_wait_for_the_rows() {
  // A lift within the first passes: the card up, two pieces filled.
  uint8_t b = pieceFilled(pieceFilled(cardDrawn(take(kOn).bits)));
  LiftIn in;
  in.bits = b;
  in.loading = true;
  in.frameDue = false;
  in.phase = true;
  LiftOut o = lift(in);
  TEST_ASSERT_TRUE(o.act == Lift::Hold);  // the pieces need a frame
  in.frameDue = true;
  o = lift(in);
  TEST_ASSERT_TRUE(o.act == Lift::Begin);
  TEST_ASSERT_EQUAL_HEX8(kOn | kUp | kLoading | kPhase, o.bits);
  TEST_ASSERT_EQUAL_UINT8(0, steps(o.bits));
  TEST_ASSERT_TRUE(carded(o.bits));
  TEST_ASSERT_EQUAL_INT(-1, nextPiece(o.bits));
  // With every piece filled already the wait begins whatever the frame.
  in.bits = cardAndPieces(take(kOn).bits);
  in.frameDue = false;
  TEST_ASSERT_TRUE(lift(in).act == Lift::Begin);
  // The wait: nothing while the clock stands, a step at each of its changes;
  // the first is silent, the spinner from the second on, dot after dot.
  in.bits = o.bits;
  in.frameDue = true;
  in.phase = true;
  TEST_ASSERT_TRUE(lift(in).act == Lift::Hold);
  bool phase = true;
  int spun = 0;
  for (int step = 1; step <= kMaxSteps; ++step) {
    phase = !phase;
    in.phase = phase;
    o = lift(in);
    if (step < kSpinFirst) {
      TEST_ASSERT_TRUE(o.act == Lift::Step);
    } else {
      TEST_ASSERT_TRUE(o.act == Lift::Spin);
      TEST_ASSERT_EQUAL_UINT8(step - kSpinFirst, o.spin);
      ++spun;
    }
    TEST_ASSERT_EQUAL_UINT8(step, steps(o.bits));
    TEST_ASSERT_TRUE((o.bits & kLoading) && (o.bits & kUp));
    in.bits = o.bits;
    // (The same clock: nothing; but after the last step the wait is over.)
    if (step < kMaxSteps) TEST_ASSERT_TRUE(lift(in).act == Lift::Hold);
  }
  TEST_ASSERT_EQUAL_INT(kMaxSteps - kSpinFirst + 1, spun);
  // The cap: the band, covers or none (when a frame may be drawn).
  in.frameDue = false;
  TEST_ASSERT_TRUE(lift(in).act == Lift::Hold);
  in.frameDue = true;
  o = lift(in);
  TEST_ASSERT_TRUE(o.act == Lift::Reveal);
  TEST_ASSERT_EQUAL_HEX8(kOn, o.bits);
  // The covers there after a step: the band at once, no spinner seen.
  in.bits = kOn | kUp | kLoading | (1 << 4);
  in.loading = false;
  TEST_ASSERT_TRUE(lift(in).act == Lift::Reveal);
  // No frame allowed during the wait: its steps are counted, nothing drawn.
  in.bits = kOn | kUp | kLoading | (2 << 4);
  in.loading = true;
  in.frameDue = false;
  in.phase = true;
  o = lift(in);
  TEST_ASSERT_TRUE(o.act == Lift::Step);
  TEST_ASSERT_EQUAL_UINT8(3, steps(o.bits));
  TEST_ASSERT_TRUE(o.bits & kPhase);
}

// On the rail again while the rows were awaited: the scrub is on again, the
// card up and the band clear; a spinner that was drawn goes.
void test_on_the_rail_again_during_the_wait() {
  Take t = take(kOn | kUp | kLoading | (1 << 4));
  TEST_ASSERT_FALSE(t.took);
  TEST_ASSERT_FALSE(t.spinnerGoes);  // (not drawn before its second step)
  TEST_ASSERT_TRUE(carded(t.bits));
  TEST_ASSERT_FALSE(t.bits & kLoading);
  TEST_ASSERT_EQUAL_INT(-1, nextPiece(t.bits));  // nothing to fill again
  t = take(kOn | kUp | kLoading | kPhase | (3 << 4) | kSwallow);
  TEST_ASSERT_TRUE(t.spinnerGoes);
  TEST_ASSERT_EQUAL_HEX8(kOn | kUp | kPhase | (kPieces << 4) | kSwallow, t.bits);
  // And its lift from there: the same passes as any.
  LiftIn in;
  in.bits = t.bits;
  in.frameDue = true;
  TEST_ASSERT_TRUE(lift(in).act == Lift::Reveal);
}

// A touch on the rows under the letter is nobody's, from its first event
// to its last; one on the rail is the scrub's.
void test_a_touch_under_the_letter() {
  const uint8_t up = cardAndPieces(take(kOn).bits);
  TEST_ASSERT_TRUE(touchBegins(up, false, false) & kSwallow);
  TEST_ASSERT_FALSE(touchBegins(up, true, false) & kSwallow);
  // A swipe up from the button strip has no Down, and is never the rail's.
  TEST_ASSERT_TRUE(touchBegins(up, true, true) & kSwallow);
  TEST_ASSERT_TRUE(touchBegins(up, false, true) & kSwallow);
  // With no letter up: none is swallowed, and a bit left set is cleared.
  TEST_ASSERT_FALSE(touchBegins(kOn, false, false) & kSwallow);
  TEST_ASSERT_FALSE(touchBegins(kOn | kSwallow, false, true) & kSwallow);
  TEST_ASSERT_EQUAL_HEX8(up, touchEnds(up | kSwallow));
  // During the wait too.
  TEST_ASSERT_TRUE(touchBegins(kOn | kUp | kLoading, false, false) & kSwallow);
}

// When the card worker may load the rows' covers.
void test_when_the_rows_may_load() {
  const uint8_t up = cardAndPieces(take(kOn).bits);
  TEST_ASSERT_FALSE(waits(kOn, false, true, true));        // no letter up
  TEST_ASSERT_FALSE(waits(up, false, true, false));         // the finger moves on the rail
  TEST_ASSERT_TRUE(waits(up, false, true, true));           // ... or rests there
  TEST_ASSERT_FALSE(waits(up, false, false, true));         // (lifted, not yet waiting: the pass decides)
  TEST_ASSERT_TRUE(waits(kOn | kUp | kLoading, false, false, false));  // the wait after the lift
  TEST_ASSERT_FALSE(waits(kOn | kUp | kLoading, true, false, false));  // a list that moves holds it
}

// A letter laid in on the card: the window round its ink's middle, and of
// it the ink's box with a pixel more each way, three times as large.
void test_a_letter_on_the_card() {
  // An "M": ink 16 x 16 in the middle of the line.
  const pixelzoom::Box m{12, 12, 28, 28};
  Zoom z = zoom(m);
  // (The window: 26 around the middle at 20: from 7.)
  TEST_ASSERT_EQUAL_INT(11, z.sx);
  TEST_ASSERT_EQUAL_INT(11, z.sy);
  TEST_ASSERT_EQUAL_INT(18, z.sw);
  TEST_ASSERT_EQUAL_INT(18, z.sh);
  TEST_ASSERT_TRUE(same(pixelzoom::Box{kInset + 12, kInset + 12, kInset + 66, kInset + 66}, z.on));
  TEST_ASSERT_TRUE(onCard(z.on));
  TEST_ASSERT_EQUAL_INT(z.sw * kZoom, z.on.x1 - z.on.x0);
  TEST_ASSERT_EQUAL_INT(z.sh * kZoom, z.on.y1 - z.on.y0);
  // An "I": narrow, the same height: a narrow box in the card's middle.
  const pixelzoom::Box i{18, 12, 22, 28};
  z = zoom(i);
  TEST_ASSERT_EQUAL_INT(17, z.sx);
  TEST_ASSERT_EQUAL_INT(6, z.sw);
  TEST_ASSERT_EQUAL_INT(kInset + (17 - 7) * kZoom, z.on.x0);
  TEST_ASSERT_EQUAL_INT(kInset + (23 - 7) * kZoom, z.on.x1);
  // Ink at the line's edge: the window stops at the line, the box at the
  // window.
  const pixelzoom::Box edge{0, 30, 9, 40};
  z = zoom(edge);
  TEST_ASSERT_EQUAL_INT(0, z.sx);
  TEST_ASSERT_EQUAL_INT(10, z.sw);
  TEST_ASSERT_EQUAL_INT(kGlyphLine - 11, z.sy);
  TEST_ASSERT_EQUAL_INT(11, z.sh);
  TEST_ASSERT_EQUAL_INT(kInset, z.on.x0);
  TEST_ASSERT_EQUAL_INT(kInset + kGlyphWin * kZoom, z.on.y1);
  TEST_ASSERT_TRUE(onCard(z.on));
  // Ink larger than the window: the window whole, never past it.
  const pixelzoom::Box big{2, 4, 38, 36};
  z = zoom(big);
  TEST_ASSERT_EQUAL_INT(kGlyphWin, z.sw);
  TEST_ASSERT_EQUAL_INT(kGlyphWin, z.sh);
  TEST_ASSERT_TRUE(same(kGlyphBox, z.on));
  // Every box an ink can give lies on the card, inside the letter's box.
  for (int x0 = 0; x0 < kGlyphLine; x0 += 3) {
    for (int x1 = x0 + 1; x1 <= kGlyphLine; x1 += 5) {
      const Zoom q = zoom(pixelzoom::Box{x0, 10, x1, 30});
      TEST_ASSERT_TRUE(q.sx >= 0 && q.sx + q.sw <= kGlyphLine);
      TEST_ASSERT_TRUE(q.on.x0 >= kGlyphBox.x0 && q.on.x1 <= kGlyphBox.x1);
      TEST_ASSERT_EQUAL_INT(q.sw * kZoom, q.on.x1 - q.on.x0);
    }
  }
}

// What a new letter changes on the card: the two letters' boxes joined; a
// box that isn't one of the card's says nothing is known.
void test_what_a_new_letter_changes() {
  const pixelzoom::Box i = zoom(pixelzoom::Box{18, 12, 22, 28}).on, m = zoom(pixelzoom::Box{12, 12, 28, 28}).on;
  TEST_ASSERT_TRUE(same(m, joined(i, m)));  // (the I's box lies in the M's)
  TEST_ASSERT_TRUE(same(m, joined(m, i)));
  const pixelzoom::Box a{10, 20, 30, 40}, b{25, 5, 50, 30};
  TEST_ASSERT_TRUE(same(pixelzoom::Box{10, 5, 50, 40}, joined(a, b)));
  TEST_ASSERT_TRUE(onCard(kCard));
  TEST_ASSERT_FALSE(onCard(pixelzoom::Box{0, 0, 0, 0}));       // nothing kept
  TEST_ASSERT_FALSE(onCard(pixelzoom::Box{10, 10, 10, 30}));   // empty
  TEST_ASSERT_FALSE(onCard(pixelzoom::Box{10, 10, 89, 30}));   // past the card
  TEST_ASSERT_FALSE(onCard(pixelzoom::Box{-1, 10, 20, 30}));
  TEST_ASSERT_FALSE(onCard(pixelzoom::Box{30, 10, 20, 30}));   // (a sheet's pixels read as a box)
}

// A lift's smear: back to where the finger rested, within reach.
void test_where_a_smeared_lift_lands() {
  constexpr int kPitch = 42, kTravel = 168 - 26;
  // 1,761 albums: 73,836 lines to scroll, 519 a px of the rail (12 rows).
  const int32_t maxOff = 73836;
  TEST_ASSERT_EQUAL_INT32(5 * (73836 / 142) + 42, smearReach(maxOff, kTravel, kPitch));
  const int32_t reach = smearReach(maxOff, kTravel, kPitch);
  // The rested place: the first row kept for it.
  TEST_ASSERT_EQUAL_INT32(803 * 42, restedOffset(803, maxOff, kPitch));
  const int32_t rested = restedOffset(803, maxOff, kPitch);
  // Three px of the rail off, either way: back. Nothing to do where it is.
  TEST_ASSERT_TRUE(smearBack(rested + 38 * 42, rested, reach));
  TEST_ASSERT_TRUE(smearBack(rested - 39 * 42, rested, reach));
  TEST_ASSERT_FALSE(smearBack(rested, rested, reach));
  // Five px: the reach's end. Twenty: the finger went there.
  TEST_ASSERT_TRUE(smearBack(rested + reach, rested, reach));
  TEST_ASSERT_FALSE(smearBack(rested + reach + 1, rested, reach));
  TEST_ASSERT_FALSE(smearBack(rested + 254 * 42, rested, reach));
  // The list's end isn't a whole row's: the rested place there is the end.
  TEST_ASSERT_EQUAL_INT32(maxOff, restedOffset(static_cast<uint32_t>(maxOff / kPitch), maxOff, kPitch));
  TEST_ASSERT_EQUAL_INT32(0, restedOffset(0, maxOff, kPitch));
  // A short list (its rail's px a row or less): the reach is a row and a bit.
  TEST_ASSERT_EQUAL_INT32(5 * (4200 / 142) + 42, smearReach(4200, kTravel, kPitch));
  TEST_ASSERT_EQUAL_INT32(42, smearReach(0, kTravel, kPitch));
  TEST_ASSERT_EQUAL_INT32(5 * 4200 + 42, smearReach(4200, 0, kPitch));  // (no travel: never divided by)
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_where_the_card_and_the_spinner_lie);
  RUN_TEST(test_the_pieces_and_the_card_are_the_band);
  RUN_TEST(test_the_letter_takes_the_band);
  RUN_TEST(test_rows_that_are_ready_come_at_the_lift);
  RUN_TEST(test_a_lift_before_the_card);
  RUN_TEST(test_the_wait_for_the_rows);
  RUN_TEST(test_on_the_rail_again_during_the_wait);
  RUN_TEST(test_a_touch_under_the_letter);
  RUN_TEST(test_when_the_rows_may_load);
  RUN_TEST(test_a_letter_on_the_card);
  RUN_TEST(test_what_a_new_letter_changes);
  RUN_TEST(test_where_a_smeared_lift_lands);
  return UNITY_END();
}
