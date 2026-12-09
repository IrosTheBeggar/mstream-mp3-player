// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// Host tests for the UI framework's portable pieces: the tab bar design's
// navigation (NavModel), the frame cap on deadlines (FrameClock), a list's
// items with its lead items and inline action bar, and the rules for rows
// that change under it (ListLayout, listlayout: its edge, where a shelf's
// rows land, what a recount leaves stale), the selection
// (BitSet), the text layer's fitting (TextFit), the tab bar's layout and
// redraws (TabBarModel) and the track length estimate (TrackProgress).
// Run: pio test -e native
#include <unity.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "BitSet.h"
#include "FrameClock.h"
#include "ListLayout.h"
#include "NavModel.h"
#include "SheetLayout.h"
#include "TabBarModel.h"
#include "TextFit.h"
#include "TextFold.h"
#include "TrackProgress.h"
#include "UiText.h"

void setUp() {}
void tearDown() {}

namespace {

using Tab = NavModel::Tab;
using PageRef = NavModel::PageRef;

PageRef page(uint8_t kind, uint32_t id = NavModel::kNone) {
  PageRef p;
  p.kind = kind;
  p.id = id;
  return p;
}

NavModel rootedModel() {
  NavModel m;
  for (int t = 0; t < NavModel::kTabs; ++t) m.setRoot(static_cast<Tab>(t), page(static_cast<uint8_t>(10 + t)));
  return m;
}

}  // namespace

// ---- NavModel ----

void test_nav_tabs_keep_their_stacks() {
  NavModel m = rootedModel();
  TEST_ASSERT_EQUAL_INT((int)Tab::NowPlaying, (int)m.tab());
  TEST_ASSERT_EQUAL_INT((int)NavModel::TabTap::Switched, (int)m.tapTab(Tab::Library));
  m.push(page(20, 7));   // an artist
  m.push(page(21, 42));  // an album
  m.top().scrollPx = 126;
  TEST_ASSERT_EQUAL_INT(3, m.depth());
  // Another tab and back: the Library is where it was, scroll and all.
  TEST_ASSERT_EQUAL_INT((int)NavModel::TabTap::Switched, (int)m.tapTab(Tab::Queue));
  TEST_ASSERT_EQUAL_UINT8(12, m.top().kind);
  TEST_ASSERT_EQUAL_INT((int)NavModel::TabTap::Switched, (int)m.tapTab(Tab::Library));
  TEST_ASSERT_EQUAL_INT(3, m.depth());
  TEST_ASSERT_EQUAL_UINT8(21, m.top().kind);
  TEST_ASSERT_EQUAL_UINT32(42, m.top().id);
  TEST_ASSERT_EQUAL_INT32(126, m.top().scrollPx);
  // The other tabs were never touched.
  TEST_ASSERT_EQUAL_INT(1, m.depth(Tab::Queue));
  TEST_ASSERT_EQUAL_UINT8(10, m.top(Tab::NowPlaying).kind);
}

void test_nav_tapping_the_active_tab_pops_to_its_root() {
  NavModel m = rootedModel();
  m.tapTab(Tab::Library);
  m.top().scrollPx = 84;  // the root's own place is kept
  m.push(page(20, 1));
  m.push(page(21, 2));
  TEST_ASSERT_EQUAL_INT((int)NavModel::TabTap::PoppedToRoot, (int)m.tapTab(Tab::Library));
  TEST_ASSERT_EQUAL_INT(1, m.depth());
  TEST_ASSERT_EQUAL_UINT8(11, m.top().kind);
  TEST_ASSERT_EQUAL_INT32(84, m.top().scrollPx);
  TEST_ASSERT_EQUAL_INT((int)NavModel::TabTap::AtRoot, (int)m.tapTab(Tab::Library));
  TEST_ASSERT_EQUAL_INT(1, m.depth());
}

void test_nav_back_pops_one_level_and_stops_at_the_root() {
  NavModel m = rootedModel();
  m.select(Tab::Library);
  m.push(page(20, 1));
  m.top().expanded = 3;
  m.push(page(21, 2));
  TEST_ASSERT_TRUE(m.back());
  TEST_ASSERT_EQUAL_UINT8(20, m.top().kind);
  TEST_ASSERT_EQUAL_INT32(3, m.top().expanded);  // the page's own state survives
  TEST_ASSERT_TRUE(m.back());
  TEST_ASSERT_FALSE(m.back());
  TEST_ASSERT_EQUAL_INT(1, m.depth());
  TEST_ASSERT_EQUAL_UINT8(11, m.top().kind);
}

// A page no tab but the shown one keeps (the playlist picker): every other
// tab whose top is of its kind loses it (the page under it its top again,
// its state as it was), a bit each said; the shown tab keeps its own, a
// tab with another kind on top keeps it, and no root is ever popped.
void test_nav_pop_tops_of() {
  constexpr uint8_t K = 40;
  NavModel m = rootedModel();
  m.select(Tab::Library);
  m.push(page(20, 1));
  m.top().scrollPx = 210;
  m.push(page(K));
  m.select(Tab::Queue);
  m.push(page(K));
  m.select(Tab::Dance);
  m.push(page(21, 2));  // another kind on top
  m.select(Tab::NowPlaying);
  m.push(page(K));
  const uint8_t libraryAndQueue =
      static_cast<uint8_t>(1u << static_cast<int>(Tab::Library) | 1u << static_cast<int>(Tab::Queue));
  TEST_ASSERT_EQUAL_UINT8(libraryAndQueue, m.popTopsOf(K));
  TEST_ASSERT_EQUAL_INT(2, m.depth(Tab::Library));
  TEST_ASSERT_EQUAL_UINT8(20, m.top(Tab::Library).kind);
  TEST_ASSERT_EQUAL_INT32(210, m.top(Tab::Library).scrollPx);
  TEST_ASSERT_EQUAL_INT(1, m.depth(Tab::Queue));
  TEST_ASSERT_EQUAL_UINT8(12, m.top(Tab::Queue).kind);
  TEST_ASSERT_EQUAL_INT(2, m.depth(Tab::Dance));
  TEST_ASSERT_EQUAL_UINT8(21, m.top(Tab::Dance).kind);
  // The shown tab, its stack untouched.
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Tab::NowPlaying), static_cast<int>(m.tab()));
  TEST_ASSERT_EQUAL_INT(2, m.depth());
  TEST_ASSERT_EQUAL_UINT8(K, m.top().kind);
  // Nothing more to pop.
  TEST_ASSERT_EQUAL_UINT8(0, m.popTopsOf(K));
  TEST_ASSERT_EQUAL_INT(2, m.depth(Tab::Library));
  // A root of that kind stays.
  m.setRoot(Tab::Output, page(K));
  TEST_ASSERT_EQUAL_UINT8(0, m.popTopsOf(K));
  TEST_ASSERT_EQUAL_INT(1, m.depth(Tab::Output));
  TEST_ASSERT_EQUAL_UINT8(K, m.top(Tab::Output).kind);
  // Kind 0 is no page's: nothing, even over a page left at kind 0.
  m.select(Tab::Queue);
  m.push(page(0));
  m.select(Tab::NowPlaying);
  TEST_ASSERT_EQUAL_UINT8(0, m.popTopsOf(0));
  TEST_ASSERT_EQUAL_INT(2, m.depth(Tab::Queue));
}

void test_nav_deep_pushes_drop_the_oldest_above_the_root() {
  NavModel m = rootedModel();
  m.select(Tab::Library);
  for (uint32_t i = 1; i <= NavModel::kMaxDepth + 3; ++i) m.push(page(30, i));
  TEST_ASSERT_EQUAL_INT(NavModel::kMaxDepth, m.depth());
  TEST_ASSERT_EQUAL_UINT8(11, m.at(Tab::Library, 0).kind);  // the root stays
  TEST_ASSERT_EQUAL_UINT32(NavModel::kMaxDepth + 3, m.top().id);
  // The pages under it are the newest ones, in order.
  for (int level = 1; level < NavModel::kMaxDepth; ++level) {
    TEST_ASSERT_EQUAL_UINT32(static_cast<uint32_t>(level + 4), m.at(Tab::Library, level).id);
  }
  // Back all the way: every level, then the root.
  int backs = 0;
  while (m.back()) ++backs;
  TEST_ASSERT_EQUAL_INT(NavModel::kMaxDepth - 1, backs);
}

void test_nav_replace_above_root() {
  NavModel m = rootedModel();
  m.select(Tab::NowPlaying);
  const PageRef jump[2] = {page(20, 5), page(21, 9)};
  m.replaceAboveRoot(Tab::Library, jump, 2);
  TEST_ASSERT_EQUAL_INT((int)Tab::NowPlaying, (int)m.tab());  // it doesn't switch by itself
  TEST_ASSERT_EQUAL_INT(3, m.depth(Tab::Library));
  TEST_ASSERT_EQUAL_UINT32(9, m.top(Tab::Library).id);
  m.select(Tab::Library);
  TEST_ASSERT_TRUE(m.back());
  TEST_ASSERT_EQUAL_UINT32(5, m.top().id);
  m.replaceAboveRoot(Tab::Library, jump, 0);
  TEST_ASSERT_EQUAL_INT(1, m.depth(Tab::Library));
  TEST_ASSERT_EQUAL_STRING("Output", NavModel::name(Tab::Output));
}

// ---- FrameClock ----

void test_frame_clock_keeps_deadlines() {
  FrameClock c(33);
  TEST_ASSERT_TRUE(c.due(1000));  // idle: at once
  c.drawn(1000);                  // the cadence starts here: 1033, 1066, ...
  TEST_ASSERT_FALSE(c.due(1032));
  TEST_ASSERT_EQUAL_UINT32(1, c.msUntilDue(1032));
  // A pass 4 ms late draws the frame; the next is still due at 1066, not 1070.
  TEST_ASSERT_TRUE(c.due(1037));
  c.drawn(1037);
  TEST_ASSERT_FALSE(c.due(1065));
  TEST_ASSERT_TRUE(c.due(1066));
  c.drawn(1066);
  // Over 30 frames with every pass 1-5 ms late, the frames stay 33 ms apart
  // on average: no drift.
  uint32_t now = 1066, frames = 0;
  for (int i = 0; i < 3000; ++i) {
    now += 1 + (i * 7) % 5;
    if (c.due(now)) {
      c.drawn(now);
      ++frames;
    }
    if (now >= 1066 + 990) break;
  }
  TEST_ASSERT_EQUAL_UINT32(30, frames);
}

void test_frame_clock_restarts_after_a_stall() {
  FrameClock c(33);
  c.drawn(0);
  // A 200 ms stall: one frame, then the cadence from there, no catch-up burst.
  TEST_ASSERT_TRUE(c.due(233));
  c.drawn(233);
  TEST_ASSERT_FALSE(c.due(240));
  TEST_ASSERT_FALSE(c.due(265));
  TEST_ASSERT_TRUE(c.due(266));
  // No cap: always due.
  FrameClock none(0);
  none.drawn(5);
  TEST_ASSERT_TRUE(none.due(5));
  TEST_ASSERT_EQUAL_UINT32(0, none.msUntilDue(5));
}

// A frame drawn before its deadline (one the clock didn't ask for) doesn't
// move the deadline: a hundred of them, 7 ms apart, and the next frame is
// still due where it was.
void test_frame_clock_isnt_pushed_by_early_frames() {
  FrameClock c(66);
  c.drawn(1000);  // the next: 1066
  for (uint32_t now = 1007; now < 1066; now += 7) {
    TEST_ASSERT_FALSE(c.due(now));
    c.drawn(now);
  }
  TEST_ASSERT_FALSE(c.due(1065));
  TEST_ASSERT_TRUE(c.due(1066));
  c.drawn(1066);
  TEST_ASSERT_EQUAL_UINT32(66, c.msUntilDue(1066));
  // (With no cap every frame is due: nothing to keep.)
  FrameClock none(0);
  none.drawn(5);
  none.drawn(6);
  TEST_ASSERT_TRUE(none.due(6));
}

// ---- ListLayout ----

