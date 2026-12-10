// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstdint>

#include "BitSet.h"

// A playlist page's edit mode's rules (the playlists design's PlEdit,
// Library.dc.html:761-766, :895-901): which moves change something, the
// order one move or one Remove gives, the ticks following their rows, the
// row the list keeps in view after a move, and the new file's body as runs
// of the old file's lines with the lines the library doesn't list kept
// where they belong. Pure: no card, no allocation. Portable, host-tested
// (test_playlist_edit).
namespace playlistedit {

// A move one place up (or down) of the ticked rows changes something: some ticked row has an unticked
// neighbour on that side (the edit bar's ▲ / ▼ press and draw live only then).
bool canMove(const BitSet& ticks, uint32_t rows, bool up);
// One move, the canvas's move(): up, for i = 1..rows-1 in turn, a ticked row (as the places hold them
// now) whose upper neighbour isn't ticked swaps places with it; down, for i = rows-2..0, with its lower
// neighbour. Each ticked block not at the edge moves one place as a whole and the row it passes goes to
// its other side; a block at the edge stays. `order` (rows entries, the caller's): the old row now at
// each place. Returns how many places changed (0: nothing moves, `order` the identity); *lo, *hi the
// first and last place that changed (0, 0 when none).
uint32_t planMove(const BitSet& ticks, uint32_t rows, bool up, uint16_t* order, uint32_t* lo, uint32_t* hi);
// The ticks after that move, each following its row (the same rule run on the bits alone).
void moveTicks(BitSet& ticks, uint32_t rows, bool up);
// How many ticked rows a move that changed something took to another place: `ticks` as after it
// (moveTicks()), `lo`, `hi` planMove()'s. The ticked rows in them are the ones that moved (a block left
// at the edge lies outside; the rows the blocks passed aren't ticked).
uint32_t tickedMoved(const BitSet& ticks, uint32_t lo, uint32_t hi);
// The row a list reveals after a move, so the block the listener watches stays in view and no other
// takes the list away: `ticks` as after it (moveTicks()), `lo`, `hi` planMove()'s (the ticked rows in
// them are the ones that moved: a block left at the edge lies outside), the list showing rows [first,
// last]. A moved ticked row on screen: the leading edge (up: the top, down: the bottom) of the topmost
// (up) or bottom (down) such block on screen. None on screen: that edge of the moved block nearest the
// screen (a tie: the move's way). No ticked row in [lo, hi]: up ? lo : hi.
uint32_t revealAfterMove(const BitSet& ticks, bool up, uint32_t lo, uint32_t hi, uint32_t first, uint32_t last);
// A Remove: `order` the unticked rows ascending (rows - ticked of them, returned).
uint32_t planRemove(const BitSet& ticks, uint32_t rows, uint16_t* order);
// The new file's body, as runs of the old file's lines (each a maximal stretch consecutive in the old
// file), in order: each kept row in its new place brings its segment, the lines between the previous
// kept row's line (in the old order) and its own, its own last; then the lines after the last kept row.
// So a line the library doesn't list moves with the row it preceded; when that row is removed it stays
// where it was (it joins the next kept row's segment); a removed row's line is never emitted. `rowLine`:
// the doc's line[] (rows of them, ascending), `lines` the file's. `order`: the kept rows in their new
// order (m of them; nullptr: every row as it is, m == rows: a rename); `removed`: a Remove's ticks
// (`order` then ascending), nullptr for a move. `newRowLine` (m entries, optional): the new line of the
// row at each place. `emit(ctx, first, count)` once a run; false stops it. Returns the lines emitted
// (lines less the removed rows), kNoRuns if `emit` stopped it or the inputs disagree (m; an order value
// past the rows; a Remove's order not exactly its unticked rows ascending; a row's line), checked before
// the first run. A move's order must be a permutation: runs() doesn't check that (a row twice and another
// missing keeps the count), the caller does (rewrite() tallies it before its tmp).
using EmitFn = bool (*)(void* ctx, uint32_t first, uint32_t count);
inline constexpr uint32_t kNoRuns = 0xFFFFFFFFu;
uint32_t runs(const uint16_t* rowLine, uint32_t rows, uint32_t lines, const uint16_t* order, uint32_t m,
              const BitSet* removed, uint16_t* newRowLine, EmitFn emit, void* ctx);
// The rows' order as a number (FNV-1a over ids[0..n), each id's 4 bytes low first): edit mode keeps its
// ticks over a doc read again only when this, the seq and the counts are what they were (a move, the
// console's Ym or a computer's reorder keep the seq and the counts, never the order).
uint32_t rowsDigest(const uint32_t* ids, uint32_t n);

}  // namespace playlistedit
