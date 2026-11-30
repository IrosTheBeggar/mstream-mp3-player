// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// Host tests for a list's frames (lib/core/ListFrames.h): what a loop pass
// does with the band (choose(), showRail()), when a move's hold begins on the
// panel's scan (window(), behind(), shownInUs(), start(), late(), lineTime()),
// what the time between two frames is for (look(), rests()), and how long a
// list that moves by itself keeps away between two holds (backAt(),
// passEnd()). Then the Core2's loop around a list, pass by pass with a clock
// of its own and a decoder above it on the core, run as the firmware's is: a
// fling's frames, the ones that miss their refresh and the rows they have to
// render themselves, as it was before that rule and with it.
// Run: pio test -e native -f test_list_frames
#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "FrameClock.h"
#include "KineticScroll.h"
#include "ListFrames.h"
#include "ListLayout.h"
#include "RowSlots.h"
#include "ScanSync.h"
#include "TouchRecognizer.h"

#include "../support/ListRig.h"

using namespace listframes;
using Phase = KineticScroll::Phase;

void setUp() {}
void tearDown() {}

namespace {

constexpr int kBand = listrig::kBand;
// The Core2's panel as measured: 244 scan lines in 13.98 ms, row 0 at line 2.
constexpr int32_t kRefreshUs = 13980;
constexpr int kScanLines = 244;

ScanSync core2() {
  ScanSync s;
  ScanSync::Panel p;
  p.frameUs = kRefreshUs;
  p.lines = kScanLines;
  p.firstRow = 2;
  s.setPanel(p);
  s.setBand(72, kBand);
  return s;
}

// A list drawn at `drawn` with its scroll at `scroll`: at rest, the screen
// lit, the hardware scroll on, the panel's scan followed, a frame due.
Pass listAt(int32_t drawn, int32_t scroll) {
  Pass p;
  p.at = scroll;
  p.drawn = drawn;
  p.frameDue = true;
  p.scan = true;
  p.hwScroll = true;
  p.mapOffset = drawn;
  p.maxStep = kMaxStep;
  return p;
}

}  // namespace

// ---- a pass ----

void test_the_figures() {
  TEST_ASSERT_EQUAL_INT(42, kPitch);
  TEST_ASSERT_EQUAL_INT(84, kMaxStep);
  TEST_ASSERT_EQUAL_UINT32(60 + 84 * 140, holdFor(84, 140));
  TEST_ASSERT_EQUAL_UINT32(60 + 84 * 140, holdFor(-84, 140));
}

// A list at rest where it is drawn owes nothing; one not drawn yet, or owed
// whole, is drawn now where its scroll is.
void test_a_list_at_rest_and_a_first_frame() {
  Choice c = choose(listAt(4200, 4200));
  TEST_ASSERT_TRUE(c.frame == Frame::None);
  TEST_ASSERT_FALSE(c.owed);
  TEST_ASSERT_EQUAL_INT32(4200, c.off);

  Pass p = listAt(-1, 4200);  // nothing drawn yet
  p.hwScroll = false;
  p.scan = false;
  c = choose(p);
  TEST_ASSERT_TRUE(c.frame == Frame::Whole);
  TEST_ASSERT_TRUE(c.owed);
  TEST_ASSERT_EQUAL_INT32(4200, c.off);

  p = listAt(4200, 4200);  // drawn there, but owed whole (a reload, an overlay gone)
  p.force = true;
  c = choose(p);
  TEST_ASSERT_TRUE(c.frame == Frame::Whole);
  TEST_ASSERT_EQUAL_INT32(4200, c.off);
  // ... and it waits for the frame clock like any frame.
  p.frameDue = false;
  c = choose(p);
  TEST_ASSERT_TRUE(c.frame == Frame::None);
  TEST_ASSERT_TRUE(c.owed);
}

// A list that moves is drawn a step a frame on the panel's scan: where the
// scroll is, or two rows towards it.
void test_a_moving_list_steps_on_the_scan() {
  Pass p = listAt(4200, 4230);
  p.phase = Phase::Flinging;
  Choice c = choose(p);
  TEST_ASSERT_TRUE(c.frame == Frame::OnScan);
  TEST_ASSERT_EQUAL_INT32(4230, c.off);
  TEST_ASSERT_FALSE(c.rows);

  p.at = 4200 + 300;  // further than a hold moves: a step of two rows
  c = choose(p);
  TEST_ASSERT_TRUE(c.frame == Frame::OnScan);
  TEST_ASSERT_EQUAL_INT32(4200 + kMaxStep, c.off);
  p.at = 4200 - 300;
  TEST_ASSERT_EQUAL_INT32(4200 - kMaxStep, choose(p).off);

  // A finger that drags it, the same; one that is down and hasn't moved it
  // owes nothing.
  p = listAt(4200, 4212);
  p.phase = Phase::Dragging;
  p.dragged = true;
  p.touch = Touch::List;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::OnScan);
  p = listAt(4200, 4200);
  p.phase = Phase::Dragging;
  p.touch = Touch::List;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::None);

  // Not due: nothing yet, but owed.
  p = listAt(4200, 4230);
  p.phase = Phase::Flinging;
  p.frameDue = false;
  c = choose(p);
  TEST_ASSERT_TRUE(c.frame == Frame::None);
  TEST_ASSERT_TRUE(c.owed);
}

// Where the scan can't be followed (it can't be read, uiv0, the screen dark,
// the hardware scroll off) a move is drawn now.
void test_off_the_scan_a_move_is_drawn_now() {
  Pass p = listAt(4200, 4230);
  p.phase = Phase::Flinging;
  p.scan = false;
  const Choice c = choose(p);
  TEST_ASSERT_TRUE(c.frame == Frame::Whole);
  TEST_ASSERT_EQUAL_INT32(4230, c.off);
}

// The governor's whole rows hold while the list moves, the rounding inside the
// step; a list at rest is drawn where it is.
void test_whole_rows_while_it_moves() {
  Pass p = listAt(4200, 4200 + 100);
  p.phase = Phase::Flinging;
  p.wholeRows = true;
  Choice c = choose(p);
  TEST_ASSERT_TRUE(c.rows);
  TEST_ASSERT_EQUAL_INT32(4200 + 2 * kPitch, c.off);  // 100 lines: two whole rows of them
  p.at = 4200 + 50;
  TEST_ASSERT_EQUAL_INT32(4200 + kPitch, choose(p).off);
  p.at = 4200 + 30;  // under a row: the list waits for one
  c = choose(p);
  TEST_ASSERT_EQUAL_INT32(4200, c.off);
  TEST_ASSERT_TRUE(c.frame == Frame::None);
  // At rest the governor's word says nothing.
  p = listAt(4200, 4230);
  p.wholeRows = true;
  c = choose(p);
  TEST_ASSERT_FALSE(c.rows);
  TEST_ASSERT_EQUAL_INT32(4230, c.off);
}

// A jump (a scroll to a row, the jump grid) goes straight there, however far:
// no step towards it, and not on the scan.
void test_a_jump_goes_straight_there() {
  Pass p = listAt(4200, 21000);
  p.jumped = true;
  const Choice c = choose(p);
  TEST_ASSERT_TRUE(c.frame == Frame::Whole);
  TEST_ASSERT_EQUAL_INT32(21000, c.off);
}

// The rail sits in the scrolled band: off the glass while the list moves or
// still catches up with a finger, back at rest.
void test_the_rail_leaves_while_the_list_moves() {
  Pass p = listAt(4200, 4230);
  p.edge = true;
  p.railSprite = true;
  p.railUp = true;
  p.railOffset = 4200;
  p.phase = Phase::Flinging;
  Choice c = choose(p);
  TEST_ASSERT_FALSE(c.railWanted);
  TEST_ASSERT_TRUE(c.hideRail);
  TEST_ASSERT_TRUE(c.frame == Frame::OnScan);  // (with the rail gone the scan is followed)

  // The finger lifted with the list 300 lines behind it: at rest by the
  // scroll, but a step a frame still: the rail stays away.
  p.phase = Phase::Idle;
  p.at = 4500;
  p.railUp = false;
  c = choose(p);
  TEST_ASSERT_FALSE(c.railWanted);
  TEST_ASSERT_FALSE(c.hideRail);
  TEST_ASSERT_TRUE(c.frame == Frame::OnScan);

  // At rest where it is drawn: wanted, and put up after a pass that drew
  // nothing; up already, nothing; drawn again when a recount left it owed.
  p = listAt(4200, 4200);
  p.edge = true;
  p.railSprite = true;
  c = choose(p);
  TEST_ASSERT_TRUE(c.railWanted);
  TEST_ASSERT_TRUE(c.frame == Frame::None);
  TEST_ASSERT_TRUE(showRail(c.owed, Touch::None, false, c.railWanted, false, -1));
  TEST_ASSERT_FALSE(showRail(c.owed, Touch::None, false, c.railWanted, true, 4200));
  TEST_ASSERT_TRUE(showRail(c.owed, Touch::None, false, c.railWanted, true, -1));
  // ... but not while a recount's items are owed (they go first), unless a
  // finger rests on the rail; and never over a frame that is owed.
  TEST_ASSERT_FALSE(showRail(false, Touch::None, true, true, false, -1));
  TEST_ASSERT_TRUE(showRail(false, Touch::Rail, true, true, false, -1));
  TEST_ASSERT_FALSE(showRail(true, Touch::None, false, true, false, -1));
  // A list with no edge has none.
  p.edge = false;
  TEST_ASSERT_FALSE(choose(p).railWanted);
}