void test_list_items_with_top_bar_and_inline_bar() {
  ListLayout l;
  l.set(10, true);
  TEST_ASSERT_EQUAL_UINT32(11, l.itemCount());
  TEST_ASSERT_EQUAL_INT((int)ListLayout::Kind::TopBar, (int)l.item(0).kind);
  TEST_ASSERT_EQUAL_INT32(0, l.item(1).row);
  TEST_ASSERT_EQUAL_UINT32(4, l.itemOfRow(3));
  l.setExpanded(3, 0, 168);
  TEST_ASSERT_EQUAL_UINT32(12, l.itemCount());
  TEST_ASSERT_EQUAL_INT((int)ListLayout::Kind::Row, (int)l.item(4).kind);
  TEST_ASSERT_EQUAL_INT32(3, l.item(4).row);
  TEST_ASSERT_EQUAL_INT((int)ListLayout::Kind::InlineBar, (int)l.item(5).kind);
  TEST_ASSERT_EQUAL_INT32(3, l.item(5).row);
  TEST_ASSERT_EQUAL_INT32(4, l.item(6).row);
  TEST_ASSERT_EQUAL_UINT32(6, l.itemOfRow(4));
  TEST_ASSERT_EQUAL_INT((int)ListLayout::Kind::None, (int)l.item(12).kind);
  // Hit test by content line.
  TEST_ASSERT_EQUAL_INT32(5, l.itemAt(5 * 42 + 41));
  TEST_ASSERT_EQUAL_INT32(-1, l.itemAt(12 * 42));
  TEST_ASSERT_EQUAL_INT32(-1, l.itemAt(-1));
  // Fewer rows: an expanded row past the end goes.
  l.set(3, true);
  TEST_ASSERT_EQUAL_INT32(-1, l.expanded());
  TEST_ASSERT_EQUAL_UINT32(4, l.itemCount());
}

void test_list_expand_keeps_the_row_and_shows_its_bar() {
  ListLayout l;
  l.set(100, false);
  // Row 12 at the top (offset 504): expanding it keeps it there, its bar is
  // on screen already.
  TEST_ASSERT_EQUAL_INT32(504, l.setExpanded(12, 504, 168));
  // Row 15 is the 4th row on screen (with row 12's bar above it: item 16 at
  // 672..714, the viewport 504..672 ends before it): expanding it closes
  // row 12's bar (everything below moves up 42), keeps row 15 in place,
  // then scrolls just enough for its own bar.
  const int32_t o = l.setExpanded(15, 504 + 42, 168);
  TEST_ASSERT_EQUAL_INT32(15, l.expanded());
  const int32_t rowTop = static_cast<int32_t>(l.itemOfRow(15)) * 42;
  const int32_t barBottom = rowTop + 2 * 42;
  TEST_ASSERT_TRUE(barBottom <= o + 168);
  TEST_ASSERT_TRUE(rowTop >= o);
  TEST_ASSERT_EQUAL_INT32(barBottom - 168, o);
  // Collapsing with the bar's row at the top: nothing on screen moves.
  const int32_t o2 = l.setExpanded(-1, rowTop, 168);
  TEST_ASSERT_EQUAL_INT32(rowTop, o2);
  // Collapsing with the bar above the viewport: the rows on screen stay put.
  l.setExpanded(2, 0, 168);
  const int32_t row20 = static_cast<int32_t>(l.itemOfRow(20)) * 42;
  const int32_t o3 = l.setExpanded(-1, row20, 168);
  TEST_ASSERT_EQUAL_INT32(static_cast<int32_t>(l.itemOfRow(20)) * 42, o3);
  TEST_ASSERT_EQUAL_INT32(row20 - 42, o3);
}

void test_list_expand_at_the_end_stays_in_the_list() {
  ListLayout l;
  l.set(6, false);  // 252 px: max offset 84
  const int32_t o = l.setExpanded(5, 84, 168);
  TEST_ASSERT_EQUAL_INT32(l.maxOffset(168), o);
  TEST_ASSERT_EQUAL_INT32(126, o);
  // A short list: no scrolling at all.
  ListLayout s;
  s.set(2, true);
  TEST_ASSERT_EQUAL_INT32(0, s.setExpanded(1, 0, 168));
  TEST_ASSERT_EQUAL_INT32(0, s.maxOffset(168));
  TEST_ASSERT_EQUAL_INT32(0, s.topOf(3, 168));
}

void test_list_reveal_and_top_of() {
  ListLayout l;
  l.set(50, false);
  TEST_ASSERT_EQUAL_INT32(42 * 10, l.reveal(10, 0, 168) + 168 - 42);  // just brought in at the bottom
  TEST_ASSERT_EQUAL_INT32(42 * 3, l.reveal(3, 42 * 20, 168));        // brought in at the top
  TEST_ASSERT_EQUAL_INT32(42 * 20, l.reveal(21, 42 * 20, 168));      // already visible: no move
  TEST_ASSERT_EQUAL_INT32(42 * 7, l.topOf(7, 168));
  TEST_ASSERT_EQUAL_INT32(l.maxOffset(168), l.topOf(49, 168));
}

// The lead items (LISTENING-STATS.md 7.2 item 1): a top row of the source's
// own (Most played's tray) ahead of the top bar, 0-2 items before row 0.
void test_list_lead_items_0_1_and_2() {
  using Kind = ListLayout::Kind;
  // None: rows from item 0.
  ListLayout l;
  l.set(5, false, false);
  TEST_ASSERT_EQUAL_UINT32(0, l.leads());
  TEST_ASSERT_FALSE(l.topRow());
  TEST_ASSERT_EQUAL_UINT32(5, l.itemCount());
  TEST_ASSERT_EQUAL_INT((int)Kind::Row, (int)l.item(0).kind);
  TEST_ASSERT_EQUAL_INT32(0, l.item(0).row);
  TEST_ASSERT_EQUAL_UINT32(3, l.itemOfRow(3));
  // One: the top row alone (a shelf at 0 rows: the tray, no top bar).
  l.set(0, false, true);
  TEST_ASSERT_EQUAL_UINT32(1, l.leads());
  TEST_ASSERT_EQUAL_UINT32(1, l.itemCount());
  TEST_ASSERT_EQUAL_INT((int)Kind::TopRow, (int)l.item(0).kind);
  TEST_ASSERT_EQUAL_INT32(-1, l.item(0).row);
  TEST_ASSERT_EQUAL_INT((int)Kind::None, (int)l.item(1).kind);
  TEST_ASSERT_EQUAL_INT32(0, l.maxOffset(168));
  l.set(3, false, true);
  TEST_ASSERT_EQUAL_UINT32(4, l.itemCount());
  TEST_ASSERT_EQUAL_INT((int)Kind::Row, (int)l.item(1).kind);
  TEST_ASSERT_EQUAL_INT32(0, l.item(1).row);
  TEST_ASSERT_EQUAL_UINT32(3, l.itemOfRow(2));
  // One: the top bar alone, as every list with a top bar has today.
  l.set(3, true, false);
  TEST_ASSERT_EQUAL_UINT32(1, l.leads());
  TEST_ASSERT_EQUAL_INT((int)Kind::TopBar, (int)l.item(0).kind);
  TEST_ASSERT_EQUAL_UINT32(1, l.itemOfRow(0));
  // Two: the top row, then the top bar, then the rows.
  l.set(10, true, true);
  TEST_ASSERT_EQUAL_UINT32(2, l.leads());
  TEST_ASSERT_EQUAL_UINT32(12, l.itemCount());
  TEST_ASSERT_EQUAL_INT32(12 * 42, l.contentPx());
  TEST_ASSERT_EQUAL_INT((int)Kind::TopRow, (int)l.item(0).kind);
  TEST_ASSERT_EQUAL_INT((int)Kind::TopBar, (int)l.item(1).kind);
  TEST_ASSERT_EQUAL_INT32(-1, l.item(1).row);
  TEST_ASSERT_EQUAL_INT((int)Kind::Row, (int)l.item(2).kind);
  TEST_ASSERT_EQUAL_INT32(0, l.item(2).row);
  TEST_ASSERT_EQUAL_INT32(9, l.item(11).row);
  TEST_ASSERT_EQUAL_INT((int)Kind::None, (int)l.item(12).kind);
  TEST_ASSERT_EQUAL_UINT32(2, l.itemOfRow(0));
  TEST_ASSERT_EQUAL_UINT32(11, l.itemOfRow(9));
  // ... with an expanded row: its bar right under it, the rows below one on.
  l.setExpanded(3, 0, 168);
  TEST_ASSERT_EQUAL_UINT32(13, l.itemCount());
  TEST_ASSERT_EQUAL_INT((int)Kind::Row, (int)l.item(5).kind);
  TEST_ASSERT_EQUAL_INT32(3, l.item(5).row);
  TEST_ASSERT_EQUAL_INT((int)Kind::InlineBar, (int)l.item(6).kind);
  TEST_ASSERT_EQUAL_INT32(3, l.item(6).row);
  TEST_ASSERT_EQUAL_INT32(4, l.item(7).row);
  TEST_ASSERT_EQUAL_UINT32(7, l.itemOfRow(4));
  TEST_ASSERT_EQUAL_INT32(6, l.itemAt(6 * 42 + 41));
  TEST_ASSERT_EQUAL_INT32(-1, l.itemAt(13 * 42));
  // Collapsing with the lead items at the top: nothing on screen moves.
  TEST_ASSERT_EQUAL_INT32(0, l.setExpanded(-1, 0, 168));
  // Expanding a row below the viewport: the row stays put, then the list
  // moves just enough for its bar (row 5 is item 7, its bar item 8).
  l.set(20, true, true);
  TEST_ASSERT_EQUAL_INT32(9 * 42 - 168, l.setExpanded(5, 0, 168));
  TEST_ASSERT_EQUAL_INT32(2 * 42, l.topOf(l.itemOfRow(0), 168));
  TEST_ASSERT_EQUAL_INT32(2 * 42, l.reveal(l.itemOfRow(0), 300, 168));
  // Fewer rows: an expanded row past the end goes; the lead items stay.
  l.set(2, true, true);
  TEST_ASSERT_EQUAL_INT32(-1, l.expanded());
  TEST_ASSERT_TRUE(l.topRow());
  TEST_ASSERT_EQUAL_UINT32(4, l.itemCount());
  // The two-argument set is today's: no top row.
  l.set(2, true);
  TEST_ASSERT_FALSE(l.topRow());
  TEST_ASSERT_EQUAL_UINT32(1, l.leads());
  TEST_ASSERT_EQUAL_UINT32(3, l.itemCount());
  TEST_ASSERT_EQUAL_INT((int)Kind::TopBar, (int)l.item(0).kind);
}

// Where a shelf's rows land (7.2, "An open bar across a new ask").
void test_list_arrival_keeps_the_place() {
  using listlayout::arrival;
  using listlayout::Place;
  constexpr int32_t kShowPlaying = -2;  // src/ui/Page.h: the caller's to resolve
  // 0 to N: the ref's scroll kept (Most played: the tray, the top bar, 20
  // rows, 924 px).
  Place p = arrival(420, -1, 20, 2, false, 168);
  TEST_ASSERT_EQUAL_INT32(420, p.offset);
  TEST_ASSERT_EQUAL_INT32(-1, p.expanded);
  // ... clamped when it is past the new end (7 items, 294 px: at most 126).
  p = arrival(420, -1, 5, 2, false, 168);
  TEST_ASSERT_EQUAL_INT32(126, p.offset);
  // ... to 0 when the rows fit (4 items, 168 px), or none came yet.
  TEST_ASSERT_EQUAL_INT32(0, arrival(420, -1, 2, 2, false, 168).offset);
  TEST_ASSERT_EQUAL_INT32(0, arrival(420, -1, 0, 1, false, 168).offset);
  // Within the visit the bar comes back, and the clamp counts it (8 items).
  p = arrival(126, 4, 5, 2, true, 168);
  TEST_ASSERT_EQUAL_INT32(4, p.expanded);
  TEST_ASSERT_EQUAL_INT32(126, p.offset);
  TEST_ASSERT_EQUAL_INT32(168, arrival(500, 4, 5, 2, true, 168).offset);
  // ... but only under a row that is there.
  p = arrival(0, 5, 5, 2, true, 168);
  TEST_ASSERT_EQUAL_INT32(-1, p.expanded);
  // Across a new ask it never comes back: the rows may have moved.
  p = arrival(126, 4, 5, 2, false, 168);
  TEST_ASSERT_EQUAL_INT32(-1, p.expanded);
  TEST_ASSERT_EQUAL_INT32(126, p.offset);
  // kShowPlaying, and -1 (the page's own default), come back as they went
  // in, for the caller (playingRow()).
  p = arrival(kShowPlaying, -1, 20, 2, false, 168);
  TEST_ASSERT_EQUAL_INT32(kShowPlaying, p.offset);
  p = arrival(-1, 3, 20, 1, true, 168);
  TEST_ASSERT_EQUAL_INT32(-1, p.offset);
  TEST_ASSERT_EQUAL_INT32(3, p.expanded);
}

