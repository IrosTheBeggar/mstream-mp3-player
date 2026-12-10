// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// Host tests for a playlist page's edit mode's rules (lib/core
// PlaylistEdit; the playlists step 2c): one move of the ticked rows against
// the canvas's own rule (Library.dc.html:761-766, the ticks keyed by row, as
// the canvas keys them by track) over 2,000 random tick patterns, both ways,
// its order, its count of places changed and their first and last, the
// ticks following their rows, the ticked rows it moved (a block left at
// the edge not among them), the row the list reveals after it (the moved
// block on screen, else the nearest; never a far one); the edges (a block at the top or the bottom,
// every row ticked, none, alternating, one row, two blocks, a block passing
// a row); a move up then down is the identity; when a move changes
// something (the edit bar's ▲ / ▼ live); a Remove's order; the new file's
// body as runs of the old file's lines against a reference (a move, a
// Remove, a rename): every line once, the lines the library doesn't list
// before the row they preceded (in place when that row is removed),
// removed rows' lines gone, the runs maximal, each row's new line; the
// refusals (m, the order, a Remove's ticks, a row's line, an emit that
// stops) before any run; moves at 5,000 rows; the rows' digest edit mode
// compares after a read again.
// Run: pio test -e native -f test_playlist_edit
#include <unity.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "BitSet.h"
#include "PlaylistEdit.h"

namespace {

namespace pe = playlistedit;

void setBits(BitSet& b, const std::vector<bool>& v) {
  TEST_ASSERT_TRUE(b.resize(static_cast<uint32_t>(v.size())));
  for (size_t i = 0; i < v.size(); ++i) b.set(static_cast<uint32_t>(i), v[i]);
}

std::vector<bool> bitsOf(const BitSet& b, uint32_t n) {
  std::vector<bool> v(n);
  for (uint32_t i = 0; i < n; ++i) v[i] = b.get(i);
  return v;
}

// The canvas's move(), as written there: the rows' ids in their places, the ticks keyed by id.
std::vector<uint32_t> canvasMove(uint32_t rows, const std::vector<bool>& sel, bool up) {
  std::vector<uint32_t> t(rows);
  for (uint32_t i = 0; i < rows; ++i) t[i] = i;
  if (up) {
    for (size_t i = 1; i < t.size(); ++i) {
      if (sel[t[i]] && !sel[t[i - 1]]) std::swap(t[i - 1], t[i]);
    }
  } else {
    for (int i = static_cast<int>(t.size()) - 2; i >= 0; --i) {
      if (sel[t[i]] && !sel[t[i + 1]]) std::swap(t[i], t[i + 1]);
    }
  }
  return t;
}

// What runs() hands its emit; `stopAt`: the call that answers false (0: none does).
struct Collect {
  std::vector<std::pair<uint32_t, uint32_t>> runs;
  size_t stopAt = 0;
  static bool emit(void* ctx, uint32_t first, uint32_t count) {
    auto* c = static_cast<Collect*>(ctx);
    c->runs.emplace_back(first, count);
    return c->stopAt == 0 || c->runs.size() < c->stopAt;
  }
  std::vector<uint32_t> lines() const {
    std::vector<uint32_t> v;
    for (const auto& r : runs) {
      for (uint32_t k = 0; k < r.second; ++k) v.push_back(r.first + k);
    }
    return v;
  }
  // No empty run, and no two in a row that touch in the old file (each run maximal).
  void assertMaximal() const {
    for (size_t i = 0; i < runs.size(); ++i) {
      TEST_ASSERT_TRUE(runs[i].second > 0);
      if (i) TEST_ASSERT_TRUE_MESSAGE(runs[i - 1].first + runs[i - 1].second != runs[i].first, "runs not merged");
    }
  }
};

// A file of `lines` lines, `unlisted` of them lines the library doesn't list: the rows' lines.
// `ends`: one of the unlisted at the start and one at the end, the rest anywhere.
std::vector<uint16_t> randomFile(std::mt19937& rng, uint32_t lines, uint32_t unlisted, bool ends) {
  std::vector<bool> hidden(lines, false);
  uint32_t left = unlisted;
  if (ends && lines >= 2 && left >= 2) {
    hidden[0] = hidden[lines - 1] = true;
    left -= 2;
  }
  while (left) {
    const uint32_t k = rng() % lines;
    if (hidden[k]) continue;
    hidden[k] = true;
    --left;
  }
  std::vector<uint16_t> rowLine;
  for (uint32_t k = 0; k < lines; ++k) {
    if (!hidden[k]) rowLine.push_back(static_cast<uint16_t>(k));
  }
  return rowLine;
}

// The reference: each kept row in its new place brings the unlisted (and only those: a removed
// row's line goes) lines between the kept row before it in the old file and itself, then its own;
// the lines after the last kept row close it. `order`: the kept rows in their new order.
std::vector<uint32_t> referenceBody(const std::vector<uint16_t>& rowLine, uint32_t lines,
                                    const std::vector<uint32_t>& order, const std::vector<bool>& removed) {
  std::vector<int> rowOfLine(lines, -1);
  for (size_t r = 0; r < rowLine.size(); ++r) rowOfLine[rowLine[r]] = static_cast<int>(r);
  // Each unlisted line's anchor: the first kept row after it (-1: the tail).
  std::vector<int> anchor(lines, -2);
  for (uint32_t k = 0; k < lines; ++k) {
    if (rowOfLine[k] >= 0) continue;
    anchor[k] = -1;
    for (size_t r = 0; r < rowLine.size(); ++r) {
      if (rowLine[r] > k && !(removed.size() && removed[r])) {
        anchor[k] = static_cast<int>(r);
        break;
      }
    }
  }
  std::vector<uint32_t> out;
  for (uint32_t r : order) {
    for (uint32_t k = 0; k < lines; ++k) {
      if (anchor[k] == static_cast<int>(r)) out.push_back(k);
    }
    out.push_back(rowLine[r]);
  }
  for (uint32_t k = 0; k < lines; ++k) {
    if (anchor[k] == -1) out.push_back(k);
  }
  return out;
}

}  // namespace