// Under a finger on the rail every position is a jump. Paced, it waits for
// the band to be due and the rail alone follows the finger; then the band is
// drawn a row a pass. Never on the scan: the rail is in the band.
void test_a_finger_on_the_rail() {
  Pass p = listAt(4200, 21000);
  p.edge = true;
  p.railSprite = true;
  p.railUp = true;
  p.railOffset = 4200;
  p.touch = Touch::Rail;
  p.jumped = true;
  p.pacing = true;
  p.pacerOwed = true;
  p.pacerDue = false;
  Choice c = choose(p);
  TEST_ASSERT_TRUE(c.railWanted);
  TEST_ASSERT_FALSE(c.hideRail);
  TEST_ASSERT_TRUE(c.frame == Frame::Rail);
  TEST_ASSERT_EQUAL_INT32(21000, c.off);
  // The rail there already (or none to draw): nothing.
  p.railOffset = 21000;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::None);
  p.railOffset = 4200;
  p.railSprite = false;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::None);
  p.railSprite = true;
  // The band due: a row a pass.
  p.pacerDue = true;
  c = choose(p);
  TEST_ASSERT_TRUE(c.frame == Frame::Band);
  TEST_ASSERT_EQUAL_INT32(21000, c.off);
  // A position a move away is one hold already: drawn now.
  p.at = 4200 + kPitch;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::Whole);
  p.at = 4200 + kMaxStep + 1;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::Band);
  p.at = 4200 - kMaxStep - 1;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::Band);
  // Unpaced (uir0): every position at once, in one go.
  p.at = 21000;
  p.pacing = false;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::Whole);
  // Nothing drawn in rows on a dark screen, or with the hardware scroll off.
  p.pacing = true;
  p.dark = true;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::Whole);
  p.dark = false;
  p.hwScroll = false;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::Whole);
}

// A band under way goes on whatever the frame clock says, and before
// anything else that is owed.
void test_a_band_goes_on_a_row_a_pass() {
  Pass p = listAt(21000, 30000);
  p.bandActive = true;
  p.touch = Touch::Rail;
  p.edge = true;
  p.jumped = true;
  p.frameDue = false;
  const Choice c = choose(p);
  TEST_ASSERT_TRUE(c.frame == Frame::BandRow);
  TEST_ASSERT_TRUE(c.railWanted);
}

// A page of the A-Z rail's arrows (lib/core ListRail) is a jump drawn as a
// page: its rows rendered first, then the band in place from them, the rail
// standing beside it. However near it goes: the list's last page is a row or
// two away, which the hardware scroll would take as a move, the rail's
// column with it.
void test_a_page_of_the_rail() {
  Pass p = listAt(4200, 4200 + 4 * kPitch);
  p.edge = true;
  p.railUp = true;
  p.jumped = true;
  // (Any other jump that far is drawn now, in one go.)
  TEST_ASSERT_TRUE(choose(p).frame == Frame::Whole);
  p.page = true;
  Choice c = choose(p);
  TEST_ASSERT_TRUE(c.frame == Frame::Page);
  TEST_ASSERT_EQUAL_INT32(4200 + 4 * kPitch, c.off);
  TEST_ASSERT_TRUE(c.railWanted);
  TEST_ASSERT_FALSE(c.hideRail);
  // It is no draw for the boost: the decoder's turn comes first.
  TEST_ASSERT_TRUE(longDraw(c.frame));
  // The same under a finger still on the arrow (its hold's pages).
  p.touch = Touch::Rail;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::Page);
  TEST_ASSERT_TRUE(choose(p).railWanted);
  p.touch = Touch::None;
  // A row away: a page still, where a recount's jump is one move.
  p.at = 4200 + kPitch;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::Page);
  p.at = 4200 - kPitch;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::Page);
  p.page = false;
  p.stageBand = true;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::Whole);
  // (A recount's jump further off stays a band a row a pass.)
  p.at = 4200 + 4 * kPitch;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::Band);
  p.stageBand = false;
  p.page = true;
  // It waits for a pass whose frame may be drawn.
  p.frameDue = false;
  c = choose(p);
  TEST_ASSERT_TRUE(c.frame == Frame::None);
  TEST_ASSERT_TRUE(c.owed);
  p.frameDue = true;
  // Where the band is owed whole, on a dark screen, or with the hardware
  // scroll off: drawn now, as any jump.
  p.force = true;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::Whole);
  p.force = false;
  p.dark = true;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::Whole);
  p.dark = false;
  p.hwScroll = false;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::Whole);
  p.hwScroll = true;
  // A band under way comes first (a recount's): the page after it.
  p.bandActive = true;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::BandRow);
}

// A scrub's letter over the band (ui/ListView's trial): no row is drawn
// while it stands there. Under the finger the thumb alone follows it, a
// frame due or not; after the lift nothing, the band owed whole to the pass
// in which the list takes the letter off.
void test_a_letter_over_the_band() {
  Pass p = listAt(4200, 21000);
  p.edge = true;
  p.railSprite = true;
  p.railUp = true;
  p.railOffset = 4200;
  p.touch = Touch::Rail;
  p.jumped = true;
  p.force = true;  // (the band is owed whole from the letter's first frame)
  p.pacing = true;
  p.pacerOwed = true;
  p.pacerDue = true;
  p.letter = true;
  Choice c = choose(p);
  TEST_ASSERT_TRUE(c.frame == Frame::Rail);  // (where it would have been a band)
  TEST_ASSERT_EQUAL_INT32(21000, c.off);
  TEST_ASSERT_TRUE(c.owed);
  TEST_ASSERT_TRUE(c.railWanted);
  // No frame due (the clock's, or the governor's for the audio): nothing.
  p.frameDue = false;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::None);
  TEST_ASSERT_TRUE(choose(p).owed);
  // The thumb where the finger is: nothing.
  p.railOffset = 21000;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::None);
  p.frameDue = true;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::None);
  // No rail's sprite: nothing either. And a band left under way doesn't go on.
  p.railOffset = 4200;
  p.railSprite = false;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::None);
  p.railSprite = true;
  p.bandActive = true;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::Rail);
  p.bandActive = false;
  // The finger gone, the letter still there (the rows loading): nothing is
  // drawn, the band stays owed, and the rail stays wanted.
  p.touch = Touch::None;
  c = choose(p);
  TEST_ASSERT_TRUE(c.frame == Frame::None);
  TEST_ASSERT_TRUE(c.owed);
  TEST_ASSERT_TRUE(c.railWanted);
  TEST_ASSERT_FALSE(c.hideRail);
  // The letter off (the list draws the band itself as it gives it back; a
  // letter taken off by a redraw leaves it to the next frame): the band
  // whole, where the finger left the rail.
  p.letter = false;
  c = choose(p);
  TEST_ASSERT_TRUE(c.frame == Frame::Whole);
  TEST_ASSERT_EQUAL_INT32(21000, c.off);
}

// A recount's stale items: one a frame at a still pass, nothing else owed.
void test_a_recounts_items_at_a_still_pass() {
  Pass p = listAt(4200, 4200);
  p.staged = true;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::Stage);
  // Not under a finger, on the list or on the rail.
  p.touch = Touch::List;
  p.phase = Phase::Dragging;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::None);
  p.touch = Touch::Rail;
  p.phase = Phase::Idle;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::None);
  // Not before the frame clock, and a frame that is owed goes first.
  p.touch = Touch::None;
  p.frameDue = false;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::None);
  p.frameDue = true;
  p.at = 4230;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::OnScan);
  // Its jump, its rows landed more than a move from where the list was
  // drawn, is a band a row a pass too (no whole band in one pass).
  p = listAt(4200, 21000);
  p.staged = true;
  p.stageBand = true;
  p.jumped = true;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::Band);
  p.at = 4200 + kPitch;
  TEST_ASSERT_TRUE(choose(p).frame == Frame::Whole);
}

// ---- a move on the panel's scan ----

// The window is the refresh under way's, but one frame a refresh: once this
// refresh has its frame the next one's.
void test_one_frame_a_refresh() {
  const ScanSync sync = core2();
  // The scan 40 lines into the band, a step of 28 lines down the list.
  const int line = 2 + 72 + 40;
  const int64_t readUs = 5000000;
  const ScanSync::Window first = window(sync, line, readUs, 0, 28, 140);
  TEST_ASSERT_TRUE(first.showsUs > 0 && first.showsUs <= kRefreshUs);
  // The frame before showed in this same refresh: the next one's window, a
  // refresh on.
  const ScanSync::Window next = window(sync, line, readUs, readUs + first.showsUs, 28, 140);
  TEST_ASSERT_EQUAL_INT32(first.showsUs + kRefreshUs, next.showsUs);
  TEST_ASSERT_TRUE(next.earliestUs >= first.earliestUs + kRefreshUs - 1);
  // The frame before showed a refresh ago: this refresh's.
  const ScanSync::Window on = window(sync, line, readUs, readUs + first.showsUs - kRefreshUs, 28, 140);
  TEST_ASSERT_EQUAL_INT32(first.showsUs, on.showsUs);
}

// A refresh that went by without a frame: the next one isn't kept for its
// window as well. Nor a motion's first.
void test_a_list_behind_isnt_kept_waiting() {
  const int64_t readUs = 5000000;
  TEST_ASSERT_TRUE(behind(readUs, 6000, 0, kRefreshUs));  // a motion's first frame
  TEST_ASSERT_FALSE(behind(readUs, 6000, readUs + 6000 - kRefreshUs, kRefreshUs));      // a refresh on: in step
  TEST_ASSERT_TRUE(behind(readUs, 6000, readUs + 6000 - 2 * kRefreshUs, kRefreshUs));   // one was missed
  TEST_ASSERT_FALSE(behind(readUs, 6000, readUs + 6000 - kRefreshUs * 3 / 2, kRefreshUs));  // (just not)
  TEST_ASSERT_TRUE(behind(readUs, 6000, readUs + 6000 - kRefreshUs * 3 / 2 - 1, kRefreshUs));
}

// A list moving by itself is drawn where it will be when the frame shows; one
// drawn at once shows when its address goes out.
void test_where_a_coasting_list_is_drawn() {
  ScanSync::Window w;
  w.showsUs = 9000;
  TEST_ASSERT_EQUAL_INT32(9000, shownInUs(w, false, 4000));
  TEST_ASSERT_EQUAL_INT32(4000, shownInUs(w, true, 4000));
  w.late = true;
  TEST_ASSERT_EQUAL_INT32(4000, shownInUs(w, false, 4000));
}