// The list's right edge (ListView::setEdge()) and the rows' width beside it.
void test_list_edge_of() {
  using listlayout::Edge;
  using listlayout::edgeOf;
  using listlayout::widthOf;
  // 320 to 312: a shelf at 0 rows (the tray alone) whose 20 rows land.
  TEST_ASSERT_EQUAL_INT((int)Edge::None, (int)edgeOf(42, 168, false, 0));
  TEST_ASSERT_EQUAL_INT(320, widthOf(Edge::None));
  TEST_ASSERT_EQUAL_INT((int)Edge::Bar, (int)edgeOf(22 * 42, 168, false, 20));
  TEST_ASSERT_EQUAL_INT(312, widthOf(Edge::Bar));
  // 320 to 284: an A-Z list over 30 rows (Not played yet's albums).
  TEST_ASSERT_EQUAL_INT((int)Edge::None, (int)edgeOf(0, 168, true, 0));
  TEST_ASSERT_EQUAL_INT((int)Edge::Rail, (int)edgeOf(40 * 42, 168, true, 40));
  TEST_ASSERT_EQUAL_INT(284, widthOf(Edge::Rail));
  // The rail wants all three: A-Z, over 30 rows, longer than the viewport.
  TEST_ASSERT_EQUAL_INT((int)Edge::Bar, (int)edgeOf(30 * 42, 168, true, 30));
  TEST_ASSERT_EQUAL_INT((int)Edge::Bar, (int)edgeOf(40 * 42, 168, false, 40));
  TEST_ASSERT_EQUAL_INT((int)Edge::None, (int)edgeOf(168, 168, true, 40));
  TEST_ASSERT_EQUAL_INT((int)Edge::Bar, (int)edgeOf(169, 168, false, 0));
}

// What a recount leaves stale on screen (7.2 item 4): the items to push one
// a pass, top first, and what the caller draws itself.
void test_list_staging_order() {
  using listlayout::Edge;
  using listlayout::Staging;
  using listlayout::staging;
  ListLayout from, to;
  // Most played's rows land (0 to 20) with the tray on screen: the edge
  // changes (320 to 312), so the tray is drawn again (the caller's
  // refreshTopRow), then the top bar and the rows, top first.
  from.set(0, false, true);
  to.set(20, true, true);
  Staging s = staging(from, Edge::None, to, Edge::Bar, 0, 0, 168, 0, false);
  TEST_ASSERT_TRUE(s.edge);
  TEST_ASSERT_TRUE(s.rail);
  TEST_ASSERT_TRUE(s.lead);
  TEST_ASSERT_FALSE(s.moves);
  TEST_ASSERT_EQUAL_INT32(0, s.offset);
  TEST_ASSERT_EQUAL_UINT32(1, s.first);
  TEST_ASSERT_EQUAL_UINT32(4, s.end);
  // The same landing after a wake on a scrolled shelf (run 3b-3): drawn at
  // 0 while pending, its ref kept at 420 (arrival()). The stale set is the
  // one at the drawn 0, and the list has to go 420 px as well, five rows,
  // more than ListView::kMaxStep (84): the caller's to make, not a push's.
  s = staging(from, Edge::None, to, Edge::Bar, 0, 420, 168, 0, false);
  TEST_ASSERT_TRUE(s.moves);
  TEST_ASSERT_EQUAL_INT32(420, s.offset);
  TEST_ASSERT_TRUE(s.lead);
  TEST_ASSERT_TRUE(s.edge);
  TEST_ASSERT_EQUAL_UINT32(1, s.first);
  TEST_ASSERT_EQUAL_UINT32(4, s.end);
  // ... a target past the new end is clamped to it (22 items, 924 px: 756),
  s = staging(from, Edge::None, to, Edge::Bar, 0, 2000, 168, 0, false);
  TEST_ASSERT_TRUE(s.moves);
  TEST_ASSERT_EQUAL_INT32(756, s.offset);
  // ... one row's move is a move too,
  s = staging(from, Edge::None, to, Edge::Bar, 0, 42, 168, 0, false);
  TEST_ASSERT_TRUE(s.moves);
  TEST_ASSERT_EQUAL_INT32(42, s.offset);
  // ... and a target below 0 (a kShowPlaying the caller didn't resolve)
  // reads as 0: no move.
  s = staging(from, Edge::None, to, Edge::Bar, 0, -2, 168, 0, false);
  TEST_ASSERT_FALSE(s.moves);
  TEST_ASSERT_EQUAL_INT32(0, s.offset);
  // Off the top of the screen the tray is nobody's: positions 1-5 on screen
  // at 50 (lines 50-217), all stale with the edge.
  s = staging(from, Edge::None, to, Edge::Bar, 50, 50, 168, 0, false);
  TEST_ASSERT_FALSE(s.lead);
  TEST_ASSERT_FALSE(s.moves);
  TEST_ASSERT_EQUAL_UINT32(1, s.first);
  TEST_ASSERT_EQUAL_UINT32(6, s.end);
  // Two rows land (168 px: no edge), and the tray's 30-day cell now reads
  // "16 days" (RCNT capped, 7.6): the lead item changed, the caller redraws it.
  to.set(2, true, true);
  s = staging(from, Edge::None, to, Edge::None, 0, 0, 168, 0, true);
  TEST_ASSERT_FALSE(s.edge);
  TEST_ASSERT_FALSE(s.rail);
  TEST_ASSERT_TRUE(s.lead);
  TEST_ASSERT_EQUAL_UINT32(1, s.first);
  TEST_ASSERT_EQUAL_UINT32(4, s.end);
  // ... without the change, the tray stays as drawn.
  TEST_ASSERT_FALSE(staging(from, Edge::None, to, Edge::None, 0, 0, 168, 0, false).lead);
  // The lead item alone changed: nothing else to push.
  from.set(5, true, true);
  to.set(5, true, true);
  s = staging(from, Edge::Bar, to, Edge::Bar, 0, 0, 168, 5, true);
  TEST_ASSERT_TRUE(s.lead);
  TEST_ASSERT_FALSE(s.rail);
  TEST_ASSERT_EQUAL_UINT32(s.first, s.end);
  // A tray tap (every row new, the same count): the top bar stays, the rows
  // under it go one a pass.
  s = staging(from, Edge::Bar, to, Edge::Bar, 0, 0, 168, 0, false);
  TEST_ASSERT_FALSE(s.lead);
  TEST_ASSERT_EQUAL_UINT32(2, s.first);
  TEST_ASSERT_EQUAL_UINT32(4, s.end);
  // 6 to 7 rows (the hub's Try again row after row 6): the new row is below
  // the screen wherever the 6-row list stood, so nothing is pushed; the
  // scrollbar's thumb follows the longer list.
  from.set(6, false);
  to.set(7, false);
  for (int32_t off : {0, 42, 84}) {
    s = staging(from, Edge::Bar, to, Edge::Bar, off, off, 168, 6, false);
    TEST_ASSERT_FALSE(s.edge);
    TEST_ASSERT_TRUE(s.rail);
    TEST_ASSERT_FALSE(s.lead);
    TEST_ASSERT_FALSE(s.moves);
    TEST_ASSERT_EQUAL_UINT32(s.first, s.end);
  }
  // A short list gaining a row: that row alone.
  from.set(3, false);
  to.set(4, false);
  s = staging(from, Edge::None, to, Edge::None, 0, 0, 168, 3, false);
  TEST_ASSERT_FALSE(s.rail);
  TEST_ASSERT_EQUAL_UINT32(3, s.first);
  TEST_ASSERT_EQUAL_UINT32(4, s.end);
  // A tray tap to fewer rows, the list scrolled: past the new end, so the
  // list has to move as well; the edge goes (312 to 320).
  from.set(20, true, true);
  to.set(2, true, true);
  s = staging(from, Edge::Bar, to, Edge::None, 30, 30, 168, 0, false);
  TEST_ASSERT_TRUE(s.moves);
  TEST_ASSERT_EQUAL_INT32(0, s.offset);
  TEST_ASSERT_TRUE(s.edge);
  TEST_ASSERT_TRUE(s.lead);
  TEST_ASSERT_EQUAL_UINT32(1, s.first);
  TEST_ASSERT_EQUAL_UINT32(5, s.end);
  // Rows to none (a window with nothing): the top bar and the rows cleared;
  // the empty line under the tray is the caller's.
  from.set(2, true, true);
  to.set(0, false, true);
  s = staging(from, Edge::None, to, Edge::None, 0, 0, 168, 0, false);
  TEST_ASSERT_FALSE(s.lead);
  TEST_ASSERT_EQUAL_UINT32(1, s.first);
  TEST_ASSERT_EQUAL_UINT32(4, s.end);
  // None to none under the same lead items ("Counting plays…" to "Nothing
  // in this period."): no item; the caller draws its empty line again.
  from.set(0, false, true);
  s = staging(from, Edge::None, to, Edge::None, 0, 0, 168, 0, false);
  TEST_ASSERT_EQUAL_UINT32(s.first, s.end);
  // A blank ground past the end stays blank: only the new row.
  from.set(1, false);
  to.set(2, false);
  s = staging(from, Edge::None, to, Edge::None, 0, 0, 168, 1, false);
  TEST_ASSERT_EQUAL_UINT32(1, s.first);
  TEST_ASSERT_EQUAL_UINT32(2, s.end);
  // The old empty line goes wherever it stood (a shelf with no lead items:
  // the line at line 40), past the new items too.
  from.set(0, false);
  to.set(1, true);
  s = staging(from, Edge::None, to, Edge::None, 0, 0, 168, 0, false);
  TEST_ASSERT_FALSE(s.lead);
  TEST_ASSERT_EQUAL_UINT32(0, s.first);
  TEST_ASSERT_EQUAL_UINT32(4, s.end);
  // A bar folded across a recount: the items from its place down move up,
  // and its row loses the expanded look (ListView::renderItem: the selected
  // fill, no divider), though its kind and row stay.
  from.set(5, false);
  from.setExpanded(1, 0, 168);
  to.set(5, false);
  s = staging(from, Edge::Bar, to, Edge::Bar, 0, 0, 168, 5, false);
  TEST_ASSERT_TRUE(s.rail);
  TEST_ASSERT_EQUAL_UINT32(1, s.first);
  TEST_ASSERT_EQUAL_UINT32(4, s.end);
  // A bar opening over unchanged rows: its row takes the look, the bar comes
  // under it (a 1-row list: nothing else on screen changes).
  from.set(1, false);
  to.set(1, false);
  to.setExpanded(0, 0, 168);
  s = staging(from, Edge::None, to, Edge::None, 0, 0, 168, 1, false);
  TEST_ASSERT_FALSE(s.rail);
  TEST_ASSERT_EQUAL_UINT32(0, s.first);
  TEST_ASSERT_EQUAL_UINT32(2, s.end);
  // ... or further down a longer list, the rows above it left as drawn.
  from.set(6, false);
  to.set(6, false);
  to.setExpanded(2, 0, 168);
  s = staging(from, Edge::Bar, to, Edge::Bar, 0, 0, 168, 6, false);
  TEST_ASSERT_EQUAL_UINT32(2, s.first);
  TEST_ASSERT_EQUAL_UINT32(4, s.end);
}

