// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// A list's band drawn in place a row a pass (ui/ListView::startBand(),
// bandStep()). With ListStage, the fourth part of making the list's
// decisions testable (after RowSlots, ListFrames and ListTouch): the rules
// as they were in ListView, which holds the Band and draws what they say.
//
// A jump further than a move is the band's 168 lines drawn again in place,
// 35-47 ms with nothing playing and 80-100 ms with an MP3 (MEASURED). Drawn
// in one go, that is the loop standing still: no touch read. So for a
// recount that has to move the list the band is drawn a row a loop pass:
// the row's render and its push, then the loop's pass (the finger read),
// then the next row. The band takes as long as it did. (Whether a jump is
// drawn so is listframes::bandInRows(). Until 2026-11-30 the A-Z rail's
// scrub was drawn so too, a band at every position of its thumb; the rail
// is three buttons since, lib/core ListRail, and a page of its arrows has
// its rows rendered first: listframes::pageInPlace().)
#pragma once
#include <cstdint>

#include "ListLayout.h"
#include "VScrollMap.h"

namespace listband {

// A band being drawn a row a pass: what is left of it.
struct Band {
  bool active = false;
  int32_t from = 0, off = 0;  // the offset on the glass before it, and the one it draws
  // Its plan (the scroll map's, in place): the band's lines top to bottom on
  // screen, in two spans where the GRAM wraps under it.
  VScrollMap::Span span[VScrollMap::kMaxSpans];
  int spans = 0, at = 0;  // ... how many, and the one being drawn
  int32_t line = 0;       // the next content line
  // For the frame's report: when its first row began, its rows rendered and
  // what they took.
  uint32_t startUs = 0, renders = 0, renderUs = 0;
};

// A band at `off` begins, the glass showing `from`: its plan is in b.span,
// `spans` of them (b fresh but for that). False: no plan, nothing to draw.
inline bool begin(Band& b, int spans, int32_t from, int32_t off, uint32_t nowUs) {
  b.spans = spans;
  if (spans <= 0) return false;
  b.active = true;
  b.from = from;
  b.off = off;
  b.line = b.span[0].contentY;
  b.startUs = nowUs;
  return true;
}

// The band's next piece: from its line to the end of that line's item (a
// row), or of the span (the band's foot, or the GRAM's wrap).
inline VScrollMap::Span piece(const Band& b) {
  const VScrollMap::Span& span = b.span[b.at];
  const int32_t end = span.contentY + span.h;
  const int32_t c = b.line;
  const int32_t itemEnd = c >= 0 ? (c / ListLayout::kPitch + 1) * ListLayout::kPitch : 0;
  VScrollMap::Span p;
  p.contentY = c;
  p.gramY = span.gramY + (c - span.contentY);
  p.h = (end < itemEnd ? end : itemEnd) - c;
  return p;
}

// That piece is on the glass: the band's line after it. True: it was the
// band's last.
inline bool drawn(Band& b, const VScrollMap::Span& p) {
  const VScrollMap::Span& span = b.span[b.at];
  b.line = p.contentY + p.h;
  if (b.line < span.contentY + span.h) return false;
  if (++b.at < b.spans) {
    b.line = b.span[b.at].contentY;
    return false;
  }
  b.active = false;
  return true;
}

}  // namespace listband
