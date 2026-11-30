// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// Host tests for a list's band drawn a row a pass and the A-Z rail's letter
// under a scrub (lib/core ListBand), and for what a recount owes the glass
// and in what order it is paid (lib/core ListStage): the rules
// ui/ListView's startBand(), bandStep(), scrub(), recountStaged() and
// stageStep() had. Each rule by itself, over the real hardware scroll's map
// and the real layout; then each against the code as it was in ListView.
// Run: pio test -e native -f test_list_band
#include <unity.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "ListBand.h"
#include "ListFrames.h"
#include "ListLayout.h"
#include "ListStage.h"
#include "VScrollMap.h"

void setUp() {}
void tearDown() {}

namespace {

using listband::Band;
using listframes::Touch;
using liststage::Owed;
using liststage::What;

constexpr int kTop = 72;    // the band's first row on the glass (ui/ListView::kTop)
constexpr int kBand = 168;  // ... and its height: four rows
constexpr int kPitch = ListLayout::kPitch;

// The hardware scroll's map as ui/ListScroller keeps it, the panel's start
// address moved `shift` lines from the band's top by the moves before.
VScrollMap mapAt(int shift) {
  VScrollMap m;
  m.configure(kTop, kBand, 84);
  VScrollMap::Span spans[VScrollMap::kMaxSpans];
  m.plan(0, spans);
  for (int at = 0; at < shift; at += 42) m.plan(std::min(shift, at + 42), spans);
  return m;
}

// ui/ListScroller::planInPlace(): the whole band at `off`, where the panel's
// address stands.
int planInPlace(VScrollMap& m, int32_t off, VScrollMap::Span spans[VScrollMap::kMaxSpans]) {
  m.invalidate();
  return m.plan(off, spans);
}

// A band at `off` from its first piece to its last: the pieces.
std::vector<VScrollMap::Span> draw(VScrollMap& m, int32_t from, int32_t off) {
  std::vector<VScrollMap::Span> pieces;
  Band b;
  const int spans = planInPlace(m, off, b.span);
  if (!listband::begin(b, spans, from, off, 1000)) return pieces;
  TEST_ASSERT_TRUE(b.active);
  TEST_ASSERT_EQUAL_INT32(from, b.from);
  TEST_ASSERT_EQUAL_INT32(off, b.off);
  for (int guard = 0; guard < 16; ++guard) {
    const VScrollMap::Span p = listband::piece(b);
    pieces.push_back(p);
    if (listband::drawn(b, p)) {
      TEST_ASSERT_FALSE(b.active);
      return pieces;
    }
    TEST_ASSERT_TRUE(b.active);
  }
  TEST_FAIL_MESSAGE("a band of more than 16 pieces");
  return pieces;
}

}  // namespace

// A band is drawn a row at a time: each piece ends where its row does, or
// where the band does.
void test_a_band_a_row_a_pass() {
  // On a row's edge: the four rows.
  VScrollMap m = mapAt(0);
  std::vector<VScrollMap::Span> p = draw(m, 0, 10 * kPitch);
  TEST_ASSERT_EQUAL_UINT32(4, p.size());
  for (size_t i = 0; i < p.size(); ++i) {
    TEST_ASSERT_EQUAL_INT32(10 * kPitch + static_cast<int32_t>(i) * kPitch, p[i].contentY);
    TEST_ASSERT_EQUAL_INT32(kPitch, p[i].h);
    TEST_ASSERT_EQUAL_INT32(kTop + static_cast<int32_t>(i) * kPitch, p[i].gramY);
  }
  // Part of the way down a row: the rest of that row, three rows, the head
  // of a fifth.
  p = draw(m, 10 * kPitch, 10 * kPitch + 20);
  TEST_ASSERT_EQUAL_UINT32(5, p.size());
  TEST_ASSERT_EQUAL_INT32(22, p[0].h);
  TEST_ASSERT_EQUAL_INT32(kPitch, p[1].h);
  TEST_ASSERT_EQUAL_INT32(kPitch, p[2].h);
  TEST_ASSERT_EQUAL_INT32(kPitch, p[3].h);
  TEST_ASSERT_EQUAL_INT32(20, p[4].h);
  TEST_ASSERT_EQUAL_INT32(10 * kPitch + 20, p[0].contentY);
  TEST_ASSERT_EQUAL_INT32(11 * kPitch, p[1].contentY);
  // No plan (the scroller isn't this list's): nothing begun.
  Band b;
  TEST_ASSERT_FALSE(listband::begin(b, 0, 0, 100, 1));
  TEST_ASSERT_FALSE(b.active);
}

