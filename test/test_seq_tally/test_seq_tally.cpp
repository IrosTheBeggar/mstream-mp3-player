// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// Host tests for SeqTally, what arrived of a run of numbered frames
// (lib/core/SeqTally.h; the link spike's receiving end): a run in order
// misses nothing, a number passed over is missing until it comes late, a
// number that comes again is a repeat and never counted twice, the window's
// edge (63 below the highest is told apart, 64 is not), a jump past the
// whole window, a run that doesn't start at 0, the unheard end of a run, and
// a link that loses, repeats and reorders against a plain model of it.
// Run: pio test -e native -f test_seq_tally
#include <unity.h>

#include <algorithm>
#include <cstdint>
#include <set>
#include <vector>

#include "SeqTally.h"

namespace {

using Kind = SeqTally::Kind;

struct Rng {
  uint32_t s;
  uint32_t next() {
    s = s * 1664525u + 1013904223u;
    return s >> 8;
  }
  // 0 .. n - 1
  uint32_t below(uint32_t n) { return next() % n; }
  bool chance(uint32_t percent) { return below(100) < percent; }
};

void expectKind(Kind want, Kind got) { TEST_ASSERT_EQUAL_INT(static_cast<int>(want), static_cast<int>(got)); }

void test_nothing_noted() {
  const SeqTally t;
  TEST_ASSERT_EQUAL_UINT32(0, t.frames());
  TEST_ASSERT_EQUAL_UINT32(0, t.arrived());
  TEST_ASSERT_EQUAL_UINT32(0, t.missing());
  TEST_ASSERT_EQUAL_UINT32(0, t.next());
  TEST_ASSERT_EQUAL_UINT32(1000, t.missingOf(1000));  // a run nothing of which arrived
  TEST_ASSERT_EQUAL_UINT32(40, sizeof(SeqTally));     // (the header's figure)
}

void test_a_run_in_order() {
  SeqTally t;
  for (uint32_t i = 0; i < 1000; ++i) expectKind(Kind::Fresh, t.note(i));
  TEST_ASSERT_EQUAL_UINT32(1000, t.frames());
  TEST_ASSERT_EQUAL_UINT32(1000, t.arrived());
  TEST_ASSERT_EQUAL_UINT32(0, t.late());
  TEST_ASSERT_EQUAL_UINT32(0, t.repeats());
  TEST_ASSERT_EQUAL_UINT32(0, t.old());
  TEST_ASSERT_EQUAL_UINT32(0, t.missing());
  TEST_ASSERT_EQUAL_UINT32(0, t.missingOf(1000));
  TEST_ASSERT_EQUAL_UINT32(0, t.jumps());
  TEST_ASSERT_EQUAL_UINT32(0, t.longestJump());
  TEST_ASSERT_EQUAL_UINT32(1000, t.next());
}

void test_passed_over_then_late() {
  SeqTally t;
  for (uint32_t i : {0u, 1u, 2u}) t.note(i);
  expectKind(Kind::Fresh, t.note(5));  // 3 and 4 passed over
  TEST_ASSERT_EQUAL_UINT32(2, t.missing());
  TEST_ASSERT_EQUAL_UINT32(1, t.jumps());
  TEST_ASSERT_EQUAL_UINT32(2, t.longestJump());
  expectKind(Kind::Late, t.note(3));
  TEST_ASSERT_EQUAL_UINT32(1, t.missing());
  TEST_ASSERT_EQUAL_UINT32(1, t.late());
  TEST_ASSERT_EQUAL_UINT32(5, t.arrived());
  expectKind(Kind::Repeat, t.note(3));  // (a late one, again)
  expectKind(Kind::Late, t.note(4));
  TEST_ASSERT_EQUAL_UINT32(0, t.missing());
  TEST_ASSERT_EQUAL_UINT32(6, t.arrived());
  TEST_ASSERT_EQUAL_UINT32(2, t.late());
  TEST_ASSERT_EQUAL_UINT32(1, t.repeats());
  TEST_ASSERT_EQUAL_UINT32(7, t.frames());
  // The jump stays counted: it was one, though nothing was lost in the end.
  TEST_ASSERT_EQUAL_UINT32(1, t.jumps());
  TEST_ASSERT_EQUAL_UINT32(2, t.longestJump());
  TEST_ASSERT_EQUAL_UINT32(6, t.next());
}

void test_repeats_are_never_counted_twice() {
  SeqTally t;
  expectKind(Kind::Fresh, t.note(0));
  expectKind(Kind::Repeat, t.note(0));  // the highest itself
  expectKind(Kind::Fresh, t.note(1));
  expectKind(Kind::Repeat, t.note(0));
  expectKind(Kind::Repeat, t.note(1));
  expectKind(Kind::Repeat, t.note(1));
  TEST_ASSERT_EQUAL_UINT32(2, t.arrived());
  TEST_ASSERT_EQUAL_UINT32(4, t.repeats());
  TEST_ASSERT_EQUAL_UINT32(0, t.late());
  TEST_ASSERT_EQUAL_UINT32(0, t.missing());
  TEST_ASSERT_EQUAL_UINT32(6, t.frames());
}

void test_the_first_arrival_above_the_runs_start() {
  SeqTally t;
  expectKind(Kind::Fresh, t.note(3));  // 0, 1 and 2 never came
  TEST_ASSERT_EQUAL_UINT32(3, t.missing());
  TEST_ASSERT_EQUAL_UINT32(1, t.jumps());
  TEST_ASSERT_EQUAL_UINT32(3, t.longestJump());
  expectKind(Kind::Late, t.note(0));
  TEST_ASSERT_EQUAL_UINT32(2, t.missing());
}

void test_the_windows_edge() {
  // 63 below the highest is the window's last number: told apart.
  {
    SeqTally t;
    t.note(0);
    t.note(63);
    expectKind(Kind::Repeat, t.note(0));
    expectKind(Kind::Late, t.note(1));  // 62 below, never seen
    TEST_ASSERT_EQUAL_UINT32(0, t.old());
  }
  // 64 below is past it: neither a first arrival nor a repeat.
  {
    SeqTally t;
    t.note(0);
    t.note(64);
    expectKind(Kind::Old, t.note(0));  // (it did come)
    expectKind(Kind::Late, t.note(1));  // 63 below
    TEST_ASSERT_EQUAL_UINT32(1, t.old());
    TEST_ASSERT_EQUAL_UINT32(0, t.repeats());
    TEST_ASSERT_EQUAL_UINT32(3, t.arrived());
    TEST_ASSERT_EQUAL_UINT32(4, t.frames());
  }
  // A number that never came, arriving past the window: Old, and still
  // counted missing.
  {
    SeqTally t;
    t.note(1);
    t.note(65);
    expectKind(Kind::Old, t.note(0));
    TEST_ASSERT_EQUAL_UINT32(2, t.arrived());
    TEST_ASSERT_EQUAL_UINT32(64, t.missing());  // 0, and 2..64
  }
  // The window moves a number at a time: each stays told apart for its 63
  // steps, and not one more.
  {
    SeqTally t;
    for (uint32_t i = 0; i < 300; ++i) {
      expectKind(Kind::Fresh, t.note(i));
      if (i >= 63) expectKind(Kind::Repeat, t.note(i - 63));
      if (i >= 64) expectKind(Kind::Old, t.note(i - 64));
    }
    TEST_ASSERT_EQUAL_UINT32(300, t.arrived());
    TEST_ASSERT_EQUAL_UINT32(0, t.missing());
  }
}

void test_a_jump_past_the_whole_window() {
  SeqTally t;
  for (uint32_t i = 0; i < 10; ++i) t.note(i);
  expectKind(Kind::Fresh, t.note(1000));
  TEST_ASSERT_EQUAL_UINT32(990, t.missing());
  TEST_ASSERT_EQUAL_UINT32(990, t.longestJump());
  expectKind(Kind::Repeat, t.note(1000));
  expectKind(Kind::Late, t.note(999));  // inside the window, never seen
  expectKind(Kind::Late, t.note(937));  // its last number
  expectKind(Kind::Old, t.note(936));
  expectKind(Kind::Old, t.note(9));     // seen, long ago
  TEST_ASSERT_EQUAL_UINT32(13, t.arrived());
  TEST_ASSERT_EQUAL_UINT32(988, t.missing());
  // A jump of exactly the window, and of one less: nothing of before stays
  // in the first, the highest of before in the second.
  SeqTally a;
  a.note(0);
  a.note(64);
  expectKind(Kind::Old, a.note(0));
  SeqTally b;
  b.note(0);
  b.note(63);
  expectKind(Kind::Repeat, b.note(0));
}

void test_a_run_that_starts_elsewhere() {
  SeqTally t(100);
  TEST_ASSERT_EQUAL_UINT32(100, t.next());
  expectKind(Kind::Old, t.note(99));  // below the run: not its frame
  TEST_ASSERT_EQUAL_UINT32(0, t.arrived());
  expectKind(Kind::Fresh, t.note(100));
  expectKind(Kind::Fresh, t.note(102));
  expectKind(Kind::Old, t.note(99));
  expectKind(Kind::Old, t.note(0));
  TEST_ASSERT_EQUAL_UINT32(2, t.arrived());
  TEST_ASSERT_EQUAL_UINT32(1, t.missing());  // 101
  TEST_ASSERT_EQUAL_UINT32(103, t.next());
  TEST_ASSERT_EQUAL_UINT32(3, t.old());
}

void test_the_unheard_end_of_a_run() {
  SeqTally t;
  for (uint32_t i = 0; i < 7; ++i) t.note(i);
  TEST_ASSERT_EQUAL_UINT32(0, t.missing());     // none up to the highest heard
  TEST_ASSERT_EQUAL_UINT32(3, t.missingOf(10));  // 7, 8 and 9
  TEST_ASSERT_EQUAL_UINT32(0, t.missingOf(7));
  TEST_ASSERT_EQUAL_UINT32(0, t.missingOf(5));   // (a total below what arrived: not negative)
}

void test_high_numbers() {
  SeqTally t(0xFFFFFF00u);
  expectKind(Kind::Fresh, t.note(0xFFFFFF00u));
  expectKind(Kind::Fresh, t.note(0xFFFFFFFDu));  // (2^32 - 2 is the last that fits)
  expectKind(Kind::Late, t.note(0xFFFFFFFCu));
  expectKind(Kind::Repeat, t.note(0xFFFFFFFDu));
  TEST_ASSERT_EQUAL_UINT32(0xFFFFFFFEu, t.next());
  TEST_ASSERT_EQUAL_UINT32(3, t.arrived());
  TEST_ASSERT_EQUAL_UINT32(0xFEu - 3, t.missing());
}

// A link between a sender and the tally: it loses frames, delivers some
// twice (at once, or a few frames later) and holds some back a few places.
// What a plain model of it (the set of numbers delivered) says, against the
// tally: with nothing held back past the window, the two agree exactly.
void test_a_lossy_link_against_a_model() {
  struct Link {
    uint32_t lose, repeat, hold;  // percent of the frames
  };
  const Link links[] = {{0, 0, 0}, {10, 0, 0}, {0, 20, 0}, {0, 0, 30}, {10, 5, 10}, {50, 30, 40}, {95, 50, 50}};
  for (const Link& link : links) {
    for (uint32_t seed = 1; seed <= 20; ++seed) {
      Rng rng{seed * 2654435761u};
      const uint32_t total = 200 + rng.below(3000);
      // The frames as they leave the link: (when, number). A held frame is
      // delivered up to 40 places late (inside the window), a repeat up to
      // 20 after its first.
      std::vector<std::pair<uint32_t, uint32_t>> out;
      for (uint32_t i = 0; i < total; ++i) {
        if (rng.chance(link.lose)) continue;
        const uint32_t at = i * 2 + (rng.chance(link.hold) ? 2 * (1 + rng.below(20)) + 1 : 0);
        out.push_back({at, i});
        if (rng.chance(link.repeat)) out.push_back({at + 1 + rng.below(40), i});
      }
      std::stable_sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.first < b.first; });

      SeqTally t;
      std::set<uint32_t> seen;
      uint32_t highest = 0, repeats = 0, late = 0, jumps = 0, longest = 0;
      bool any = false;
      for (const auto& frame : out) {
        const uint32_t n = frame.second;
        const bool again = seen.count(n) != 0;
        const bool below = any && n < highest;
        const Kind kind = t.note(n);
        if (again) {
          ++repeats;
          expectKind(Kind::Repeat, kind);
        } else if (below) {
          ++late;
          expectKind(Kind::Late, kind);
        } else {
          const uint32_t from = any ? highest + 1 : 0;
          if (n > from) {
            ++jumps;
            longest = std::max(longest, n - from);
          }
          expectKind(Kind::Fresh, kind);
        }
        seen.insert(n);
        if (!any || n > highest) highest = n;
        any = true;
      }
      TEST_ASSERT_EQUAL_UINT32(out.size(), t.frames());
      TEST_ASSERT_EQUAL_UINT32(seen.size(), t.arrived());
      TEST_ASSERT_EQUAL_UINT32(repeats, t.repeats());
      TEST_ASSERT_EQUAL_UINT32(late, t.late());
      TEST_ASSERT_EQUAL_UINT32(0, t.old());
      TEST_ASSERT_EQUAL_UINT32(jumps, t.jumps());
      TEST_ASSERT_EQUAL_UINT32(longest, t.longestJump());
      TEST_ASSERT_EQUAL_UINT32(total - seen.size(), t.missingOf(total));
      TEST_ASSERT_EQUAL_UINT32(any ? highest + 1 - seen.size() : 0, t.missing());
      TEST_ASSERT_EQUAL_UINT32(any ? highest + 1 : 0, t.next());
    }
  }
}