void setUp() {}
void tearDown() {}

// ---- a move ----

void test_move_matches_the_canvas() {
  std::mt19937 rng(20261209);
  std::vector<uint16_t> order(64);
  for (int c = 0; c < 2000; ++c) {
    const uint32_t rows = rng() % 41;  // 0..40
    std::vector<bool> sel(rows);
    const uint32_t density = 1 + rng() % 4;  // a quarter of them ticked, up to all of them
    for (uint32_t i = 0; i < rows; ++i) sel[i] = rng() % 4 < density;
    for (bool up : {true, false}) {
      BitSet ticks;
      setBits(ticks, sel);
      const std::vector<uint32_t> model = canvasMove(rows, sel, up);
      uint32_t lo = 99, hi = 99;
      const uint32_t changed = pe::planMove(ticks, rows, up, order.data(), &lo, &hi);
      uint32_t want = 0, wantLo = 0, wantHi = 0, wantTicked = 0;
      for (uint32_t i = 0; i < rows; ++i) {
        TEST_ASSERT_EQUAL_UINT32(model[i], order[i]);
        if (model[i] == i) continue;
        if (want++ == 0) wantLo = i;
        wantHi = i;
        if (sel[model[i]]) ++wantTicked;
      }
      TEST_ASSERT_EQUAL_UINT32(want, changed);
      TEST_ASSERT_EQUAL_UINT32(wantLo, lo);
      TEST_ASSERT_EQUAL_UINT32(wantHi, hi);
      // The bar's ▲ / ▼ live exactly when the move changes something.
      TEST_ASSERT_EQUAL(changed > 0, pe::canMove(ticks, rows, up));
      // The ticks follow their rows: the model's ticks by place, and the old bit of the row now there.
      pe::moveTicks(ticks, rows, up);
      for (uint32_t i = 0; i < rows; ++i) {
        TEST_ASSERT_EQUAL(sel[model[i]], ticks.get(i));
        TEST_ASSERT_EQUAL(sel[order[i]], ticks.get(i));
      }
      TEST_ASSERT_EQUAL_UINT32(static_cast<uint32_t>(std::count(sel.begin(), sel.end(), true)), ticks.count());
      // The ticked rows it took to another place: the ticked ones in [lo, hi] after it.
      if (changed) TEST_ASSERT_EQUAL_UINT32(wantTicked, pe::tickedMoved(ticks, lo, hi));
    }
  }
}

// rows, the ticked rows, the direction: the order expected (empty: nothing moves).
struct MoveCase {
  uint32_t rows;
  std::vector<uint32_t> ticked;
  bool up;
  std::vector<uint16_t> want;
  uint32_t lo, hi;
};

