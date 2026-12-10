// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstdint>

#include "BitSet.h"
#include "PlaylistText.h"
#include "app/Psram.h"
#include "ui/ListView.h"

// A playlist page's edit mode (the playlists design's PlEdit): which rows
// are ticked (ListView's selection mode reads them:
// LibraryPage::selection()), the doc they are over (its seq, lines and
// rows' order: a change that isn't ours clears them), what its More sheet
// or delete dialog is asking, the bar's press and whether the touch went
// down on the bar. PSRAM, made at the Edit pill's tap and given back when
// edit mode ends (ui::Ui keeps the pointer in the 4 B after fps_: no
// growth). Its rules (which moves change something, the ticks following
// their rows) are lib/core PlaylistEdit's. Loop task only.
namespace ui {

class PlaylistEditor final : public ListView::Selection {
public:
  enum class Ask : uint8_t { None, More, Delete };
  explicit PlaylistEditor(uint32_t playlist) : id(playlist), ticks(psramAlloc, psramFree) {}
  bool selecting() override { return true; }
  bool selected(uint32_t row) override { return ticks.get(row); }
  uint32_t id;            // the playlist (its page's PageRef id)
  uint32_t seq = 0;       // the doc the ticks are over: its seq ...
  uint32_t lines = 0;     // ... its lines ...
  uint32_t digest = 0;    // ... and its rows' order (playlistedit::rowsDigest(): a move keeps seq and counts)
  BitSet ticks;           // a bit a shown row (Doc::shown)
  Ask ask = Ask::None;
  int8_t pressed = -1;    // the bar's button under a finger: 0 Remove, 1 ▲, 2 ▼, 3 …
  bool onBar = false;     // this touch went down on the bar
};
static_assert(sizeof(PlaylistEditor) <= 48, "edit mode's state is small (PSRAM; its bits apart)");

// An edit's answer that means the page must read its playlist again: the
// file changed or gone (Changed, Missing, Bad, NotWhole), or a write that
// may have changed it (touched, not Ok). The edit's caller runs the news
// pass itself, right after the host's call and before the answer's text,
// so the frame that holds that text does no card work.
inline bool readsAgain(const playlist::Edited& r) {
  using W = playlist::Edited::What;
  return r.what == W::Changed || r.what == W::Missing || r.what == W::Bad || r.what == W::NotWhole ||
         (r.touched && r.what != W::Ok);
}

}  // namespace ui