// How ListView::recountStaged() draws a recount whose place moves (7.2
// item 4; S3b's rule): in place when it doesn't; one hardware-scroll move
// of at most ListView::kMaxStep (84 lines, one bus hold), then the stale
// items; further, the band in place at the new offset a row a pass (as a
// scrub's jump), never the whole band in one pass, nor a slide there.
void test_list_recount_way() {
  using listlayout::Edge;
  using listlayout::Way;
  using listlayout::staging;
  using listlayout::wayOf;
  constexpr int32_t kMaxStep = 84;
  ListLayout from, to;
  // Most played's rows land (0 to 20) where the shelf was drawn: in place.
  from.set(0, false, true);
  to.set(20, true, true);
  listlayout::Staging s = staging(from, Edge::None, to, Edge::Bar, 0, 0, 168, 0, false);
  TEST_ASSERT_EQUAL_INT((int)Way::InPlace, (int)wayOf(s, 0, kMaxStep));
  // Its ref kept a row or two down: one move first.
  s = staging(from, Edge::None, to, Edge::Bar, 0, 42, 168, 0, false);
  TEST_ASSERT_EQUAL_INT((int)Way::Move, (int)wayOf(s, 0, kMaxStep));
  s = staging(from, Edge::None, to, Edge::Bar, 0, 84, 168, 0, false);
  TEST_ASSERT_EQUAL_INT((int)Way::Move, (int)wayOf(s, 0, kMaxStep));
  // A wake on a shelf scrolled to 420 (run 3b-3), or a line past two rows:
  // the band, a row a pass, at the kept scroll.
  s = staging(from, Edge::None, to, Edge::Bar, 0, 420, 168, 0, false);
  TEST_ASSERT_EQUAL_INT((int)Way::Band, (int)wayOf(s, 0, kMaxStep));
  s = staging(from, Edge::None, to, Edge::Bar, 0, 85, 168, 0, false);
  TEST_ASSERT_EQUAL_INT((int)Way::Band, (int)wayOf(s, 0, kMaxStep));
  // Up the list the same: a tray tap to 2 rows (4 items, 168 px: offset 0)
  // from 60 is a move, from 300 the band.
  from.set(20, true, true);
  to.set(2, true, true);
  s = staging(from, Edge::Bar, to, Edge::None, 60, 60, 168, 0, false);
  TEST_ASSERT_TRUE(s.moves);
  TEST_ASSERT_EQUAL_INT((int)Way::Move, (int)wayOf(s, 60, kMaxStep));
  s = staging(from, Edge::Bar, to, Edge::None, 300, 300, 168, 0, false);
  TEST_ASSERT_EQUAL_INT((int)Way::Band, (int)wayOf(s, 300, kMaxStep));
  // A drawn offset below 0 reads as 0, as staging() reads it: the place
  // doesn't move (staging()'s own clamp).
  s = staging(from, Edge::Bar, to, Edge::None, -5, -5, 168, 0, false);
  TEST_ASSERT_EQUAL_INT((int)Way::InPlace, (int)wayOf(s, -5, kMaxStep));
  // And wayOf()'s, with a place that moves: rows landing at 84 on a shelf
  // whose drawn offset is given as -5 are one move of 84, where -5 taken as
  // it is would be 89 lines, past kMaxStep: the band.
  from.set(0, false, true);
  to.set(20, true, true);
  s = staging(from, Edge::None, to, Edge::Bar, -5, 84, 168, 0, false);
  TEST_ASSERT_TRUE(s.moves);
  TEST_ASSERT_EQUAL_INT(84, s.offset);
  TEST_ASSERT_EQUAL_INT((int)Way::Move, (int)wayOf(s, -5, kMaxStep));
}

// What an empty list draws in its band (ListView::drawEmpty(), 7.2 item 5):
// with no rows under lead items that are rows, the line alone below them,
// at the lead count's 42 px each; with no items, the source's empty state.
void test_list_empty_line_under_the_lead_items() {
  using listlayout::Empty;
  using listlayout::EmptyLine;
  using listlayout::emptyLine;
  ListLayout l;
  // No items: the source's empty state, or its line in the strip from line
  // 40, the text at 24 (screen y 112 and 136, as before).
  l.set(0, false);
  EmptyLine e = emptyLine(l, false);
  TEST_ASSERT_EQUAL_INT((int)Empty::State, (int)e.kind);
  TEST_ASSERT_EQUAL_INT32(40, e.top);
  TEST_ASSERT_EQUAL_INT32(24, e.textY);
  // A top bar of buttons over no rows: neither, the bar alone (as before;
  // asked anyway, as ListView::redrawEmpty() can, the place is the same).
  l.set(0, true);
  e = emptyLine(l, false);
  TEST_ASSERT_EQUAL_INT((int)Empty::None, (int)e.kind);
  TEST_ASSERT_EQUAL_INT32(40, e.top);
  TEST_ASSERT_EQUAL_INT32(24, e.textY);
  // The top bar as a row (the Albums list's filters, nothing fits): the
  // line under it, the strip from its foot (y 114), the text at y 150, as
  // before.
  e = emptyLine(l, true);
  TEST_ASSERT_EQUAL_INT((int)Empty::Line, (int)e.kind);
  TEST_ASSERT_EQUAL_INT32(42, e.top);
  TEST_ASSERT_EQUAL_INT32(36, e.textY);
  // The top row alone (Most played's tray, "Counting plays…" or "Nothing
  // in this period." under it): the same place.
  l.set(0, false, true);
  e = emptyLine(l, false);
  TEST_ASSERT_EQUAL_INT((int)Empty::Line, (int)e.kind);
  TEST_ASSERT_EQUAL_INT32(42, e.top);
  TEST_ASSERT_EQUAL_INT32(36, e.textY);
  // Two lead items (the top row over a top bar, of buttons or a row): the
  // line under both, from y 156.
  l.set(0, true, true);
  for (bool barIsRow : {false, true}) {
    e = emptyLine(l, barIsRow);
    TEST_ASSERT_EQUAL_INT((int)Empty::Line, (int)e.kind);
    TEST_ASSERT_EQUAL_INT32(84, e.top);
    TEST_ASSERT_EQUAL_INT32(36, e.textY);
  }
  // Rows: none of it, whatever leads them.
  for (bool bar : {false, true}) {
    for (bool row : {false, true}) {
      l.set(3, bar, row);
      TEST_ASSERT_EQUAL_INT((int)Empty::None, (int)emptyLine(l, false).kind);
      TEST_ASSERT_EQUAL_INT((int)Empty::None, (int)emptyLine(l, true).kind);
    }
  }
}

void test_list_scrollbar_geometry() {
  // Track 160 px, thumb 30: 130 px of travel over the whole list.
  TEST_ASSERT_EQUAL_INT(0, ListLayout::thumbTop(0, 4200, 160, 30));
  TEST_ASSERT_EQUAL_INT(130, ListLayout::thumbTop(4200, 4200, 160, 30));
  TEST_ASSERT_EQUAL_INT(65, ListLayout::thumbTop(2100, 4200, 160, 30));
  TEST_ASSERT_EQUAL_INT(0, ListLayout::thumbTop(100, 0, 160, 30));
  // Down the list the thumb never goes back up, and it stays on its track.
  int last = -1;
  for (int32_t off = 0; off <= 4200; off += 42) {
    const int y = ListLayout::thumbTop(off, 4200, 160, 30);
    TEST_ASSERT_TRUE(y >= last && y >= 0 && y <= 130);
    last = y;
  }
  // (A list pulled past its ends reads as at them.)
  TEST_ASSERT_EQUAL_INT(0, ListLayout::thumbTop(-50, 4200, 160, 30));
  TEST_ASSERT_EQUAL_INT(130, ListLayout::thumbTop(4300, 4200, 160, 30));
}

// ---- BitSet ----

void test_bitset_select_count_list() {
  BitSet s;
  TEST_ASSERT_TRUE(s.resize(100));
  TEST_ASSERT_EQUAL_UINT32(0, s.count());
  s.set(3, true);
  s.set(64, true);
  s.set(99, true);
  s.set(99, true);  // again: no change
  s.set(100, true); // out of range: ignored
  TEST_ASSERT_EQUAL_UINT32(3, s.count());
  s.toggle(3);
  TEST_ASSERT_FALSE(s.get(3));
  TEST_ASSERT_EQUAL_UINT32(2, s.count());
  uint32_t out[8];
  TEST_ASSERT_EQUAL_UINT32(2, s.list(out, 8));
  TEST_ASSERT_EQUAL_UINT32(64, out[0]);
  TEST_ASSERT_EQUAL_UINT32(99, out[1]);
  s.setAll(true);
  TEST_ASSERT_EQUAL_UINT32(100, s.count());
  TEST_ASSERT_EQUAL_UINT32(8, s.list(out, 8));
  TEST_ASSERT_EQUAL_UINT32(7, out[7]);
  s.setAll(false);
  TEST_ASSERT_EQUAL_UINT32(0, s.count());
  TEST_ASSERT_TRUE(s.resize(10));  // a new size: clear
  TEST_ASSERT_EQUAL_UINT32(10, s.size());
  TEST_ASSERT_FALSE(s.get(9));
}

namespace {
void* noMemory(size_t) { return nullptr; }
void noFree(void*) {}
}  // namespace

void test_bitset_without_memory() {
  BitSet s(noMemory, noFree);
  TEST_ASSERT_FALSE(s.resize(10));
  TEST_ASSERT_EQUAL_UINT32(0, s.size());
  s.set(1, true);
  TEST_ASSERT_FALSE(s.get(1));
  TEST_ASSERT_EQUAL_UINT32(0, s.count());
}

// ---- TextFit ----

namespace {

// A fake font: 7 px a character (a code point), "…" 9 px; no glyphs for
// Ł (U+0141) or CJK.
int fakeWidth(void*, const char* s) {
  int w = 0;
  for (const char* p = s; *p;) {
    const auto c = static_cast<unsigned char>(*p);
    if (c == 0xE2 && static_cast<unsigned char>(p[1]) == 0x80 && static_cast<unsigned char>(p[2]) == 0xA6) {
      w += 9;
      p += 3;
      continue;
    }
    w += 7;
    ++p;
    while ((static_cast<unsigned char>(*p) & 0xC0) == 0x80) ++p;
  }
  return w;
}
bool fakeHas(void*, uint32_t cp) { return cp != 0x141 && cp < 0x3000; }
bool noEllipsis(void*, uint32_t cp) { return cp != 0x2026; }

textfit::Font fakeFont() {
  textfit::Font f;
  f.width = fakeWidth;
  f.has = fakeHas;
  return f;
}

}  // namespace

void test_textfit_keeps_what_fits() {
  const textfit::Font f = fakeFont();
  char out[64];
  const textfit::Result r = textfit::fit(f, "Pénélope", strlen("Pénélope"), out, sizeof(out), 100);
  TEST_ASSERT_EQUAL_STRING("Pénélope", out);  // the font has é: kept as it is
  TEST_ASSERT_FALSE(r.folded);
  TEST_ASSERT_FALSE(r.cut);
  // Only the first inLen bytes (titles aren't NUL-terminated).
  textfit::fit(f, "Good Life.mp3", 9, out, sizeof(out), 200);
  TEST_ASSERT_EQUAL_STRING("Good Life", out);
}

void test_textfit_folds_missing_glyphs() {
  const textfit::Font f = fakeFont();
  char out[64];
  const char* in = "Łódź 東";
  const textfit::Result r = textfit::fit(f, in, strlen(in), out, sizeof(out), 300);
  TEST_ASSERT_TRUE(r.folded);
  TEST_ASSERT_EQUAL_STRING("Lódź ?", out);  // Ł folded, ó and ź kept, CJK '?'
}

void test_textfit_ellipsises_to_the_width() {
  const textfit::Font f = fakeFont();
  char out[64];
  const char* in = "Harder, Better, Faster, Stronger";
  const textfit::Result r = textfit::fit(f, in, strlen(in), out, sizeof(out), 100);
  TEST_ASSERT_TRUE(r.cut);
  TEST_ASSERT_TRUE(fakeWidth(nullptr, out) <= 100);
  // 13 characters (91 px) + "…" (9 px) = 100: the longest that fits.
  TEST_ASSERT_EQUAL_STRING("Harder, Bette\xE2\x80\xA6", out);
  // A font without "…": three dots.
  textfit::Font g = f;
  g.has = noEllipsis;
  textfit::fit(g, in, strlen(in), out, sizeof(out), 100);
  TEST_ASSERT_EQUAL_STRING("Harder, Bet...", out);
  // Never cuts inside a character.
  const char* acc = "éééééééééé";
  textfit::fit(f, acc, strlen(acc), out, sizeof(out), 40);
  TEST_ASSERT_EQUAL_STRING("éééé\xE2\x80\xA6", out);
}

void test_textfit_short_buffer_still_ends_in_an_ellipsis() {
  const textfit::Font f = fakeFont();
  char out[12];
  const char* in = "A very long album name indeed";
  const textfit::Result r = textfit::fit(f, in, strlen(in), out, sizeof(out), 1000);
  TEST_ASSERT_TRUE(r.cut);
  TEST_ASSERT_TRUE(strlen(out) < sizeof(out));
  TEST_ASSERT_EQUAL_STRING("A very\xE2\x80\xA6", out);  // the space before it dropped
  // Malformed UTF-8 never runs past the input.
  const char bad[] = {'a', static_cast<char>(0xE2), static_cast<char>(0x80)};
  char o2[16];
  textfit::fit(f, bad, sizeof(bad), o2, sizeof(o2), 1000);
  TEST_ASSERT_EQUAL_STRING("a??", o2);
}