void test_move_edges() {
  const std::vector<MoveCase> cases = {
      {6, {0, 1}, true, {}, 0, 0},                          // a block at the top, ▲: nothing
      {6, {0, 1}, false, {2, 0, 1, 3, 4, 5}, 0, 2},         // ... ▼ moves it
      {6, {4, 5}, false, {}, 0, 0},                         // at the bottom, ▼: nothing
      {6, {4, 5}, true, {0, 1, 2, 4, 5, 3}, 3, 5},          // ... ▲ moves it
      {6, {0, 1, 2, 3, 4, 5}, true, {}, 0, 0},              // every row ticked
      {6, {0, 1, 2, 3, 4, 5}, false, {}, 0, 0},
      {6, {}, true, {}, 0, 0},                              // none
      {6, {}, false, {}, 0, 0},
      {6, {1, 3, 5}, true, {1, 0, 3, 2, 5, 4}, 0, 5},       // alternating
      {6, {0, 2, 4}, true, {0, 2, 1, 4, 3, 5}, 1, 4},       // ... the top one stays
      {6, {0, 2, 4}, false, {1, 0, 3, 2, 5, 4}, 0, 5},
      {1, {0}, true, {}, 0, 0},                             // one row
      {1, {0}, false, {}, 0, 0},
      {8, {2, 3, 6}, true, {0, 2, 3, 1, 4, 6, 5, 7}, 1, 6},  // two blocks: both move
      {8, {2, 3, 6}, false, {0, 1, 4, 2, 3, 5, 7, 6}, 2, 7},
      {5, {1, 2, 3}, true, {1, 2, 3, 0, 4}, 0, 3},          // a block of 3 passes row 0: it ends below
      {5, {1, 2, 3}, false, {0, 4, 1, 2, 3}, 1, 4},
  };
  for (const MoveCase& m : cases) {
    std::vector<bool> sel(m.rows, false);
    for (uint32_t t : m.ticked) sel[t] = true;
    BitSet ticks;
    setBits(ticks, sel);
    std::vector<uint16_t> order(m.rows + 1, 0xBEEF);
    uint32_t lo = 99, hi = 99;
    const uint32_t changed = pe::planMove(ticks, m.rows, m.up, order.data(), &lo, &hi);
    char msg[64];
    std::snprintf(msg, sizeof(msg), "rows %u, %s, %u ticked", static_cast<unsigned>(m.rows), m.up ? "up" : "down",
                  static_cast<unsigned>(m.ticked.size()));
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(0xBEEF, order[m.rows], msg);  // nothing past `rows`
    if (m.want.empty()) {
      TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, changed, msg);
      TEST_ASSERT_FALSE_MESSAGE(pe::canMove(ticks, m.rows, m.up), msg);
      for (uint32_t i = 0; i < m.rows; ++i) TEST_ASSERT_EQUAL_UINT16_MESSAGE(i, order[i], msg);
      TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, lo, msg);
      TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, hi, msg);
      continue;
    }
    TEST_ASSERT_TRUE_MESSAGE(pe::canMove(ticks, m.rows, m.up), msg);
    TEST_ASSERT_EQUAL_UINT16_ARRAY_MESSAGE(m.want.data(), order.data(), m.rows, msg);
    uint32_t want = 0;
    for (uint32_t i = 0; i < m.rows; ++i) want += m.want[i] != i;
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(want, changed, msg);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(m.lo, lo, msg);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(m.hi, hi, msg);
  }
  // No rows at all, and the bounds left out.
  BitSet none;
  TEST_ASSERT_EQUAL_UINT32(0, pe::planMove(none, 0, true, nullptr, nullptr, nullptr));
  TEST_ASSERT_EQUAL_UINT32(0, pe::planMove(none, 0, false, nullptr, nullptr, nullptr));
  pe::moveTicks(none, 0, false);
}

// The move's log line counts the ticked rows that moved: a block left at the edge isn't among them,
// nor is the row a moved block passed.
void test_ticked_moved_skips_a_block_at_the_edge() {
  const uint32_t rows = 24;
  std::vector<bool> sel(rows, false);
  sel[0] = sel[1] = sel[9] = true;  // a block at the top, and one row lower down
  BitSet ticks;
  setBits(ticks, sel);
  std::vector<uint16_t> order(rows);
  uint32_t lo = 0, hi = 0;
  TEST_ASSERT_EQUAL_UINT32(2, pe::planMove(ticks, rows, true, order.data(), &lo, &hi));  // places 9-10
  TEST_ASSERT_EQUAL_UINT32(8, lo);
  TEST_ASSERT_EQUAL_UINT32(9, hi);
  pe::moveTicks(ticks, rows, true);
  TEST_ASSERT_EQUAL_UINT32(3, ticks.count());
  TEST_ASSERT_EQUAL_UINT32(1, pe::tickedMoved(ticks, lo, hi));  // not ticks.count()'s 3
  // Down from there ({0, 1, 8}), all three move: the block passes row 2 (places 1-3), row 8 passes
  // row 9 (places 9-10).
  TEST_ASSERT_EQUAL_UINT32(5, pe::planMove(ticks, rows, false, order.data(), &lo, &hi));
  TEST_ASSERT_EQUAL_UINT32(0, lo);
  TEST_ASSERT_EQUAL_UINT32(9, hi);
  pe::moveTicks(ticks, rows, false);
  TEST_ASSERT_EQUAL_UINT32(3, pe::tickedMoved(ticks, lo, hi));
  // [lo, hi] past the ticks' rows: only theirs counted.
  TEST_ASSERT_EQUAL_UINT32(0, pe::tickedMoved(ticks, rows, rows + 5));
  BitSet none;
  TEST_ASSERT_EQUAL_UINT32(0, pe::tickedMoved(none, 0, 0));
}

// A move's ticks (`before`, `rows`) and its lo, hi, the ticks moved after it: revealAfterMove() over
// the screen [first, last].
uint32_t revealFor(uint32_t rows, const std::vector<uint32_t>& before, bool up, uint32_t first, uint32_t last,
                   uint32_t* lo = nullptr, uint32_t* hi = nullptr) {
  std::vector<bool> sel(rows, false);
  for (uint32_t t : before) sel[t] = true;
  BitSet ticks;
  setBits(ticks, sel);
  std::vector<uint16_t> order(rows);
  uint32_t l = 0, h = 0;
  TEST_ASSERT_TRUE(pe::planMove(ticks, rows, up, order.data(), &l, &h) > 0);
  pe::moveTicks(ticks, rows, up);
  if (lo) *lo = l;
  if (hi) *hi = h;
  return pe::revealAfterMove(ticks, up, l, h, first, last);
}