// The hold begins now, at its window, or not in this pass.
void test_when_the_hold_begins() {
  const int64_t readUs = 5000000;
  ScanSync::Window w;
  w.earliestUs = 4000;
  w.latestUs = 7000;
  w.addressUs = 9000;
  w.showsUs = 12000;
  // A list moving by itself sleeps to its window (its rows took 1 ms).
  Start s = start(w, false, readUs, readUs + 1000, true);
  TEST_ASSERT_FALSE(s.atOnce);
  TEST_ASSERT_FALSE(s.comeBack);
  TEST_ASSERT_TRUE(s.earliestUs == readUs + 4000);
  TEST_ASSERT_TRUE(s.addressUs == readUs + 9000);
  // Under a finger the loop comes back for it, until it is 1.5 ms off.
  s = start(w, false, readUs, readUs + 1000, false);
  TEST_ASSERT_TRUE(s.comeBack);
  s = start(w, false, readUs, readUs + 2500, false);
  TEST_ASSERT_FALSE(s.comeBack);
  TEST_ASSERT_TRUE(s.earliestUs == readUs + 4000);
  // A window further off than a list sleeps (13 ms): the loop comes back.
  w.earliestUs = 15000;
  TEST_ASSERT_TRUE(start(w, false, readUs, readUs + 1000, true).comeBack);
  // Its window over, or the list behind: at once, the address as its lines
  // are out.
  w.earliestUs = 0;
  w.late = true;
  s = start(w, false, readUs, readUs + 1000, true);
  TEST_ASSERT_TRUE(s.atOnce);
  TEST_ASSERT_FALSE(s.comeBack);
  TEST_ASSERT_TRUE(s.earliestUs == readUs + 1000);
  TEST_ASSERT_TRUE(s.addressUs == 0);
  w.late = false;
  w.earliestUs = 4000;
  s = start(w, true, readUs, readUs + 1000, false);
  TEST_ASSERT_TRUE(s.atOnce);
  TEST_ASSERT_FALSE(s.comeBack);
}

void test_a_late_hold() {
  const int64_t readUs = 5000000;
  ScanSync::Window w;
  w.latestUs = 7000;
  TEST_ASSERT_FALSE(late(w, false, readUs, readUs + 7000));
  TEST_ASSERT_FALSE(late(w, false, readUs, readUs + 7000 + kLateOkUs));  // (half the margin before the band)
  TEST_ASSERT_TRUE(late(w, false, readUs, readUs + 7000 + kLateOkUs + 1));
  TEST_ASSERT_TRUE(late(w, true, readUs, readUs + 3000));  // drawn at once: late by its name
}

// What a line costs on the bus follows the holds, a quarter at a time; a
// short hold, or one something cut into, says nothing.
void test_what_a_line_costs() {
  TEST_ASSERT_EQUAL_UINT32(140, lineTime(140, 28, 60 + 28 * 140));
  TEST_ASSERT_EQUAL_UINT32(137, lineTime(140, 28, 60 + 28 * 128));   // (140 * 3 + 128) / 4
  TEST_ASSERT_EQUAL_UINT32(140, lineTime(140, 7, 60 + 7 * 100));     // under 8 lines
  TEST_ASSERT_EQUAL_UINT32(140, lineTime(140, 28, 60 + 28 * 280));   // twice a line's time: something cut in
  TEST_ASSERT_EQUAL_UINT32(140, lineTime(140, 28, 40));
}

// ---- between two frames ----

void test_what_the_time_between_frames_is_for() {
  LookIn l;
  l.at = 4230;
  l.drawn = 4230;
  l.moving = true;
  l.lastDir = 1;
  l.items = 700;
  l.onScan = true;
  l.frameUs = kRefreshUs;
  l.rowUs = 4000;
  // A refresh after the last hold began the next one does: a row fits until
  // 5 ms before (its 4 ms and one more).
  l.sinceHoldUs = 3000;
  TEST_ASSERT_TRUE(look(l) == Look::Ahead);
  l.sinceHoldUs = 8900;
  TEST_ASSERT_TRUE(look(l) == Look::Ahead);
  l.sinceHoldUs = 9000;
  TEST_ASSERT_TRUE(look(l) == Look::None);
  // A hold two refreshes ago says nothing: a motion's first frames take
  // what comes.
  l.sinceHoldUs = 2 * kRefreshUs;
  TEST_ASSERT_TRUE(look(l) == Look::Ahead);
  // No hold yet, or off the scan: by the frame clock's deadline.
  l.sinceHoldUs = -1;
  l.untilDueMs = 5;
  TEST_ASSERT_TRUE(look(l) == Look::None);
  l.untilDueMs = 6;
  TEST_ASSERT_TRUE(look(l) == Look::Ahead);
  l.onScan = false;
  l.sinceHoldUs = 3000;
  l.untilDueMs = 0;
  TEST_ASSERT_TRUE(look(l) == Look::None);
  // Nothing to be ahead of: no frame yet this way, at rest, a band owed
  // whole, a jump, nothing drawn, no items.
  l.onScan = true;
  l.lastDir = 0;
  TEST_ASSERT_TRUE(look(l) == Look::None);
  l.lastDir = -1;
  TEST_ASSERT_TRUE(look(l) == Look::Ahead);
  l.moving = false;
  TEST_ASSERT_TRUE(look(l) == Look::None);
  l.moving = true;
  l.force = true;
  TEST_ASSERT_TRUE(look(l) == Look::None);
  l.force = false;
  l.jumped = true;
  TEST_ASSERT_TRUE(look(l) == Look::None);
  l.jumped = false;
  l.drawn = -1;
  TEST_ASSERT_TRUE(look(l) == Look::None);
  l.drawn = 4230;
  l.items = 0;
  TEST_ASSERT_TRUE(look(l) == Look::None);
}

// A caught list, standing still under its finger: the row its fling's
// look-ahead took, whatever the clock says; caught between two of its frames
// it owes the last one first.
void test_a_caught_list_gets_its_row() {
  LookIn l;
  l.at = 4230;
  l.drawn = 4230;
  l.moving = true;
  l.grabbed = true;
  l.items = 700;
  l.onScan = true;
  l.frameUs = kRefreshUs;
  l.rowUs = 4000;
  l.sinceHoldUs = 9500;  // (no room by the scan: it doesn't ask)
  TEST_ASSERT_TRUE(look(l) == Look::Unheld);
  l.at = 4240;
  TEST_ASSERT_TRUE(look(l) == Look::None);
}

void test_a_list_at_rest() {
  RestIn r;
  r.at = 4200;
  r.drawn = 4200;
  r.items = 700;
  TEST_ASSERT_TRUE(rests(r));
  r.touch = Touch::List;
  TEST_ASSERT_FALSE(rests(r));
  r.touch = Touch::None;
  r.phase = Phase::Snapping;
  TEST_ASSERT_FALSE(rests(r));
  r.phase = Phase::Idle;
  r.at = 4201;
  TEST_ASSERT_FALSE(rests(r));
  r.at = 4200;
  r.bandActive = true;
  TEST_ASSERT_FALSE(rests(r));
  r.bandActive = false;
  r.dark = true;
  TEST_ASSERT_FALSE(rests(r));
  r.dark = false;
  r.force = true;
  TEST_ASSERT_FALSE(rests(r));
  r.force = false;
  r.items = 0;
  TEST_ASSERT_FALSE(rests(r));
}

// ---- the loop around a list, with a clock ----

namespace {

// The Core2's loop with a list page up, a pass after another, each doing what
// ui/Ui and ui/ListView do with it: the frame clock's deadline, the pass's
// choice (choose()), a move's hold on the panel's scan (window(), start()),
// a row between two frames (look()), the loop's own delay to the next pass,
// over the real scroll (KineticScroll), the real scan rule (ScanSync) and the
// real sprites' rules (RowSlots, the hardware scroll's map: listrig::List).
//
// What things cost is the model's: a row's render, a line on the bus, the
// rest of a pass. And one task above the loop, the decoder, as the firmware's
// own runs (audio/Core2AudioBackend): a pass makes an MP3 frame, 1152 ring
// frames, in `decodeUs` of the core, then rests a tick; with the ring full
// (no room for two passes) it rests 10 ms and looks again; the ring empties
// at 44.1 frames a millisecond. The loop's own work waits for it; the loop
// asleep for a window, its hold, and what a rule keeps above it, don't.
struct Loop {
  // What things cost, in microseconds.
  uint32_t rowUs = 3000;   // a row's render with the core to itself
  uint32_t lineUs = 130;   // a line on the bus
  uint32_t passUs = 1200;  // a pass besides the list
  // What a decoder's pass keeps the core for (0: nothing plays). An MP3's
  // own share on the Core2 is 9.4 ms a pass (36 % of the core: MEASURED);
  // the Core2's figures for a fling under one are those of 14 ms here (what
  // the other 4.6 are is not known: the pump beside it, the card's reads,
  // or this model's loop being cheaper than the real one).
  uint32_t decodeUs = 0;
  double spaceFrom = 0;  // the ring's room at the start: where its passes fall against the fling
  // The rule (lib/core ListFrames, "between two holds"; ui/PanelScan's
  // keeps()): a list moving by itself away after its hold, and above the
  // decoder from its waking to the next. False: as before it.
  bool keeps = true;
  // The list this far behind its scroll when the fling begins (a finger
  // faster than a frame's step of two rows: its first frames catch up).
  float behindPx = 0;
  // ... and while a finger is on the list too (the whole of its gesture):
  // no boost is given back when it catches a list that moves. False: kept
  // by a list that moves by itself alone, as it was first built.
  bool wholeGesture = true;
  // ... and a pass above the decoder for a finger that draws nothing is away
  // before it ends (kStillUs; a move that waits for its window: back kBackUs
  // before it opens). False: as the whole gesture was first built, such a
  // pass ending at once and the next one a tick after it.
  bool restsStill = true;
  // A finger (as the console's scripted one: a point that lands, rests
  // there, moves at a steady pace, rests, lifts), read by the input layer at
  // each pass's start through the real recogniser.
  TouchRecognizer touch;
  bool touchOnList = false;
  int64_t fingerDownUs = 0, fingerUpUs = 0;  // (0: none)
  int64_t fingerDwellUs = 0;                 // at rest where it landed, this long
  int64_t fingerMoveUs = 0;                  // then moving this long (0: to its lift), at rest after
  int fingerY = 0;
  float fingerPxPerS = 0;
  // What a catch came to: the pass that read the landing, from its start
  // to its end, and the first move drawn under the finger after it.
  int64_t passBeganUs = 0, seenUs = 0, catchEndUs = 0, turnFrameUs = 0;
  int dragCadence = 0, dragGaps = 0;  // a drag's frames after another of its frames, and those a refresh and a half after it
  int64_t dragGapMaxUs = 0, lastDragUs = 0;