// Where the panel's address has moved, the band wraps in the GRAM: its plan
// is two spans, and a piece ends at the wrap as well. Every line of the
// band is drawn once, top to bottom, wherever the address stands.
void test_a_band_across_the_wrap() {
  bool wrapped = false, splitRow = false;
  for (int shift = 0; shift < kBand; shift += 7) {
    for (int32_t off : {0, 13, 42, 500, 1000 * kPitch + 41}) {
      VScrollMap m = mapAt(shift);
      Band probe;
      const int spans = planInPlace(m, off, probe.span);
      TEST_ASSERT_TRUE(spans >= 1 && spans <= 2);
      wrapped = wrapped || spans == 2;
      const std::vector<VScrollMap::Span> p = draw(m, 7, off);
      int32_t c = off;
      int span = 0;
      for (const VScrollMap::Span& piece : p) {
        // The next content line, in order.
        TEST_ASSERT_EQUAL_INT32(c, piece.contentY);
        TEST_ASSERT_TRUE(piece.h > 0 && piece.h <= kPitch);
        // Inside one row ...
        TEST_ASSERT_EQUAL_INT32(piece.contentY / kPitch, (piece.contentY + piece.h - 1) / kPitch);
        // ... and inside one span, at its GRAM lines.
        if (piece.contentY >= probe.span[span].contentY + probe.span[span].h) ++span;
        TEST_ASSERT_TRUE(span < spans);
        TEST_ASSERT_TRUE(piece.contentY + piece.h <= probe.span[span].contentY + probe.span[span].h);
        TEST_ASSERT_EQUAL_INT32(probe.span[span].gramY + (piece.contentY - probe.span[span].contentY), piece.gramY);
        TEST_ASSERT_EQUAL_INT(m.gramLineForContent(piece.contentY), piece.gramY);
        splitRow = splitRow || (piece.h < kPitch && piece.contentY % kPitch != 0 && piece.contentY != off);
        c += piece.h;
      }
      TEST_ASSERT_EQUAL_INT32(off + kBand, c);
      TEST_ASSERT_TRUE(p.size() >= 4 && p.size() <= 6);
    }
  }
  TEST_ASSERT_TRUE(wrapped);   // (the test met a band in two spans ...
  TEST_ASSERT_TRUE(splitRow);  //  ... and a row cut by the wrap)
}

// The thumb before a band's row: the finger on the rail, the rail wanted
// and with a sprite, and not drawn for where the finger is. In every pass,
// whatever the frame clock says (the rule takes no frame's word since
// 2026-11-29: a thumb the finger left waits for no clock).
void test_the_thumb_before_a_row() {
  TEST_ASSERT_TRUE(listband::thumbFirst(Touch::Rail, true, true, 420, 840));
  TEST_ASSERT_FALSE(listband::thumbFirst(Touch::List, true, true, 420, 840));   // a recount's band
  TEST_ASSERT_FALSE(listband::thumbFirst(Touch::None, true, true, 420, 840));
  TEST_ASSERT_FALSE(listband::thumbFirst(Touch::Rail, false, true, 420, 840));  // no rail's sprite
  TEST_ASSERT_FALSE(listband::thumbFirst(Touch::Rail, true, false, 420, 840));  // the rail not wanted
  TEST_ASSERT_FALSE(listband::thumbFirst(Touch::Rail, true, true, 840, 840));   // drawn where the finger is
  TEST_ASSERT_TRUE(listband::thumbFirst(Touch::Rail, true, true, -1, 0));       // (not up yet)
  // A band of a scrub: every pass in which the finger has moved on draws the
  // thumb (about a fifth of them went without it while it waited for the
  // frame clock: measured on the device).
  int thumbs = 0;
  int32_t rail = 0;
  for (int pass = 0; pass < 40; ++pass) {
    const int32_t finger = 1000 + pass * 126;  // (three rows of an album list a pass)
    if (listband::thumbFirst(Touch::Rail, true, true, rail, finger)) {
      rail = finger;
      ++thumbs;
    }
  }
  TEST_ASSERT_EQUAL_INT(40, thumbs);
}