void test_textfit_wraps_two_lines() {
  const textfit::Font f = fakeFont();
  char lines[3][64];
  const char* in = "Harder, Better, Faster, Stronger";
  // 140 px = 20 characters a line.
  int n = textfit::wrap(f, in, strlen(in), 140, 2, &lines[0][0], sizeof(lines[0]));
  TEST_ASSERT_EQUAL_INT(2, n);
  TEST_ASSERT_EQUAL_STRING("Harder, Better,", lines[0]);
  TEST_ASSERT_EQUAL_STRING("Faster, Stronger", lines[1]);
  // One line only: the rest ellipsised.
  n = textfit::wrap(f, in, strlen(in), 140, 1, &lines[0][0], sizeof(lines[0]));
  TEST_ASSERT_EQUAL_INT(1, n);
  TEST_ASSERT_TRUE(fakeWidth(nullptr, lines[0]) <= 140);
  TEST_ASSERT_EQUAL_STRING("Harder, Better, Fa\xE2\x80\xA6", lines[0]);
  // Short: one line.
  n = textfit::wrap(f, "Air", 3, 140, 2, &lines[0][0], sizeof(lines[0]));
  TEST_ASSERT_EQUAL_INT(1, n);
  TEST_ASSERT_EQUAL_STRING("Air", lines[0]);
  // A word longer than a line is cut where it overflows.
  const char* longWord = "Supercalifragilisticexpialidocious";
  n = textfit::wrap(f, longWord, strlen(longWord), 70, 3, &lines[0][0], sizeof(lines[0]));
  TEST_ASSERT_EQUAL_INT(3, n);
  TEST_ASSERT_EQUAL_STRING("Supercalif", lines[0]);
  TEST_ASSERT_EQUAL_STRING("ragilistic", lines[1]);
  TEST_ASSERT_TRUE(fakeWidth(nullptr, lines[2]) <= 70);
  // Empty.
  TEST_ASSERT_EQUAL_INT(0, textfit::wrap(f, "", 0, 140, 2, &lines[0][0], sizeof(lines[0])));
}

namespace {

// A font with the glyph store behind it (ui/Fonts since docs/I18N.md's
// phase 2): ASCII 7 px, "…" 9, Han, kana and CJK punctuation 16 (the
// ideographic space too), Hangul 15, the kana's combining voicing marks 0.
// No glyph for Ł, the halfwidth katakana or the conjoining jamo (the store
// has neither), which measure 5 px, as M5GFX draws a missing glyph: a blank
// of the space's width.
int cjkAdvance(uint32_t cp) {
  if (cp == 0x2026) return 9;
  if (cp == 0x3099 || cp == 0x309A) return 0;
  if (cp >= 0xAC00 && cp <= 0xD7A3) return 15;
  return cp >= 0x2E80 ? 16 : 7;
}
bool cjkHas(void*, uint32_t cp) {
  return cp != 0x141 && !(cp >= 0xFF61 && cp <= 0xFF9F) && !(cp >= 0x1100 && cp <= 0x11FF);
}
int cjkWidth(void*, const char* s) {
  int w = 0;
  for (const char* p = s; *p;) {
    const uint32_t cp = textfold::decode(p);
    w += cjkHas(nullptr, cp) ? cjkAdvance(cp) : 5;
  }
  return w;
}
// The same with no spacing voicing marks (゛ ゜): a combining one stays.
bool cjkHasNoSpacingMarks(void* ctx, uint32_t cp) { return cp != 0x309B && cp != 0x309C && cjkHas(ctx, cp); }

textfit::Font cjkFont() {
  textfit::Font f;
  f.width = cjkWidth;
  f.has = cjkHas;
  return f;
}

std::vector<std::string> wrapped(const char* in, int maxW, int maxLines) {
  char lines[4][96];
  const int n = textfit::wrap(cjkFont(), in, strlen(in), maxW, maxLines, &lines[0][0], sizeof(lines[0]));
  std::vector<std::string> v;
  for (int i = 0; i < n; ++i) v.push_back(lines[i]);
  return v;
}

}  // namespace

// Chinese, Japanese and Korean names fitted (docs/I18N.md, phase 2): drawn
// as they are, cut with "…" at a character, never between a letter and the
// voicing mark on it; halfwidth katakana as the fullwidth.
void test_textfit_fits_cjk() {
  const textfit::Font f = cjkFont();
  char out[96];
  textfit::Result r = textfit::fit(f, "宇多田ヒカル", strlen("宇多田ヒカル"), out, sizeof(out), 200);
  TEST_ASSERT_EQUAL_STRING("宇多田ヒカル", out);
  TEST_ASSERT_FALSE(r.folded);
  TEST_ASSERT_FALSE(r.cut);
  // 6 x 16 + 9 = 105 > 100: five characters and the ellipsis.
  const char* longName = "東京事変の夜明けのスキャット";
  r = textfit::fit(f, longName, strlen(longName), out, sizeof(out), 100);
  TEST_ASSERT_TRUE(r.cut);
  TEST_ASSERT_EQUAL_STRING("東京事変の…", out);
  TEST_ASSERT_TRUE(cjkWidth(nullptr, out) <= 100);
  textfit::fit(f, "아이유 방탄소년단", strlen("아이유 방탄소년단"), out, sizeof(out), 100);
  TEST_ASSERT_EQUAL_STRING("아이유 방탄…", out);  // 45 + 7 + 30 + 9 = 91
  // A voicing mark the composer leaves (あ + U+3099: no such kana) is the
  // spacing ゛ when the font has it; else it stays, and a cut keeps the
  // letter with it (two code points, 16 px).
  const char* marked = "あ\xE3\x82\x99あ\xE3\x82\x99あ\xE3\x82\x99";
  r = textfit::fit(f, marked, strlen(marked), out, sizeof(out), 200);
  TEST_ASSERT_EQUAL_STRING("あ゛あ゛あ゛", out);
  TEST_ASSERT_TRUE(r.folded);
  textfit::fit(f, "ｱﾞ", strlen("ｱﾞ"), out, sizeof(out), 200);
  TEST_ASSERT_EQUAL_STRING("ア゛", out);
  textfit::Font noSpacing = f;
  noSpacing.has = cjkHasNoSpacingMarks;
  for (int w = 25; w <= 47; ++w) {
    textfit::fit(noSpacing, marked, strlen(marked), out, sizeof(out), w);
    const std::string s = out;
    TEST_ASSERT_TRUE(s.size() >= 3);
    TEST_ASSERT_TRUE_MESSAGE(s.compare(s.size() - 3, 3, "\xE2\x80\xA6") == 0, out);
    const std::string body = s.substr(0, s.size() - 3);
    TEST_ASSERT_TRUE_MESSAGE(body.size() % 6 == 0, out);  // whole あ + U+3099 pairs
  }
  // The mark is 0 px, so a cut by width always takes it: the cuts a buffer
  // makes are the ones that could part them. fit() into a buffer that ends
  // inside a pair, and wrap() into lines that do (the last line, and one
  // broken between pairs, 64 px).
  for (size_t size = 4; size <= 18; ++size) {
    char small[18];
    textfit::fit(noSpacing, marked, strlen(marked), small, size, 1000);
    const std::string s = small;
    TEST_ASSERT_TRUE(s.size() < size);
    TEST_ASSERT_TRUE_MESSAGE(s.size() >= 3 && s.compare(s.size() - 3, 3, "\xE2\x80\xA6") == 0, small);
    TEST_ASSERT_TRUE_MESSAGE((s.size() - 3) % 6 == 0, small);
  }
  const char* five = "あ\xE3\x82\x99あ\xE3\x82\x99あ\xE3\x82\x99あ\xE3\x82\x99あ\xE3\x82\x99";
  for (size_t lineSize = 4; lineSize <= 19; ++lineSize) {
    char lines[2][19];
    for (int maxLines = 1; maxLines <= 2; ++maxLines) {
      const int n = textfit::wrap(noSpacing, five, strlen(five), maxLines == 1 ? 1000 : 64, maxLines, &lines[0][0],
                                  lineSize);
      TEST_ASSERT_EQUAL_INT(maxLines, n);
      for (int i = 0; i < n; ++i) {
        const char* line = &lines[0][0] + static_cast<size_t>(i) * lineSize;
        std::string body = line;
        TEST_ASSERT_TRUE(body.size() < lineSize);
        if (body.size() >= 3 && body.compare(body.size() - 3, 3, "\xE2\x80\xA6") == 0) body.resize(body.size() - 3);
        TEST_ASSERT_TRUE_MESSAGE(body.size() % 6 == 0, line);
      }
    }
  }
  // Halfwidth katakana: the fullwidth (the composer's NFKC), the voicing composed.
  r = textfit::fit(f, "ｶﾞｸｼﾞﾁｮｳ", strlen("ｶﾞｸｼﾞﾁｮｳ"), out, sizeof(out), 200);
  TEST_ASSERT_EQUAL_STRING("ガクジチョウ", out);
  TEST_ASSERT_FALSE(r.folded);
  // A font with no store: '?' as before.
  textfit::fit(fakeFont(), "東京", strlen("東京"), out, sizeof(out), 200);
  TEST_ASSERT_EQUAL_STRING("??", out);
}

// wrap() breaks between Chinese and Japanese characters, by the kinsoku
// rules' commonest: never before a closing mark, a small kana, ー or 々,
// never after an opening mark; beside Latin too. Hangul breaks at spaces.
void test_textfit_wraps_cjk() {
  // 16 px a character: 80 px is five.
  std::vector<std::string> l = wrapped("東京事変の夜明け", 80, 2);
  TEST_ASSERT_EQUAL_INT(2, static_cast<int>(l.size()));
  TEST_ASSERT_EQUAL_STRING("東京事変の", l[0].c_str());
  TEST_ASSERT_EQUAL_STRING("夜明け", l[1].c_str());
  // Not before 。: the line ends a character sooner.
  l = wrapped("あいうえお。かきくけこ", 80, 3);
  TEST_ASSERT_EQUAL_INT(3, static_cast<int>(l.size()));
  TEST_ASSERT_EQUAL_STRING("あいうえ", l[0].c_str());
  TEST_ASSERT_EQUAL_STRING("お。かきく", l[1].c_str());
  TEST_ASSERT_EQUAL_STRING("けこ", l[2].c_str());
  // Not after 「.
  l = wrapped("あいうえ「おか」", 80, 2);
  TEST_ASSERT_EQUAL_STRING("あいうえ", l[0].c_str());
  TEST_ASSERT_EQUAL_STRING("「おか」", l[1].c_str());
  // The curly quotes Chinese uses (DejaVu's, 7 px here): not after “, not
  // before ”.
  l = wrapped("他说“周杰倫”好", 40, 3);
  TEST_ASSERT_EQUAL_INT(3, static_cast<int>(l.size()));
  TEST_ASSERT_EQUAL_STRING("他说", l[0].c_str());
  TEST_ASSERT_EQUAL_STRING("“周杰", l[1].c_str());
  TEST_ASSERT_EQUAL_STRING("倫”好", l[2].c_str());
  l = wrapped("他说“周杰倫”好", 88, 2);
  TEST_ASSERT_EQUAL_STRING("他说“周杰", l[0].c_str());
  TEST_ASSERT_EQUAL_STRING("倫”好", l[1].c_str());
  l = wrapped("他说‘周杰倫’好", 88, 2);
  TEST_ASSERT_EQUAL_STRING("他说‘周杰", l[0].c_str());
  TEST_ASSERT_EQUAL_STRING("倫’好", l[1].c_str());
  // Not before an ellipsis or 〜.
  l = wrapped("さよなら…また", 64, 2);
  TEST_ASSERT_EQUAL_STRING("さよな", l[0].c_str());
  TEST_ASSERT_EQUAL_STRING("ら…また", l[1].c_str());
  l = wrapped("あいうえ〜おか", 64, 2);
  TEST_ASSERT_EQUAL_STRING("あいう", l[0].c_str());
  TEST_ASSERT_EQUAL_STRING("え〜おか", l[1].c_str());
  // Not before ー or a small kana, nor 々.
  l = wrapped("きゃりーぱみゅぱみゅ", 48, 4);
  for (size_t i = 1; i < l.size(); ++i) {
    const char* p = l[i].c_str();
    const uint32_t first = textfold::decode(p);
    TEST_ASSERT_TRUE_MESSAGE(first != 0x30FC && textfold::kanaKey(first) == first, l[i].c_str());
  }
  TEST_ASSERT_EQUAL_STRING("きゃ", l[0].c_str());
  TEST_ASSERT_EQUAL_STRING("りーぱ", l[1].c_str());
  l = wrapped("山田人々時々", 48, 3);
  TEST_ASSERT_EQUAL_STRING("山田", l[0].c_str());
  TEST_ASSERT_EQUAL_STRING("人々", l[1].c_str());
  TEST_ASSERT_EQUAL_STRING("時々", l[2].c_str());
  // Beside Latin: a break between them, not inside the Latin word.
  l = wrapped("Tokyo東京Jihen事変", 70, 2);
  TEST_ASSERT_EQUAL_STRING("Tokyo東京", l[0].c_str());
  TEST_ASSERT_EQUAL_STRING("Jihen事変", l[1].c_str());
  l = wrapped("東京Jihen", 50, 2);
  TEST_ASSERT_EQUAL_STRING("東京", l[0].c_str());
  TEST_ASSERT_EQUAL_STRING("Jihen", l[1].c_str());
  // Hangul: at its spaces; inside a word only when the word alone is too wide.
  l = wrapped("아이유 방탄소년단", 90, 2);
  TEST_ASSERT_EQUAL_STRING("아이유", l[0].c_str());
  TEST_ASSERT_EQUAL_STRING("방탄소년단", l[1].c_str());
  l = wrapped("방탄소년단 아이유", 70, 2);
  TEST_ASSERT_EQUAL_STRING("방탄소년", l[0].c_str());
  TEST_ASSERT_EQUAL_STRING("단 아이유", l[1].c_str());
  // The ideographic space: a break, dropped at the line's end and start.
  l = wrapped("宇多田\xE3\x80\x80ヒカル", 64, 2);
  TEST_ASSERT_EQUAL_STRING("宇多田", l[0].c_str());
  TEST_ASSERT_EQUAL_STRING("ヒカル", l[1].c_str());
  // The last line ellipsised, as before.
  l = wrapped("東京事変の夜明けのスキャットの歌", 80, 2);
  TEST_ASSERT_EQUAL_STRING("東京事変の", l[0].c_str());
  TEST_ASSERT_EQUAL_STRING("夜明けの…", l[1].c_str());
  // Latin alone wraps as it always did.
  l = wrapped("Harder, Better, Faster, Stronger", 140, 2);
  TEST_ASSERT_EQUAL_STRING("Harder, Better,", l[0].c_str());
  TEST_ASSERT_EQUAL_STRING("Faster, Stronger", l[1].c_str());
}