  int64_t us = 1000000;  // the clock
  // The decoder's state, and what it came to.
  int64_t decLeftUs = 0, decWakeUs = 0, decBeganUs = 0;
  double spaceWas = 0;
  int64_t spaceAtUs = 0;
  int decPasses = 0;
  int64_t decPassMaxUs = 0;  // its longest pass by the clock (the loop's time above it in it)
  double spaceMax = 0;       // the most room the ring had: how far the decoder fell behind
  // The loop above the decoder (ui/PanelScan: raise(), keep(), passEnded()).
  bool raised = false;
  uint8_t kept = kKeptNot;
  // The rule allowed, as the Ui says each pass (keepAllowed(): the ring's
  // guard; with nothing playing the model's rule stays as its switch says,
  // to show it alone), and how often the guard took the boost from a finger
  // that held it.
  bool allowed = true;
  int givenBack = 0;
  double ringMinMs = 0;
  int64_t aboveUs = 0;  // its time there
  int passesAbove = 0;  // passes begun there that drew no frame
  listrig::List list{700};
  KineticScroll scroll;
  ScanSync sync = core2();
  FrameClock clock{10};  // (a list's frame clock on the scan: it only keeps two frames out of one refresh)
  // The list's own.
  bool dragged = false;
  int64_t lastHoldUs = 0, lastShowUs = 0;
  uint32_t lineEst = 140, rowEst = 4000;
  // The counts of a motion.
  int frames = 0;        // moves drawn
  int late = 0;          // ... at once, or begun after their window
  int cadence = 0;       // a fast fling's frames after another of its frames
  int gaps = 0;          // ... more than a refresh and a half after it
  int64_t gapMaxUs = 0;
  int64_t lastFastUs = 0;
  int rowsInFrames = 0;  // rows a frame had to render itself
  int rowsAhead = 0;     // ... rendered between two frames
  int64_t lastFrameUs = 0;
  int64_t firstFrameUs = 0;

  Loop() {
    scroll.setExtent(700.0f * kPitch, static_cast<float>(kBand));
    scroll.jumpTo(100.0f * kPitch);
    list.jump(100 * kPitch);
    list.rest();
  }

  // ---- the core ----
  static int64_t tickAfter(int64_t t, int ticks) { return (t / 1000 + ticks) * 1000; }
  double space() const { return spaceWas + (us - spaceAtUs) * 0.0441; }
  // What the ring holds, as the Ui reads it: 1.46 s less its room (the
  // Core2's reads 1416 to 1439 ms full).
  double ringMs() const { return 1462.0 - space() / 44.1; }
  // The decoder has the core (the loop is asleep, or at its own priority):
  // woken from a rest, it looks at the ring.
  void decoderWakes() {
    while (decodeUs && decLeftUs == 0 && decWakeUs <= us) {
      if (space() >= 2048.0) {
        decLeftUs = decodeUs;
        decBeganUs = us;
      } else {
        decWakeUs = tickAfter(us, 10);
      }
    }
  }
  void decoderPassEnds() {
    spaceWas = space() - 1152.0;
    spaceAtUs = us;
    ++decPasses;
    decPassMaxUs = std::max(decPassMaxUs, us - decBeganUs);
    decWakeUs = tickAfter(us, 1);
  }
  // The loop works `cost` at its own priority: the decoder's passes come first.
  void work(int64_t cost) {
    for (;;) {
      decoderWakes();
      if (decLeftUs > 0) {
        us += decLeftUs;
        decLeftUs = 0;
        decoderPassEnds();
        continue;
      }
      if (cost <= 0) return;
      const int64_t run = decodeUs ? std::min(cost, decWakeUs - us) : cost;
      us += run;
      cost -= run;
    }
  }
  // ... above the decoder: the decoder waits.
  void above(int64_t cost) {
    us += cost;
    aboveUs += cost;
    if (decodeUs) spaceMax = std::max(spaceMax, space());
  }
  // ... at whichever it has.
  void run(int64_t cost) {
    if (raised) {
      above(cost);
    } else {
      work(cost);
    }
  }
  // Back at its own priority (PanelScan::lower()): the decoder's turn comes
  // at once.
  void lower() {
    raised = false;
    kept = kKeptNot;
    work(0);
  }
  // The loop asleep until `at`: the decoder has the core meanwhile. (Woken
  // above the decoder it goes on at once; at its own priority the caller
  // lets a pass under way end: work(0).)
  void sleepTo(int64_t at) {
    while (us < at) {
      decoderWakes();
      if (decLeftUs > 0) {
        const int64_t part = std::min(decLeftUs, at - us);
        us += part;
        decLeftUs -= part;
        if (decLeftUs == 0) decoderPassEnds();
        continue;
      }
      us = decodeUs ? std::min(at, decWakeUs) : at;
      if (decodeUs) spaceMax = std::max(spaceMax, space());
    }
  }

  // ---- the list ----
  int scanLine() const { return static_cast<int>((us % kRefreshUs) * kScanLines / kRefreshUs); }
  int32_t at() const { return static_cast<int32_t>(std::lround(scroll.offset())); }
  bool moving() const { return listframes::moving(scroll.phase(), dragged); }
  bool coasting() const { return scroll.phase() == Phase::Flinging || scroll.phase() == Phase::Snapping; }
  uint32_t ms() const { return static_cast<uint32_t>(us / 1000); }

  // A row rendered; what it took is what the next one is taken to cost
  // (ListView::noteRowTime()).
  void renderRow() {
    const int64_t t0 = us;
    run(rowUs);
    rowEst = rowslots::rowTime(rowEst, static_cast<uint32_t>(us - t0));
  }
  // ListView::renderAhead(): the row the list moves toward, when there is
  // time for one.
  void renderAhead(bool onScan) {
    LookIn l;
    l.at = at();
    l.drawn = list.drawn;
    l.moving = moving();
    l.grabbed = list.grabbed;
    l.lastDir = list.dir;
    l.items = list.items;
    l.onScan = onScan;
    l.sinceHoldUs = lastHoldUs ? us - lastHoldUs : -1;
    l.frameUs = kRefreshUs;
    l.untilDueMs = clock.msUntilDue(ms());
    l.rowUs = rowEst;
    if (look(l) != Look::None && list.renderAhead()) {
      renderRow();
      ++rowsAhead;
    }
  }

  // A pass above the decoder for a finger at rest: the decoder's turn before
  // it ends (not a list just caught: its first move is the turn).
  void restStill() {
    if (restsStill && stillAway(list.grabbed, lastHoldUs ? us - lastHoldUs : -1)) sleepTo(stillUntil(us));
  }

  // ui/ListView::scanFrame().
  bool scanFrame(bool rows) {
    const int line = scanLine();
    const int64_t readUs = us;
    int32_t off = frameOffset(list.drawn, at(), true, rows);
    int d = off - list.drawn;
    // (The pass is above the decoder for a finger: ListView::update().)
    const bool finger = allowed && wholeGesture && touchOnList;
    if (d == 0) {
      if (finger) restStill();
      return false;
    }
    ScanSync::Window w = window(sync, line, readUs, lastShowUs, d, lineEst);
    const bool isBehind = behind(readUs, w.showsUs, lastShowUs, kRefreshUs);
    const bool coast = coasting();
    if (coast) {
      const int32_t showsUs = shownInUs(w, isBehind, holdFor(d, lineEst));
      scroll.update(ms() + static_cast<uint32_t>((showsUs + 500) / 1000));
      off = frameOffset(list.drawn, at(), true, rows);
      d = off - list.drawn;
      if (d == 0) return false;
      w = window(sync, line, readUs, lastShowUs, d, lineEst);
    }
    // prerender(): the rows the move brings on.
    const rowslots::Items on = rowslots::broughtOn(list.drawn, off, list.height, list.items);
    list.keep = rowslots::shown(off, list.height, static_cast<uint32_t>(list.items));
    for (int32_t i = on.first; i <= on.last; ++i) {
      if (list.rendered(i)) {
        renderRow();
        ++rowsInFrames;
      }
    }
    const Start s = start(w, isBehind, readUs, us, coast);
    if (s.comeBack) {
      if (finger && restsStill) sleepTo(comeBackAt(us, s.earliestUs));
      return false;
    }
    const bool keep = allowed && (coast || finger);
    sleepTo(s.earliestUs);
    const int64_t began = us;
    if (seenUs && !turnFrameUs && touchOnList && dragged && !list.grabbed) turnFrameUs = began;
    // A drag's cadence: the time between two frames under a finger that moves.
    if (touchOnList && dragged && !list.grabbed) {
      if (lastDragUs) {
        ++dragCadence;
        dragGapMaxUs = std::max(dragGapMaxUs, began - lastDragUs);
        if (began - lastDragUs > kRefreshUs + kRefreshUs / 2) ++dragGaps;
      }
      lastDragUs = began;
    } else {
      lastDragUs = 0;
    }
    // The hold, above the decoder: its lines (a row still to render is
    // rendered in it), then the address once the scan has left the band.
    const int inHold = list.frame(off);
    rowsInFrames += inHold;
    int64_t held = holdFor(d, lineUs) + static_cast<int64_t>(inHold) * rowUs;
    if (s.addressUs > began + held) held = s.addressUs - began;
    above(held);
    if (!keep) lower();
    if (listframes::late(w, s.atOnce, readUs, began)) ++late;
    // A fling's cadence: the time between its frames while every refresh
    // moves it (over 150 px/s: the Ui's count).
    const bool fast = scroll.phase() == Phase::Flinging && std::fabs(scroll.velocity()) > 150.0f;
    if (fast && lastFastUs) {
      const int64_t gap = began - lastFastUs;
      ++cadence;
      gapMaxUs = std::max(gapMaxUs, gap);
      if (gap > kRefreshUs + kRefreshUs / 2) ++gaps;
    }
    lastFastUs = fast ? began : 0;
    if (!lastFrameUs) firstFrameUs = began;
    lastFrameUs = began;
    lastHoldUs = began;
    lastShowUs = readUs + w.showsUs;
    lineEst = lineTime(lineEst, d < 0 ? -d : d, static_cast<uint32_t>(holdFor(d, lineUs)));
    ++frames;
    if (keep && !coasting() && !(wholeGesture && touchOnList)) {
      lower();  // (this frame was its last: the list rests)
    } else if (keep) {
      // Between two holds: the next frame's row before the decoder's turn,
      // then away to shortly before the next window opens, the boost kept.
      raised = true;
      renderAhead(true);
      // (A finger that has caught the list and not moved it yet is read
      // every pass: its first move is the turn.)
      if (awayAfter(coasting(), finger, list.grabbed)) sleepTo(backAt(lastShowUs, sync.opensUs(d, holdFor(d, lineEst))));
      kept = kKeptNow;
    }
    return true;
  }