void test_reveal_after_a_move() {
  uint32_t lo = 0, hi = 0;
  // Two blocks far apart (rows 3 and 151 of 200, 1-based), the screen on the lower one: ▲ keeps it,
  // where the first place changed (row 2) would take the list to the top.
  TEST_ASSERT_EQUAL_UINT32(149, revealFor(200, {2, 150}, true, 149, 151, &lo, &hi));
  TEST_ASSERT_EQUAL_UINT32(1, lo);
  TEST_ASSERT_EQUAL_UINT32(150, hi);
  // ▼ with the screen at the top: the upper one (now row 3) one place below the screen, not the bottom.
  TEST_ASSERT_EQUAL_UINT32(3, revealFor(200, {2, 150}, false, 0, 2, &lo, &hi));
  TEST_ASSERT_EQUAL_UINT32(151, hi);
  // A block on screen: its leading edge, even off the screen's top (▲) or bottom (▼) by a place.
  TEST_ASSERT_EQUAL_UINT32(4, revealFor(20, {5, 6}, true, 5, 7));
  TEST_ASSERT_EQUAL_UINT32(7, revealFor(20, {5, 6}, false, 3, 6));
  // A block taller than the screen: its top (▲), as the first place changed.
  TEST_ASSERT_EQUAL_UINT32(4, revealFor(30, {5, 6, 7, 8, 9, 10, 11, 12}, true, 8, 10));
  // Two blocks on screen: ▲ the topmost's top, ▼ the bottom one's bottom.
  TEST_ASSERT_EQUAL_UINT32(3, revealFor(30, {4, 5, 9}, true, 2, 10));
  TEST_ASSERT_EQUAL_UINT32(10, revealFor(30, {4, 5, 9}, false, 2, 12));
  // None on screen: the nearer moved block's leading edge; a tie the move's way.
  TEST_ASSERT_EQUAL_UINT32(9, revealFor(100, {10, 11, 60}, true, 20, 22));   // 10 rows above, 37 below
  TEST_ASSERT_EQUAL_UINT32(59, revealFor(100, {10, 11, 60}, true, 45, 47));  // 35 above, 12 below
  TEST_ASSERT_EQUAL_UINT32(9, revealFor(100, {10, 30}, true, 15, 23));       // 6 and 6: up, the one above
  TEST_ASSERT_EQUAL_UINT32(31, revealFor(100, {10, 30}, false, 16, 26));     // 5 and 5: down, the one below
  // A block left at the top isn't a candidate (it didn't move): the moved one, though farther.
  TEST_ASSERT_EQUAL_UINT32(149, revealFor(200, {0, 1, 150}, true, 20, 22, &lo, &hi));
  TEST_ASSERT_EQUAL_UINT32(149, lo);
  // A moved row that joins the block at the top: its own place, not the block's top.
  TEST_ASSERT_EQUAL_UINT32(2, revealFor(10, {0, 1, 3}, true, 5, 7));
  // Nothing ticked in [lo, hi]: the first (▲) or last (▼) place changed.
  BitSet none;
  TEST_ASSERT_TRUE(none.resize(10));
  TEST_ASSERT_EQUAL_UINT32(3, pe::revealAfterMove(none, true, 3, 6, 0, 2));
  TEST_ASSERT_EQUAL_UINT32(6, pe::revealAfterMove(none, false, 3, 6, 0, 2));
  // One moved block, any screen: always the first (▲) or last (▼) place changed, as before two blocks.
  std::mt19937 rng(20261210);
  for (int c = 0; c < 2000; ++c) {
    const uint32_t rows = 3 + rng() % 60;
    const uint32_t len = 1 + rng() % (rows - 2);
    const uint32_t top = 1 + rng() % (rows - len - 1);  // touching neither end
    std::vector<uint32_t> block;
    for (uint32_t i = 0; i < len; ++i) block.push_back(top + i);
    const uint32_t first = rng() % rows;
    // (mt19937's result is uint_fast32_t: 64-bit on Linux, so the type is given.)
    const uint32_t last = std::min<uint32_t>(rows - 1, first + static_cast<uint32_t>(rng() % 4));
    for (bool up : {true, false}) {
      const uint32_t got = revealFor(rows, block, up, first, last, &lo, &hi);
      TEST_ASSERT_EQUAL_UINT32(up ? lo : hi, got);
    }
  }
}

void test_move_up_then_down_is_the_identity() {
  const uint32_t rows = 10;
  std::vector<bool> sel(rows, false);
  sel[3] = sel[4] = sel[5] = true;  // touching neither end
  BitSet ticks;
  setBits(ticks, sel);
  std::vector<uint16_t> up(rows), down(rows);
  TEST_ASSERT_EQUAL_UINT32(4, pe::planMove(ticks, rows, true, up.data(), nullptr, nullptr));
  pe::moveTicks(ticks, rows, true);
  TEST_ASSERT_TRUE(ticks.get(2) && ticks.get(3) && ticks.get(4) && !ticks.get(5));
  TEST_ASSERT_EQUAL_UINT32(4, pe::planMove(ticks, rows, false, down.data(), nullptr, nullptr));
  pe::moveTicks(ticks, rows, false);
  // The row at place i after both: the first move's row at the place the second took from.
  for (uint32_t i = 0; i < rows; ++i) TEST_ASSERT_EQUAL_UINT32(i, up[down[i]]);
  for (uint32_t i = 0; i < rows; ++i) TEST_ASSERT_EQUAL(sel[i], ticks.get(i));
}