// drawnWidth() measures a stored text as fit() draws it, so a page that
// measures a name to choose a font, a line or a cut gets what is drawn:
// halfwidth katakana as the fullwidth, NFD Hangul as its syllables, a
// missing glyph as its fold. Measured raw, each of those code points would
// be a 5 px blank.
void test_textfit_measures_what_draws() {
  const textfit::Font f = cjkFont();
  const char* nfdSeoul = "\xE1\x84\x89\xE1\x85\xA5\xE1\x84\x8B\xE1\x85\xAE\xE1\x86\xAF";  // 서울
  TEST_ASSERT_EQUAL_INT(64, textfit::drawnWidth(f, "ｶﾀｶﾅ"));  // カタカナ
  TEST_ASSERT_EQUAL_INT(20, cjkWidth(nullptr, "ｶﾀｶﾅ"));        // raw
  TEST_ASSERT_EQUAL_INT(textfit::drawnWidth(f, "ダブルファンタジー"), textfit::drawnWidth(f, "ﾀﾞﾌﾞﾙﾌｧﾝﾀｼﾞｰ"));
  TEST_ASSERT_EQUAL_INT(30, textfit::drawnWidth(f, nfdSeoul));
  TEST_ASSERT_EQUAL_INT(25, cjkWidth(nullptr, nfdSeoul));
  TEST_ASSERT_EQUAL_INT(28, textfit::drawnWidth(f, "Łódź"));  // Ł as L
  TEST_ASSERT_EQUAL_INT(0, textfit::drawnWidth(f, ""));
  TEST_ASSERT_EQUAL_INT(0, textfit::drawnWidth(f, nullptr));
  // Always the width of what prepare() makes, longer than a piece too.
  std::string longText;
  for (int i = 0; i < 40; ++i) longText += "ｶﾞ ";
  const char* texts[] = {"ｶﾀｶﾅ ﾊﾟﾗﾀﾞｲｽ", "ｱﾞ", "あ\xE3\x82\x99", "Tokyo 東京事変 · 서울", "Beyonce\xCC\x81",
                         "ＡＢＣ ½", "Don\xC2\x92t", "Ninja \xF0\x9F\xA5\xB7", nfdSeoul, longText.c_str()};
  for (const char* t : texts) {
    char prepared[256];
    textfit::prepare(f, t, strlen(t), prepared, sizeof(prepared));
    TEST_ASSERT_EQUAL_INT_MESSAGE(cjkWidth(nullptr, prepared), textfit::drawnWidth(f, t), t);
  }
  TEST_ASSERT_EQUAL_INT(40 * 23, textfit::drawnWidth(f, longText.c_str()));
  // A path is cut as it draws: the last folder kept, halfwidth or not.
  char cut[96];
  textfit::cutPathLeft(f, "/music/ｱﾆﾒ/ｻｳﾝﾄﾞﾄﾗｯｸ", 150, cut, sizeof(cut));
  TEST_ASSERT_EQUAL_STRING("…/ｻｳﾝﾄﾞﾄﾗｯｸ", cut);
  textfit::cutPathLeft(f, "/music/アニメ/サウンドトラック", 150, cut, sizeof(cut));
  TEST_ASSERT_EQUAL_STRING("…/サウンドトラック", cut);
  textfit::cutPathLeft(f, "/music/ｱﾆﾒ/ｻｳﾝﾄﾞﾄﾗｯｸ", 232, cut, sizeof(cut));  // fits: whole
  TEST_ASSERT_EQUAL_STRING("/music/ｱﾆﾒ/ｻｳﾝﾄﾞﾄﾗｯｸ", cut);
  const char* nfdPath =
      "/music/\xE1\x84\x8B\xE1\x85\xA1\xE1\x84\x8B\xE1\x85\xB5\xE1\x84\x8B\xE1\x85\xB2/"  // 아이유
      "\xE1\x84\x89\xE1\x85\xA5\xE1\x84\x8B\xE1\x85\xAE\xE1\x86\xAF\xE1\x84\x8B\xE1\x85\xB4"  // 서울의
      " \xE1\x84\x87\xE1\x85\xA1\xE1\x86\xB7";                                              // 밤
  TEST_ASSERT_EQUAL_INT(168, textfit::drawnWidth(f, nfdPath));
  textfit::cutPathLeft(f, nfdPath, 150, cut, sizeof(cut));
  TEST_ASSERT_EQUAL_STRING((std::string("\xE2\x80\xA6") + std::strchr(nfdPath + 1, '/')).c_str(), cut);
}

namespace {

// The store-like font's glyphs past U+2E80 (Han, kana, Hangul), as
// ui/Fonts::fromStore() asks for the store's. Counts the code points asked.
int asked = 0;
bool cjkGlyph(void*, uint32_t cp) {
  ++asked;
  return cp >= 0x2E80 && cjkHas(nullptr, cp);
}
bool askedFor(void* ctx, uint32_t cp) { return cp == *static_cast<uint32_t*>(ctx); }

}  // namespace

// drawnAny() asks about the text as fit() draws it (composed and folded),
// as Now Playing chooses its title's font: halfwidth katakana as the
// fullwidth, NFD jamo as their syllable, a fold as what it folds to; and
// stops at the first yes.
void test_textfit_asks_about_what_draws() {
  const textfit::Font f = cjkFont();
  TEST_ASSERT_TRUE(textfit::drawnAny(f, "Tokyo 東京", cjkGlyph, nullptr));
  TEST_ASSERT_TRUE(textfit::drawnAny(f, "ｶﾀｶﾅ", cjkGlyph, nullptr));  // the font has no halfwidth: カタカナ
  TEST_ASSERT_TRUE(textfit::drawnAny(f, "\xE1\x84\x89\xE1\x85\xA5", cjkGlyph, nullptr));  // NFD 서
  TEST_ASSERT_FALSE(textfit::drawnAny(f, "Łódź", cjkGlyph, nullptr));
  TEST_ASSERT_FALSE(textfit::drawnAny(f, "", cjkGlyph, nullptr));
  TEST_ASSERT_FALSE(textfit::drawnAny(f, nullptr, cjkGlyph, nullptr));
  TEST_ASSERT_FALSE(textfit::drawnAny(f, "abc", nullptr, nullptr));
  // The code points asked are the drawn ones: Ł as L, ｶﾞ as ガ (one), a
  // missing emoji as '?'.
  uint32_t want = 'L';
  TEST_ASSERT_TRUE(textfit::drawnAny(f, "Łódź", askedFor, &want));
  want = 0x0141;
  TEST_ASSERT_FALSE(textfit::drawnAny(f, "Łódź", askedFor, &want));
  want = 0x30AC;  // ガ
  TEST_ASSERT_TRUE(textfit::drawnAny(f, "ｶﾞ", askedFor, &want));
  want = 0xFF76;  // ｶ
  TEST_ASSERT_FALSE(textfit::drawnAny(f, "ｶﾞ", askedFor, &want));
  want = 0xC11C;  // 서
  TEST_ASSERT_TRUE(textfit::drawnAny(f, "\xE1\x84\x89\xE1\x85\xA5", askedFor, &want));
  want = 0x1100 + 9;  // its jamo
  TEST_ASSERT_FALSE(textfit::drawnAny(f, "\xE1\x84\x89\xE1\x85\xA5", askedFor, &want));
  want = 'A';
  TEST_ASSERT_TRUE(textfit::drawnAny(fakeFont(), "Ａ", askedFor, &want));  // fakeFont has no fullwidth: A
  // It stops at the first yes.
  asked = 0;
  TEST_ASSERT_TRUE(textfit::drawnAny(f, "東abcdef", cjkGlyph, nullptr));
  TEST_ASSERT_EQUAL_INT(1, asked);
  asked = 0;
  TEST_ASSERT_FALSE(textfit::drawnAny(f, "abcdef", cjkGlyph, nullptr));
  TEST_ASSERT_EQUAL_INT(6, asked);
}

// ---- TabBarModel ----

void test_tabbar_hit_areas_reach_the_right_edge() {
  TEST_ASSERT_EQUAL_INT(0, tabbar::tabAt(0, false));
  TEST_ASSERT_EQUAL_INT(0, tabbar::tabAt(53, false));
  TEST_ASSERT_EQUAL_INT(1, tabbar::tabAt(54, false));
  TEST_ASSERT_EQUAL_INT(3, tabbar::tabAt(215, false));
  TEST_ASSERT_EQUAL_INT(4, tabbar::tabAt(216, false));
  TEST_ASSERT_EQUAL_INT(4, tabbar::tabAt(319, false));
  // The panel stops at 319 and the correction puts that at ~281: a clamped
  // reading is the Output tab wherever it was corrected to.
  TEST_ASSERT_EQUAL_INT(4, tabbar::tabAt(190, true));
  TEST_ASSERT_EQUAL_INT(319, tabbar::cellX1(4));
  TEST_ASSERT_EQUAL_INT(161, tabbar::cellX1(2));
}