  // The input layer (ui/Input), each pass: the finger as it is now, through
  // the recogniser, its events to the list (ui/ListView::onEvent()).
  void readFinger(uint32_t nowMs) {
    TouchRecognizer::Sample s;
    if (fingerDownUs && us >= fingerDownUs && us < fingerUpUs) {
      int64_t moved = us - fingerDownUs - fingerDwellUs;
      if (moved < 0) moved = 0;
      if (fingerMoveUs && moved > fingerMoveUs) moved = fingerMoveUs;
      s.pressed = true;
      s.x = s.rawX = 160;
      s.y = s.rawY = static_cast<int16_t>(fingerY + std::lround(moved * 1e-6 * fingerPxPerS));
    }
    InputEvent ev[TouchRecognizer::kMaxEvents];
    const int n = touch.update(nowMs, s, ev);
    for (int i = 0; i < n; ++i) onEvent(ev[i]);
  }
  void onEvent(const InputEvent& e) {
    using T = InputEvent::Type;
    switch (e.type) {
      case T::Down: {
        // A finger on a list that moves takes hold of it.
        const bool was = scroll.moving();
        touchOnList = true;
        dragged = was;
        list.grabbed = was;
        if (was) {
          touch.grab();
          if (!seenUs) seenUs = passBeganUs;
        }
        scroll.press(e.ms, e.y);
        break;
      }
      case T::DragStart:
      case T::DragMove:
        dragged = true;
        list.grabbed = false;
        scroll.drag(e.ms, e.y);
        break;
      case T::DragEnd:
        scroll.release(e.ms, -e.vy);
        break;
      case T::Tap:
      case T::Release:
      case T::Cancel:
        scroll.release(e.ms, 0.0f);
        break;
      default:
        break;
    }
    if (e.type == T::Tap || e.type == T::Release || e.type == T::DragEnd || e.type == T::Cancel) {
      touchOnList = false;
      list.grabbed = false;
    }
  }

  // ui/Ui's pass, ui/ListView::update() in it.
  void pass() {
    const uint32_t nowMs = ms();
    const bool wasAbove = raised;
    passBeganUs = us;
    // ui/Ui: the rule allowed or not, from the ring as the pass finds it.
    if (decodeUs) ringMinMs = ringMinMs == 0 ? ringMs() : std::min(ringMinMs, ringMs());
    allowed = keeps && (decodeUs == 0 || keepAllowed(true, true, static_cast<uint32_t>(ringMs())));
    if (wasAbove && touchOnList && keeps && wholeGesture && !allowed) ++givenBack;
    run(passUs / 2);
    readFinger(nowMs);
    const bool due = clock.due(nowMs);
    scroll.update(nowMs);
    Pass p;
    p.at = at();
    p.drawn = list.drawn;
    p.phase = scroll.phase();
    p.dragged = dragged;
    p.touch = touchOnList ? Touch::List : Touch::None;
    p.frameDue = due;
    p.hwScroll = list.map.valid();
    p.scan = p.hwScroll;
    p.mapOffset = list.map.offset();
    p.maxStep = kMaxStep;
    const Choice c = choose(p);
    // ListView::update(): the finger's hold on the boost, and what is drawn
    // below the decoder whoever holds it.
    const bool finger = fingerHolds(p.scan, p.touch, allowed && wholeGesture);
    if (longDraw(c.frame) || (!finger && c.frame == Frame::None)) {
      if (raised) lower();
    } else if (finger) {
      raised = true;
      kept = kKeptNow;
    }
    bool frame = false;
    if (c.frame == Frame::OnScan) {
      frame = scanFrame(c.rows);
    } else if (c.frame == Frame::Whole) {
      rowsInFrames += list.jump(c.off);
      frame = true;
    } else if (c.frame == Frame::None && finger) {
      restStill();
    }
    if (frame) clock.drawn(nowMs);
    if (wasAbove && !frame && !touchOnList) ++passesAbove;
    // Between frames: a row ahead while the list moves, a neighbour at rest.
    if (scroll.moving() || at() != list.drawn) {
      renderAhead(p.scan);
    } else if (!frame && list.renderNeighbours()) {
      renderRow();
    }
    run(passUs - passUs / 2);
    // The pass ends (PanelScan::passEnded()), then the loop's delay (Ui::idleMs()).
    const PassEnd e = passEnd(kept, raised);
    if (e.lower) {
      lower();
    } else {
      kept = e.kept;
    }
    if (seenUs && !catchEndUs) catchEndUs = us;
    const uint32_t d = std::max<uint32_t>(1, std::min<uint32_t>(5, clock.msUntilDue(ms())));
    sleepTo(tickAfter(us, static_cast<int>(d)));
    if (!raised) work(0);
  }

  // A fling at `pxPerS` from where the list rests, to its rest; the counts
  // are the motion's.
  void fling(float pxPerS) {
    frames = late = cadence = gaps = rowsInFrames = rowsAhead = 0;
    gapMaxUs = lastFrameUs = firstFrameUs = lastFastUs = 0;
    lastHoldUs = lastShowUs = 0;
    aboveUs = 0;
    passesAbove = 0;
    dragCadence = dragGaps = 0;
    dragGapMaxUs = lastDragUs = 0;
    spaceWas = spaceFrom;
    spaceAtUs = us;
    spaceMax = 0;
    givenBack = 0;
    ringMinMs = 0;
    decPasses = 0;
    decPassMaxUs = 0;
    decLeftUs = 0;
    decWakeUs = us;
    list.dir = 0;
    list.betweenFrames = 0;
    if (behindPx != 0) scroll.jumpTo(scroll.offset() + behindPx);
    if (pxPerS != 0) scroll.fling(ms(), pxPerS);
    int guard = 0;
    int consecutive = 0;
    while ((scroll.moving() || at() != list.drawn || (fingerUpUs && us < fingerUpUs + 20000)) && ++guard < 20000) {
      const int before = passesAbove;
      pass();
      // Never two passes in a row above the decoder with no frame to show.
      consecutive = passesAbove > before ? consecutive + 1 : 0;
      TEST_ASSERT_TRUE(consecutive <= 1);
      list.check();
    }
    TEST_ASSERT_TRUE(guard < 20000);
    // At rest: the neighbours, for the next one; and the loop back below
    // the decoder.
    for (int i = 0; i < 8; ++i) pass();
    TEST_ASSERT_FALSE(raised);
    TEST_ASSERT_EQUAL_UINT8(kKeptNot, kept);
  }
  // A fling at `pxPerS`, caught `afterUs` into it by a finger that swipes
  // the other way at once (`swipePx` in `swipeUs`) and lifts: a quick scroll
  // one way and back. The counts are the whole motion's, to its rest.
  void run0() { fling(0.0f); }
  // (`dwellUs`: the finger rests that long on the list it stopped before it
  // swipes.)
  void turn(float pxPerS, int64_t afterUs, int swipePx, int64_t swipeUs, int64_t dwellUs = 0) {
    seenUs = catchEndUs = turnFrameUs = 0;
    fingerDownUs = us + afterUs;
    fingerDwellUs = dwellUs;
    fingerMoveUs = 0;
    fingerUpUs = fingerDownUs + dwellUs + swipeUs;
    fingerY = pxPerS > 0 ? 100 : 230;
    fingerPxPerS = (pxPerS > 0 ? 1.0f : -1.0f) * static_cast<float>(swipePx) * 1e6f / static_cast<float>(swipeUs);
    fling(pxPerS);
  }
  // A finger that lands on the list at rest, drags it `px` in `forUs` and
  // lifts (the list goes on by itself from there, to its rest).
  // (`dwellUs`, `restUs`: at rest that long where it landed, and where it
  // ends, before it lifts: the console's scripted drag is 30 and 150 ms.)
  void drag(int px, int64_t forUs, int64_t dwellUs = 0, int64_t restUs = 0) {
    seenUs = catchEndUs = turnFrameUs = 0;
    fingerDownUs = us + 20000;
    fingerDwellUs = dwellUs;
    fingerMoveUs = restUs ? forUs : 0;
    fingerUpUs = fingerDownUs + dwellUs + forUs + restUs;
    fingerY = px > 0 ? 220 : 90;  // (a finger moving up the glass moves the list down it)
    fingerPxPerS = -static_cast<float>(px) * 1e6f / static_cast<float>(forUs);
    run0();
  }
  // From the pass that read the landing to that pass's end; and from the
  // finger's move past the smear a catch allows (2 px) to the first move
  // drawn under it.
  int64_t landingToFrameUs() const { return turnFrameUs ? turnFrameUs - fingerDownUs : -1; }
  int64_t turnUs() const {
    const int64_t moved =
        fingerDownUs + fingerDwellUs + static_cast<int64_t>(TouchRecognizer::kGrabSlopPx * 1e6f / std::fabs(fingerPxPerS));
    return turnFrameUs ? turnFrameUs - moved : -1;
  }
  float fps() const {
    return frames > 1 ? (frames - 1) * 1e6f / static_cast<float>(lastFrameUs - firstFrameUs) : 0.0f;
  }
  // The loop's share of the fling's time above the decoder, in a hundred.
  int abovePct() const {
    return lastFrameUs > firstFrameUs ? static_cast<int>(aboveUs * 100 / (lastFrameUs - firstFrameUs)) : 0;
  }
};

// A fling under a decoder, at each of nine places its passes can fall
// against it: the sums.
struct Flings {
  int frames = 0, late = 0, cadence = 0, gaps = 0, rows = 0, rowsMin = 1000, rowsMax = 0, abovePct = 0;
  float fps = 0;
  int64_t gapMaxUs = 0, decPassMaxUs = 0;
  double roomMs = 0;
  static constexpr int kPlaces = 9;

