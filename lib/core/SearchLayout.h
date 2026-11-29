// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstdint>

#include "FilterGrid.h"
#include "UiText.h"

// The Library's search as numbers: the letter grid's keys and their hits,
// the keys page's header (the back zone, the field, the count pill), and
// the Library root's header that leads there (the search button, the three
// segments, their hits, the Albums segment's mood-filter dot). ui/SearchPage
// and ui/LibraryPage draw them; the jump grid (ui/Overlays) shares the
// keys' look and their numbers.
//
// The keys: the jump grid's geometry (JumpGrid's 44 x 41 cells from (6,
// 74)): key c (0-27) is 40 x 37, radius 8, at x 8 + 44 (c % 7), y 76 + 41
// (c / 7): 'A'-'Z', then the space and delete (librarysearch's live bits
// have the same numbers). Hits: the rows split at y 115, 156 and 197, the
// first from the header's rule (y 72), the last to the screen's bottom; two
// columns split at their gap's middle (6 + 44 k: 50, 94, 138, 182, 226 and
// 270), so a calibrated panel, which reads true, keeps every key's whole
// width its own. With no touch correction saved (`skewed`: the panel may
// read right, as TouchCalibration's lab panel does, ~+20 px at x 190 and
// +35-45 px from 240) the splits move right by filtergrid::skew(): 50, 94,
// 138, 188, 239 and 283, each key's centre its own on that panel and on a
// true one (a skewed split on a calibrated panel would put the left 10 px
// of F, M, T, the space and delete on the key before them). The first
// column from the left edge (a reading there saturates at 0), the last to
// the right edge (a clamped reading is it, wherever it was corrected to).
//
// The keys page's header (y 36-71; strip coordinates, y 0-35): the "‹" at
// (14, 17), its zone x 0-55 (Header::hit()'s, the toast's pass-through);
// the field, fillRoundRect(32, 4, w, 28, 10), 216 wide, shrinking to end 4
// px before a wider pill: the magnifier 9 px in (its 14 px centred on y
// 17), the query (Bold) 6 px after it, its end shown when it is too long
// ("…" and the tail), a 2 x 18 caret (y 8-25) 1 px after it; empty, the
// caret at the text's start and the placeholder (Body) 2 px after it; the
// text's room ends 9 px before the field's end. The count pill, only with a
// query: the count (Bold) and a chevron, as wide as the count and
// uitext::kHeaderPillPad and kHeaderChevronW, ending at x 314 (y 5, 26
// tall, radius 13), hit from x 240 to the edge (uitext::kHeaderPillZoneX).
//
// The Library root's header: the plate fillRoundRect(6, 4, 308, 28, 10)
// holds the search button (26 px, an icon) and Artists | Albums | Folders
// (100, 99 and 73 px), 2 px apart, from x 8 to 311. The widths are the
// measured rule (test_ui_library): every language's label fits its
// segment less uitext::kSegmentPad in Bold, else Small (Japanese's
// アーティスト needs 96 in Small: Artists stays 100), English's in Bold, and
// the dot (filtergrid::kDotY, kDotD) kept 1 px inside the Albums segment's
// right end clears its label in every language: Russian's "Альбомы" (83 px
// in Bold) needs 99 px there, and any narrower width puts a label on it
// (Spanish's "Álbumes", 77, under 93; English's "Albums", 66, under 81,
// where the others fall to Small), so Albums and Folders can't be equal.
// A tap's zone: the button from x 0 to its gap's middle, each segment to
// the next gap's middle (`skewed`, no touch correction saved: moved right
// by skew(), as the keys' splits), a reading clamped at the right edge
// Folders. Portable, host-tested (test_ui_library).
namespace searchlayout {

// ---- the keys ----
inline constexpr int kCols = 7, kRows = 4, kKeys = kCols * kRows;
inline constexpr int kSpaceKey = 26, kDeleteKey = 27;
inline constexpr int kKeyW = 40, kKeyH = 37, kKeyR = 8;
inline constexpr int kPitchX = 44, kPitchY = 41;
inline constexpr int kKeysX = 8, kKeysY = 76;  // key 0's top-left
inline constexpr int kGridTop = 72;            // the page's band: y 72-239, all of it the page's
inline constexpr int kScreenW = 320, kScreenH = 240;

constexpr int keyX(int c) { return kKeysX + kPitchX * (c % kCols); }
constexpr int keyY(int c) { return kKeysY + kPitchY * (c / kCols); }
// What a key types ('a'-'z', the space), 0 for delete; and the key of a
// character (-1: none).
constexpr char keyChar(int c) { return c >= 0 && c < 26 ? static_cast<char>('a' + c) : c == kSpaceKey ? ' ' : 0; }
constexpr int keyOf(char ch) { return ch >= 'a' && ch <= 'z' ? ch - 'a' : ch == ' ' ? kSpaceKey : -1; }
// Its live bit (librarysearch::Search::live()).
constexpr uint32_t keyBit(int c) { return 1u << c; }

// Column k (1-6) starts here for a hit (`skewed`: no touch correction
// saved, Input::calibrated() false); row k (1-3) here.
constexpr int colSplit(int k, bool skewed) {
  return kKeysX - 2 + kPitchX * k + (skewed ? filtergrid::skew(kKeysX - 2 + kPitchX * k) : 0);
}
constexpr int rowSplit(int k) { return kKeysY - 2 + kPitchY * k; }
// The key a reading at (x, y) is (`rightEdge`: clamped at the right edge,
// InputEvent::atRightEdge(); `skewed` as colSplit()'s); -1 above the band.
constexpr int keyAt(int x, int y, bool rightEdge, bool skewed) {
  if (y < kGridTop) return -1;
  int row = 0;
  while (row < kRows - 1 && y >= rowSplit(row + 1)) ++row;
  int col = 0;
  if (rightEdge) {
    col = kCols - 1;
  } else {
    while (col < kCols - 1 && x >= colSplit(col + 1, skewed)) ++col;
  }
  return row * kCols + col;
}

// ---- the keys page's header (strip coordinates: the screen's y less 36) ----
inline constexpr int kBackZoneX = 56;  // a reading left of it is "‹"
inline constexpr int kBackX = 14, kBackY = 17;
inline constexpr int kFieldX = 32, kFieldY = 4, kFieldW = 216, kFieldH = 28, kFieldR = 10;
inline constexpr int kFieldPad = 9;     // the magnifier this far in; the text's room ends this far from the end
inline constexpr int kFieldIconW = 14;  // the magnifier (ui/Icons' kSearch)
inline constexpr int kFieldIconY = 17;
inline constexpr int kFieldTextGap = 6;
inline constexpr int kFieldTextX = kFieldX + kFieldPad + kFieldIconW + kFieldTextGap;  // 61
inline constexpr int kFieldTextY = 17;
inline constexpr int kCaretW = 2, kCaretY = 8, kCaretH = 18, kCaretGap = 1;
inline constexpr int kPlaceholderGap = 2;  // the placeholder after the caret
inline constexpr int kPillRight = 314, kPillY = 5, kPillH = 26, kPillR = 13;
inline constexpr int kPillTextPad = 12;  // the count from the pill's left; the chevron 6 px after it
inline constexpr int kPillChevronGap = 6;
inline constexpr int kPillGap = 4;  // between the field and a pill that reaches it
inline constexpr int kRuleY = 34;   // the 2 px accent rule

// The pill's width for a count `textW` px wide (Bold), and its x.
constexpr int pillW(int textW) { return textW + uitext::kHeaderPillPad + uitext::kHeaderChevronW; }
constexpr int pillX(int w) { return kPillRight - w; }
// Its chevron's centre (kChevronRight, 6 x 10) on y 18.
constexpr int pillChevronX(int x, int textW) { return x + kPillTextPad + textW + kPillChevronGap + 3; }
// The field's width beside a pill `w` px wide (0: none).
constexpr int fieldW(int w) {
  return w <= 0 || pillX(w) - kPillGap - kFieldX >= kFieldW ? kFieldW : pillX(w) - kPillGap - kFieldX;
}
// The query's room in a field `fw` px wide (the caret after it); the
// caret's x after a query `textW` px wide (0: empty, at the text's start).
constexpr int textRoom(int fw) { return kFieldX + fw - kFieldPad - kFieldTextX - kCaretGap - kCaretW; }
constexpr int caretX(int textW) { return textW > 0 ? kFieldTextX + textW + kCaretGap : kFieldTextX; }
// The placeholder (Body, the query empty: no pill) and its room.
inline constexpr int kPlaceholderX = kFieldTextX + kCaretW + kPlaceholderGap;  // 65
inline constexpr int kPlaceholderW = kFieldX + kFieldW - kFieldPad - kPlaceholderX;  // 174
static_assert(kPlaceholderW == uitext::kSearchPlaceholderW, "search.placeholder's room is the field's");
// What a reading in the header row hits: 1 "‹", 2 the pill (`pill`: one is
// drawn), 0 nothing (the field is no control).
enum Hit : int { kHitNone = 0, kHitBack = 1, kHitPill = 2 };
constexpr int headerHit(int x, bool rightEdge, bool pill) {
  return x < kBackZoneX ? kHitBack : pill && (x >= uitext::kHeaderPillZoneX || rightEdge) ? kHitPill : kHitNone;
}

// ---- the Library root's header (strip coordinates) ----
inline constexpr int kPlateX = 6, kPlateY = 4, kPlateW = 308, kPlateH = 28, kPlateR = 10;
inline constexpr int kButtonX = 8, kButtonW = 26;
inline constexpr int kRootGap = 2;
inline constexpr int kSegmentWs[3] = {100, 99, 73};  // Artists, Albums, Folders
inline constexpr int kSegmentY = 6, kSegmentH = 24, kSegmentR = 8;  // an active or pressed one's plate
inline constexpr int kLabelY = 18;                                  // the labels' and the icon's centre

constexpr int segmentW(int k) { return kSegmentWs[k]; }
constexpr int segmentX(int k) {
  return k <= 0 ? kButtonX + kButtonW + kRootGap : segmentX(k - 1) + segmentW(k - 1) + kRootGap;
}
// Its label's centre (Fonts' Centre: x + w / 2) and room (Bold, else Small).
constexpr int segmentCentre(int k) { return segmentX(k) + segmentW(k) / 2; }
constexpr int segmentRoom(int k) { return segmentW(k) - uitext::kSegmentPad; }
inline constexpr int kButtonCentre = kButtonX + kButtonW / 2;
// Where zone k ends (one past it): 0 the button, 1-3 a segment.
constexpr int zoneEnd(int k) { return k <= 0 ? kButtonX + kButtonW : segmentX(k - 1) + segmentW(k - 1); }
// Zone k + 1 (k 0-2) starts here: the gap after zone k, its middle
// (`skewed`, no touch correction saved: moved right by skew()).
constexpr int rootSplit(int k, bool skewed) {
  return zoneEnd(k) + 1 + (skewed ? filtergrid::skew(zoneEnd(k) + 1) : 0);
}
// What a tap in the root's header is: 0 the search button, 1 + its segment
// (Artists 1, Albums 2, Folders 3). Every reading is one of them.
constexpr int rootHit(int x, bool rightEdge, bool skewed) {
  return rightEdge || x >= rootSplit(2, skewed) ? 3 : x >= rootSplit(1, skewed) ? 2 : x >= rootSplit(0, skewed) ? 1 : 0;
}
// The dot on Albums (MOOD-FILTERS.md 7.2): filtergrid::kDotD px, 1 px
// inside its right end, at filtergrid::kDotY.
inline constexpr int kDotX = segmentX(1) + segmentW(1) - filtergrid::kDotD - 1;

static_assert(kButtonW >= 26, "the search button is 26 px at least");
static_assert(segmentX(2) + segmentW(2) == kPlateX + kPlateW - 2, "Folders ends 2 px inside the plate, as before");
static_assert(segmentW(0) >= 100, "Artists keeps 100 px: Japanese's アーティスト is 96 in Small");

}  // namespace searchlayout