// Any order at all, far past the window too: the counts stay consistent
// with each other, whatever each frame was called.
void test_any_order_keeps_the_counts_sound() {
  for (uint32_t seed = 1; seed <= 50; ++seed) {
    Rng rng{seed * 40503u + 7};
    SeqTally t;
    const uint32_t span = 1 + rng.below(seed % 2 ? 100 : 5000);
    uint32_t noted = 0, highest = 0;
    std::set<uint32_t> seen;
    for (uint32_t i = 0; i < 4000; ++i) {
      const uint32_t n = rng.below(span);
      const Kind kind = t.note(n);
      ++noted;
      // Never a first arrival for a number that came before, and never a
      // repeat for one that didn't.
      if (seen.count(n)) TEST_ASSERT_TRUE(kind == Kind::Repeat || kind == Kind::Old);
      if (!seen.count(n)) TEST_ASSERT_TRUE(kind != Kind::Repeat);
      seen.insert(n);
      highest = std::max(highest, n);
      TEST_ASSERT_EQUAL_UINT32(noted, t.frames());
      TEST_ASSERT_EQUAL_UINT32(highest + 1, t.next());
      TEST_ASSERT_TRUE(t.arrived() <= seen.size());
      TEST_ASSERT_TRUE(t.late() <= t.arrived());
      TEST_ASSERT_EQUAL_UINT32(highest + 1 - t.arrived(), t.missing());
    }
  }
}

}  // namespace

void setUp() {}
void tearDown() {}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_nothing_noted);
  RUN_TEST(test_a_run_in_order);
  RUN_TEST(test_passed_over_then_late);
  RUN_TEST(test_repeats_are_never_counted_twice);
  RUN_TEST(test_the_first_arrival_above_the_runs_start);
  RUN_TEST(test_the_windows_edge);
  RUN_TEST(test_a_jump_past_the_whole_window);
  RUN_TEST(test_a_run_that_starts_elsewhere);
  RUN_TEST(test_the_unheard_end_of_a_run);
  RUN_TEST(test_high_numbers);
  RUN_TEST(test_a_lossy_link_against_a_model);
  RUN_TEST(test_any_order_keeps_the_counts_sound);
  return UNITY_END();
}