  Flings(uint32_t decodeUs, bool keeps, uint32_t passUs = 1200, float behindPx = 0) {
    for (int place = 0; place < kPlaces; ++place) {
      Loop l;
      l.decodeUs = decodeUs;
      l.passUs = passUs;
      l.behindPx = behindPx;
      l.spaceFrom = place * 230.0;
      l.keeps = keeps;
      l.fling(2000.0f);
      TEST_ASSERT_TRUE(l.frames > 120);
      TEST_ASSERT_TRUE(l.rowsInFrames + l.rowsAhead >= 30);
      frames += l.frames;
      late += l.late;
      cadence += l.cadence;
      gaps += l.gaps;
      rows += l.rowsInFrames;
      rowsMin = std::min(rowsMin, l.rowsInFrames);
      rowsMax = std::max(rowsMax, l.rowsInFrames);
      fps += l.fps() / kPlaces;
      gapMaxUs = std::max(gapMaxUs, l.gapMaxUs);
      decPassMaxUs = std::max(decPassMaxUs, l.decPassMaxUs);
      roomMs = std::max(roomMs, l.spaceMax / 44.1);
      abovePct = std::max(abovePct, l.abovePct());
    }
  }
  int latePct() const { return late * 100 / frames; }
  int apartPct() const { return gaps * 100 / cadence; }
  void say(const char* what) const {
    char line[300];
    snprintf(line, sizeof(line),
             "%s: %.1f frames a second, %d of 100 late, %d of 100 apart (%.1f ms at most); rows in frames %d-%d a fling; "
             "the decoder's longest pass %.1f ms, the ring's room %.0f ms at most; the loop above it %d of 100",
             what, fps, latePct(), apartPct(), gapMaxUs / 1000.0, rowsMin, rowsMax, decPassMaxUs / 1000.0, roomMs, abovePct);
    TEST_MESSAGE(line);
  }
};

}  // namespace

// The loop's time away after a coasting list's hold, and the boost it keeps.
void test_between_two_holds() {
  // Back 3 ms before the next refresh's window opens: this frame shows at
  // 1.000000 s, a window for such a move opens 9.5 ms into a refresh.
  TEST_ASSERT_EQUAL_INT64(1000000 + 9500 - 3000, backAt(1000000, 9500));
  TEST_ASSERT_EQUAL_INT32(3000, kBackUs);
  // ... which is where plan() opens it: a move of 28 lines whose hold takes
  // 3.7 ms, the scan read 50 rows into the band (the window of the refresh
  // under way, still ahead).
  const ScanSync sync = core2();
  const ScanSync::Window w = sync.plan(72 + 2 + 50, 28, 3700);
  TEST_ASSERT_FALSE(w.late);
  TEST_ASSERT_TRUE(w.earliestUs > 0);
  TEST_ASSERT_EQUAL_INT32(w.earliestUs - (w.showsUs - kRefreshUs), sync.opensUs(28, 3700));
  // A shorter hold's window opens later (the address waits for the scan to
  // leave the band): the loop is back a little early for it, never late.
  TEST_ASSERT_TRUE(sync.opensUs(20, 2660) >= sync.opensUs(28, 3700));
  TEST_ASSERT_TRUE(sync.opensUs(1, 190) >= sync.opensUs(20, 2660));
  // Allowed only while a track plays, the governor has nothing to say and
  // the ring holds 1,050 ms of its 1.42 s or more (what two swipes back take
  // of it and some: the Core2's lowest in fourteen such gestures was 1,166).
  TEST_ASSERT_EQUAL_UINT32(1050, kKeepRingMs);
  TEST_ASSERT_TRUE(keepAllowed(true, true, 1416));
  TEST_ASSERT_TRUE(keepAllowed(true, true, 1166));
  TEST_ASSERT_TRUE(keepAllowed(true, true, 1050));
  TEST_ASSERT_FALSE(keepAllowed(true, true, 1049));   // the rule has taken what it may: the core back to the decoder
  TEST_ASSERT_FALSE(keepAllowed(true, false, 1416));  // nothing plays: the list as it was
  TEST_ASSERT_FALSE(keepAllowed(true, false, 0));
  TEST_ASSERT_FALSE(keepAllowed(false, true, 1416));  // the governor's fewer frames
  TEST_ASSERT_TRUE(kKeepRingMs > 900);                // (above the governor's first step: ScrollGovernor::Config)
  // A pass's end: the boost this pass's frame kept is the next pass's to run
  // under ...
  PassEnd e = passEnd(kKeptNow, true);
  TEST_ASSERT_EQUAL_UINT8(kKeptBefore, e.kept);
  TEST_ASSERT_FALSE(e.lower);
  // ... and that pass keeps it again with its own frame, or gives it back.
  e = passEnd(kKeptBefore, true);
  TEST_ASSERT_TRUE(e.lower);
  TEST_ASSERT_EQUAL_UINT8(kKeptNot, e.kept);
  // Nothing kept, nothing raised: nothing to do. A boost nobody kept (there
  // is none: a hold's is given back with the hold) would be given back too.
  e = passEnd(kKeptNot, false);
  TEST_ASSERT_FALSE(e.lower);
  TEST_ASSERT_EQUAL_UINT8(kKeptNot, e.kept);
  TEST_ASSERT_TRUE(passEnd(kKeptNot, true).lower);
  // (Kept with the loop not above the decoder, at 3 or over already: the
  // state is cleared all the same.)
  TEST_ASSERT_TRUE(passEnd(kKeptBefore, false).lower);
}

// With the core to itself: a fling at the cap has a frame at nearly every
// refresh, none of them a refresh and a half after the one before, and every
// row it brings on was rendered between two frames; with the rule or as
// before it. (The Core2, the same fling with nothing playing: 199-208 frames
// at 67-70 a second, none of 117-145 apart, 14-16 ms at the most, a row in a
// frame once in four flings.)
void test_a_fling_with_the_core_to_itself() {
  for (bool keeps : {false, true}) {
    Loop l;
    l.keeps = keeps;
    l.fling(2000.0f);
    char line[200];
    snprintf(line, sizeof(line),
             "nothing playing, %s: %d frames (%.1f a second), %d late; %d of %d apart (%.1f ms at most); rows: %d in frames, %d ahead",
             keeps ? "kept away" : "as before", l.frames, l.fps(), l.late, l.gaps, l.cadence, l.gapMaxUs / 1000.0,
             l.rowsInFrames, l.rowsAhead);
    TEST_MESSAGE(line);
    TEST_ASSERT_TRUE(l.frames >= 195);
    TEST_ASSERT_TRUE(l.fps() > 68.0f);
    TEST_ASSERT_TRUE(l.cadence > 120);
    TEST_ASSERT_EQUAL_INT(0, l.gaps);
    TEST_ASSERT_TRUE(l.gapMaxUs < kRefreshUs + kRefreshUs / 2);
    TEST_ASSERT_EQUAL_INT(0, l.rowsInFrames);
    TEST_ASSERT_TRUE(l.rowsAhead >= 30);
    // And back up the list.
    l.fling(-2000.0f);
    TEST_ASSERT_EQUAL_INT(0, l.rowsInFrames);
    TEST_ASSERT_EQUAL_INT(0, l.gaps);
    TEST_ASSERT_TRUE(l.fps() > 68.0f);
  }
}

// As it was before the rule, with an MP3's decoder above the loop: the loop
// is back below the decoder the moment a hold ends, and a pass of the
// decoder between there and the plan for the next frame (the loop's own
// pass, a millisecond of work) leaves that plan made after its window: the
// frame is drawn at once, late, or a refresh goes by without one. With the
// decoder's own share of the core (9.4 ms a pass) one frame in ten is late;
// with 14 ms a pass, which is what the Core2's own figures fit, one in three
// is and as many come a refresh and a half after the one before. (The
// Core2, an MP3 playing: 53-56 frames a second, 34-38 of a hundred late,
// 21-31 of a hundred apart, 26-43 ms at the most, 0 to 13 rows rendered in
// frames a fling.)
void test_a_fling_under_a_decoder_as_it_was() {
  const Flings own(9400, false);
  own.say("as before, the decoder's own 9.4 ms a pass");
  TEST_ASSERT_TRUE(own.fps > 64.0f && own.fps < 69.0f);
  TEST_ASSERT_TRUE(own.latePct() >= 6 && own.latePct() <= 20);
  const Flings fit(14000, false);
  fit.say("as before, 14 ms a pass (the Core2's figures)");
  TEST_ASSERT_TRUE(fit.fps > 50.0f && fit.fps < 60.0f);
  TEST_ASSERT_TRUE(fit.latePct() >= 28 && fit.latePct() <= 48);
  TEST_ASSERT_TRUE(fit.apartPct() >= 20 && fit.apartPct() <= 40);
  TEST_ASSERT_TRUE(fit.gapMaxUs > 2 * kRefreshUs);
  // What a pass keeps the core for is what it costs.
  const Flings mid(12000, false);
  TEST_ASSERT_TRUE(own.apartPct() < mid.apartPct());
  TEST_ASSERT_TRUE(mid.apartPct() < fit.apartPct());
  // The loop above the decoder for its holds alone.
  TEST_ASSERT_TRUE(fit.abovePct <= 10);
}

