// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstdint>

#include "FilterGrid.h"
#include "UiText.h"

// The Library's search as numbers: the letter grid's keys and their hits;
// the other boards the Output tab's Search keys picks (the phone keys, the
// smart keys and QWERTY, each in its own section below) and the key ids
// every board shares; the keys page's header (the back zone, the field,
// the count pill); the name pad's header (searchlayout::name, ui/NamePad:
// the keys page's, Save in the count pill's place); and the Library root's
// header that leads there (the search button, the view pill, their hits,
// the mood-filter dot; the tiles the pill opens are lib/core/ViewTiles').
// ui/SearchPage, ui/NamePad and ui/LibraryPage draw them; the jump grid
// (ui/Overlays) shares the letter grid's look and its numbers.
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
// holds the search button (26 px, an icon) and the view pill, 2 px apart,
// from x 8 to 311 (until 2026-12, Artists | Albums | Folders segments of
// 100, 99 and 73 px there: the playlists design's B, picked 2026-12-07,
// put one pill in their place, as a fourth segment couldn't fit). The pill
// shows the view (its icon, its label, the list's row count) and a caret;
// a tap opens the view tiles (lib/core/ViewTiles). The rule (test_ui_
// library): every language's view label fits kViewLabelRoom in Bold
// (Japanese's アーティスト is 102 px), and with the dot and the count at
// their widest the caret stays clear. Portable, host-tested
// (test_ui_library; the other boards and the ids, test_search_keys).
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
// Its live bit (librarysearch::Search::live()); 0 for an id past delete
// (a phone key, a result row: below), which live() never has.
constexpr uint32_t keyBit(int c) { return c >= 0 && c < kKeys ? 1u << c : 0u; }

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

// ---- the keys' ids, every board's ----
// ui/SearchPage holds the key a finger is on (down_) and the keys tapped
// while the engine works (its queue) in a byte: the letters 0-25 ('a' +
// k), the space 26 and delete 27 (above: the letter grid's cells and
// librarysearch's live bits); 28 and 29 are the page's own (the pill,
// "‹"); the phone's keys '2'-'9' are 30-37 and its Clear 38; a result row
// r shown above the keys (the phone's one, QWERTY's line, the smart keys'
// up to three) is 40 + r.
inline constexpr int kGroupKey0 = 30;  // phone key '2' + g is kGroupKey0 + g (g 0-7)
inline constexpr int kGroups = 8;
inline constexpr int kClearKey = 38;  // the phone's Clear
inline constexpr int kRowKey0 = 40;   // a preview result row r (0-2) above the keys
inline constexpr int kRowKeys = 3;
// The phone key that types `digit` ('2'-'9': 30-37), else -1; and the
// digit a phone key types (30-37: '2'-'9'), else 0.
constexpr int groupKey(char digit) { return digit >= '2' && digit <= '9' ? kGroupKey0 + (digit - '2') : -1; }
constexpr char groupDigit(int key) {
  return key >= kGroupKey0 && key < kGroupKey0 + kGroups ? static_cast<char>('2' + (key - kGroupKey0)) : 0;
}
static_assert(kGroupKey0 == kKeys + 2 && kGroupKey0 + kGroups == kClearKey && kClearKey < kRowKey0 &&
                  kRowKey0 + kRowKeys - 1 <= 127,
              "the boards' ids: apart, past the page's 28 and 29, each in an int8");

// A drawn box: its top-left, its width and height (0 wide: none);
// filtergrid's, as skew() is.
using Box = filtergrid::Box;

