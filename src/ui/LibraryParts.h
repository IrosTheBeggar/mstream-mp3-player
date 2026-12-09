// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// What the Library tab's two list pages say and draw alike
// (ui/LibraryPage, the Library's own lists; ui/StatsPage, the listening
// stats' pages; what they share as a page is LibraryTabPage): the three
// actions' names and + Playlist…'s action, the stats rows' recipe and the
// hub's bars icon, an album's row, and a place on the tab for Ui::push().
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "LibraryText.h"
#include "StatsView.h"
#include "UiStrings.h"
#include "ui/Fonts.h"
#include "ui/Pages.h"
#include "ui/Theme.h"
#include "ui/Thumbs.h"

namespace ui {
namespace libraryparts {

// Play, Play next, + Queue: a container's bar, a row's, a held row's sheet.
inline constexpr uistr::S kActions[3] = {uistr::S::library_action_play, uistr::S::library_action_play_next,
                                         uistr::S::library_action_queue};
// A held row's sheet's last row's right half ("+ Playlist…", the split
// row): its action, one past + Queue's (LibraryTabPage::onSheet()'s shift
// gives it on both sheet sizes). act() hands its ids to the playlist
// picker.
inline constexpr int kToPlaylist = 3;

// The stats' row recipe (docs/LISTENING-STATS.md 7.4; the Artists root's
// entry row was drawn by it too until the view tiles, 7.3): the icon
// centred at (26, 21), drawn
// there directly (not ListView::icon()'s x + 22); the title and line from
// x 54.
constexpr int kIconX = 26, kIconY = 21, kTextX = 54;

// The hub's Last 7 days icon (the Artists root's entry row's fixed bars
// until the view tiles: 7.3, call 2: an icon, not the week): past DIM, the last violet, standing on y 32.
inline void drawBars(M5Canvas& c) {
  for (int k = 0; k < statsview::kEntryBarCount; ++k) {
    const int h = statsview::kEntryBars[k];
    c.fillRect(statsview::kEntryBarX + k * statsview::kEntryBarStep, statsview::kEntryBarBase - h,
               statsview::kEntryBarW, h, k == statsview::kEntryBarCount - 1 ? accent::Library : col::DIM);
  }
}

// A place on the tab, for Ui::push().
inline NavModel::PageRef page(PageKind kind, uint32_t id) {
  NavModel::PageRef p;
  p.kind = static_cast<uint8_t>(kind);
  p.id = id;
  return p;
}

// An album's row: its cover (`covers`: the card's library's; none on a
// synthetic one, nor before it is made: the list's placeholder), its name,
// and its line as `place` has it (A-Z: its artist line and year; an
// artist's: its year and its tracks), what plays in the accent and Bold.
// The line into `sub`, the caller's buffer: always inlined, so a row's
// texts stay in the one frame that draws it (the loop task's deepest text
// path is under ListView::lines()).
__attribute__((always_inline)) inline void albumRow(ListView::Row& r, const LibraryIndex& i, uint32_t album,
                                                    Thumbs* covers, bool now, librarytext::AlbumPlace place, char* sub,
                                                    size_t subSize) {
  const uint16_t* px = covers && covers->hasCover(album) ? covers->get(album, ThumbCache::Size::Small) : nullptr;
  const int x = ListView::thumb(r, px);
  const int right = ListView::chevron(r);
  librarytext::albumSub(i, album, place, sub, subSize);
  const char* shown = librarytext::albumShown(i, album);
  ListView::lines(r, x, right, shown, strlen(shown), sub, strlen(sub), now ? accent::Library : col::TXT,
                  now ? Font::Bold : Font::Body);
}

}  // namespace libraryparts
}  // namespace ui
