// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once

#include "FilterGrid.h"

// The Library's views as tiles (the playlists design's B, picked
// 2026-12-07; the design canvas's BOpen frame): the root header's view pill
// (lib/core/SearchLayout) opens them over the list's band, y 72-239 (the
// overlays' panel, its top 168 rows). Two columns of three tiles, 149 x 50
// px, radius 10, at x 8 and 163, y 76, 130 and 184, in this order:
//   Artists   | Albums
//   Playlists | Folders
//   Stats     | (none)
// Playlists is live since the playlists work's step 2a (this player's
// playlists), the sixth slot is kept for Tracks (a title sort the index
// doesn't have yet). A tile: its icon centred 20 px in, its label from 38
// px (Bold, else Small, in kLabelRoom), the list's row count under it
// (Small); Stats has no count, its label on the tile's middle. The view
// shown has a 2 px ring in the accent (the sleep sheet's running choice's
// look); a press, the accent and DARK (the jump grid's keys').
//
// Hits: y reads true (TouchCalibration), so the rows split at their gaps'
// middles (y 128 and 182), the first from the header's rule (y 72), the
// last to the screen's bottom; the columns at their gap's middle, x 160
// (`skewed`, no touch correction saved: right by filtergrid::skew(), 166,
// as every split does), a reading clamped at the right edge the right
// column. Above y 72 (the header: the pill, the search button) is outside
// the tiles: it closes them. Portable, host-tested (test_ui_library).
namespace viewtiles {

inline constexpr int kTop = 72;  // the panel's top: the list's band (to the screen's bottom)
inline constexpr int kCols = 2, kRows = 3, kSlots = kCols * kRows;
inline constexpr int kX0 = 8, kX1 = 163, kW = 149;
inline constexpr int kY0 = 76, kPitchY = 54, kH = 50, kR = 10;
inline constexpr int kRing = 2;  // the view shown: its ring, px

enum Slot : int { kArtists = 0, kAlbums = 1, kPlaylists = 2, kFolders = 3, kStats = 4, kSpare = 5 };

constexpr int tileX(int slot) { return slot % kCols ? kX1 : kX0; }
constexpr int tileY(int slot) { return kY0 + (slot / kCols) * kPitchY; }

// Inside a tile, from its top-left.
inline constexpr int kIconX = 20, kIconY = kH / 2;     // the icon's centre (22 px at most: kFolder, kPlaylist)
inline constexpr int kLabelX = 38;                     // the label's start
inline constexpr int kLabelRoom = kW - kLabelX - 6;    // 105: Bold, else Small
inline constexpr int kLabelY = 17, kCountY = 35;       // with a count: the two lines' centres
inline constexpr int kLabelOnlyY = kH / 2;             // without one

// A Library view (the root's LibrarySegment: 0 Artists, 1 Albums, 2
// Folders, 3 Playlists; the value NVS "ui"/"lib_view" keeps) and its
// tile; -1 none.
constexpr int segmentOf(int slot) {
  return slot == kArtists ? 0 : slot == kAlbums ? 1 : slot == kFolders ? 2 : slot == kPlaylists ? 3 : -1;
}
constexpr int slotOf(int segment) {
  return segment == 0   ? kArtists
         : segment == 1 ? kAlbums
         : segment == 2 ? kFolders
         : segment == 3 ? kPlaylists
                        : -1;
}

// The splits (above).
inline constexpr int kColSplit = (kX0 + kW + kX1) / 2;                  // 160
inline constexpr int kRowSplit1 = (kY0 + kH + kY0 + kPitchY) / 2;       // 128
inline constexpr int kRowSplit2 = kRowSplit1 + kPitchY;                 // 182
constexpr int colSplit(bool skewed) { return kColSplit + (skewed ? filtergrid::skew(kColSplit) : 0); }
// The slot a reading at (x, y) is on; -1 above the panel (outside: close).
constexpr int slotAt(int x, int y, bool rightEdge, bool skewed) {
  return y < kTop ? -1
                  : (y < kRowSplit1 ? 0 : y < kRowSplit2 ? kCols : 2 * kCols) +
                        (rightEdge || x >= colSplit(skewed) ? 1 : 0);
}

static_assert(kX1 + kW == 312, "the right column ends where the root header's plate does, 2 px in");
static_assert(tileY(kSlots - 1) + kH <= 240, "the last row is on the screen");
static_assert(kY0 > kTop, "the first row is under the header's rule");
static_assert(kH >= 40, "a tile is no shorter than the 40 px every sheet row keeps");
static_assert(kLabelRoom >= 102, "Japanese's アーティスト (102 px) stays Bold");
static_assert(kIconX + 11 < kLabelX, "Folders' and Playlists' 22 px icons clear the label");
static_assert(segmentOf(slotOf(0)) == 0 && segmentOf(slotOf(1)) == 1 && segmentOf(slotOf(2)) == 2 &&
                  segmentOf(slotOf(3)) == 3,
              "every view has its tile");

}  // namespace viewtiles