// ---- the phone keys (the board Phone) ----
// The band: the result row, y 72-113 (one 42 px list row: the best match,
// or the hint), then 4 x 3 keys, each 76 x 38, radius 8, at x 2 + 80 col,
// y 116 + 42 row (x 2-317, y 116-237). Row 0: '2' ABC, '3' DEF, '4' GHI,
// delete; row 1: '5' JKL, '6' MNO, '7' PQRS, Clear; row 2: '8' TUV, '9'
// WXYZ, then the space over columns 2-3 (x 162, 156 wide). No key for 0
// or 1: a name's digits match no key (librarysearch's phone mode). Cell c
// (0-10) is a key, row by row; the space is cell 10. A key's
// face: its digit (Small), the line's top-left at (x + 7, y + 3), and its
// letters (Bold) centred across, on y + 24 (their line's rows cross the
// digit's, but not their ink: the digit's ends at y + 15, theirs starts at
// y + 18, two clear rows and 3 px at least between 9 and its W, so
// ui/SearchPage draws the digit's glyphs alone over them; J ends at y + 32
// and Q at y + 31, in the key); Clear (Bold), the space's and delete's
// icons centred.
// Hits: the key rows from y 114 (above it the result row, its own zone:
// inRow()), split at the gaps' middles (y 156 and 198), the last to the
// screen's bottom; the columns split at the gaps' middles (x 80, 160 and
// 240; `skewed`, as the letter grid's: moved right by skew(), 80, 166 and
// 253), the first from the left edge, the last to the right edge (a
// clamped reading is it). Row 2's columns 2 and 3 are the space.
namespace phone {

inline constexpr int kRowY = 72, kRowH = 42;    // the result row: y 72-113
inline constexpr int kKeysTop = kRowY + kRowH;  // 114: the keys' zone from here
inline constexpr int kCols = 4, kRows = 3, kCells = 11;
inline constexpr int kSpaceCell = 10;
inline constexpr int kKeyW = 76, kKeyH = 38, kKeyR = 8;
inline constexpr int kPitchX = 80, kPitchY = 42;
inline constexpr int kSpaceW = kPitchX + kKeyW;  // 156: columns 2-3 and the gap between them
inline constexpr int kKeysX = 2, kKeysY = 116;   // cell 0's top-left
inline constexpr int kDigitX = 7, kDigitY = 3;   // the digit's line: its top-left from the key's
inline constexpr int kLettersY = 24;             // the letters' centre, from the key's top
// Each cell's key, row by row.
inline constexpr int8_t kCellKeys[kCells] = {
    kGroupKey0,     kGroupKey0 + 1, kGroupKey0 + 2, kDeleteKey,  // '2' ABC, '3' DEF, '4' GHI, delete
    kGroupKey0 + 3, kGroupKey0 + 4, kGroupKey0 + 5, kClearKey,   // '5' JKL, '6' MNO, '7' PQRS, Clear
    kGroupKey0 + 6, kGroupKey0 + 7, kSpaceKey,                   // '8' TUV, '9' WXYZ, the space
};
// The letters on key '2' + g's face.
inline constexpr char kLetters[kGroups][5] = {"ABC", "DEF", "GHI", "JKL", "MNO", "PQRS", "TUV", "WXYZ"};

// Cell `cell`'s key (-1: no cell), and a key's cell (-1: not a phone key).
constexpr int cellKey(int cell) { return cell >= 0 && cell < kCells ? kCellKeys[cell] : -1; }
constexpr int keyCell(int key) {
  for (int c = 0; c < kCells; ++c) {
    if (kCellKeys[c] == key) return c;
  }
  return -1;
}
// A cell's key as drawn: its top-left and width (kKeyH tall).
constexpr int keyX(int cell) { return kKeysX + kPitchX * (cell % kCols); }
constexpr int keyY(int cell) { return kKeysY + kPitchY * (cell / kCols); }
constexpr int keyW(int cell) { return cell == kSpaceCell ? kSpaceW : kKeyW; }
// The key's centre: Clear and the icons are drawn on it, a group key's
// letters on its x (on y + kLettersY).
constexpr int centreX(int cell) { return keyX(cell) + keyW(cell) / 2; }
constexpr int centreY(int cell) { return keyY(cell) + kKeyH / 2; }
// A group key's letters ("ABC"); "" for any other key.
constexpr const char* letters(int key) { return groupDigit(key) ? kLetters[key - kGroupKey0] : ""; }

// Column k (1-3) starts here for a hit (`skewed` as the letter grid's
// colSplit()'s); key row k (1-2) here.
constexpr int colSplit(int k, bool skewed) {
  return kKeysX - 2 + kPitchX * k + (skewed ? filtergrid::skew(kKeysX - 2 + kPitchX * k) : 0);
}
constexpr int rowSplit(int k) { return kKeysY - 2 + kPitchY * k; }
// The key a reading at (x, y) is: a group, delete, Clear or the space
// (`rightEdge`, `skewed` as the letter grid's keyAt()'s); -1 above y 114.
constexpr int keyAt(int x, int y, bool rightEdge, bool skewed) {
  if (y < kKeysTop) return -1;
  int row = 0;
  while (row < kRows - 1 && y >= rowSplit(row + 1)) ++row;
  int col = 0;
  if (rightEdge) {
    col = kCols - 1;
  } else {
    while (col < kCols - 1 && x >= colSplit(col + 1, skewed)) ++col;
  }
  return kCellKeys[row == kRows - 1 && col >= 2 ? kSpaceCell : row * kCols + col];
}
// A reading in the result row (y 72-113).
constexpr bool inRow(int y) { return y >= kRowY && y < kKeysTop; }

static_assert(keyX(kCols - 1) + kKeyW == 318 && keyY(kCells - 1) + kKeyH == 238, "the keys: x 2-317, y 116-237");
static_assert(keyX(kSpaceCell) == keyX(2) && keyX(kSpaceCell) + keyW(kSpaceCell) == keyX(3) + kKeyW,
              "the space over columns 2-3");
static_assert(colSplit(1, false) == 80 && colSplit(2, false) == 160 && colSplit(3, false) == 240 &&
                  colSplit(2, true) == 166 && colSplit(3, true) == 253,
              "the columns split at the gaps' middles; with no correction saved, right of them");
static_assert(kKeysTop == 114 && rowSplit(1) == 156 && rowSplit(2) == 198, "the key rows split at the gaps' middles");
static_assert(uitext::kSearchClearW == kKeyW - 8, "search.phone_clear's room: the key less 4 px each side");
static_assert(uitext::kSearchHintW == kScreenW - 2 * 8, "the hint's room: the result row less 8 px each side");

}  // namespace phone

