// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// What a recount still owes the glass (ui/ListView::recountStaged(),
// stageStep()): a list whose rows changed under it (a stats page's ask
// landing, a tray's tap) is not drawn again whole. The items that changed
// are pushed in place one a pass: the lead item first, then the stale
// positions top first, then the empty line (LISTENING-STATS.md 7.2 item 4:
// never the whole band in one pass). Which positions are stale is
// listlayout::staging()'s; what a recount owes on top of one before it, and
// in what order it is paid, is here. With ListBand, the fourth part of
// making the list's decisions testable: the rules as they were in ListView.
#pragma once
#include <cstdint>

#include "ListLayout.h"

namespace liststage {

// What is owed. (ui/ListView keeps it in bytes of its own, its size being
// pinned: it hands them in and takes them back.)
struct Owed {
  bool lead = false;   // the lead item (item 0), first
  uint32_t next = 0;   // then `left` positions from this one (item indexes), top first
  uint8_t left = 0;    // (positions on screen: five at the most)
  bool empty = false;  // then the empty line
  // Or the whole band, a row a pass: a recount that has to move the list
  // further than a frame's step (listlayout::Way::Band). Every line on
  // screen is drawn again by it, so nothing else is owed with it.
  bool band = false;
};

// Something is owed in place (not the band: that is a jump's).
constexpr bool staged(const Owed& o) { return o.lead || o.left > 0 || o.empty; }

// What a pass pushes.
enum class What : uint8_t { None, Lead, Position, EmptyLine };
struct Step {
  What what = What::None;
  uint32_t item = 0;  // Lead: 0; Position: its item index (one past the items is the ground, cleared)
};

// The next to push, taken off what is owed: the lead item, then the
// positions top first, then the empty line.
constexpr Step take(Owed& o) {
  Step s;
  if (o.lead) {
    o.lead = false;
    s.what = What::Lead;
  } else if (o.left > 0) {
    --o.left;
    s.what = What::Position;
    s.item = o.next++;
  } else if (o.empty) {
    o.empty = false;
    s.what = What::EmptyLine;
  }
  return s;
}

// A run of positions (item indexes): [first, end), none when first == end.
struct Run {
  uint32_t first = 0, end = 0;
};

// `r` with the positions [a, b) owed as well, those of them on screen
// ([onTop, onEnd)): one run from the first to the last (a superset, never a
// miss).
constexpr Run joined(Run r, uint32_t a, uint32_t b, uint32_t onTop, uint32_t onEnd) {
  if (a < onTop) a = onTop;
  if (b > onEnd) b = onEnd;
  if (a >= b) return r;
  const bool none = r.first == r.end;
  return Run{none ? a : (r.first < a ? r.first : a), none ? b : (r.end > b ? r.end : b)};
}

// A recount over the band drawn at `drawn` (`height` lines of it), with
// what one before it still owed: what is owed now. `s`: what this recount
// makes stale (listlayout::staging()). What was owed stays owed, for those
// positions show what was there before both: a band owed and not begun
// owes every position on screen; positions owed, those of them still on
// screen (one the list moved off came back from a slot rendered since: as
// new). `covered`: the list has no items now and the source's empty state
// covers the band whole when it is drawn, last: the ground under it isn't
// filled a position a pass first. `emptyLine`: the list has no rows, and its
// empty line (or its empty state) is drawn after the positions.
constexpr Owed recount(const Owed& before, const listlayout::Staging& s, int32_t drawn, int32_t height, bool covered,
                       bool emptyLine) {
  const auto onTop = static_cast<uint32_t>(drawn / ListLayout::kPitch);
  const auto onEnd = static_cast<uint32_t>((drawn + height + ListLayout::kPitch - 1) / ListLayout::kPitch);
  Run r{s.first, s.end};
  if (before.band) r = joined(r, onTop, onEnd, onTop, onEnd);
  if (before.left > 0) r = joined(r, before.next, before.next + before.left, onTop, onEnd);
  Owed o;
  o.lead = before.lead || s.lead;
  if (covered) {
    r = Run{};
    o.lead = false;
  }
  o.next = r.first;
  o.left = static_cast<uint8_t>(r.end - r.first);
  o.empty = emptyLine;
  return o;
}

// The lead item's sprite keeps its picture across a recount: a lead item
// before and after, of the same kind, its picture unchanged and the rows'
// width too. (Every other sprite is rendered again when next needed: one
// rendered ahead, off screen, holds the old picture too.)
inline bool leadKept(const ListLayout& from, const ListLayout& to, bool leadChanged, bool edgeChanged) {
  return from.leads() > 0 && to.leads() > 0 && from.item(0).kind == to.item(0).kind && !leadChanged && !edgeChanged;
}

}  // namespace liststage