// The rail's letter is the row's at the band's top; a lead item or a top
// bar reads the first row's. A scrub ticks at each new letter, not at its
// first.
void test_the_rails_letter() {
  ListLayout plain;
  plain.set(100, false, false);
  TEST_ASSERT_EQUAL_UINT32(0, listband::railRow(plain, 0));
  TEST_ASSERT_EQUAL_UINT32(0, listband::railRow(plain, 41));
  TEST_ASSERT_EQUAL_UINT32(1, listband::railRow(plain, 42));
  TEST_ASSERT_EQUAL_UINT32(57, listband::railRow(plain, 57 * kPitch + 3));
  TEST_ASSERT_EQUAL_UINT32(0, listband::railRow(plain, -5));  // (the band pulled past its head)
  ListLayout led;
  led.set(100, true, true);  // the lead row, the top bar, then the rows
  TEST_ASSERT_EQUAL_UINT32(0, listband::railRow(led, 0));
  TEST_ASSERT_EQUAL_UINT32(0, listband::railRow(led, kPitch));
  TEST_ASSERT_EQUAL_UINT32(0, listband::railRow(led, 2 * kPitch));
  TEST_ASSERT_EQUAL_UINT32(1, listband::railRow(led, 3 * kPitch));
  // A row's open bar reads its row's.
  ListLayout open;
  open.set(100, false, false);
  open.setExpanded(5, 0, kBand);
  TEST_ASSERT_TRUE(open.item(6).kind == ListLayout::Kind::InlineBar);
  TEST_ASSERT_EQUAL_UINT32(5, listband::railRow(open, 6 * kPitch));
  TEST_ASSERT_EQUAL_UINT32(6, listband::railRow(open, 7 * kPitch));
  // Past the items (a list shorter than asked): the first row's.
  TEST_ASSERT_EQUAL_UINT32(0, listband::railRow(plain, 500 * kPitch));
  TEST_ASSERT_FALSE(listband::letterTicks(-1, 'A'));  // the finger's landing
  TEST_ASSERT_TRUE(listband::letterTicks('A', 'B'));
  TEST_ASSERT_FALSE(listband::letterTicks('B', 'B'));
  TEST_ASSERT_TRUE(listband::letterTicks('B', 'A'));
}

// What a recount owes is paid one a pass: the lead item, the positions top
// first, the empty line.
void test_the_order_a_recount_is_paid_in() {
  Owed o;
  TEST_ASSERT_FALSE(liststage::staged(o));
  TEST_ASSERT_TRUE(liststage::take(o).what == What::None);
  o.lead = true;
  o.next = 7;
  o.left = 3;
  o.empty = true;
  TEST_ASSERT_TRUE(liststage::staged(o));
  liststage::Step s = liststage::take(o);
  TEST_ASSERT_TRUE(s.what == What::Lead);
  TEST_ASSERT_EQUAL_UINT32(0, s.item);
  for (uint32_t item = 7; item < 10; ++item) {
    TEST_ASSERT_TRUE(liststage::staged(o));
    s = liststage::take(o);
    TEST_ASSERT_TRUE(s.what == What::Position);
    TEST_ASSERT_EQUAL_UINT32(item, s.item);
  }
  TEST_ASSERT_EQUAL_UINT8(0, o.left);
  TEST_ASSERT_TRUE(liststage::staged(o));
  TEST_ASSERT_TRUE(liststage::take(o).what == What::EmptyLine);
  TEST_ASSERT_FALSE(liststage::staged(o));
  TEST_ASSERT_TRUE(liststage::take(o).what == What::None);
  // A band owed is a jump's, not a push in place.
  Owed band;
  band.band = true;
  TEST_ASSERT_FALSE(liststage::staged(band));
  TEST_ASSERT_TRUE(liststage::take(band).what == What::None);
  TEST_ASSERT_TRUE(band.band);
}