// ---- the smart keys (the board Smart) ----
// Only the keys that find something: the live letters in order, then the
// tail, the space when it is live and delete when the query isn't empty;
// as large as their count n allows, the rows they leave showing results
// above them. n <= 4: 1 row of 4 cells, 80 x 42; n <= 8: 2 x 4 of 80 x 42;
// n <= 14: 2 x 7 of 44 x 42; n <= 21: 3 x 7 of 44 x 42; else 4 x 7 of 44 x
// 41 (n is 28 at most). The cells sit at the band's bottom (y0 = 240 -
// rows ch; four rows, the jump grid's: y0 74), centred across (x0 = (320 -
// cols cw) / 2: 0 for 4 columns, 6 for 7). A key is its cell less 2 px each
// side, radius 8: the 4 x 7 layout's keys are the letter grid's exactly (40
// x 37 at x 8 + 44 c, y 76 + 41 r), the 4-column ones the phone's (76 x 38
// at x 2 + 80 c). The letters fill the cells from the first; the tail
// takes the last (the space, then delete); the cells between are empty.
// The result rows, 4 - rows of them (3, 2, 1, none), 42 px each from y 72,
// end at y0.
// Hits: the cells tile their area. The columns split at the cells' edges
// (`skewed`: moved right by skew(); the 7-column layouts' are the letter
// grid's splits), the first from the left edge, the last to the right edge
// (a clamped reading is it); the rows split at the cells' edges from y0
// (the 4-row layout's first row from y 72, as the letter grid's), the last
// to the screen's bottom. An empty cell is no key; above the keys, a
// result row (rowAt()).
namespace smart {

inline constexpr int kCells = 28;             // 4 x 7 at most: 26 letters, the space and delete
inline constexpr int kRowY = 72, kRowH = 42;  // result row r: y 72 + 42 r
inline constexpr int kBandRows = 4;           // the keys' rows and the result rows
inline constexpr int kInset = 2, kKeyR = 8;   // a key: its cell 2 px in

// The cells for up to `most` keys: rows x cols, each cw x ch.
struct Shape {
  uint8_t most, rows, cols, cw, ch;
};
inline constexpr int kShapes = 5;
inline constexpr Shape kShape[kShapes] = {
    {4, 1, 4, 80, 42}, {8, 2, 4, 80, 42}, {14, 2, 7, 44, 42}, {21, 3, 7, 44, 42}, {28, 4, 7, 44, 41},
};

struct Layout {
  uint8_t rows = 0, cols = 0;  // the cells (a default Layout has none)
  uint8_t cw = 0, ch = 0;      // a cell's width and height
  uint8_t x0 = 0, y0 = 0;      // cell 0's top-left
  uint8_t n = 0;               // the keys: the letters and the tail
  int8_t key[kCells] = {};     // each cell's key, row by row (-1: empty); the first rows x cols
};

// The keys for librarysearch's live bits `live` (the letters 0-25, the
// space 26; delete's bit 27 isn't read: delete is there when `hasQuery`,
// as the engine has it live).
constexpr Layout layoutFor(uint32_t live, bool hasQuery) {
  const bool space = (live & keyBit(kSpaceKey)) != 0;
  int n = (space ? 1 : 0) + (hasQuery ? 1 : 0);
  for (int c = 0; c < 26; ++c) {
    if (live & keyBit(c)) ++n;
  }
  int s = 0;
  while (s < kShapes - 1 && n > kShape[s].most) ++s;
  Layout l;
  l.rows = kShape[s].rows;
  l.cols = kShape[s].cols;
  l.cw = kShape[s].cw;
  l.ch = kShape[s].ch;
  l.x0 = static_cast<uint8_t>((kScreenW - l.cols * l.cw) / 2);
  l.y0 = static_cast<uint8_t>(l.rows == kBandRows ? searchlayout::kKeysY - kInset : kScreenH - l.rows * l.ch);
  l.n = static_cast<uint8_t>(n);
  for (int c = 0; c < kCells; ++c) l.key[c] = -1;
  int cell = 0;
  for (int c = 0; c < 26; ++c) {
    if (live & keyBit(c)) l.key[cell++] = static_cast<int8_t>(c);
  }
  int end = l.rows * l.cols;
  if (hasQuery) l.key[--end] = kDeleteKey;
  if (space) l.key[--end] = kSpaceKey;
  return l;
}
// A key's cell (-1: not shown). No key, -1 (keyAt()'s for an empty cell,
// SearchPage's for no finger), has none, though the empty cells hold -1.
constexpr int cellOf(const Layout& l, int key) {
  if (key < 0) return -1;
  for (int c = 0; c < l.rows * l.cols; ++c) {
    if (l.key[c] == key) return c;
  }
  return -1;
}
// A cell's key as drawn: the cell 2 px in (0 wide: no such cell).
constexpr Box cellBox(const Layout& l, int cell) {
  return cell < 0 || cell >= l.rows * l.cols ? Box{}
                                             : Box{l.x0 + l.cw * (cell % l.cols) + kInset,
                                                   l.y0 + l.ch * (cell / l.cols) + kInset, l.cw - 2 * kInset,
                                                   l.ch - 2 * kInset};
}
// The result rows above the keys (3, 2, 1, none); result row r's top.
constexpr int resultRows(const Layout& l) { return l.rows > 0 ? kBandRows - l.rows : 0; }
constexpr int rowY(int r) { return kRowY + kRowH * r; }
// Where the keys' hits start: y0; the 4-row layout's at y 72.
constexpr int keysTop(const Layout& l) { return l.rows >= kBandRows ? kRowY : l.y0; }
// Column k (1 to cols - 1) starts here for a hit (`skewed` as the letter
// grid's colSplit()'s); key row k (1 to rows - 1) here.
constexpr int colSplit(const Layout& l, int k, bool skewed) {
  return l.x0 + l.cw * k + (skewed ? filtergrid::skew(l.x0 + l.cw * k) : 0);
}
constexpr int rowSplit(const Layout& l, int k) { return l.y0 + l.ch * k; }
// The key a reading at (x, y) is (`rightEdge`, `skewed` as the letter
// grid's keyAt()'s); -1 in an empty cell and above the keys.
constexpr int keyAt(const Layout& l, int x, int y, bool rightEdge, bool skewed) {
  if (l.rows == 0 || y < keysTop(l)) return -1;
  int row = 0;
  while (row < l.rows - 1 && y >= rowSplit(l, row + 1)) ++row;
  int col = 0;
  if (rightEdge) {
    col = l.cols - 1;
  } else {
    while (col < l.cols - 1 && x >= colSplit(l, col + 1, skewed)) ++col;
  }
  return l.key[row * l.cols + col];
}
// The result row (0-2) a reading at y is in; -1 on the keys or above y 72.
constexpr int rowAt(const Layout& l, int y) { return y >= kRowY && y < keysTop(l) ? (y - kRowY) / kRowH : -1; }

static_assert(layoutFor(0, false).rows == 1 && layoutFor(0, false).cols == 4 && layoutFor(0, false).y0 == 198 &&
                  layoutFor(0, false).n == 0 && layoutFor(0, false).key[0] == -1,
              "nothing live: one row of empty cells under three result rows");
static_assert(layoutFor(~0u, true).n == kCells && cellBox(layoutFor(~0u, true), 0).x == searchlayout::keyX(0) &&
                  cellBox(layoutFor(~0u, true), 0).y == searchlayout::keyY(0) &&
                  cellBox(layoutFor(~0u, true), 27).x == searchlayout::keyX(27) &&
                  cellBox(layoutFor(~0u, true), 27).y == searchlayout::keyY(27) &&
                  cellBox(layoutFor(~0u, true), 27).w == searchlayout::kKeyW &&
                  cellBox(layoutFor(~0u, true), 27).h == searchlayout::kKeyH &&
                  layoutFor(~0u, true).key[kSpaceKey] == kSpaceKey && layoutFor(~0u, true).key[kDeleteKey] == kDeleteKey,
              "every key live: the letter grid itself");

}  // namespace smart