void test_can_move() {
  struct Row {
    uint32_t rows;
    std::vector<uint32_t> ticked;
    bool up, down;
  };
  const std::vector<Row> table = {
      {0, {}, false, false},
      {1, {}, false, false},
      {1, {0}, false, false},
      {2, {}, false, false},
      {2, {0}, false, true},
      {2, {1}, true, false},
      {2, {0, 1}, false, false},
      {5, {2}, true, true},
      {5, {0}, false, true},
      {5, {4}, true, false},
      {5, {0, 4}, true, true},
      {5, {0, 1}, false, true},
      {5, {3, 4}, true, false},
      {5, {0, 1, 2, 3, 4}, false, false},
  };
  for (const Row& r : table) {
    BitSet ticks;
    TEST_ASSERT_TRUE(ticks.resize(8));  // a set wider than the rows: what lies past them never counts
    for (uint32_t t : r.ticked) ticks.set(t, true);
    ticks.set(r.rows, true);
    char msg[48];
    std::snprintf(msg, sizeof(msg), "rows %u, %u ticked", static_cast<unsigned>(r.rows),
                  static_cast<unsigned>(r.ticked.size()));
    TEST_ASSERT_EQUAL_MESSAGE(r.up, pe::canMove(ticks, r.rows, true), msg);
    TEST_ASSERT_EQUAL_MESSAGE(r.down, pe::canMove(ticks, r.rows, false), msg);
  }
}

// ---- a Remove ----

void test_plan_remove() {
  BitSet ticks;
  setBits(ticks, {false, true, false, false, true, false});
  uint16_t order[6];
  TEST_ASSERT_EQUAL_UINT32(4, pe::planRemove(ticks, 6, order));
  const uint16_t want[] = {0, 2, 3, 5};
  TEST_ASSERT_EQUAL_UINT16_ARRAY(want, order, 4);
  ticks.setAll(false);
  TEST_ASSERT_EQUAL_UINT32(6, pe::planRemove(ticks, 6, order));  // none ticked: every row kept
  for (uint16_t i = 0; i < 6; ++i) TEST_ASSERT_EQUAL_UINT16(i, order[i]);
  ticks.setAll(true);
  TEST_ASSERT_EQUAL_UINT32(0, pe::planRemove(ticks, 6, order));  // all ticked: none
  TEST_ASSERT_EQUAL_UINT32(0, pe::planRemove(ticks, 0, nullptr));
}

// ---- the new file's runs ----

void test_runs_move() {
  std::mt19937 rng(7);
  const uint32_t lines = 40;
  for (int c = 0; c <= 200; ++c) {
    const std::vector<uint16_t> rowLine = randomFile(rng, lines, 8, c % 2 == 0);
    const uint32_t rows = static_cast<uint32_t>(rowLine.size());
    TEST_ASSERT_EQUAL_UINT32(32, rows);
    std::vector<uint16_t> order(rows);
    if (c == 200) {
      for (uint32_t i = 0; i < rows; ++i) order[i] = static_cast<uint16_t>(i);  // the identity
    } else {
      std::vector<bool> sel(rows);
      for (uint32_t i = 0; i < rows; ++i) sel[i] = rng() % 3 == 0;
      BitSet ticks;
      setBits(ticks, sel);
      pe::planMove(ticks, rows, rng() % 2 == 0, order.data(), nullptr, nullptr);
    }
    Collect got;
    std::vector<uint16_t> newRowLine(rows, 0xFFFF);
    const uint32_t n = pe::runs(rowLine.data(), rows, lines, order.data(), rows, nullptr, newRowLine.data(),
                                Collect::emit, &got);
    TEST_ASSERT_EQUAL_UINT32(lines, n);
    const std::vector<uint32_t> body = got.lines();
    const std::vector<uint32_t> want =
        referenceBody(rowLine, lines, std::vector<uint32_t>(order.begin(), order.end()), {});
    TEST_ASSERT_EQUAL_UINT32(want.size(), body.size());
    TEST_ASSERT_EQUAL_UINT32_ARRAY(want.data(), body.data(), want.size());
    // Every line once.
    std::vector<uint32_t> sorted = body;
    std::sort(sorted.begin(), sorted.end());
    for (uint32_t k = 0; k < lines; ++k) TEST_ASSERT_EQUAL_UINT32(k, sorted[k]);
    got.assertMaximal();
    // The rows in their new order, each at its new line.
    for (uint32_t i = 0; i < rows; ++i) TEST_ASSERT_EQUAL_UINT32(rowLine[order[i]], body[newRowLine[i]]);
    for (uint32_t i = 1; i < rows; ++i) TEST_ASSERT_TRUE(newRowLine[i] > newRowLine[i - 1]);
    if (c == 200) {
      TEST_ASSERT_EQUAL_UINT32(1, got.runs.size());  // nothing moved: the file as it is
      TEST_ASSERT_EQUAL_UINT16_ARRAY(rowLine.data(), newRowLine.data(), rows);
    }
  }
  // A move of one row past one unlisted line and another row: the unlisted line goes with the row
  // it preceded. Lines: 0 row A, 1 unlisted, 2 row B; B up: B's segment is lines 1-2.
  const uint16_t rowLine[] = {0, 2};
  const uint16_t order[] = {1, 0};
  Collect got;
  uint16_t newRowLine[2];
  TEST_ASSERT_EQUAL_UINT32(3, pe::runs(rowLine, 2, 3, order, 2, nullptr, newRowLine, Collect::emit, &got));
  const std::vector<uint32_t> want = {1, 2, 0};
  TEST_ASSERT_TRUE(got.lines() == want);
  TEST_ASSERT_EQUAL_UINT32(2, got.runs.size());
  TEST_ASSERT_EQUAL_UINT16(1, newRowLine[0]);
  TEST_ASSERT_EQUAL_UINT16(2, newRowLine[1]);
}