// A recount over one that isn't paid yet: what was owed stays owed where it
// is still on screen, joined to what the new one makes stale.
void test_a_recount_over_one_unpaid() {
  // The band at item 10: positions 10..13 on screen (a fifth showing when
  // the band isn't on a row's edge).
  const int32_t drawn = 10 * kPitch;
  listlayout::Staging s;
  // Nothing owed before: this recount's own.
  s.first = 11;
  s.end = 13;
  Owed o = liststage::recount(Owed{}, s, drawn, kBand, false, false);
  TEST_ASSERT_FALSE(o.lead);
  TEST_ASSERT_EQUAL_UINT32(11, o.next);
  TEST_ASSERT_EQUAL_UINT8(2, o.left);
  TEST_ASSERT_FALSE(o.empty);
  TEST_ASSERT_FALSE(o.band);
  // Positions owed before, further up: one run from the first to the last.
  Owed before;
  before.next = 10;
  before.left = 1;
  o = liststage::recount(before, s, drawn, kBand, false, false);
  TEST_ASSERT_EQUAL_UINT32(10, o.next);
  TEST_ASSERT_EQUAL_UINT8(3, o.left);
  // ... those of them still on screen (the list moved since): 8 and 9 are
  // gone, 10 stays.
  before.next = 8;
  before.left = 3;
  s.first = s.end = 0;  // (this recount changes nothing on screen)
  o = liststage::recount(before, s, drawn, kBand, false, false);
  TEST_ASSERT_EQUAL_UINT32(10, o.next);
  TEST_ASSERT_EQUAL_UINT8(1, o.left);
  // ... all off screen: nothing.
  before.next = 2;
  before.left = 3;
  o = liststage::recount(before, s, drawn, kBand, false, false);
  TEST_ASSERT_EQUAL_UINT8(0, o.left);
  // A band owed and not begun: every position on screen, and no band.
  Owed band;
  band.band = true;
  o = liststage::recount(band, s, drawn, kBand, false, false);
  TEST_ASSERT_EQUAL_UINT32(10, o.next);
  TEST_ASSERT_EQUAL_UINT8(4, o.left);
  TEST_ASSERT_FALSE(o.band);
  o = liststage::recount(band, s, drawn + 20, kBand, false, false);  // (five positions show)
  TEST_ASSERT_EQUAL_UINT32(10, o.next);
  TEST_ASSERT_EQUAL_UINT8(5, o.left);
  // The lead item: owed before, or by this one.
  Owed lead;
  lead.lead = true;
  TEST_ASSERT_TRUE(liststage::recount(lead, s, drawn, kBand, false, false).lead);
  s.lead = true;
  TEST_ASSERT_TRUE(liststage::recount(Owed{}, s, drawn, kBand, false, false).lead);
  // No items now and the source's empty state covers the band: no position
  // filled first, no lead item; the state itself is drawn last.
  s.first = 0;
  s.end = 4;
  o = liststage::recount(lead, s, 0, kBand, true, true);
  TEST_ASSERT_FALSE(o.lead);
  TEST_ASSERT_EQUAL_UINT8(0, o.left);
  TEST_ASSERT_TRUE(o.empty);
  TEST_ASSERT_TRUE(liststage::staged(o));
  // No rows under lead items: the positions, then the line.
  s.lead = false;
  o = liststage::recount(Owed{}, s, 0, kBand, false, true);
  TEST_ASSERT_EQUAL_UINT8(4, o.left);
  TEST_ASSERT_TRUE(o.empty);
  // The runs' joining by itself.
  liststage::Run r = liststage::joined(liststage::Run{}, 3, 6, 0, 10);
  TEST_ASSERT_EQUAL_UINT32(3, r.first);
  TEST_ASSERT_EQUAL_UINT32(6, r.end);
  r = liststage::joined(r, 8, 9, 0, 10);  // (the gap between them is owed too)
  TEST_ASSERT_EQUAL_UINT32(3, r.first);
  TEST_ASSERT_EQUAL_UINT32(9, r.end);
  r = liststage::joined(r, 0, 50, 2, 12);  // (clipped to the screen)
  TEST_ASSERT_EQUAL_UINT32(2, r.first);
  TEST_ASSERT_EQUAL_UINT32(12, r.end);
  r = liststage::joined(r, 20, 30, 2, 12);  // (off screen: as it was)
  TEST_ASSERT_EQUAL_UINT32(2, r.first);
  TEST_ASSERT_EQUAL_UINT32(12, r.end);
}