// ---- QWERTY, slide to type (the board QWERTY) ----
// The band: a line y 72-94 (the best match, or the hint), a 1 px rule at
// y 95, then the keyboard y 96-239, four 36 px rows at y 96 + 36 r: row 0
// "qwertyuiop" in 32 px cells at x 32 i; row 1 "asdfghjkl" at 16 + 32 i;
// row 2 "zxcvbnm" at 48 + 32 i, then delete at x 272, 48 wide; row 3 the
// space at x 48, 224 wide. A key is drawn 2 px inside its cell (a letter
// 28 x 32), radius 5.
// The hit, the key under the finger as it slides and where it lifts: none
// above y 46 (the finger is in the page's header, well off the keys); else
// the row clamp((y - 96) / 36, 0, 3) (y 46-95 is row 0), and in it the key
// nearest in x (0 inside its cell, else the distance to the cell's nearest
// pixel), none when that is over 20 px. With no touch correction saved
// (`skewed`) a cell's edges, its x and its end (x + w), move right by
// skew() there. A reading clamped at the right edge is its row's last key
// (p, l, delete, the space).
// With no correction saved that leaves the board's right half little room.
// On a panel that reads true the left 11 px of u to p, j to l, n, m and
// delete are the key left of them (their centres keep 3 px at least). The
// lab's panel reads further right than skew() (+34 px at x 272): o's
// centre reads as p, and the right 13 px of m's key (x 257-269) as delete,
// so a quick tap there deletes a letter instead of typing m (the same 13
// px of k read l). No shift of o's cell keeps its centre on both panels:
// it reads 272 on one and 306 on the other, too far apart for 32 px. Slide
// to type shows the key under the finger before the lift; a saved
// calibration ends all of it (on a panel that reads true too: Save,
// though it says there's no need).
// The bubble over a letter under the finger: 52 x 56, radius 10, its left
// clamp(kx - 26, 2, 266) (kx the key's centre), its top the key row's less
// 59 (row 0's reaches y 37, over the header); its tip, a triangle 12 wide
// and 7 tall pointing down at the key, its left clamp(kx - 6, 6, 302), its
// top the key row's less 4. The letter (Title) at the bubble's centre. The
// space and delete have none: they only highlight.
namespace qwerty {

inline constexpr int kLineY = 72, kLineH = 23;  // the best match, or the hint: y 72-94
inline constexpr int kLineRuleY = 95;           // the rule under it, 1 px
inline constexpr int kBoardY = 96, kRowH = 36, kRows = 4;
inline constexpr int kPitch = 32;  // a letter's cell: 32 x 36
inline constexpr char kRowLetters[3][11] = {"qwertyuiop", "asdfghjkl", "zxcvbnm"};
inline constexpr int kRowLetterN[3] = {10, 9, 7};
inline constexpr int kRowX[3] = {0, 16, 48};         // each letter row's first cell
inline constexpr int kDeleteX = 272, kDeleteW = 48;  // row 2, after m, to the edge
inline constexpr int kSpaceX = 48, kSpaceW = 224;    // row 3, under z to m
inline constexpr int kInset = 2, kKeyR = 5;          // a key drawn 2 px inside its cell
inline constexpr int kHitTop = 46;                   // above it no key: the finger is in the header
inline constexpr int kReach = 20;                    // a row's nearest key, this far off its cell at most
inline constexpr int kBubbleW = 52, kBubbleH = 56, kBubbleR = 10;
inline constexpr int kBubbleRise = 59;  // its top, above the key row's
inline constexpr int kBubbleMinX = 2, kBubbleMaxX = 266;
inline constexpr int kTipW = 12, kTipH = 7;
inline constexpr int kTipRise = 4;  // its top, above the key row's
inline constexpr int kTipMinX = 6, kTipMaxX = 302;

// The keys in row `row` (0-3): 10, 9, 8 (z to m and delete), 1 (the space).
constexpr int rowKeys(int row) {
  return row >= 0 && row < 3 ? kRowLetterN[row] + (row == 2 ? 1 : 0) : row == 3 ? 1 : 0;
}
// Its key i from the left ('a' + k is k; kDeleteKey; kSpaceKey), -1 past them.
constexpr int rowKey(int row, int i) {
  return row >= 0 && row < 3 && i >= 0 && i < kRowLetterN[row] ? kRowLetters[row][i] - 'a'
         : row == 2 && i == kRowLetterN[2]                     ? kDeleteKey
         : row == 3 && i == 0                                  ? kSpaceKey
                                                               : -1;
}
// That key's cell: x, the row's top, its width, 36 (0 wide: no key).
constexpr Box cellIn(int row, int i) {
  const int top = kBoardY + kRowH * row;
  return rowKey(row, i) < 0                ? Box{}
         : row == 3                        ? Box{kSpaceX, top, kSpaceW, kRowH}
         : row == 2 && i == kRowLetterN[2] ? Box{kDeleteX, top, kDeleteW, kRowH}
                                           : Box{kRowX[row] + kPitch * i, top, kPitch, kRowH};
}
// A key's row (-1: not a key) and its place in it from the left.
constexpr int rowOf(int key) {
  for (int r = 0; r < kRows; ++r) {
    for (int i = 0; i < rowKeys(r); ++i) {
      if (rowKey(r, i) == key) return r;
    }
  }
  return -1;
}
constexpr int placeOf(int key) {
  for (int r = 0; r < kRows; ++r) {
    for (int i = 0; i < rowKeys(r); ++i) {
      if (rowKey(r, i) == key) return i;
    }
  }
  return -1;
}
// Its cell, and its box as drawn: the cell 2 px in (0 wide: no key); the
// box of key i of row `row` too, with no search for its place.
constexpr Box cellOf(int key) { return cellIn(rowOf(key), placeOf(key)); }
constexpr Box keyBoxIn(int row, int i) {
  const Box c = cellIn(row, i);
  return c.w == 0 ? c : Box{c.x + kInset, c.y + kInset, c.w - 2 * kInset, c.h - 2 * kInset};
}
constexpr Box keyBox(int key) { return keyBoxIn(rowOf(key), placeOf(key)); }

// The row a reading at y is on: -1 above y 46, else clamp((y - 96) / 36,
// 0, 3).
constexpr int rowAt(int y) {
  return y < kHitTop ? -1 : y < kBoardY ? 0 : (y - kBoardY) / kRowH < kRows ? (y - kBoardY) / kRowH : kRows - 1;
}
// A Down on the line (y 72-94) is its result row (ui/SearchPage: a tap opens
// the best match); one on the rule (y 95) is nothing. A finger already
// sliding reads them as row 0 (rowAt()).
constexpr bool inLine(int y) { return y >= kLineY && y < kLineY + kLineH; }
// How far a reading at x is off a cell, in pixels to its nearest one (0
// inside it; `skewed`: its edges moved right by skew()).
constexpr int distanceTo(const Box& cell, int x, bool skewed) {
  const int left = cell.x + (skewed ? filtergrid::skew(cell.x) : 0);
  const int end = cell.x + cell.w + (skewed ? filtergrid::skew(cell.x + cell.w) : 0);
  return x < left ? left - x : x >= end ? x - (end - 1) : 0;
}
// The key under a reading at (x, y) (`rightEdge`, `skewed` as the letter
// grid's keyAt()'s): a letter, delete or the space; -1 for none.
constexpr int keyAt(int x, int y, bool rightEdge, bool skewed) {
  const int row = rowAt(y);
  if (row < 0) return -1;
  if (rightEdge) return rowKey(row, rowKeys(row) - 1);
  int best = -1, least = kReach + 1;
  for (int i = 0; i < rowKeys(row); ++i) {
    const int d = distanceTo(cellIn(row, i), x, skewed);
    if (d < least) {
      least = d;
      best = rowKey(row, i);
    }
  }
  return best;
}

// The bubble over a letter: its box (radius kBubbleR) and its tip's (the
// triangle's base its top edge, its point the bottom row's middle). Both 0
// wide for any other key.
struct Bubble {
  Box body, tip;
};
constexpr int within(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
constexpr Bubble bubbleFor(int key) {
  if (key < 0 || key >= 26) return Bubble{};
  const Box c = cellOf(key);
  const int kx = c.x + c.w / 2;
  return Bubble{Box{within(kx - kBubbleW / 2, kBubbleMinX, kBubbleMaxX), c.y - kBubbleRise, kBubbleW, kBubbleH},
                Box{within(kx - kTipW / 2, kTipMinX, kTipMaxX), c.y - kTipRise, kTipW, kTipH}};
}

static_assert(kLineY + kLineH == kLineRuleY && kLineRuleY + 1 == kBoardY && kBoardY + kRows * kRowH == kScreenH,
              "the line, its rule, then four rows to the screen's bottom");
static_assert(cellOf('p' - 'a').x + kPitch == kScreenW && cellOf('m' - 'a').x + kPitch == kDeleteX &&
                  kDeleteX + kDeleteW == kScreenW && cellOf('z' - 'a').x == kSpaceX && kSpaceX + kSpaceW == kDeleteX,
              "rows 0 and 2 to the right edge; delete after m; the space under z to m");
static_assert(keyBox('a' - 'a').w == 28 && keyBox('a' - 'a').h == 32 && keyBox(kSpaceKey).w == kSpaceW - 4,
              "a letter drawn 28 x 32");
static_assert(bubbleFor('q' - 'a').body.y == 37 && bubbleFor('q' - 'a').body.x == kBubbleMinX &&
                  bubbleFor('p' - 'a').body.x == kBubbleMaxX && bubbleFor(kSpaceKey).body.w == 0,
              "row 0's bubble reaches y 37; q's and p's held on the screen; none over the space");

}  // namespace qwerty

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

// ---- the name pad's header (the playlists design's Name frame; ui/NamePad), strip coordinates ----
// The keys page's ‹, field, caret and rule, its keys and their hits (keyAt()); no magnifier, so the
// text from x 44; Save at the count pill's place, as wide as its label (Bold within
// uitext::kNameSaveTextW, else Small) and 12 px each side, no chevron; the hint (the default name,
// Body DIM) 2 px after the caret while nothing is typed.
namespace name {
inline constexpr int kTextX = kFieldX + 12;                        // 44
inline constexpr int kHintX = kTextX + kCaretW + kPlaceholderGap;  // 48
constexpr int saveW(int textW) { return textW + 2 * kPillTextPad; }
constexpr int saveX(int w) { return pillX(w); }
constexpr int textRoom(int fw) { return kFieldX + fw - kFieldPad - kTextX - kCaretGap - kCaretW; }
constexpr int caretX(int textW) { return textW > 0 ? kTextX + textW + kCaretGap : kTextX; }
constexpr int hintRoom(int fw) { return kFieldX + fw - kFieldPad - kHintX; }
// 1 ‹ (x < 56), 2 Save (from uitext::headerPillZoneX(saveX, false), or the right edge), 0 nothing.
constexpr int hit(int x, bool rightEdge, int saveX) {
  return x < kBackZoneX ? kHitBack : rightEdge || x >= uitext::headerPillZoneX(saveX, false) ? kHitPill : kHitNone;
}
static_assert(kTextX == 44 && kHintX == 48, "the canvas's text and hint");
static_assert(fieldW(saveW(44)) == 210, "English's Save leaves the canvas's 210 px field");
static_assert(textRoom(fieldW(saveW(uitext::kNameSaveTextW))) >= 150, "the widest Save leaves the text 150 px");
}  // namespace name

// ---- the Library root's header (strip coordinates) ----
inline constexpr int kPlateX = 6, kPlateY = 4, kPlateW = 308, kPlateH = 28, kPlateR = 10;
inline constexpr int kButtonX = 8, kButtonW = 26;
inline constexpr int kRootGap = 2;
inline constexpr int kSegmentY = 6, kSegmentH = 24, kSegmentR = 8;  // the button's or the pill's plate
inline constexpr int kLabelY = 18;                                  // the texts' and the icons' centre
inline constexpr int kButtonCentre = kButtonX + kButtonW / 2;

// The view pill (the playlists design's B: one pill in place of the
// segments): from the button's gap to 2 px inside the plate, x 36-311. The
// view's icon centred at 52 (22 px at most: Folders' kFolder), its label from 68 (Bold, else
// Small, in kViewLabelRoom), the mood dot 4 px after the label (the Albums
// list with a filter on, its first row scrolled away), the row count 8 px
// after the label or the dot (Small, DIM, drawn whole or not at all, ending
// before the caret's 8 px gap), the caret centred at 296.
inline constexpr int kViewX = kButtonX + kButtonW + kRootGap;  // 36
inline constexpr int kViewW = kPlateX + kPlateW - 2 - kViewX;  // 276
inline constexpr int kViewIconX = kViewX + 16;                  // 52
inline constexpr int kViewLabelX = kViewX + 32;                 // 68
inline constexpr int kViewLabelRoom = 140;
inline constexpr int kViewCaretX = kViewX + kViewW - 16;  // 296 (the caret is 10 px wide)
inline constexpr int kViewDotGap = 4, kViewCountGap = 8;
inline constexpr int kViewTextEnd = kViewCaretX - 5 - 8;  // 283
// The mood dot's x after a label `labelW` px wide; the count's x and room.
constexpr int viewDotX(int labelW) { return kViewLabelX + labelW + kViewDotGap; }
constexpr int viewCountX(int labelW, bool dot) {
  return kViewLabelX + labelW + (dot ? kViewDotGap + filtergrid::kDotD : 0) + kViewCountGap;
}
constexpr int viewCountRoom(int labelW, bool dot) { return kViewTextEnd - viewCountX(labelW, dot); }

// A tap's zone: the button from x 0 to its gap's middle (`skewed`, no touch
// correction saved: moved right by skew(), as the keys' splits), the pill
// from there to the right edge (a clamped reading is it).
enum RootHit : int { kRootSearch = 0, kRootView = 1 };
constexpr int rootSplit(bool skewed) {
  return kButtonX + kButtonW + 1 + (skewed ? filtergrid::skew(kButtonX + kButtonW + 1) : 0);
}
constexpr int rootHit(int x, bool rightEdge, bool skewed) {
  return rightEdge || x >= rootSplit(skewed) ? kRootView : kRootSearch;
}

static_assert(kButtonW >= 26, "the search button is 26 px at least");
static_assert(kViewX + kViewW == kPlateX + kPlateW - 2, "the pill ends 2 px inside the plate, as Folders did");
static_assert(kViewLabelX + kViewLabelRoom < kViewTextEnd, "a label at its widest leaves the caret clear");
static_assert(kViewIconX + 11 < kViewLabelX, "Folders' 22 px icon clears the label");

}  // namespace searchlayout