// With the rule: the frames keep the refresh's pace under the same decoders,
// none a refresh and a half after the one before, every row rendered ahead.
// What it costs the decoder: the loop above it a quarter of a fling's time
// at the most (its holds were 7 in a hundred already), a pass of its own
// stretched by the loop's turns, and the ring some 20 to 40 ms less full at
// its worst moment (of 1.4 s; the scroll governor's first step is at 900 ms).
void test_a_fling_under_a_decoder_keeps_its_pace() {
  for (uint32_t decodeUs : {9400u, 12000u, 14000u}) {
    const Flings before(decodeUs, false);
    const Flings f(decodeUs, true);
    f.say(decodeUs == 9400 ? "kept away, the decoder's own 9.4 ms a pass" : decodeUs == 12000 ? "kept away, 12 ms a pass" : "kept away, 14 ms a pass");
    TEST_ASSERT_TRUE(f.fps > 67.5f);
    TEST_ASSERT_TRUE(f.latePct() <= 5);
    TEST_ASSERT_EQUAL_INT(0, f.apartPct());
    TEST_ASSERT_TRUE(f.gapMaxUs < kRefreshUs + kRefreshUs / 2);
    TEST_ASSERT_EQUAL_INT(0, f.rowsMax);
    TEST_ASSERT_TRUE(f.abovePct <= 27);
    // The decoder keeps up: the ring never has more room than two passes
    // and a half beyond what it had before.
    TEST_ASSERT_TRUE(f.roomMs < before.roomMs + 45.0);
    TEST_ASSERT_TRUE(f.roomMs < 120.0);
  }
  // What the rule takes from the decoder at a fling's start: the list 130 px
  // behind a fast finger catches up in steps of two rows (11 ms on the bus
  // and rows to render, a frame), which leave no time to be away, and the
  // loop is above the decoder for all of it. The decoder's pass under way
  // is held off for some 60 ms and the ring is 40 ms less full at the worst
  // than in a fling begun in step. (The Core2: 57-83 ms, and 41-145 ms less
  // full than without the rule. That is what kKeepRingMs is for.)
  {
    const Flings instep(14000, true);
    const Flings behind(14000, true, 1200, 130.0f);
    behind.say("kept away, 14 ms a pass, the list 130 px behind at the start");
    TEST_ASSERT_TRUE(behind.fps > 67.0f);
    TEST_ASSERT_EQUAL_INT(0, behind.apartPct());
    TEST_ASSERT_TRUE(behind.decPassMaxUs > instep.decPassMaxUs + 20000);
    TEST_ASSERT_TRUE(behind.decPassMaxUs < 90000);
    TEST_ASSERT_TRUE(behind.roomMs > instep.roomMs + 20.0);
    TEST_ASSERT_TRUE(behind.roomMs < 1420.0 - kKeepRingMs);  // (the rule stays allowed through it)
    // As it was, such a start costs the list instead: its first frames late.
    const Flings was(14000, false, 1200, 130.0f);
    was.say("as before, 14 ms a pass, the list 130 px behind at the start");
    TEST_ASSERT_TRUE(was.decPassMaxUs < 25000);
    TEST_ASSERT_TRUE(was.fps < 60.0f);
  }
  // A loop whose passes cost more (2 ms): the 3 ms it comes back early
  // still cover them.
  const Flings heavy(14000, true, 2000);
  heavy.say("kept away, 14 ms a pass, the loop's pass 2 ms");
  TEST_ASSERT_TRUE(heavy.fps > 67.0f);
  TEST_ASSERT_EQUAL_INT(0, heavy.apartPct());
  TEST_ASSERT_TRUE(heavy.latePct() <= 6);
}

// The whole of a finger's gesture: who holds the boost, what is drawn below
// the decoder all the same, and when the loop keeps away after a frame.
void test_the_whole_of_a_gesture() {
  // A finger on the list's rows holds it, a frame in the pass or none: where
  // the list's moves follow the scan and the rule is allowed.
  TEST_ASSERT_TRUE(fingerHolds(true, Touch::List, true));
  TEST_ASSERT_FALSE(fingerHolds(true, Touch::None, true));
  TEST_ASSERT_FALSE(fingerHolds(true, Touch::Rail, true));   // (its frames are bands)
  TEST_ASSERT_FALSE(fingerHolds(false, Touch::List, true));  // (off the scan: the list as it was)
  TEST_ASSERT_FALSE(fingerHolds(true, Touch::List, false));  // (nothing plays, or the ring is not full enough)
  // Below the decoder whoever holds the boost: everything but a move on the
  // scan and a pass that draws nothing.
  TEST_ASSERT_FALSE(longDraw(Frame::OnScan));
  TEST_ASSERT_FALSE(longDraw(Frame::None));
  for (Frame f : {Frame::BandRow, Frame::Rail, Frame::Band, Frame::Whole, Frame::Stage}) TEST_ASSERT_TRUE(longDraw(f));
  // Away after a frame: a list that moves by itself, a list a finger drags;
  // not one a finger has caught and not yet moved.
  TEST_ASSERT_TRUE(awayAfter(true, false, false));
  TEST_ASSERT_TRUE(awayAfter(false, true, false));
  TEST_ASSERT_FALSE(awayAfter(false, true, true));
  TEST_ASSERT_FALSE(awayAfter(false, false, false));
}

namespace {

// A fling caught 0.3 s in by a finger that swipes the other way at once and
// lifts (130 px in `swipeMs`), at 45 places its landing can fall against the
// refresh, the tick and the decoder: from the landing to the first move
// drawn under the finger, and the two flings' frames.
struct Turns {
  std::vector<int64_t> toFrame;  // sorted
  int frames = 0, late = 0, cadence = 0, gaps = 0;
  int64_t decPassMaxUs = 0;
  double roomMs = 0;

  Turns(uint32_t decodeUs, bool keeps, bool whole, int swipeMs = 60) {
    for (int place = 0; place < 45; ++place) {
      Loop l;
      l.decodeUs = decodeUs;
      l.spaceFrom = (place % 9) * 230.0;
      l.keeps = keeps;
      l.wholeGesture = whole;
      l.turn(2000.0f, 300000 + place * 1100, 130, swipeMs * 1000);
      TEST_ASSERT_TRUE(l.landingToFrameUs() > 0);
      toFrame.push_back(l.landingToFrameUs());
      frames += l.frames;
      late += l.late;
      cadence += l.cadence;
      gaps += l.gaps;
      decPassMaxUs = std::max(decPassMaxUs, l.decPassMaxUs);
      roomMs = std::max(roomMs, l.spaceMax / 44.1);
    }
    std::sort(toFrame.begin(), toFrame.end());
  }
  int64_t median() const { return toFrame[toFrame.size() / 2]; }
  int64_t most() const { return toFrame.back(); }
  int apartPct() const { return gaps * 100 / cadence; }
  void say(const char* what) const {
    char line[260];
    snprintf(line, sizeof(line),
             "%s: from the landing to the first move under the finger %.1f ms (%.1f at the most); the flings %d of 100 apart; "
             "the decoder's longest pass %.1f ms, the ring's room %.0f ms",
             what, median() / 1000.0, most() / 1000.0, apartPct(), decPassMaxUs / 1000.0, roomMs);
    TEST_MESSAGE(line);
  }
};

// A finger that drags a resting list 300 px in 0.6 s and lifts, at 27 places.
struct Drags {
  int cadence = 0, gaps = 0;
  int64_t gapMaxUs = 0, decPassMaxUs = 0;
  double roomMs = 0;

  Drags(uint32_t decodeUs, bool keeps, bool whole) {
    for (int place = 0; place < 27; ++place) {
      Loop l;
      l.decodeUs = decodeUs;
      l.spaceFrom = (place % 9) * 230.0;
      l.keeps = keeps;
      l.wholeGesture = whole;
      l.us += place * 1300;
      l.drag(300, 600000);
      TEST_ASSERT_TRUE(l.dragCadence > 20);
      cadence += l.dragCadence;
      gaps += l.dragGaps;
      gapMaxUs = std::max(gapMaxUs, l.dragGapMaxUs);
      decPassMaxUs = std::max(decPassMaxUs, l.decPassMaxUs);
      roomMs = std::max(roomMs, l.spaceMax / 44.1);
    }
  }
  int apartPct() const { return gaps * 100 / cadence; }
  void say(const char* what) const {
    char line[220];
    snprintf(line, sizeof(line),
             "%s: a drag's frames %d of 100 a refresh and a half apart (%.1f ms at the most); the decoder's longest pass %.1f ms, "
             "the ring's room %.0f ms",
             what, apartPct(), gapMaxUs / 1000.0, decPassMaxUs / 1000.0, roomMs);
    TEST_MESSAGE(line);
  }
};

}  // namespace

// A quick scroll one way and back, with a decoder above the loop. As it was
// before any rule the first move under the finger comes some 15 ms after its
// landing, 31 at the most. Kept above the decoder only while the list moves
// by itself, the boost is given back at the catch and the decoder takes what
// it is owed there: the turn waits for it (the Core2: the pass the finger
// lands in 42 ms long, 104 at the most, for 2 or 3). Kept for the whole of
// the gesture, nothing is given back at the catch: the turn is as quick as
// it was, and both flings keep the refresh's pace.
void test_a_turn_under_a_decoder() {
  for (uint32_t decodeUs : {9400u, 14000u}) {
    const Turns was(decodeUs, false, false);
    const Turns coasting(decodeUs, true, false);
    const Turns whole(decodeUs, true, true);
    was.say(decodeUs == 9400 ? "as before, 9.4 ms a pass" : "as before, 14 ms a pass");
    coasting.say("kept while it moves by itself alone");
    whole.say("kept for the whole of the gesture");
    // The boost given back at the catch costs the turn ...
    TEST_ASSERT_TRUE(coasting.median() > was.median() + 2000);
    // ... and held through it does not: within 4 ms of what it was at the
    // middle, no longer at the worst.
    TEST_ASSERT_TRUE(whole.median() < was.median() + 4000);
    TEST_ASSERT_TRUE(whole.median() < coasting.median());
    TEST_ASSERT_TRUE(whole.most() <= was.most() + 1000);
    TEST_ASSERT_TRUE(whole.most() < 2 * kRefreshUs + 4000);
    // The flings either side of it keep their pace.
    TEST_ASSERT_EQUAL_INT(0, whole.apartPct());
    // And the decoder keeps up: its ring never has more room than five
    // frames of audio.
    TEST_ASSERT_TRUE(whole.roomMs < 130.0);
  }
  TEST_ASSERT_TRUE(Turns(14000, false, false).apartPct() >= 20);
  // A slower hand (the swipe 150 ms long): the same.
  const Turns was(14000, false, false, 150);
  const Turns whole(14000, true, true, 150);
  TEST_ASSERT_TRUE(whole.median() < was.median() + 4000);
  TEST_ASSERT_TRUE(whole.most() <= was.most() + 1000);
}