// The lead item's sprite keeps its picture across a recount only when
// nothing of it changed.
void test_the_lead_items_sprite() {
  ListLayout bar, row, both, none;
  bar.set(10, true, false);
  row.set(10, false, true);
  both.set(10, true, true);
  none.set(10, false, false);
  TEST_ASSERT_TRUE(liststage::leadKept(bar, bar, false, false));
  TEST_ASSERT_TRUE(liststage::leadKept(row, both, false, false));  // (item 0 is the lead row in both)
  TEST_ASSERT_FALSE(liststage::leadKept(bar, bar, true, false));   // its picture changed
  TEST_ASSERT_FALSE(liststage::leadKept(bar, bar, false, true));   // the rows' width did
  TEST_ASSERT_FALSE(liststage::leadKept(bar, row, false, false));  // another kind of lead item
  TEST_ASSERT_FALSE(liststage::leadKept(none, bar, false, false));
  TEST_ASSERT_FALSE(liststage::leadKept(bar, none, false, false));
}

namespace {

// ---- as it was ----
//
// ui/ListView's band and staging code as it stood before the rules moved
// (main at 2b70f4d): startBand()'s and bandStep()'s arithmetic on the band,
// stageStep()'s order, recountStaged()'s owed positions, scrub()'s and
// drawRailSprite()'s letter. Line for line, on values of the test's own.
struct OldBand {
  bool active = false;
  int32_t from = 0, off = 0;
  VScrollMap::Span span[VScrollMap::kMaxSpans];
  int spans = 0, at = 0;
  int32_t line = 0;

  bool start(VScrollMap& m, int32_t drawnOffset, int32_t o) {
    *this = OldBand{};
    spans = planInPlace(m, o, span);
    if (spans <= 0) return false;
    active = true;
    from = drawnOffset;
    off = o;
    line = span[0].contentY;
    return true;
  }
  VScrollMap::Span step() {
    const VScrollMap::Span& sp = span[at];
    const int32_t end = sp.contentY + sp.h;
    const int32_t c = line;
    const int32_t itemEnd = c >= 0 ? (c / kPitch + 1) * kPitch : 0;
    VScrollMap::Span piece;
    piece.contentY = c;
    piece.gramY = sp.gramY + (c - sp.contentY);
    piece.h = std::min(end, itemEnd) - c;
    line = c + piece.h;
    if (line >= end) {
      if (++at < spans) {
        line = span[at].contentY;
      } else {
        active = false;
      }
    }
    return piece;
  }
};

struct OldStage {
  bool stageLead_ = false, stageEmpty_ = false, stageBand_ = false;
  uint8_t stageLeft_ = 0;
  uint32_t stageNext_ = 0;