void test_runs_remove() {
  std::mt19937 rng(11);
  const uint32_t lines = 40;
  for (int c = 0; c < 200; ++c) {
    const std::vector<uint16_t> rowLine = randomFile(rng, lines, 8, c % 2 == 0);
    const uint32_t rows = static_cast<uint32_t>(rowLine.size());
    std::vector<bool> sel(rows);
    const uint32_t kind = c % 10;  // 0: none removed, 1: every row, else some
    for (uint32_t i = 0; i < rows; ++i) sel[i] = kind == 1 || (kind > 1 && rng() % 3 == 0);
    BitSet ticks;
    setBits(ticks, sel);
    std::vector<uint16_t> order(rows);
    const uint32_t m = pe::planRemove(ticks, rows, order.data());
    Collect got;
    std::vector<uint16_t> newRowLine(rows, 0xFFFF);
    const uint32_t n =
        pe::runs(rowLine.data(), rows, lines, order.data(), m, &ticks, newRowLine.data(), Collect::emit, &got);
    TEST_ASSERT_EQUAL_UINT32(lines - (rows - m), n);
    const std::vector<uint32_t> body = got.lines();
    const std::vector<uint32_t> want =
        referenceBody(rowLine, lines, std::vector<uint32_t>(order.begin(), order.begin() + m), sel);
    TEST_ASSERT_EQUAL_UINT32(want.size(), body.size());
    if (!want.empty()) TEST_ASSERT_EQUAL_UINT32_ARRAY(want.data(), body.data(), want.size());
    got.assertMaximal();
    // Removed rows' lines gone; every other line once, in the old order (a Remove moves nothing).
    for (uint32_t r = 0; r < rows; ++r) {
      if (sel[r]) TEST_ASSERT_TRUE(std::find(body.begin(), body.end(), rowLine[r]) == body.end());
    }
    for (size_t k = 1; k < body.size(); ++k) TEST_ASSERT_TRUE(body[k] > body[k - 1]);
    for (uint32_t i = 0; i < m; ++i) TEST_ASSERT_EQUAL_UINT32(rowLine[order[i]], body[newRowLine[i]]);
    if (kind == 0) {
      TEST_ASSERT_EQUAL_UINT32(1, got.runs.size());  // none removed: one run, the whole file
      TEST_ASSERT_EQUAL_UINT32(lines, got.runs[0].second);
    }
    if (kind == 1) {
      TEST_ASSERT_EQUAL_UINT32(0, m);
      TEST_ASSERT_EQUAL_UINT32(8, body.size());  // every row removed: the unlisted lines alone
      for (uint32_t k : body) {
        TEST_ASSERT_TRUE(std::find(rowLine.begin(), rowLine.end(), k) == rowLine.end());
      }
    }
  }
  // A removed row's unlisted line stays in place: it joins the next kept row's segment. Lines: 0
  // row A, 1 unlisted, 2 row B (removed), 3 unlisted, 4 row C; B removed: 0, 1, 3, 4, two runs.
  const uint16_t rowLine[] = {0, 2, 4};
  BitSet ticks;
  setBits(ticks, {false, true, false});
  const uint16_t order[] = {0, 2};
  Collect got;
  uint16_t newRowLine[2];
  TEST_ASSERT_EQUAL_UINT32(4, pe::runs(rowLine, 3, 5, order, 2, &ticks, newRowLine, Collect::emit, &got));
  const std::vector<uint32_t> want = {0, 1, 3, 4};
  TEST_ASSERT_TRUE(got.lines() == want);
  TEST_ASSERT_EQUAL_UINT32(2, got.runs.size());
  TEST_ASSERT_EQUAL_UINT16(0, newRowLine[0]);
  TEST_ASSERT_EQUAL_UINT16(3, newRowLine[1]);
}

void test_runs_rename() {
  // The rows as they are (no order): one run, the whole body.
  const uint16_t rowLine[] = {1, 2, 4, 5};
  Collect got;
  uint16_t newRowLine[4];
  TEST_ASSERT_EQUAL_UINT32(7, pe::runs(rowLine, 4, 7, nullptr, 4, nullptr, newRowLine, Collect::emit, &got));
  TEST_ASSERT_EQUAL_UINT32(1, got.runs.size());
  TEST_ASSERT_EQUAL_UINT32(0, got.runs[0].first);
  TEST_ASSERT_EQUAL_UINT32(7, got.runs[0].second);
  TEST_ASSERT_EQUAL_UINT16_ARRAY(rowLine, newRowLine, 4);
  // A file with no rows: one run of its unlisted lines.
  got = Collect();
  TEST_ASSERT_EQUAL_UINT32(3, pe::runs(nullptr, 0, 3, nullptr, 0, nullptr, nullptr, Collect::emit, &got));
  TEST_ASSERT_EQUAL_UINT32(1, got.runs.size());
  TEST_ASSERT_EQUAL_UINT32(0, got.runs[0].first);
  TEST_ASSERT_EQUAL_UINT32(3, got.runs[0].second);
  // No lines at all: no run.
  got = Collect();
  TEST_ASSERT_EQUAL_UINT32(0, pe::runs(nullptr, 0, 0, nullptr, 0, nullptr, nullptr, Collect::emit, &got));
  TEST_ASSERT_EQUAL_UINT32(0, got.runs.size());
}

