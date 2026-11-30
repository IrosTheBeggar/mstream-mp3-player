// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// A list's band drawn in place a row a pass, and the letter of the A-Z rail
// under a scrub (ui/ListView::startBand(), bandStep(), scrub()). With
// ListStage, the fourth part of making the list's decisions testable (after
// RowSlots, ListFrames and ListTouch): the rules as they were in ListView,
// which holds the Band and draws what they say.
//
// Every position a scrub asks for is a jump: the band's 168 lines drawn
// again in place, 35-47 ms with nothing playing and 80-100 ms with an MP3
// (MEASURED). Drawn in one go, that was the loop standing still: no touch
// read, the thumb at 10-19 frames a second. So under a finger on the rail
// (and for a recount that has to move the list) the band is drawn a row a
// loop pass: the row's render and its push, then the loop's pass (the
// finger read, the thumb drawn where it is now), then the next row. The
// band takes as long as it did; the thumb never waits for it. (Whether a
// jump is drawn so is listframes::bandInRows(); when the next band is due
// under a scrub is ScrubPacer's.)
#pragma once
#include <cstdint>

#include "ListFrames.h"
#include "ListLayout.h"
#include "VScrollMap.h"

namespace listband {

using listframes::Touch;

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

// Before a band's row, the thumb where the finger is now: the finger is on
// the rail, the rail is wanted and has a sprite, and it isn't drawn for
// where the finger is (`railOffset`: the offset the rail on the glass was
// drawn for). In every pass of the band, a frame due by the frame clock or
// not: the thumb is the rows of the rail it left and takes, under a
// millisecond of the bus, and it is what the finger holds. Until 2026-11-29
// it waited for the frame clock, and about a fifth of a band's passes went
// without it. MEASURED on the Core2 (a
// scripted finger down the Albums rail of a 1,761-album library and back,
// twice each way): in 1 s the thumb 39 times a second before and 50 since,
// a band 53 ms for 55; with an MP3 decoding 21 for 27, a band about 103 ms
// either way. In 3 s (the finger a pixel every 20 ms) 37 for 42, and 23
// for 29. The owner's hand, that day, with the two side by side: "feels
// better".
constexpr bool thumbFirst(Touch touch, bool railSprite, bool railWanted, int32_t railOffset, int32_t finger) {
  return touch == Touch::Rail && railSprite && railWanted && railOffset != finger;
}

// ---- the rail's letter ----

// The data row whose letter the rail's thumb shows with the list at
// `offset`: the row of the item at the band's top. A lead item or a top bar
// reads the first row's (reaching one under a scrub is no new letter:
// Artists' entry row, Albums' Filters row, the Folders root's bar).
inline uint32_t railRow(const ListLayout& layout, int32_t offset) {
  const int32_t item = offset > 0 ? offset / ListLayout::kPitch : 0;
  const ListLayout::Item it = layout.item(static_cast<uint32_t>(item));
  return it.row >= 0 ? static_cast<uint32_t>(it.row) : 0u;
}

// A scrub reaches the letter `key`, the last it showed being `shown` (-1:
// none yet, the finger has just landed): a tick at each new one, but not
// for the first.
constexpr bool letterTicks(int shown, int key) { return key != shown && shown >= 0; }

}  // namespace listband
