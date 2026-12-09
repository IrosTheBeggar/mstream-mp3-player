// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once

#include "FilterGrid.h"

// Where a sheet sits (ui/Overlays' Sheet: a title with a close pill, then
// rows, from the bottom of the screen): every row kRowH, the 40 px touch
// minimum, however many rows. Up to 3 rows it stays in the list's band
// (from y 72; 3 rows from y 80: the Library's long-press sheet). A 4-row
// sheet rises into the header row (from y 40), as the dialog and the jump
// grid do, never onto the tab bar: Now Playing's navigation menu ("Add to
// playlist…" its first row, the Go to rows where a 3-row sheet has them:
// docs/QUEUE-MODES.md), its playback menu (its 4th row Auto DJ) and the
// Library's long-press sheet on a track the Auto DJ index knows ("Auto DJ
// from here" its first row: the three below stay where a 3-row sheet has
// them); kMaxRows is 4. A 4 px margin keeps its last row off the touch
// strip. The panel sprite the sheets are drawn in (overlaysBegin()) is
// kPanelH tall: the content area, the tallest any overlay needs. A row's
// label (Body) starts 16 px in; its detail (Small, dim) is right-aligned
// 16 px from the edge, in what the label leaves less 16 px between
// (detailRoom()), or under the label when it doesn't fit there
// (detailOnTwoLines()). The Library's long-press sheets end in a split
// row, "+ Queue | + Playlist…": two halves, each its own answer (answer(),
// below). Portable, host-tested (test_ui_nav, test_ui_library,
// test_ui_playlists).
namespace sheet {

inline constexpr int kScreenW = 320;
inline constexpr int kScreenH = 240;
inline constexpr int kContentY = 36;  // below the tab bar
inline constexpr int kTitleH = 36;
inline constexpr int kRowH = 40;
inline constexpr int kMaxRows = 4;
inline constexpr int kMargin = 4;
inline constexpr int kPanelH = kScreenH - kContentY;  // 204
// The title (Small, dim): from x 16 to 8 px before the ✕ pill's hit area
// (x 250 to the edge).
inline constexpr int kTitleW = 226;

// The sheet's height with `rows` rows (title, rows, margin).
constexpr int height(int rows) { return kTitleH + rows * kRowH + kMargin; }
// Its top on the screen.
constexpr int top(int rows) { return kScreenH - height(rows); }
// The room a row's detail has beside a label `labelW` px wide
// (Sheet::render() draws it there; Now Playing cuts the folder, the artist's
// name and the album's to it).
constexpr int detailRoom(int labelW) { return kScreenW - 16 - (16 + labelW + 16); }
// A detail (`detailW` px, Small) that doesn't fit whole beside its label
// (or with kMinDetailRoom px or less there) is drawn under it, never cut:
// the label centred on y kTwoLineLabelY of the row, the detail (Small, dim)
// on kTwoLineDetailY, both from x 16, kTwoLineW wide, as a list's two-line
// row (ui/ListView::lines()). Spanish's "Fin de la cola" under
// "Temporizador de apagado", German's "der laufende Titel bleibt" under
// "Alles danach entfernen". A label that leaves it room keeps one line, as
// every English one does.
inline constexpr int kMinDetailRoom = 24;
inline constexpr int kTwoLineW = kScreenW - 32;
inline constexpr int kTwoLineLabelY = 13, kTwoLineDetailY = 31;
constexpr bool detailOnTwoLines(int labelW, int detailW) {
  return detailW > detailRoom(labelW) || detailRoom(labelW) <= kMinDetailRoom;
}

// The split row (the Library tab's long-press sheets' last: "+ Queue | + Playlist…", the
// playlists design's Hold frame, Library.dc.html:286-294): two halves at x kSplitX, each label
// centred in its half in kSplitLabelW (Body, else Small; the canvas's 144: 8 px clear of the
// half's edges), a 1 px rule between them on the row's y kSplitRuleY to + kSplitRuleH, the pressed
// half ROW_SEL. A touch is on the right half from splitAt() (`skewed`: no touch correction saved,
// right by filtergrid::skew(), 166, as the house's other splits), or a clamped right-edge reading;
// it answers n, one past the last row's n - 1: kAnswers, a bit each in the Ui's stays and leaves
// bytes. The left half answers n - 1, as the whole row did.
inline constexpr int kSplitX = kScreenW / 2;  // 160: halves 0-159 and 160-319
inline constexpr int kSplitLabelW = 144;
inline constexpr int kSplitRuleY = 9, kSplitRuleH = 23;
inline constexpr int kAnswers = kMaxRows + 1;  // a row, or a split row's right half
constexpr int splitAt(bool skewed) { return kSplitX + (skewed ? filtergrid::skew(kSplitX) : 0); }
// The answer of a touch at x on row `row` of an n-row sheet.
constexpr int answer(int row, int n, bool split, int x, bool rightEdge, bool skewed) {
  return split && row == n - 1 && (rightEdge || x >= splitAt(skewed)) ? n : row;
}

static_assert(top(kMaxRows) >= kContentY, "a sheet never covers the tab bar");
static_assert(height(kMaxRows) <= kPanelH, "the panel sprite holds the tallest sheet");
static_assert(kSplitLabelW + 2 * 8 <= kSplitX, "a half's label keeps 8 px clear of its edges");
static_assert(kAnswers <= 8, "the Ui keeps a bit an answer in a byte");

}  // namespace sheet