// A list dragged under a finger with a decoder above the loop. As it was,
// the pass that reads the finger and plans the frame runs when the decoder
// lets it: one frame in four or five comes a refresh and a half after the
// one before. With the finger holding the boost the loop is away after each
// frame and back a moment before the next, the finger read then: a frame a
// refresh. (With the rule kept by a coasting list alone a drag is as it
// was: the Core2's "a finger that drags a list is not a list moving by
// itself".)
void test_a_drag_under_a_decoder() {
  const Drags was(14000, false, false);
  const Drags coasting(14000, true, false);
  const Drags whole(14000, true, true);
  was.say("a drag as before, 14 ms a pass");
  whole.say("a drag with the finger holding the boost");
  TEST_ASSERT_TRUE(was.apartPct() >= 10);
  TEST_ASSERT_TRUE(coasting.apartPct() >= 10);
  TEST_ASSERT_TRUE(whole.apartPct() <= 2);
  TEST_ASSERT_TRUE(whole.gapMaxUs < 2 * kRefreshUs + 2000);
  TEST_ASSERT_TRUE(whole.roomMs < 130.0);
  // With nothing above the loop a drag is the same either way.
  const Drags idleWas(0, false, false);
  const Drags idleWhole(0, true, true);
  TEST_ASSERT_EQUAL_INT(0, idleWas.apartPct());
  TEST_ASSERT_EQUAL_INT(0, idleWhole.apartPct());
}

namespace {

// A finger at rest on the list with a decoder above the loop, at 27 places
// its landing can fall, for a loop whose pass costs `passUs`.
// `caught`: a fling caught 0.3 s in by a finger that rests 0.6 s on the list
// it stopped, then swipes back and lifts. Else the console's long drag, from
// rest: 30 ms where it landed, 120 px in 1.5 s, 150 ms where it ends.
struct Rests {
  int64_t decPassMaxUs = 0;
  double roomMs = 0, ringMinMs = 1e9;
  int givenBack = 0;
  int cadence = 0, gaps = 0;
  std::vector<int64_t> toFrame;  // a caught list: from the finger's first move after its rest to that move drawn (sorted)

  Rests(uint32_t decodeUs, bool still, uint32_t passUs, bool caught) {
    for (int place = 0; place < 27; ++place) {
      Loop l;
      l.decodeUs = decodeUs;
      l.passUs = passUs;
      l.spaceFrom = (place % 9) * 230.0;
      l.restsStill = still;
      l.us += place * 1300;
      if (caught) {
        l.turn(2000.0f, 300000 + place * 1100, 130, 60000, 600000);
        TEST_ASSERT_TRUE(l.turnUs() > 0);
        toFrame.push_back(l.turnUs());
      } else {
        l.drag(120, 1500000, 30000, 150000);
        TEST_ASSERT_TRUE(l.dragCadence > 60);
        cadence += l.dragCadence;
        gaps += l.dragGaps;
      }
      decPassMaxUs = std::max(decPassMaxUs, l.decPassMaxUs);
      roomMs = std::max(roomMs, l.spaceMax / 44.1);
      ringMinMs = std::min(ringMinMs, l.ringMinMs);
      givenBack += l.givenBack;
    }
    std::sort(toFrame.begin(), toFrame.end());
  }
  int64_t median() const { return toFrame[toFrame.size() / 2]; }
  int64_t most() const { return toFrame.back(); }
  void say(const char* what, uint32_t passUs) const {
    char line[300];
    if (toFrame.empty()) {
      snprintf(line, sizeof(line),
               "%s, a pass of %.1f ms: the decoder's longest pass %.1f ms, the ring %.0f ms at its lowest (its room %.0f ms), "
               "the boost given back %d times; the drag's frames %d of %d apart",
               what, passUs / 1000.0, decPassMaxUs / 1000.0, ringMinMs, roomMs, givenBack, gaps, cadence);
    } else {
      snprintf(line, sizeof(line),
               "%s, a pass of %.1f ms: the decoder's longest pass %.1f ms, the ring %.0f ms at its lowest (its room %.0f ms), "
               "the boost given back %d times; the swipe after the rest drawn %.1f ms after its first move (%.1f at the most)",
               what, passUs / 1000.0, decPassMaxUs / 1000.0, ringMinMs, roomMs, givenBack, median() / 1000.0, most() / 1000.0);
    }
    TEST_MESSAGE(line);
  }
};

}  // namespace

// A finger that rests on the list while it holds the boost. The loop's delay
// to its next pass is a tick, of which the decoder has what the pass left:
// with a pass that ends shortly before a tick (0.9, 1.8, 1.9 ms) a still
// finger leaves it a tenth of the core. (The Core2, the whole gesture as
// first built: a pass of the decoder 57 to 106 ms by the clock in a drag
// begun from rest, where it takes 30, the ring 1,277 to 1,346 ms at its
// lowest.) Resting 0.6 s on a list it caught, the finger brings the ring to
// its guard, the boost is given back there, and the swipe that follows may
// wait for the decoder as a catch did. With a still pass away 3 ms before it ends
// the decoder keeps up whatever a pass costs, the guard is never reached,
// and the swipe is drawn within a refresh of its first move.
void test_a_finger_that_rests() {
  TEST_ASSERT_EQUAL_INT32(3000, kStillUs);
  TEST_ASSERT_EQUAL_INT64(1000000 + 3000, stillUntil(1000000));
  // A move that waits for its window: back 3 ms before it opens, no later
  // than a still pass is, and not at all when it opens sooner.
  TEST_ASSERT_EQUAL_INT64(1005000 - 3000, comeBackAt(1000000, 1005000));
  TEST_ASSERT_EQUAL_INT64(1000000 + 3000, comeBackAt(1000000, 1012000));
  TEST_ASSERT_TRUE(comeBackAt(1000000, 1002000) < 1000000);
  // A list just caught is read every pass; one rested on, or one dragged, or
  // one not caught at all, is away.
  TEST_ASSERT_EQUAL_INT32(50000, kTurnUs);
  TEST_ASSERT_FALSE(stillAway(true, 0));
  TEST_ASSERT_FALSE(stillAway(true, 49999));
  TEST_ASSERT_TRUE(stillAway(true, 50000));
  TEST_ASSERT_TRUE(stillAway(true, -1));
  TEST_ASSERT_TRUE(stillAway(false, 0));
  TEST_ASSERT_TRUE(stillAway(false, -1));
  int64_t worstWas = 0;  // as first built: the swipe after a rest, at the worst
  for (uint32_t decodeUs : {9400u, 14000u}) {
    for (uint32_t passUs : {900u, 1200u, 1500u, 1800u, 1900u, 2400u}) {
      const bool say = passUs == 1200 || passUs == 1800;
      // The console's long drag, from rest.
      {
        const Rests was(decodeUs, false, passUs, false);
        const Rests now(decodeUs, true, passUs, false);
        if (say) {
          was.say(decodeUs == 9400 ? "a long drag, 9.4 ms a pass, as first built" : "a long drag, 14 ms a pass, as first built", passUs);
          now.say("  ... its still passes away 3 ms", passUs);
        }
        TEST_ASSERT_TRUE(now.decPassMaxUs < 40000);
        TEST_ASSERT_TRUE(now.ringMinMs > 1360.0);
        TEST_ASSERT_EQUAL_INT(0, now.givenBack);
        TEST_ASSERT_TRUE(now.gaps * 100 < now.cadence);  // (a frame a refresh, as it was)
        TEST_ASSERT_TRUE(now.decPassMaxUs <= was.decPassMaxUs);
        // As first built, a pass that ends shortly before a tick: the
        // Core2's 57 to 106 ms.
        if (passUs == 1800 || passUs == 1900) {
          TEST_ASSERT_TRUE(was.decPassMaxUs > 57000);
          TEST_ASSERT_TRUE(was.ringMinMs < 1280.0);
        }
      }
      // A fling caught, the finger at rest on it 0.6 s, then a swipe back.
      {
        const Rests was(decodeUs, false, passUs, true);
        const Rests now(decodeUs, true, passUs, true);
        if (say) {
          was.say(decodeUs == 9400 ? "caught and held, 9.4 ms a pass, as first built" : "caught and held, 14 ms a pass, as first built", passUs);
          now.say("  ... its still passes away 3 ms", passUs);
        }
        TEST_ASSERT_EQUAL_INT(0, now.givenBack);
        TEST_ASSERT_TRUE(now.ringMinMs > 1300.0);
        TEST_ASSERT_TRUE(now.decPassMaxUs < 70000);  // (the fling's start and the swipe: as a turn's)
        TEST_ASSERT_TRUE(now.most() < kRefreshUs);
        if (passUs == 1800 || passUs == 1900) {
          TEST_ASSERT_TRUE(was.givenBack > 0);
          TEST_ASSERT_TRUE(was.ringMinMs < kKeepRingMs);
          worstWas = std::max(worstWas, was.most());
        }
      }
    }
  }
  // (Where in the decoder's catching up the swipe falls is the place's: at
  // the worst it waits two refreshes and more.)
  TEST_ASSERT_TRUE(worstWas > 2 * kRefreshUs);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_the_figures);
  RUN_TEST(test_a_list_at_rest_and_a_first_frame);
  RUN_TEST(test_a_moving_list_steps_on_the_scan);
  RUN_TEST(test_off_the_scan_a_move_is_drawn_now);
  RUN_TEST(test_whole_rows_while_it_moves);
  RUN_TEST(test_a_jump_goes_straight_there);
  RUN_TEST(test_the_rail_leaves_while_the_list_moves);
  RUN_TEST(test_a_finger_on_the_rail);
  RUN_TEST(test_a_band_goes_on_a_row_a_pass);
  RUN_TEST(test_a_page_of_the_rail);
  RUN_TEST(test_a_letter_over_the_band);
  RUN_TEST(test_a_recounts_items_at_a_still_pass);
  RUN_TEST(test_one_frame_a_refresh);
  RUN_TEST(test_a_list_behind_isnt_kept_waiting);
  RUN_TEST(test_where_a_coasting_list_is_drawn);
  RUN_TEST(test_when_the_hold_begins);
  RUN_TEST(test_a_late_hold);
  RUN_TEST(test_what_a_line_costs);
  RUN_TEST(test_what_the_time_between_frames_is_for);
  RUN_TEST(test_a_caught_list_gets_its_row);
  RUN_TEST(test_a_list_at_rest);
  RUN_TEST(test_between_two_holds);
  RUN_TEST(test_a_fling_with_the_core_to_itself);
  RUN_TEST(test_a_fling_under_a_decoder_as_it_was);
  RUN_TEST(test_a_fling_under_a_decoder_keeps_its_pace);
  RUN_TEST(test_the_whole_of_a_gesture);
  RUN_TEST(test_a_turn_under_a_decoder);
  RUN_TEST(test_a_drag_under_a_decoder);
  RUN_TEST(test_a_finger_that_rests);
  return UNITY_END();
}
