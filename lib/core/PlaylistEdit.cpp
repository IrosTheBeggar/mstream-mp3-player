// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#include "PlaylistEdit.h"

namespace playlistedit {

namespace {

uint32_t rowAt(const uint16_t* order, uint32_t place) { return order ? order[place] : place; }

// The runs as they come, merged: a stretch that starts where the one before ended joins it, so
// each run handed to `emit` is a maximal stretch of the old file. `total`: the lines taken.
struct Runs {
  EmitFn emit;
  void* ctx;
  uint32_t first = 0, count = 0;
  uint32_t total = 0;
  bool stopped = false;

  void add(uint32_t from, uint32_t n) {
    if (n == 0 || stopped) return;
    total += n;
    if (count && first + count == from) {
      count += n;
      return;
    }
    if (count && !emit(ctx, first, count)) stopped = true;
    first = from;
    count = n;
  }
  bool flush() {
    if (!stopped && count && !emit(ctx, first, count)) stopped = true;
    count = 0;
    return !stopped;
  }
};

// The old lines in [from, to) but those of rows [r0, r1) (a Remove's, each inside it, ascending).
void addSkipping(Runs& out, const uint16_t* rowLine, uint32_t r0, uint32_t r1, uint32_t from, uint32_t to) {
  for (uint32_t r = r0; r < r1; ++r) {
    out.add(from, rowLine[r] - from);
    from = rowLine[r] + 1u;
  }
  out.add(from, to - from);
}

}  // namespace

bool canMove(const BitSet& ticks, uint32_t rows, bool up) {
  for (uint32_t i = 0; i + 1 < rows; ++i) {
    const bool a = ticks.get(i), b = ticks.get(i + 1);
    if (up ? (b && !a) : (a && !b)) return true;
  }
  return false;
}

uint32_t planMove(const BitSet& ticks, uint32_t rows, bool up, uint16_t* order, uint32_t* lo, uint32_t* hi) {
  for (uint32_t i = 0; i < rows; ++i) order[i] = static_cast<uint16_t>(i);
  // The ticks are read by old row: they travel with their rows (the canvas keys them by track),
  // so a row the loop has just moved is read as itself at its new place.
  if (up) {
    for (uint32_t i = 1; i < rows; ++i) {
      if (ticks.get(order[i]) && !ticks.get(order[i - 1])) {
        const uint16_t t = order[i - 1];
        order[i - 1] = order[i];
        order[i] = t;
      }
    }
  } else if (rows >= 2) {
    for (uint32_t i = rows - 1; i-- > 0;) {  // rows - 2 down to 0
      if (ticks.get(order[i]) && !ticks.get(order[i + 1])) {
        const uint16_t t = order[i + 1];
        order[i + 1] = order[i];
        order[i] = t;
      }
    }
  }
  uint32_t changed = 0, first = 0, last = 0;
  for (uint32_t i = 0; i < rows; ++i) {
    if (order[i] == i) continue;
    if (changed++ == 0) first = i;
    last = i;
  }
  if (lo) *lo = first;
  if (hi) *hi = last;
  return changed;
}

void moveTicks(BitSet& ticks, uint32_t rows, bool up) {
  if (up) {
    for (uint32_t i = 1; i < rows; ++i) {
      if (ticks.get(i) && !ticks.get(i - 1)) {
        ticks.set(i - 1, true);
        ticks.set(i, false);
      }
    }
  } else if (rows >= 2) {
    for (uint32_t i = rows - 1; i-- > 0;) {
      if (ticks.get(i) && !ticks.get(i + 1)) {
        ticks.set(i + 1, true);
        ticks.set(i, false);
      }
    }
  }
}

uint32_t tickedMoved(const BitSet& ticks, uint32_t lo, uint32_t hi) {
  uint32_t n = 0;
  for (uint32_t i = lo; i <= hi && i < ticks.size(); ++i) {
    if (ticks.get(i)) ++n;
  }
  return n;
}

uint32_t revealAfterMove(const BitSet& ticks, bool up, uint32_t lo, uint32_t hi, uint32_t first, uint32_t last) {
  const uint32_t none = up ? lo : hi;
  if (lo > hi || first > last) return none;
  // A moved ticked row on screen: the move's leading one (up: the topmost).
  uint32_t at = 0;
  bool found = false;
  const uint32_t a = first > lo ? first : lo;
  const uint32_t b = last < hi ? last : hi;
  for (uint32_t k = 0; a <= b && k <= b - a; ++k) {
    const uint32_t i = up ? a + k : b - k;
    if (ticks.get(i)) {
      at = i;
      found = true;
      break;
    }
  }
  if (!found) {
    // None: the nearest above the screen and below it.
    uint32_t above = 0, below = 0;
    bool hasAbove = false, hasBelow = false;
    for (uint32_t i = first < hi + 1u ? first : hi + 1u; i-- > lo;) {
      if (ticks.get(i)) {
        above = i;
        hasAbove = true;
        break;
      }
    }
    for (uint32_t i = last + 1u > lo ? last + 1u : lo; i <= hi; ++i) {
      if (ticks.get(i)) {
        below = i;
        hasBelow = true;
        break;
      }
    }
    if (!hasAbove && !hasBelow) return none;
    const bool takeAbove =
        hasAbove && (!hasBelow || first - above < below - last || (first - above == below - last && up));
    at = takeAbove ? above : below;
  }
  // Its block's leading edge (in the places that changed).
  if (up) {
    while (at > lo && ticks.get(at - 1)) --at;
  } else {
    while (at < hi && ticks.get(at + 1)) ++at;
  }
  return at;
}

uint32_t planRemove(const BitSet& ticks, uint32_t rows, uint16_t* order) {
  uint32_t k = 0;
  for (uint32_t r = 0; r < rows; ++r) {
    if (!ticks.get(r)) order[k++] = static_cast<uint16_t>(r);
  }
  return k;
}

uint32_t runs(const uint16_t* rowLine, uint32_t rows, uint32_t lines, const uint16_t* order, uint32_t m,
              const BitSet* removed, uint16_t* newRowLine, EmitFn emit, void* ctx) {
  // Everything checked before the first run: a refusal writes nothing.
  if (!emit || m > rows || (rows && !rowLine)) return kNoRuns;
  for (uint32_t r = 0; r < rows; ++r) {
    if (rowLine[r] >= lines || (r && rowLine[r] <= rowLine[r - 1])) return kNoRuns;
  }
  if (removed) {
    // A Remove: the kept rows ascending, exactly the unticked ones (every row it skips ticked).
    if (m + removed->count() != rows) return kNoRuns;
    uint32_t next = 0;  // the first old row not yet accounted for
    for (uint32_t i = 0; i < m; ++i) {
      const uint32_t r = rowAt(order, i);
      if (r >= rows || r < next || removed->get(r)) return kNoRuns;
      for (; next < r; ++next) {
        if (!removed->get(next)) return kNoRuns;
      }
      next = r + 1;
    }
    for (; next < rows; ++next) {
      if (!removed->get(next)) return kNoRuns;
    }
  } else {
    if (m != rows) return kNoRuns;
    for (uint32_t i = 0; i < m; ++i) {
      if (rowAt(order, i) >= rows) return kNoRuns;
    }
  }

  Runs out{emit, ctx};
  for (uint32_t i = 0; i < m && !out.stopped; ++i) {
    const uint32_t r = rowAt(order, i);
    // Its segment: from the line after the previous kept row's (in the old order: the rows right
    // before it a Remove takes are passed, their lines skipped) through its own.
    uint32_t p = r;
    while (p > 0 && removed && removed->get(p - 1)) --p;
    addSkipping(out, rowLine, p, r, p ? rowLine[p - 1] + 1u : 0u, rowLine[r] + 1u);
    if (newRowLine) newRowLine[i] = static_cast<uint16_t>(out.total - 1);
  }
  // The tail: the lines after the last kept row's (a Remove's rows after it skipped).
  uint32_t q = rows;
  while (q > 0 && removed && removed->get(q - 1)) --q;
  addSkipping(out, rowLine, q, rows, q ? rowLine[q - 1] + 1u : 0u, lines);
  if (!out.flush()) return kNoRuns;
  return out.total;
}

uint32_t rowsDigest(const uint32_t* ids, uint32_t n) {
  uint32_t h = 2166136261u;  // FNV-1a's offset basis
  for (uint32_t i = 0; i < n; ++i) {
    uint32_t v = ids[i];
    for (int b = 0; b < 4; ++b) {
      h ^= v & 0xFFu;
      h *= 16777619u;
      v >>= 8;
    }
  }
  return h;
}

}  // namespace playlistedit
