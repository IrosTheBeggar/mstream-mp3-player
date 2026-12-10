// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <M5GFX.h>

#include <cstdint>

// The edit bars' parts (the Queue's selection bar, a playlist's edit bar:
// y 198-239 under the 126 px band, docs/ARCHITECTURE.md): Remove N's
// button, shared so both say a 4-digit count whole, and a playlist's bar
// whole. Drawn in the strip and pushed. Loop task only.
namespace ui {
namespace editbar {

// Remove N (RED, SOFT pressed; DARK ink) or, with none ticked, "Remove"
// outlined in FAINT: at (uitext::kRemoveX, 5), kRemoveW x 32 r 8 in the
// strip `c`; its label by uitext::removeLabel(): the trash at kRemoveX + 18
// and Bold from kRemoveX + kRemoveTextX within kRemoveIconTextW, else Bold
// centred within kRemoveAloneW, else Small centred there (no icon): the
// count always shows.
void drawRemove(M5Canvas& c, uint32_t ticked, bool pressed);
// A playlist's edit bar: SURF, a DIV rule at its top, Remove N, then ▲
// (icons::kChevronUp), ▼ (kChevronDown) and … (kMore) centred in BTN
// buttons (BTN_HI pressed) at uitext::kPlUpX / kPlDownX / kPlMoreX,
// kPlIconW x 32 r 8, y 5; the chevrons TXT when a move that way changes
// something, else FAINT; … always TXT. Pushed at y QueuePage::kBarY.
// `pressed`: 0-3, -1 none.
void drawPlaylistBar(uint32_t ticked, bool canUp, bool canDown, int pressed);

}  // namespace editbar
}  // namespace ui