void test_tabbar_redraws_only_what_changed() {
  tabbar::State a;
  a.active = 1;
  a.play = tabbar::Play::Playing;
  tabbar::State b = a;
  TEST_ASSERT_EQUAL_UINT8(0, tabbar::dirty(a, b));
  b.active = 3;
  TEST_ASSERT_EQUAL_UINT8((1u << 1) | (1u << 3), tabbar::dirty(a, b));
  b = a;
  b.eqStep = 5;
  TEST_ASSERT_EQUAL_UINT8(1u << 0, tabbar::dirty(a, b));
  a.play = b.play = tabbar::Play::Paused;  // paused: the step doesn't move anything
  TEST_ASSERT_EQUAL_UINT8(0, tabbar::dirty(a, b));
  b = a;
  b.upNext = 12;
  TEST_ASSERT_EQUAL_UINT8(1u << 2, tabbar::dirty(a, b));
  b = a;
  b.volume = 65;  // the volume lives in the Output cell
  TEST_ASSERT_EQUAL_UINT8(1u << 4, tabbar::dirty(a, b));
  b = a;
  b.battery = 50;
  b.output = tabbar::Output::BtConnecting;
  TEST_ASSERT_EQUAL_UINT8(1u << 4, tabbar::dirty(a, b));
  // The sleep timer's moon is the Now Playing cell's; its minutes aren't
  // in the bar (no redraw as they pass), only running or fading.
  b = a;
  b.sleep = tabbar::Sleep::Running;
  TEST_ASSERT_EQUAL_UINT8(1u << 0, tabbar::dirty(a, b));
  a = b;
  b.sleep = tabbar::Sleep::Fading;
  TEST_ASSERT_EQUAL_UINT8(1u << 0, tabbar::dirty(a, b));
  // It fits in the cell, clear of the EQ bars (x -9..+9 from the centre).
  TEST_ASSERT_TRUE(tabbar::kTabW / 2 + tabbar::kMoonRight <= tabbar::kTabW);
  TEST_ASSERT_TRUE(tabbar::kMoonRight - tabbar::kMoonPx > 9);
  // A label that spills over its plate (tabbar::labelFit(): the Library's,
  // the Queue's) is drawn by its neighbours too: they redraw with it. On
  // its plate (every English label), the bits are as above.
  using F = tabbar::LabelFit;
  a = tabbar::State{};
  a.active = 1;
  a.label = F::Spill;
  b = a;
  b.active = 3;
  b.label = F::Plate;
  TEST_ASSERT_EQUAL_UINT8((1u << 0) | (1u << 1) | (1u << 2) | (1u << 3), tabbar::dirty(a, b));
  TEST_ASSERT_EQUAL_UINT8((1u << 0) | (1u << 1) | (1u << 2) | (1u << 3), tabbar::dirty(b, a));
  b = a;
  b.active = 2;  // the Queue's spills too
  TEST_ASSERT_EQUAL_UINT8((1u << 0) | (1u << 1) | (1u << 2) | (1u << 3), tabbar::dirty(a, b));
  b.active = 4;
  b.label = F::Plate;
  a.active = 2;
  TEST_ASSERT_EQUAL_UINT8((1u << 1) | (1u << 2) | (1u << 3) | (1u << 4), tabbar::dirty(a, b));
  // The label alone changing (another language): the active cell, and a
  // spill's neighbours.
  a = tabbar::State{};
  a.active = 1;
  b = a;
  b.label = F::Spill;
  TEST_ASSERT_EQUAL_UINT8((1u << 0) | (1u << 1) | (1u << 2), tabbar::dirty(a, b));
  b.label = F::None;  // the icon alone
  TEST_ASSERT_EQUAL_UINT8(1u << 1, tabbar::dirty(a, b));
  // A spill leaves the other changes as they were: the Now Playing cell's
  // EQ redraws it alone (its drawing has the label's end in it).
  a.label = F::Spill;
  a.play = tabbar::Play::Playing;
  b = a;
  b.eqStep = 9;
  TEST_ASSERT_EQUAL_UINT8(1u << 0, tabbar::dirty(a, b));
}

// The Output icon: amber only while something is on its way; resting
// (nothing looks for them, they come back by themselves) is the plain icon.
void test_tabbar_output_state() {
  using O = tabbar::Output;
  // outputFor(onBluetooth, connected, lost, asked, failed, looking)
  TEST_ASSERT_EQUAL(O::Speaker, tabbar::outputFor(false, false, false, false, false, true));
  TEST_ASSERT_EQUAL(O::BtConnecting, tabbar::outputFor(false, false, false, true, false, true));
  TEST_ASSERT_EQUAL(O::BtConnected, tabbar::outputFor(true, true, false, false, false, false));
  TEST_ASSERT_EQUAL(O::BtConnecting, tabbar::outputFor(true, false, false, false, false, true));
  TEST_ASSERT_EQUAL(O::BtIdle, tabbar::outputFor(true, false, false, false, false, false));
  TEST_ASSERT_EQUAL(O::BtLost, tabbar::outputFor(true, false, true, false, false, false));
  TEST_ASSERT_EQUAL(O::BtLost, tabbar::outputFor(true, false, false, false, true, true));
  // An ask on its way is amber even before the link starts paging.
  TEST_ASSERT_EQUAL(O::BtConnecting, tabbar::outputFor(true, false, false, true, false, false));
  tabbar::State a, b;
  a.output = O::BtConnecting;
  b = a;
  b.output = O::BtIdle;
  TEST_ASSERT_EQUAL_UINT8(1u << 4, tabbar::dirty(a, b));
}

// The glance's top row (TabBar::updateGlance()): the Output cell's drawing
// alone, as an inactive tab has it, drawn again only when that cell would
// be; never for the Now Playing cell's EQ steps (4 a second while playing),
// nor for the tab, the label, the badge, the moon or the hairline.
void test_the_glance_row_redraws_only_its_output_cell() {
  using O = tabbar::Output;
  TEST_ASSERT_EQUAL_UINT8(1u << 4, tabbar::kOutputCell);
  tabbar::State a;
  a.active = 4;  // the Output tab on top under the glance: its cell drawn inactive
  a.label = tabbar::LabelFit::Spill;
  a.play = tabbar::Play::Playing;
  a.volume = 60;
  a.battery = 80;
  const tabbar::State g = tabbar::glanceOf(a);
  TEST_ASSERT_EQUAL_UINT8(0, g.active);  // no plate, no label, no underline in drawCell(4)
  TEST_ASSERT_EQUAL(tabbar::LabelFit::Plate, g.label);
  TEST_ASSERT_EQUAL_UINT8(60, g.volume);  // the rest as it was
  TEST_ASSERT_EQUAL_UINT8(80, g.battery);
  TEST_ASSERT_EQUAL(tabbar::Play::Playing, g.play);
  TEST_ASSERT_FALSE(tabbar::glanceDirty(a, a));
  // What isn't in the Output cell: nothing to draw.
  tabbar::State b = a;
  b.eqStep = 9;
  TEST_ASSERT_TRUE(tabbar::dirty(a, b) != 0);  // (the bar's Now Playing cell would)
  TEST_ASSERT_FALSE(tabbar::glanceDirty(a, b));
  b = a;
  b.play = tabbar::Play::Paused;
  TEST_ASSERT_FALSE(tabbar::glanceDirty(a, b));
  b = a;
  b.progressPx = 17;
  b.progressKnown = true;
  TEST_ASSERT_FALSE(tabbar::glanceDirty(a, b));
  b = a;
  b.upNext = 12;
  b.badgeFlash = true;
  TEST_ASSERT_FALSE(tabbar::glanceDirty(a, b));
  b = a;
  b.sleep = tabbar::Sleep::Fading;
  TEST_ASSERT_FALSE(tabbar::glanceDirty(a, b));
  // Another tab, another label (a console tab change, a language): the
  // bar's cells would, the glance's row doesn't (dirty() is never asked
  // about an `active` of 4 against 1: both are 0 by then).
  b = a;
  b.active = 1;
  TEST_ASSERT_TRUE((tabbar::dirty(a, b) & tabbar::kOutputCell) != 0);
  TEST_ASSERT_FALSE(tabbar::glanceDirty(a, b));
  b.label = tabbar::LabelFit::None;
  TEST_ASSERT_FALSE(tabbar::glanceDirty(a, b));
  // What is in it: every output, the volume, the battery, charging, the
  // low blink.
  for (O o : {O::Speaker, O::BtConnected, O::BtConnecting, O::BtLost, O::BtIdle}) {
    b = a;
    b.output = o;
    TEST_ASSERT_EQUAL(o != a.output, tabbar::glanceDirty(a, b));
  }
  b = a;
  b.volume = 65;
  TEST_ASSERT_TRUE(tabbar::glanceDirty(a, b));
  b = a;
  b.battery = 79;
  TEST_ASSERT_TRUE(tabbar::glanceDirty(a, b));
  b = a;
  b.charging = true;
  TEST_ASSERT_TRUE(tabbar::glanceDirty(a, b));
  b = a;
  b.battery = 9;
  a.battery = 9;
  b.lowBlink = true;
  TEST_ASSERT_TRUE(tabbar::glanceDirty(a, b));
  // Drawn as glanceOf() has it, compared with a fresh state: the same.
  TEST_ASSERT_FALSE(tabbar::glanceDirty(tabbar::glanceOf(a), a));
}

void test_tabbar_eq_badge_progress() {
  uint8_t h[4], h2[4];
  tabbar::eqBars(7, true, h);
  tabbar::eqBars(7, true, h2);
  bool differs = false;
  for (int i = 0; i < 4; ++i) {
    TEST_ASSERT_TRUE(h[i] >= 1 && h[i] <= tabbar::kEqMaxH);
    TEST_ASSERT_EQUAL_UINT8(h[i], h2[i]);  // the same step, the same bars
  }
  for (uint8_t s = 0; s < 16; ++s) {
    tabbar::eqBars(s, true, h2);
    for (int i = 0; i < 4; ++i) differs |= h2[i] != h[i];
  }
  TEST_ASSERT_TRUE(differs);
  tabbar::eqBars(7, false, h);
  TEST_ASSERT_EQUAL_UINT8(h[0], h[3]);  // paused: flat
  char t[4];
  tabbar::badgeText(0, t);
  TEST_ASSERT_EQUAL_STRING("", t);
  tabbar::badgeText(12, t);
  TEST_ASSERT_EQUAL_STRING("12", t);
  tabbar::badgeText(1234, t);
  TEST_ASSERT_EQUAL_STRING("99+", t);
  TEST_ASSERT_EQUAL_UINT8(0, tabbar::progressPx(1000, 0));
  TEST_ASSERT_EQUAL_UINT8(16, tabbar::progressPx(30000, 60000));
  TEST_ASSERT_EQUAL_UINT8(tabbar::kProgressW, tabbar::progressPx(70000, 60000));
}

// ---- TrackProgress ----

void test_progress_estimate_from_the_file() {
  // A 128 kbit/s MP3 (16,000 B/s) of 200 s after a 300 KB ID3 tag with a
  // cover: 10 s in, the decoder has read 160,000 B past the tag.
  const uint32_t tag = 300000, size = tag + 200 * 16000;
  const uint64_t frames = 10ull * 44100;
  const uint32_t est = progress::estimateDurationMs(frames, 44100, tag, tag + 160000, size);
  TEST_ASSERT_UINT32_WITHIN(5, 200000, est);
  // Too early, nothing read, or nonsense: unknown.
  TEST_ASSERT_EQUAL_UINT32(0, progress::estimateDurationMs(1000, 44100, tag, tag + 400, size));
  TEST_ASSERT_EQUAL_UINT32(0, progress::estimateDurationMs(frames, 44100, tag, tag, size));
  TEST_ASSERT_EQUAL_UINT32(0, progress::estimateDurationMs(frames, 0, tag, tag + 160000, size));
  TEST_ASSERT_EQUAL_UINT32(0, progress::estimateDurationMs(frames, 44100, tag, size + 1, size));
  // At the end of the file: what was made.
  TEST_ASSERT_EQUAL_UINT32(10000, progress::estimateDurationMs(frames, 44100, 0, 1000, 1000));
}

// A Layer III frame header: MPEG-1, 128 kbit/s, 44.1 kHz, joint stereo.
static void putFrameHeader(uint8_t* p, bool mpeg1 = true, bool mono = false) {
  p[0] = 0xFF;
  p[1] = mpeg1 ? 0xFB : 0xF3;           // MPEG-1 or -2, Layer III, no CRC
  p[2] = 0x90;                          // 128 kbit/s (MPEG-1) / 80 (MPEG-2), 44.1 / 22.05 kHz, no padding
  p[3] = mono ? 0xC4 : 0x44;
}

static void putBe32(uint8_t* p, uint32_t v) {
  p[0] = static_cast<uint8_t>(v >> 24);
  p[1] = static_cast<uint8_t>(v >> 16);
  p[2] = static_cast<uint8_t>(v >> 8);
  p[3] = static_cast<uint8_t>(v);
}