void test_runs_refuses_bad_inputs() {
  const uint16_t rowLine[] = {0, 2, 3, 5};  // 6 lines: 1 and 4 unlisted
  const uint16_t twice[] = {0, 2, 2, 5};    // a line two rows'
  struct Bad {
    const char* what;
    const uint16_t* rowLine;
    uint32_t rows, lines;
    std::vector<uint16_t> order;
    uint32_t m;
    std::vector<bool> removed;  // empty: a move
  };
  const std::vector<Bad> bad = {
      {"m past the rows", rowLine, 4, 6, {0, 1, 2, 3, 0}, 5, {}},
      {"a move of fewer rows", rowLine, 4, 6, {0, 1, 2}, 3, {}},
      {"an order past the rows", rowLine, 4, 6, {0, 4, 1, 2}, 4, {}},
      {"a Remove's order not ascending", rowLine, 4, 6, {2, 0, 3}, 3, {false, true, false, false}},
      {"a Remove's order too short", rowLine, 4, 6, {0, 2}, 2, {false, true, false, false}},
      {"a Remove's order too long", rowLine, 4, 6, {0, 1, 2, 3}, 4, {false, true, false, false}},
      {"a Remove keeping a ticked row", rowLine, 4, 6, {0, 1, 3}, 3, {false, true, false, false}},
      {"a Remove's order repeated", rowLine, 4, 6, {0, 0, 2}, 3, {false, true, false, false}},
      {"a Remove's order past the rows", rowLine, 4, 6, {0, 2, 4}, 3, {false, true, false, false}},
      {"ticks past the rows", rowLine, 4, 6, {0, 1, 2, 3}, 4, {false, false, false, false, false, true}},
      {"a row's line past the file", rowLine, 4, 5, {0, 1, 2, 3}, 4, {}},
      {"rows' lines not ascending", twice, 4, 6, {0, 1, 2, 3}, 4, {}},
      {"no rows' lines", nullptr, 4, 6, {0, 1, 2, 3}, 4, {}},
  };
  for (const Bad& b : bad) {
    BitSet ticks;
    if (!b.removed.empty()) setBits(ticks, b.removed);
    Collect got;
    uint16_t newRowLine[8];
    const uint32_t n = pe::runs(b.rowLine, b.rows, b.lines, b.order.data(), b.m, b.removed.empty() ? nullptr : &ticks,
                                newRowLine, Collect::emit, &got);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(pe::kNoRuns, n, b.what);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, got.runs.size(), b.what);  // refused before any run
  }
  // A move's order with a row twice is not refused: the count still adds up (row 0's segment twice, row
  // 1's line lost). A permutation is the caller's to check (rewrite()'s tally).
  {
    const uint16_t pair[] = {0, 1};
    const uint16_t repeated[] = {0, 0};
    Collect got;
    TEST_ASSERT_EQUAL_UINT32(2, pe::runs(pair, 2, 2, repeated, 2, nullptr, nullptr, Collect::emit, &got));
    TEST_ASSERT_TRUE(got.lines() == std::vector<uint32_t>({0, 0}));
  }
  // No emit at all.
  TEST_ASSERT_EQUAL_UINT32(pe::kNoRuns, pe::runs(rowLine, 4, 6, nullptr, 4, nullptr, nullptr, nullptr, nullptr));
  // An emit that answers false stops it, at the first run and at a later one; nothing after.
  const uint16_t swapped[] = {1, 0, 3, 2};  // 3 runs or more
  for (size_t stop : {static_cast<size_t>(1), static_cast<size_t>(2)}) {
    Collect got;
    got.stopAt = stop;
    TEST_ASSERT_EQUAL_UINT32(pe::kNoRuns, pe::runs(rowLine, 4, 6, swapped, 4, nullptr, nullptr, Collect::emit, &got));
    TEST_ASSERT_EQUAL_UINT32(stop, got.runs.size());
  }
  // The same inputs with an emit that goes on: fine.
  Collect all;
  TEST_ASSERT_EQUAL_UINT32(6, pe::runs(rowLine, 4, 6, swapped, 4, nullptr, nullptr, Collect::emit, &all));
  TEST_ASSERT_TRUE(all.runs.size() >= 3);
}

// ---- at the cap ----