  bool staged() const { return stageLead_ || stageLeft_ > 0 || stageEmpty_; }
  void dropStaging() {
    stageLead_ = false;
    stageEmpty_ = false;
    stageLeft_ = 0;
    stageBand_ = false;
  }
  // stageStep()'s loop body: 0 the lead item, 1 a position (`item`), 2 the
  // empty line.
  int step(uint32_t& item) {
    if (stageLead_) {
      stageLead_ = false;
      item = 0;
      return 0;
    } else if (stageLeft_ > 0) {
      --stageLeft_;
      item = stageNext_++;
      return 1;
    } else {
      stageEmpty_ = false;
      return 2;
    }
  }
  // recountStaged(), from staging()'s answer to the fields set.
  void recount(const listlayout::Staging& s, int32_t drawnOffset_, int32_t height_, bool noItemsAndEmptyState,
               bool emptyLine) {
    const auto onTop = static_cast<uint32_t>(drawnOffset_ / kPitch);
    const auto onEnd = static_cast<uint32_t>((drawnOffset_ + height_ + kPitch - 1) / kPitch);
    uint32_t first = s.first, end = s.end;
    auto owe = [&](uint32_t a, uint32_t b) {
      a = std::max(a, onTop);
      b = std::min(b, onEnd);
      if (a >= b) return;
      const bool none = first == end;
      first = none ? a : std::min(first, a);
      end = none ? b : std::max(end, b);
    };
    if (stageBand_) owe(onTop, onEnd);
    if (stageLeft_ > 0) owe(stageNext_, stageNext_ + stageLeft_);
    bool leadOwed = stageLead_ || s.lead;
    if (noItemsAndEmptyState) {
      first = end = 0;
      leadOwed = false;
    }
    dropStaging();
    stageLead_ = leadOwed;
    stageNext_ = first;
    stageLeft_ = static_cast<uint8_t>(end - first);
    stageEmpty_ = emptyLine;
  }
};

// drawRailSprite()'s row for the thumb's letter, and scrub()'s.
uint32_t oldRailRowDrawn(const ListLayout& layout, int32_t off) {
  const int32_t item = std::max<int32_t>(0, off / kPitch);
  const ListLayout::Item it = layout.item(static_cast<uint32_t>(item));
  return it.kind == ListLayout::Kind::Row || it.kind == ListLayout::Kind::InlineBar ? static_cast<uint32_t>(it.row) : 0u;
}
uint32_t oldRailRowScrubbed(const ListLayout& layout, int32_t o) {
  const ListLayout::Item it = layout.item(static_cast<uint32_t>(o / kPitch));
  return it.row >= 0 ? static_cast<uint32_t>(it.row) : 0u;
}

struct Rng {
  uint32_t s;
  uint32_t next() {
    s = s * 1664525u + 1013904223u;
    return s >> 8;
  }
  int below(int n) { return static_cast<int>(next() % static_cast<uint32_t>(n)); }
  bool one(int in) { return below(in) == 0; }
};

}  // namespace

// The band's rules against the code as it was: 20,000 bands at every
// address the panel can stand at and offsets of every kind, piece for
// piece.
void test_a_band_as_it_was_in_the_list() {
  Rng r{12345};
  long pieces = 0;
  int twoSpans = 0;
  for (int n = 0; n < 20000; ++n) {
    const int shift = r.below(kBand);
    const int32_t off = r.one(5) ? r.below(4) * kPitch : r.below(60000);
    VScrollMap a = mapAt(shift), b = mapAt(shift);
    OldBand old;
    Band band;
    const bool oldBegan = old.start(a, 99, off);
    const bool began = listband::begin(band, planInPlace(b, off, band.span), 99, off, 5);
    TEST_ASSERT_EQUAL(oldBegan, began);
    if (!began) continue;
    twoSpans += band.spans == 2;
    for (int guard = 0; old.active && guard < 16; ++guard) {
      TEST_ASSERT_TRUE(band.active);
      const VScrollMap::Span was = old.step();
      const VScrollMap::Span is = listband::piece(band);
      const bool done = listband::drawn(band, is);
      TEST_ASSERT_EQUAL_INT32(was.contentY, is.contentY);
      TEST_ASSERT_EQUAL_INT32(was.gramY, is.gramY);
      TEST_ASSERT_EQUAL_INT32(was.h, is.h);
      TEST_ASSERT_EQUAL(!old.active, done);
      TEST_ASSERT_EQUAL(old.active, band.active);
      TEST_ASSERT_EQUAL_INT(old.at, band.at);
      if (old.active) TEST_ASSERT_EQUAL_INT32(old.line, band.line);
      ++pieces;
    }
    TEST_ASSERT_FALSE(old.active);
    TEST_ASSERT_FALSE(band.active);
  }
  char line[100];
  snprintf(line, sizeof(line), "20000 bands, %ld pieces, %d of the bands in two spans: the same", pieces, twoSpans);
  TEST_MESSAGE(line);
  TEST_ASSERT_TRUE(twoSpans > 5000);
  // The letter's row, the two ways the list read it: one rule.
  for (int n = 0; n < 20000; ++n) {
    ListLayout l;
    l.set(static_cast<uint32_t>(1 + r.below(300)), r.one(2), r.one(3));
    if (r.one(3)) l.setExpanded(r.below(static_cast<int>(l.rows())), 0, kBand);
    const int32_t off = r.below(static_cast<int>(l.contentPx()) + 100);
    TEST_ASSERT_EQUAL_UINT32(oldRailRowDrawn(l, off), listband::railRow(l, off));
    TEST_ASSERT_EQUAL_UINT32(oldRailRowScrubbed(l, off), listband::railRow(l, off));
    TEST_ASSERT_EQUAL_UINT32(oldRailRowDrawn(l, -off), listband::railRow(l, -off));
  }
}