void test_progress_mp3_header_length() {
  static uint8_t buf[2048];
  // A LAME VBR file: junk, then a Xing frame (frames flag) and the next frame.
  memset(buf, 0, sizeof(buf));
  buf[3] = 0xFF;  // a stray sync byte in the junk
  const int at = 20;
  putFrameHeader(buf + at);
  memcpy(buf + at + 4 + 32, "Xing", 4);
  putBe32(buf + at + 4 + 32 + 4, 0x0F);
  putBe32(buf + at + 4 + 32 + 8, 12000);  // frames
  putFrameHeader(buf + at + 417);         // 144 * 128000 / 44100 = 417
  // 12,000 x 1152 / 44100 = 313.469 s
  TEST_ASSERT_EQUAL_UINT32(313469, progress::mp3HeaderDurationMs(buf, sizeof(buf)));
  // "Info" (LAME's CBR tag) says it the same way.
  memcpy(buf + at + 4 + 32, "Info", 4);
  TEST_ASSERT_EQUAL_UINT32(313469, progress::mp3HeaderDurationMs(buf, sizeof(buf)));
  // No frame count in the flags: unknown.
  putBe32(buf + at + 4 + 32 + 4, 0x0E);
  TEST_ASSERT_EQUAL_UINT32(0, progress::mp3HeaderDurationMs(buf, sizeof(buf)));
  // A plain CBR frame: no header, 0 (the estimate is exact there).
  memset(buf + at + 4, 0, 60);
  TEST_ASSERT_EQUAL_UINT32(0, progress::mp3HeaderDurationMs(buf, sizeof(buf)));

  // VBRI (Fraunhofer), 32 bytes after the header whatever the mode.
  memset(buf, 0, sizeof(buf));
  putFrameHeader(buf);
  memcpy(buf + 36, "VBRI", 4);
  putBe32(buf + 36 + 14, 4410);
  putFrameHeader(buf + 417);
  TEST_ASSERT_EQUAL_UINT32(115200, progress::mp3HeaderDurationMs(buf, sizeof(buf)));  // 4410 x 1152 / 44.1

  // MPEG-2 mono: 576 samples a frame at 22,050 Hz, side info 9 bytes.
  memset(buf, 0, sizeof(buf));
  putFrameHeader(buf, false, true);
  memcpy(buf + 4 + 9, "Xing", 4);
  putBe32(buf + 4 + 9 + 4, 1);
  putBe32(buf + 4 + 9 + 8, 3828);
  TEST_ASSERT_EQUAL_UINT32(99996, progress::mp3HeaderDurationMs(buf, 64));  // 3828 x 576 / 22050, next frame past the end

  // Nothing but zeros, or too short.
  memset(buf, 0, sizeof(buf));
  TEST_ASSERT_EQUAL_UINT32(0, progress::mp3HeaderDurationMs(buf, sizeof(buf)));
  TEST_ASSERT_EQUAL_UINT32(0, progress::mp3HeaderDurationMs(buf, 3));
}

void test_progress_flac_streaminfo() {
  uint8_t b[42] = {'f', 'L', 'a', 'C', 0x80, 0, 0, 34};  // last block, STREAMINFO, 34 bytes
  // 44,100 Hz (0x0AC44), 2 channels, 16 bits, 10,000,000 samples (0x989680).
  b[18] = 0x0A;
  b[19] = 0xC4;
  b[20] = 0x42;  // rate's last 4 bits (4), channels-1 (1) and the top bit of bps-1 (0)
  b[21] = 0xF0;  // the rest of bps-1 (15), total's top 4 bits (0)
  putBe32(b + 22, 10000000);
  TEST_ASSERT_EQUAL_UINT32(226757, progress::flacDurationMs(b, sizeof(b)));  // 10e6 / 44100 s
  b[21] = 0xF1;  // 36-bit totals: + 2^32 samples
  TEST_ASSERT_EQUAL_UINT32(static_cast<uint32_t>((4294967296ull + 10000000ull) * 1000 / 44100),
                           progress::flacDurationMs(b, sizeof(b)));
  b[21] = 0xF0;
  putBe32(b + 22, 0);  // total unknown
  TEST_ASSERT_EQUAL_UINT32(0, progress::flacDurationMs(b, sizeof(b)));
  putBe32(b + 22, 10000000);
  b[0] = 'I';  // not a FLAC file
  TEST_ASSERT_EQUAL_UINT32(0, progress::flacDurationMs(b, sizeof(b)));
  b[0] = 'f';
  TEST_ASSERT_EQUAL_UINT32(0, progress::flacDurationMs(b, 20));
}

void test_progress_id3v2_size() {
  const uint8_t tag[10] = {'I', 'D', '3', 4, 0, 0, 0x00, 0x12, 0x2B, 0x05};  // syncsafe 0x12 0x2B 0x05
  TEST_ASSERT_EQUAL_UINT32(10 + ((0x12u << 14) | (0x2Bu << 7) | 0x05u), progress::id3v2Size(tag, 10));
  uint8_t footer[10];
  memcpy(footer, tag, 10);
  footer[5] = 0x10;
  TEST_ASSERT_EQUAL_UINT32(20 + ((0x12u << 14) | (0x2Bu << 7) | 0x05u), progress::id3v2Size(footer, 10));
  const uint8_t frame[10] = {0xFF, 0xFB, 0x90, 0x44, 0, 0, 0, 0, 0, 0};
  TEST_ASSERT_EQUAL_UINT32(0, progress::id3v2Size(frame, 10));
  uint8_t bad[10];
  memcpy(bad, tag, 10);
  bad[7] = 0x80;  // not syncsafe
  TEST_ASSERT_EQUAL_UINT32(0, progress::id3v2Size(bad, 10));
  TEST_ASSERT_EQUAL_UINT32(0, progress::id3v2Size(tag, 9));
}

// Every sheet row is at least 40 px, the touch minimum, however many rows
// (a 4th rises into the header row, never onto the tab bar, and keeps 4
// px off the touch strip: Now Playing's navigation menu with Add to
// playlist…, its playback menu with Auto DJ, the Library's long-press
// sheet with "Auto DJ from here", all from y 40); up to 3 stay in the
// list's band (the Library's long-press sheet: 3 rows from y 80). The
// panel sprite holds the tallest. A row's detail has what its label
// leaves (Sheet::render()).
void test_sheet_rows_are_never_under_40_px() {
  TEST_ASSERT_TRUE(sheet::kRowH >= 40);
  for (int n = 1; n <= sheet::kMaxRows; ++n) {
    TEST_ASSERT_TRUE(sheet::top(n) >= sheet::kContentY);
    TEST_ASSERT_EQUAL_INT(sheet::kScreenH - sheet::kMargin, sheet::top(n) + sheet::kTitleH + n * sheet::kRowH);
    TEST_ASSERT_TRUE(sheet::height(n) <= sheet::kPanelH);
    if (n <= 3) TEST_ASSERT_TRUE(sheet::top(n) >= 72);
  }
  TEST_ASSERT_EQUAL_INT(40, sheet::top(4));
  TEST_ASSERT_EQUAL_INT(80, sheet::top(3));
  // The detail's room: the screen less 16 px each side, the label and 16
  // between them.
  TEST_ASSERT_EQUAL_INT(sheet::kScreenW - 16 - (16 + 89 + 16), sheet::detailRoom(89));
  TEST_ASSERT_EQUAL_INT(183, sheet::detailRoom(89));
  TEST_ASSERT_EQUAL_INT(272, sheet::detailRoom(0));
  // The sleep and idle toasts' buttons: 36 px drawn, 40 or more to touch.
  TEST_ASSERT_TRUE(36 + uitext::kToastButtonSlop >= 40);
}

// The split row (the Library's long-press sheets' last, "+ Queue |
// + Playlist…"): its halves at x 160, the right one from 166 on a panel
// with no correction saved (filtergrid::skew(), as the house's other
// splits), and a clamped right-edge reading on it wherever it says it is;
// the right half answers n, one past the last row (kAnswers - 1 on a
// 4-row sheet), the left n - 1 as the whole row did. The other rows, and
// an unsplit sheet's last, answer their row wherever the touch is. Each
// half's label 8 px clear of its edges, the rule inside the row.
void test_sheet_split_row_answers() {
  TEST_ASSERT_EQUAL_INT(160, sheet::splitAt(false));
  TEST_ASSERT_EQUAL_INT(166, sheet::splitAt(true));
  TEST_ASSERT_EQUAL_INT(2, sheet::answer(2, 3, true, 159, false, false));
  TEST_ASSERT_EQUAL_INT(3, sheet::answer(2, 3, true, 160, false, false));
  TEST_ASSERT_EQUAL_INT(2, sheet::answer(2, 3, true, 165, false, true));
  TEST_ASSERT_EQUAL_INT(3, sheet::answer(2, 3, true, 166, false, true));
  TEST_ASSERT_EQUAL_INT(3, sheet::answer(2, 3, true, 120, true, false));  // a clamped reading
  TEST_ASSERT_EQUAL_INT(1, sheet::answer(1, 3, true, 300, false, false));
  TEST_ASSERT_EQUAL_INT(1, sheet::answer(1, 3, true, 300, true, true));
  TEST_ASSERT_EQUAL_INT(2, sheet::answer(2, 3, false, 300, false, false));
  TEST_ASSERT_EQUAL_INT(2, sheet::answer(2, 3, false, 300, true, false));
  TEST_ASSERT_EQUAL_INT(3, sheet::answer(3, 4, true, 100, false, false));
  TEST_ASSERT_EQUAL_INT(4, sheet::answer(3, 4, true, 200, false, false));
  TEST_ASSERT_EQUAL_INT(sheet::kAnswers - 1, sheet::answer(3, 4, true, 200, false, false));
  TEST_ASSERT_TRUE(sheet::kSplitLabelW + 16 <= sheet::kSplitX);
  TEST_ASSERT_TRUE(sheet::kSplitRuleY > 0 && sheet::kSplitRuleY + sheet::kSplitRuleH < sheet::kRowH);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_nav_tabs_keep_their_stacks);
  RUN_TEST(test_nav_tapping_the_active_tab_pops_to_its_root);
  RUN_TEST(test_nav_back_pops_one_level_and_stops_at_the_root);
  RUN_TEST(test_nav_pop_tops_of);
  RUN_TEST(test_nav_deep_pushes_drop_the_oldest_above_the_root);
  RUN_TEST(test_nav_replace_above_root);
  RUN_TEST(test_frame_clock_keeps_deadlines);
  RUN_TEST(test_frame_clock_restarts_after_a_stall);
  RUN_TEST(test_frame_clock_isnt_pushed_by_early_frames);
  RUN_TEST(test_list_items_with_top_bar_and_inline_bar);
  RUN_TEST(test_list_expand_keeps_the_row_and_shows_its_bar);
  RUN_TEST(test_list_expand_at_the_end_stays_in_the_list);
  RUN_TEST(test_list_reveal_and_top_of);
  RUN_TEST(test_list_lead_items_0_1_and_2);
  RUN_TEST(test_list_arrival_keeps_the_place);
  RUN_TEST(test_list_edge_of);
  RUN_TEST(test_list_staging_order);
  RUN_TEST(test_list_recount_way);
  RUN_TEST(test_list_empty_line_under_the_lead_items);
  RUN_TEST(test_list_scrollbar_geometry);
  RUN_TEST(test_bitset_select_count_list);
  RUN_TEST(test_bitset_without_memory);
  RUN_TEST(test_textfit_keeps_what_fits);
  RUN_TEST(test_textfit_folds_missing_glyphs);
  RUN_TEST(test_textfit_ellipsises_to_the_width);
  RUN_TEST(test_textfit_short_buffer_still_ends_in_an_ellipsis);
  RUN_TEST(test_textfit_wraps_two_lines);
  RUN_TEST(test_textfit_fits_cjk);
  RUN_TEST(test_textfit_wraps_cjk);
  RUN_TEST(test_textfit_measures_what_draws);
  RUN_TEST(test_textfit_asks_about_what_draws);
  RUN_TEST(test_tabbar_hit_areas_reach_the_right_edge);
  RUN_TEST(test_tabbar_redraws_only_what_changed);
  RUN_TEST(test_tabbar_output_state);
  RUN_TEST(test_the_glance_row_redraws_only_its_output_cell);
  RUN_TEST(test_tabbar_eq_badge_progress);
  RUN_TEST(test_progress_estimate_from_the_file);
  RUN_TEST(test_progress_mp3_header_length);
  RUN_TEST(test_progress_id3v2_size);
  RUN_TEST(test_progress_flac_streaminfo);
  RUN_TEST(test_sheet_rows_are_never_under_40_px);
  RUN_TEST(test_sheet_split_row_answers);
  return UNITY_END();
}
