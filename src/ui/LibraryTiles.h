// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstdint>

#include "InputEvent.h"
#include "ViewTiles.h"
#include "ui/Icons.h"

// The Library's view tiles (the playlists design's B, picked 2026-12-07;
// geometry and hits: lib/core/ViewTiles): the root header's view pill
// opens them over the list's band, y 72-239, an overlay as the jump grid
// is (Ui::openTiles()): the tab bar and the header stay, a tab tap, a
// push or the library's update closes them (Ui::closeModal()), a touch
// within Sheet::kSettleMs of the opening goes nowhere, a tap on the header
// (the pill again) closes them. A tile picks its view (the list switches,
// its place kept, as a segment did) and closes them; the view shown again
// closes them at its list's top; Stats opens the listening stats' hub.
//
//    8              157 163             312
//    [icon] Artists      [icon] Albums           y  76-125
//           705                 1,741
//                        [icon] Folders          y 130-179
//                               2,600
//    [icon] Stats                                y 184-233
//
// Each tile's face (label, icon, count, live) is its owner's, built for
// each draw (LibraryPage::tileFaces()): nothing of it is kept here, so the
// object is 3 B, in the Ui's padding (no growth: its size is pinned).
// Drawn in the overlays' panel (its top 168 rows); a press draws its tile
// alone (a whole render and push is ~50 ms, as the jump grid's 58).
namespace ui {

class LibraryTiles {
public:
  struct Face {
    const char* label = nullptr;        // none (or ""): no tile in this slot
    const icons::Icon* icon = nullptr;  // centred 20 px in
    uint16_t ink = 0;                   // the icon's colour at rest
    char count[16] = "";                // the list's rows ("": none, the label on the middle)
    bool live = false;                  // false: drawn FAINT on a CARD plate, a tap is the owner's to refuse
  };
  // `current`: the slot shown (its ring), -1 none.
  void open(int current, const Face* faces);
  void close() { up_ = false; }
  bool up() const { return up_; }
  void draw(const Face* faces);
  // A Tap: the slot of a tile (live or not: the owner refuses a dead one),
  // -2 above the band (the header: close), -1 nothing (no tile there, or a
  // drag).
  int onEvent(const InputEvent& e, const Face* faces, bool skewed);

private:
  void render(const Face* faces);
  void renderTile(int slot, const Face& f);
  // Slot `slot` drawn again alone: its press look.
  void drawTile(int slot, const Face* faces);
  bool up_ = false;
  int8_t current_ = -1;
  int8_t pressed_ = -1;  // a slot, -2 above the band, -1 none
};

static_assert(sizeof(LibraryTiles) == 3 && alignof(LibraryTiles) == 1,
              "the view tiles fill the Ui's 3 B of padding after volumeSheetBt_ (ui::Ui's size is pinned)");

}  // namespace ui