// The staging's rules against the code as it was: 200,000 recounts over
// whatever the ones before left owed, each paid off for a few passes, the
// fields the same after every step.
void test_a_recount_as_it_was_in_the_list() {
  Rng r{777};
  OldStage old;
  Owed owed;
  long paid = 0;
  auto same = [&]() {
    TEST_ASSERT_EQUAL(old.stageLead_, owed.lead);
    TEST_ASSERT_EQUAL(old.stageEmpty_, owed.empty);
    TEST_ASSERT_EQUAL(old.stageBand_, owed.band);
    TEST_ASSERT_EQUAL_UINT8(old.stageLeft_, owed.left);
    // (Where the next position is matters while any is left.)
    if (old.stageLeft_ > 0) TEST_ASSERT_EQUAL_UINT32(old.stageNext_, owed.next);
    TEST_ASSERT_EQUAL(old.staged(), liststage::staged(owed));
  };
  for (int n = 0; n < 200000; ++n) {
    // A recount.
    const int32_t drawn = r.one(4) ? r.below(50) * kPitch : r.below(20000);
    const int32_t height = r.one(5) ? 126 : kBand;
    const auto onTop = static_cast<uint32_t>(drawn / kPitch);
    listlayout::Staging s;
    if (!r.one(3)) {
      s.first = onTop + static_cast<uint32_t>(r.below(5));
      s.end = s.first + static_cast<uint32_t>(r.below(6));
      if (s.end > onTop + 5) s.end = onTop + 5;
    }
    s.lead = r.one(4);
    const bool covered = r.one(9), emptyLine = r.one(7);
    old.recount(s, drawn, height, covered, emptyLine);
    owed = liststage::recount(owed, s, drawn, height, covered, emptyLine);
    same();
    // A recount that has to move the list far: the band owed, alone.
    if (r.one(11)) {
      old.dropStaging();
      old.stageBand_ = true;
      owed = Owed{};
      owed.band = true;
      same();
    }
    // Some of it paid, a pass at a time.
    for (int k = r.below(4); k > 0 && old.staged(); --k) {
      uint32_t item = 0;
      const int was = old.step(item);
      const liststage::Step is = liststage::take(owed);
      TEST_ASSERT_EQUAL_INT(was, is.what == What::Lead ? 0 : is.what == What::Position ? 1 : 2);
      if (was == 1) TEST_ASSERT_EQUAL_UINT32(item, is.item);
      same();
      ++paid;
    }
    // A frame draws the band whole now and then: nothing is owed after it.
    if (r.one(13)) {
      old.dropStaging();
      owed = Owed{};
      same();
    }
  }
  char line[100];
  snprintf(line, sizeof(line), "200000 recounts, %ld items paid: the same", paid);
  TEST_MESSAGE(line);
  TEST_ASSERT_TRUE(paid > 50000);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_a_band_a_row_a_pass);
  RUN_TEST(test_a_band_across_the_wrap);
  RUN_TEST(test_the_thumb_before_a_row);
  RUN_TEST(test_the_rails_letter);
  RUN_TEST(test_the_order_a_recount_is_paid_in);
  RUN_TEST(test_a_recount_over_one_unpaid);
  RUN_TEST(test_the_lead_items_sprite);
  RUN_TEST(test_a_band_as_it_was_in_the_list);
  RUN_TEST(test_a_recount_as_it_was_in_the_list);
  return UNITY_END();
}
