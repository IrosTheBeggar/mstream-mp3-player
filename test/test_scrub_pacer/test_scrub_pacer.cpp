// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// Host tests for ScrubPacer: when the list under a rail scrub is drawn
// again (ui/ListView draws the rail alone on the frames between).
// Run: pio test -e native -f test_scrub_pacer
#include <unity.h>

#include <cstdint>

#include "ScrubPacer.h"

namespace {
constexpr uint32_t kCadence = 60;
constexpr uint32_t kSettle = 40;

ScrubPacer pacer(uint32_t beginMs) {
  ScrubPacer::Config c;
  c.cadenceMs = kCadence;
  c.settleMs = kSettle;
  ScrubPacer p(c);
  p.begin(beginMs);
  return p;
}
}  // namespace

void setUp() {}
void tearDown() {}

void test_nothing_is_due_until_a_position_is_asked_for() {
  ScrubPacer p = pacer(1000);
  TEST_ASSERT_FALSE(p.owed());
  TEST_ASSERT_FALSE(p.bandDue(1000));
  TEST_ASSERT_FALSE(p.bandDue(5000));
}

void test_the_first_position_is_due_at_once() {
  ScrubPacer p = pacer(1000);
  p.targetChanged(1030);  // the drag's first move, past the slop
  TEST_ASSERT_TRUE(p.owed());
  TEST_ASSERT_TRUE(p.bandDue(1030));
}

// Right after a band draw a moving finger waits for the cadence, counted
// from the draw's END (a slow draw doesn't make the next due at once).
void test_a_moving_finger_waits_for_the_cadence_after_the_draw_ended() {
  ScrubPacer p = pacer(1000);
  p.targetChanged(1030);
  p.bandDrawn(1100);  // a 70 ms draw
  TEST_ASSERT_FALSE(p.owed());
  TEST_ASSERT_FALSE(p.bandDue(1100));
  // The finger keeps moving: a change every 10 ms.
  for (uint32_t t = 1110; t < 1100 + kCadence; t += 10) {
    p.targetChanged(t);
    TEST_ASSERT_FALSE(p.bandDue(t));
  }
  p.targetChanged(1160);
  TEST_ASSERT_TRUE(p.bandDue(1160));
}

// A finger that rests gets the band before the cadence.
void test_a_resting_finger_gets_the_band_after_the_settle_time() {
  ScrubPacer p = pacer(1000);
  p.targetChanged(1030);
  p.bandDrawn(1100);
  p.targetChanged(1105);  // one more move, then it rests
  TEST_ASSERT_FALSE(p.bandDue(1105));
  TEST_ASSERT_FALSE(p.bandDue(1105 + kSettle - 1));
  TEST_ASSERT_TRUE(p.bandDue(1105 + kSettle));  // 1145: before the cadence's 1160
}

void test_a_draw_clears_what_was_owed() {
  ScrubPacer p = pacer(1000);
  p.targetChanged(1030);
  p.bandDrawn(1100);
  p.targetChanged(1110);
  p.bandDrawn(1200);
  TEST_ASSERT_FALSE(p.owed());
  TEST_ASSERT_FALSE(p.bandDue(1200 + kCadence + 1000));
}

void test_begin_forgets_the_last_scrub() {
  ScrubPacer p = pacer(1000);
  p.targetChanged(1030);
  p.bandDrawn(1100);
  p.targetChanged(1110);  // owed, not due yet
  p.begin(1120);          // a new finger on the rail
  TEST_ASSERT_FALSE(p.owed());
  TEST_ASSERT_FALSE(p.bandDue(1120));
  p.targetChanged(1140);
  TEST_ASSERT_TRUE(p.bandDue(1140));  // the new scrub's first position: at once
}

void test_the_times_wrap_safely() {
  const uint32_t t0 = 0xFFFFFFF0u;
  ScrubPacer p = pacer(t0);
  p.targetChanged(t0 + 5);
  TEST_ASSERT_TRUE(p.bandDue(t0 + 5));
  p.bandDrawn(t0 + 20);  // past the wrap: 4
  p.targetChanged(t0 + 25);
  TEST_ASSERT_FALSE(p.bandDue(t0 + 25));
  TEST_ASSERT_TRUE(p.bandDue(t0 + 25 + kSettle));
}