void test_moves_at_5000() {
  const uint32_t rows = 5000;
  BitSet ticks;
  TEST_ASSERT_TRUE(ticks.resize(rows));
  for (uint32_t i = 0; i < rows; ++i) ticks.set(i, i % 3 == 1);  // every third: 1, 4, ... 4999
  TEST_ASSERT_TRUE(pe::canMove(ticks, rows, true));
  TEST_ASSERT_TRUE(pe::canMove(ticks, rows, false));
  std::vector<uint16_t> up(rows), down(rows);
  uint32_t lo = 0, hi = 0;
  TEST_ASSERT_EQUAL_UINT32(2 * 1667, pe::planMove(ticks, rows, true, up.data(), &lo, &hi));
  TEST_ASSERT_EQUAL_UINT32(0, lo);
  TEST_ASSERT_EQUAL_UINT32(4999, hi);
  pe::moveTicks(ticks, rows, true);
  TEST_ASSERT_EQUAL_UINT32(1667, ticks.count());
  TEST_ASSERT_EQUAL_UINT32(2 * 1667, pe::planMove(ticks, rows, false, down.data(), nullptr, nullptr));
  pe::moveTicks(ticks, rows, false);
  for (uint32_t i = 0; i < rows; ++i) {
    TEST_ASSERT_EQUAL_UINT32(i, up[down[i]]);
    TEST_ASSERT_EQUAL(i % 3 == 1, ticks.get(i));
  }
  // The new body of the first move: every line once, row up[i]'s at place i (each row its own line, so
  // the body is `up` itself; `up` a permutation, by the check above).
  std::vector<uint16_t> rowLine(rows);
  for (uint32_t i = 0; i < rows; ++i) rowLine[i] = static_cast<uint16_t>(i);
  Collect got;
  TEST_ASSERT_EQUAL_UINT32(rows, pe::runs(rowLine.data(), rows, rows, up.data(), rows, nullptr, nullptr,
                                          Collect::emit, &got));
  got.assertMaximal();
  const std::vector<uint32_t> body = got.lines();
  TEST_ASSERT_EQUAL_UINT32(rows, body.size());
  for (uint32_t i = 0; i < rows; ++i) TEST_ASSERT_EQUAL_UINT32(up[i], body[i]);
}

// ---- the rows' digest ----

void test_rows_digest() {
  // FNV-1a over the bytes, the reference: each id's 4 bytes low first.
  auto reference = [](const std::vector<uint32_t>& ids) {
    uint32_t h = 2166136261u;
    for (uint32_t v : ids) {
      const uint8_t b[4] = {static_cast<uint8_t>(v), static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v >> 16),
                            static_cast<uint8_t>(v >> 24)};
      for (uint8_t x : b) {
        h ^= x;
        h *= 16777619u;
      }
    }
    return h;
  };
  TEST_ASSERT_EQUAL_UINT32(2166136261u, pe::rowsDigest(nullptr, 0));
  const std::vector<uint32_t> abc = {1, 2, 3};
  TEST_ASSERT_EQUAL_UINT32(reference(abc), pe::rowsDigest(abc.data(), 3));
  TEST_ASSERT_EQUAL_HEX32(0x794671B5u, pe::rowsDigest(abc.data(), 3));
  std::mt19937 rng(3);
  int moves = 0;
  for (int c = 0; c < 200; ++c) {
    const uint32_t rows = 2 + rng() % 60;
    std::vector<uint32_t> ids(rows);
    for (uint32_t i = 0; i < rows; ++i) ids[i] = (rng() & 0x00FFFFFFu) * 64 + i;  // distinct
    const std::vector<uint32_t> copy = ids;
    TEST_ASSERT_EQUAL_UINT32(pe::rowsDigest(ids.data(), rows), pe::rowsDigest(copy.data(), rows));
    TEST_ASSERT_EQUAL_UINT32(reference(ids), pe::rowsDigest(ids.data(), rows));
    // After a move that changes something, the ids permuted by its order: another digest.
    std::vector<bool> sel(rows);
    for (uint32_t i = 0; i < rows; ++i) sel[i] = rng() % 3 == 0;
    BitSet ticks;
    setBits(ticks, sel);
    std::vector<uint16_t> order(rows);
    if (pe::planMove(ticks, rows, rng() % 2 == 0, order.data(), nullptr, nullptr)) {
      std::vector<uint32_t> moved(rows);
      for (uint32_t i = 0; i < rows; ++i) moved[i] = ids[order[i]];
      TEST_ASSERT_TRUE(pe::rowsDigest(moved.data(), rows) != pe::rowsDigest(ids.data(), rows));
      ++moves;
    }
    // Two rows swapped: another digest.
    std::vector<uint32_t> swapped = ids;
    std::swap(swapped[0], swapped[rows - 1]);
    TEST_ASSERT_TRUE(pe::rowsDigest(swapped.data(), rows) != pe::rowsDigest(ids.data(), rows));
  }
  TEST_ASSERT_TRUE(moves > 150);  // most of the 200 moved something
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_move_matches_the_canvas);
  RUN_TEST(test_move_edges);
  RUN_TEST(test_ticked_moved_skips_a_block_at_the_edge);
  RUN_TEST(test_reveal_after_a_move);
  RUN_TEST(test_move_up_then_down_is_the_identity);
  RUN_TEST(test_can_move);
  RUN_TEST(test_plan_remove);
  RUN_TEST(test_runs_move);
  RUN_TEST(test_runs_remove);
  RUN_TEST(test_runs_rename);
  RUN_TEST(test_runs_refuses_bad_inputs);
  RUN_TEST(test_moves_at_5000);
  RUN_TEST(test_rows_digest);
  return UNITY_END();
}
