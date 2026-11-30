// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// The A-Z rail of a long list sorted by name (ui/ListView): three buttons in
// the column at the list's right edge. An up arrow, the letters' button and
// a down arrow, top to bottom. An arrow's tap takes the list a page its
// way, and held it pages on; the letters' button opens the jump grid (the
// Ui's overlay: '#', A-Z, and a big letter's two-letter starts).
//
// Until 2026-11-30 the column held a thumb to drag (a scrub: every position
// of it a jump of the list, with the letter it was at over the rows). The
// jump grid goes to the places that did, in two taps or three, with nothing
// drawn on the way; the owner had the thumb taken out for it.
//
// Here: where the buttons are in the column and which one a finger is on,
// what each does with the list where it stands, and where a page takes it.
// What a touch on them comes to is ListTouch's. Portable, host-tested
// (test_list_rail).
#pragma once
#include <cstdint>

#include "ListLayout.h"

namespace listrail {

constexpr int kButtons = 3;
constexpr int kUp = 0, kLetters = 1, kDown = 2;

// The column: the screen's last 36 px, beside the rows.
constexpr int kColumnW = listlayout::widthOf(listlayout::Edge::None) - listlayout::widthOf(listlayout::Edge::Rail);

// A button's plate in the column: 30 px of its 36, from x 4; 2 px clear of
// the band's ends and 4 px from the next one.
constexpr int kPlateX = 4, kPlateW = 30, kPlateR = 8;
constexpr int kEndGap = 2, kGap = 4;

struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
};

// Each button has a third of the band (`heightPx`: 168 px, 56 each): its
// zone's first line.
constexpr int zoneTop(int button, int heightPx) { return heightPx * button / kButtons; }

// The button whose zone holds line `y` of the band (0: its first). A
// reading past either end is the end's button.
constexpr int buttonAt(int y, int heightPx) {
  if (heightPx <= 0 || y < 0) return kUp;
  const int b = y * kButtons / heightPx;
  return b >= kButtons ? kButtons - 1 : b;
}

// Its plate, in the column (x from the column's left, y from the band's top).
constexpr Rect plate(int button, int heightPx) {
  const int y0 = zoneTop(button, heightPx) + (button == 0 ? kEndGap : kGap / 2);
  const int y1 = zoneTop(button + 1, heightPx) - (button == kButtons - 1 ? kEndGap : kGap / 2);
  return Rect{kPlateX, y0, kPlateW, y1 > y0 ? y1 - y0 : 0};
}

// The way an arrow goes: -1 up the list, 1 down it; 0: not an arrow.
constexpr int dirOf(int button) { return button == kUp ? -1 : button == kDown ? 1 : 0; }
// ... and the arrow that goes `dir`'s way.
constexpr int arrowOf(int dir) { return dir < 0 ? kUp : kDown; }

// Whether a button does something with the list at `offset`: an arrow while
// there is list its way, the letters' button while its grid has somewhere to
// open (`letters`). One that does nothing is drawn faint and takes no press.
constexpr bool acts(int button, int32_t offset, int32_t maxOffset, bool letters) {
  return button == kUp ? offset > 0 : button == kDown ? offset < maxOffset : button == kLetters && letters;
}

// A page: the rows the band shows whole (4 of 42 px in its 168; one at the
// least), so the row after the last one read is the first of the next page.
constexpr int32_t pagePx(int heightPx, int pitch) {
  const int rows = pitch > 0 ? heightPx / pitch : 0;
  return (rows > 0 ? rows : 1) * pitch;
}

// Where an arrow's page takes the list from `offset`: a page on `dir`'s way,
// on a row (as the list rests), within the list. At the list's end that
// way: where it is.
constexpr int32_t page(int32_t offset, int dir, int32_t maxOffset, int heightPx, int pitch) {
  if (dir == 0 || pitch <= 0) return offset;
  const int32_t to = offset + (dir < 0 ? -pagePx(heightPx, pitch) : pagePx(heightPx, pitch));
  if (to <= 0) return 0;
  if (to >= maxOffset) return maxOffset;
  const int32_t row = (to + pitch / 2) / pitch * pitch;
  return row > maxOffset ? maxOffset : row;
}

// An arrow held (the touch's hold: 500 ms) pages at once and then again
// every kRepeatMs while the finger stays: ten rows a second and some, slow
// enough to see the names go by. (A page is four rows rendered and the band
// drawn in place: 35-50 ms of the loop, 80-100 with an MP3.) `lastMs`: when
// the last page was asked.
// A page asked later in a pass than the pass's own time is not due.
constexpr uint32_t kRepeatMs = 300;
constexpr bool repeatDue(uint32_t nowMs, uint32_t lastMs) {
  return static_cast<int32_t>(nowMs - lastMs) >= static_cast<int32_t>(kRepeatMs);
}

}  // namespace listrail