// How long the finger has asked for nothing else: from its landing, then
// from each move; a band drawn meanwhile changes nothing of it.
void test_a_finger_rests_since_its_last_move() {
  ScrubPacer p = pacer(1000);
  TEST_ASSERT_FALSE(p.rested(1000 + 59, 60));
  TEST_ASSERT_TRUE(p.rested(1000 + 60, 60));  // (still where it landed)
  p.targetChanged(1100);
  TEST_ASSERT_FALSE(p.rested(1100, 60));
  p.bandDrawn(1120);
  TEST_ASSERT_FALSE(p.rested(1159, 60));
  TEST_ASSERT_TRUE(p.rested(1160, 60));
  TEST_ASSERT_TRUE(p.rested(1100, 0));
  p.targetChanged(1170);  // it moves on
  TEST_ASSERT_FALSE(p.rested(1200, 60));
  // (Across the clock's wrap.)
  const uint32_t t0 = 0xFFFFFFF0u;
  ScrubPacer q = pacer(t0);
  q.targetChanged(t0 + 5);
  TEST_ASSERT_FALSE(q.rested(t0 + 30, 60));
  TEST_ASSERT_TRUE(q.rested(t0 + 65, 60));
}

// A lift on the heels of a move or two that followed a rest whose place was
// noted: the finger's smear as it leaves, not a place it asked for.
void test_a_lift_s_smear() {
  ScrubPacer p = pacer(1000);
  // Nothing settled on: no smear, whatever moved.
  TEST_ASSERT_EQUAL_UINT8(ScrubPacer::kUnsettled, p.sinceSettled());
  p.targetChanged(1100);
  TEST_ASSERT_FALSE(p.smeared(1105, 2, 30));
  TEST_ASSERT_EQUAL_UINT8(ScrubPacer::kUnsettled, p.sinceSettled());
  // It rests, its place is noted; lifted from there with no move: none.
  p.settled();
  TEST_ASSERT_EQUAL_UINT8(0, p.sinceSettled());
  TEST_ASSERT_FALSE(p.smeared(1400, 2, 30));
  // One move, the lift 12 ms after it: its smear. 30 ms after it still; 31 not.
  p.targetChanged(1500);
  TEST_ASSERT_TRUE(p.smeared(1512, 2, 30));
  TEST_ASSERT_TRUE(p.smeared(1530, 2, 30));
  TEST_ASSERT_FALSE(p.smeared(1531, 2, 30));
  // A second move 10 ms on: still; a third: the finger is going somewhere.
  p.targetChanged(1510);
  TEST_ASSERT_TRUE(p.smeared(1520, 2, 30));
  TEST_ASSERT_FALSE(p.smeared(1520, 1, 30));
  p.targetChanged(1520);
  TEST_ASSERT_FALSE(p.smeared(1525, 2, 30));
  // Settled again where it rests next; a new finger forgets it.
  p.settled();
  p.targetChanged(1700);
  TEST_ASSERT_TRUE(p.smeared(1709, 2, 30));
  p.begin(1800);
  TEST_ASSERT_FALSE(p.smeared(1805, 2, 30));
  p.targetChanged(1810);
  TEST_ASSERT_FALSE(p.smeared(1815, 2, 30));
  // A long scrub's count stops short of "nothing settled".
  p.settled();
  for (uint32_t i = 0; i < 400; ++i) p.targetChanged(2000 + i);
  TEST_ASSERT_EQUAL_UINT8(254, p.sinceSettled());  // (never round to none, nor to "just settled")
  TEST_ASSERT_FALSE(p.smeared(2400, 2, 30));
  // (Across the clock's wrap.)
  const uint32_t t0 = 0xFFFFFFF0u;
  ScrubPacer q = pacer(t0);
  q.settled();
  q.targetChanged(t0 + 10);
  TEST_ASSERT_TRUE(q.smeared(t0 + 30, 2, 30));
  TEST_ASSERT_FALSE(q.smeared(t0 + 50, 2, 30));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_nothing_is_due_until_a_position_is_asked_for);
  RUN_TEST(test_the_first_position_is_due_at_once);
  RUN_TEST(test_a_moving_finger_waits_for_the_cadence_after_the_draw_ended);
  RUN_TEST(test_a_resting_finger_gets_the_band_after_the_settle_time);
  RUN_TEST(test_a_draw_clears_what_was_owed);
  RUN_TEST(test_begin_forgets_the_last_scrub);
  RUN_TEST(test_the_times_wrap_safely);
  RUN_TEST(test_a_finger_rests_since_its_last_move);
  RUN_TEST(test_a_lift_s_smear);
  return UNITY_END();
}
