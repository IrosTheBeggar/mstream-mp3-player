// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// A playlist page's edit mode, the Ui's side (docs/ARCHITECTURE.md
// "Playlists"): its editor's life, the bar (Remove, ▲ / ▼, the More
// sheet's open), the ticks' and the header's following, and an edit's
// answer. Members of ui::Ui in a file of their own, as ui/UiPlaylists.cpp.
// Each edit is written at its tap (the store's: nothing is ever unsaved).
// The editor (ui/PlaylistEditor, PSRAM) is read again after every call that
// can free it: the news pass, a navigation, endPlaylistEdit().
#include "ui/Ui.h"
#include <M5Unified.h>
#include <cstdio>
#include <cstring>
#include "ListLayout.h"
#include "PlaylistEdit.h"
#include "UiStrings.h"
#include "UiText.h"
#include "app/Psram.h"
#include "ui/EditBar.h"
#include "ui/PlaylistEditor.h"

namespace ui {

using uistr::S;

namespace {

bool isPlaylist(const NavModel::PageRef& p) { return p.kind == static_cast<uint8_t>(PageKind::Playlist); }

}  // namespace

// ---- its life ----

void Ui::beginPlaylistEdit() {
  const NavModel::PageRef& top = nav_.top();
  if (!started_ || suspended_ || page_ != &libraryPage_ || !isPlaylist(top)) {
    Serial.println("[ui] playlists: edit mode: not on a playlist's page");
    return;
  }
  // (The Edit pill's tap and uiYe both: a row a sheet left held, its sheet
  // closed unanswered as another screen took the display, is forgotten
  // whether edit mode begins or is refused.)
  libraryPage_.forgetHeld();
  if (plEditor_) return;  // (on already)
  if (state_.libraryFenced) {
    Serial.println("[ui] playlists: edit mode: refused (the library is updating)");
    toast(tr(S::library_updating_wait), false);
    return;
  }
  if (!host_.playlistsAvailable()) {
    Serial.println("[ui] playlists: edit mode: refused (no store: the card's FatFs or PSRAM)");
    warn(tr(S::playlist_not_saved));
    return;
  }
  const playlist::Doc* const d = host_.playlistDoc();
  if (!d || d->id != top.id) {
    input_.missBuzz();
    Serial.printf("[ui] playlists: edit mode: refused (playlist %08lx isn't read)\n",
                  static_cast<unsigned long>(top.id));
    return;
  }
  PlaylistEditor* const ed = psramNew<PlaylistEditor>(d->id);
  if (!ed) {
    Serial.println("[ui] playlists: edit mode: NO MEMORY for its editor");
    toast(tr(S::toast_no_memory), false);
    return;
  }
  plEditor_ = ed;
  const uint32_t rows = d->shown;
  if (rows && !ed->ticks.resize(rows)) {
    closePlaylistEditor("no memory for its ticks");
    toast(tr(S::toast_no_memory), false);
    return;
  }
  ed->seq = d->seq;
  ed->lines = d->lines;
  ed->digest = playlistedit::rowsDigest(d->ids, rows);
  // The list loses its top bar (the page's topBar() is false while the
  // editor lives), one item of ListLayout::kPitch above row 0 (every item
  // is one pitch): the offset a pitch less keeps the same rows where they
  // were, in a band of 126 px with the bar under it. (Read after the
  // collapse: an inline bar folding keeps the row at the top where it is,
  // and moves the offset.)
  list_.collapse();
  const int32_t off = list_.offset();
  setListBand(QueuePage::kEditBand);
  list_.reload();
  list_.scrollTo(off >= ListLayout::kPitch ? off - ListLayout::kPitch : 0);
  drawEditBar();
  page_->repaintHeader();
  Serial.printf("[ui] playlists: edit mode on (%08lx, %lu rows)\n", static_cast<unsigned long>(ed->id),
                static_cast<unsigned long>(rows));
}

void Ui::endPlaylistEdit(const char* why) {
  if (!plEditor_) return;
  closePlaylistEditor(why);
  if (!started_ || suspended_ || page_ != &libraryPage_ || !isPlaylist(nav_.top())) return;
  // The top bar back above the same rows (the offset a pitch more; at the
  // top, the bar shows over them), the band whole: its next frame draws
  // where the bar was (setHeight() invalidates).
  const int32_t off = list_.offset();
  setListBand(ListView::kHeight);
  list_.reload();
  list_.scrollTo(off > 0 ? off + ListLayout::kPitch : 0);
  page_->repaintHeader();
}

void Ui::closePlaylistEditor(const char* why) {
  PlaylistEditor* const ed = plEditor_;
  if (!ed) return;
  const uint32_t id = ed->id;
  plEditor_ = nullptr;
  psramDelete(ed);
  Serial.printf("[ui] playlists: edit mode off (%08lx): %s\n", static_cast<unsigned long>(id), why);
}

void Ui::playlistEditEdge(const char* why) {
  const PlaylistEditor* const ed = plEditor_;
  if (!ed) return;
  // The page's leave() saved the edit layout's offset (ListView::detach()),
  // which has no top bar row: its entry still on the Library tab's stack
  // gets that row back, so the page shows plain with the same rows where
  // they were (a popped one is gone and needs none; -1 and kShowPlaying
  // aren't places). Not in the page's leave(): the news pass's leave() and
  // enter() keep edit mode, and its offset the edit layout's.
  const int depth = nav_.depth(NavModel::Tab::Library);
  for (int i = 0; i < depth; ++i) {
    NavModel::PageRef& p = nav_.at(NavModel::Tab::Library, i);
    if (isPlaylist(p) && p.id == ed->id && p.scrollPx > 0) p.scrollPx += ListLayout::kPitch;
  }
  closePlaylistEditor(why);
}

void Ui::playlistEditEntered() {
  PlaylistEditor* const ed = plEditor_;
  if (!ed) return;
  // (Before the page's enterList(): a close here gives its entry back the
  // top bar's row, through the edge, before the list is attached at it.
  // Its band whole again, but not under a modal (the news pass's re-read
  // under a sheet, a dialog or the name pad): the scroller's registers
  // aren't behind the dark gate, and the modal, drawn through the edit
  // band's rotated mapping, would show shifted; the page's repaint() sets
  // it once the modal goes, as updateStatus() waits.)
  const NavModel::PageRef& top = nav_.top();
  if (!isPlaylist(top) || top.id != ed->id) {
    playlistEditEdge("another page");
    if (!modalUp()) setListBand(ListView::kHeight);
    return;
  }
  const playlist::Doc* const d = host_.playlistDoc();
  if (!d || d->id != ed->id) {
    playlistEditEdge("its playlist isn't read");
    if (!modalUp()) setListBand(ListView::kHeight);
    return;
  }
  // The same rows in the same order keep their ticks; anything else (an
  // add, a Remove from the console, a move: the seq and the counts kept,
  // not the order) clears them.
  const uint32_t dg = playlistedit::rowsDigest(d->ids, d->shown);
  const bool counts = d->seq == ed->seq && d->lines == ed->lines && d->shown == ed->ticks.size();
  if (!counts || dg != ed->digest) {
    const uint32_t wasSeq = ed->seq, wasLines = ed->lines;
    if (!ed->ticks.resize(d->shown) && d->shown) {
      playlistEditEdge("no memory for its ticks");
      if (!modalUp()) setListBand(ListView::kHeight);
      toast(tr(S::toast_no_memory), false, QueueModel::kNone, millis());
      return;
    }
    ed->seq = d->seq;
    ed->lines = d->lines;
    ed->digest = dg;
    Serial.printf("[ui] playlists: edit: ticks cleared (the playlist changed: seq %lu -> %lu, %lu -> %lu lines%s)\n",
                  static_cast<unsigned long>(wasSeq), static_cast<unsigned long>(d->seq),
                  static_cast<unsigned long>(wasLines), static_cast<unsigned long>(d->lines),
                  counts ? ", its rows' order" : "");
  }
  // (Nothing drawn: the page's enterList() and drawEditBar() follow; under
  // a modal the news pass's dark gate holds.)
  if (list_.height() != QueuePage::kEditBand) setListBand(QueuePage::kEditBand);
}

// ---- the bar, the ticks, the header ----

void Ui::drawEditBar() {
  const PlaylistEditor* const ed = plEditor_;
  if (!ed || !started_ || suspended_ || page_ != &libraryPage_ || !isPlaylist(nav_.top())) return;
  const uint32_t n = ed->ticks.size();
  editbar::drawPlaylistBar(ed->ticks.count(), playlistedit::canMove(ed->ticks, n, true),
                           playlistedit::canMove(ed->ticks, n, false), ed->pressed);
}

void Ui::editBarEvent(const InputEvent& e) {
  using T = InputEvent::Type;
  PlaylistEditor* const ed = plEditor_;
  if (!ed) return;
  switch (e.type) {
    case T::Down: {
      // Only what would act presses: Remove with some ticked, ▲ or ▼ when a
      // move that way changes something, … always.
      const int b = uitext::plEditBarAt(e.x, e.atRightEdge());
      const bool live =
          b == 3 || (b == 0 ? ed->ticks.count() > 0 : playlistedit::canMove(ed->ticks, ed->ticks.size(), b == 1));
      ed->pressed = static_cast<int8_t>(live ? b : -1);
      if (live) drawEditBar();
      return;
    }
    case T::Tap: {
      // Where it went down acts (its press look first gone: a Remove or a
      // move writes the card before the next draw).
      const int b = ed->pressed;
      ed->pressed = -1;
      ed->onBar = false;
      drawEditBar();
      if (b < 0) return;
      tick();
      if (b == 0) {
        Serial.printf("[ui] playlists: edit: Remove %lu\n", static_cast<unsigned long>(ed->ticks.count()));
        editRemove();
      } else if (b == 1 || b == 2) {
        Serial.printf("[ui] playlists: edit: %s\n", b == 1 ? "up" : "down");
        editMove(b == 1);
      } else {
        openEditMore();  // (its line)
      }
      return;
    }
    case T::DragStart:
    case T::Release:
    case T::Cancel:
    case T::DragEnd: {
      // (A swipe from the strip never gets here: the page hands it to the
      // list.)
      const bool was = ed->pressed >= 0;
      ed->pressed = -1;
      if (e.type != T::DragStart) ed->onBar = false;
      if (was) drawEditBar();
      return;
    }
    default:
      return;
  }
}

void Ui::editToggled() {
  if (!plEditor_ || !started_ || suspended_ || page_ != &libraryPage_ || !isPlaylist(nav_.top())) return;
  drawEditBar();
  page_->repaintHeader();
}

void Ui::editAll() {
  PlaylistEditor* const ed = plEditor_;
  if (!ed || !started_ || suspended_ || page_ != &libraryPage_ || !isPlaylist(nav_.top())) return;
  const uint32_t n = ed->ticks.size();
  if (!n) return;
  ed->ticks.setAll(ed->ticks.count() != n);  // all, or (all were) none
  list_.refreshAll();
  drawEditBar();
  page_->repaintHeader();
  Serial.printf("[ui] playlists: edit: %s (%lu rows)\n", ed->ticks.count() ? "all ticked" : "none ticked",
                static_cast<unsigned long>(n));
}

// ---- the edits ----

__attribute__((noinline)) void Ui::editRemove() {
  using W = playlist::Edited::What;
  PlaylistEditor* const ed = plEditor_;
  if (!ed) return;
  if (state_.libraryFenced) {
    toast(tr(S::library_updating_wait), false);
    return;
  }
  if (!ed->ticks.count()) return;
  const playlist::Edited r = host_.playlistRemove(ed->id, ed->ticks);
  // The page reads what is on the card now, before any text (the answer's
  // frame does no card work); the editor may be gone after it.
  if (readsAgain(r)) {
    playlistsNewsPass(r.what == W::Failed || r.what == W::CardFailed ? "an edit's write failed"
                                                                      : "an edit found the file changed");
  }
  editAnswered(r, true, false);
}

__attribute__((noinline)) void Ui::editMove(bool up) {
  using W = playlist::Edited::What;
  PlaylistEditor* const ed = plEditor_;
  if (!ed) return;
  if (state_.libraryFenced) {
    toast(tr(S::library_updating_wait), false);
    return;
  }
  if (!playlistedit::canMove(ed->ticks, ed->ticks.size(), up)) return;
  // (The ticks follow their rows in the store's Ok.)
  const playlist::Edited r = host_.playlistMove(ed->id, ed->ticks, up);
  if (readsAgain(r)) {
    playlistsNewsPass(r.what == W::Failed || r.what == W::CardFailed ? "an edit's write failed"
                                                                      : "an edit found the file changed");
  }
  editAnswered(r, false, up);
}

__attribute__((noinline)) void Ui::editAnswered(const playlist::Edited& r, bool remove, bool up) {
  using W = playlist::Edited::What;
  const char* const act = remove ? "the Remove" : up ? "the move up" : "the move down";
  if (r.what == W::Ok) {
    // The store swapped the new file's doc in place: no news for the page
    // (only a list it held and freed raises any: taken here, as an add's).
    (void)host_.playlistsTakeNews();
    PlaylistEditor* const ed = plEditor_;
    const playlist::Doc* const d = host_.playlistDoc();
    if (!ed || !d || d->id != ed->id || !started_ || suspended_ || page_ != &libraryPage_ ||
        !isPlaylist(nav_.top())) {
      Serial.printf("[ui] playlists: edit: %s done, its page no longer edits it\n", act);
      return;
    }
    if (remove && !ed->ticks.resize(d->shown) && d->shown) {
      endPlaylistEdit("no memory for its ticks");
      toast(tr(S::toast_no_memory), false, QueueModel::kNone, millis());
      return;
    }
    ed->seq = d->seq;
    ed->lines = d->lines;
    ed->digest = playlistedit::rowsDigest(d->ids, d->shown);
    if (remove) {
      // Edit mode stays (the canvas), nothing ticked over the rows left.
      list_.reload();
      char t[128];
      trnf(t, sizeof(t), S::queue_removed_n, r.rows, r.rows);
      drawEditBar();
      page_->repaintHeader();
      playlistToast(t, r.id, /*view=*/false, /*undo=*/true);  // (its 4 s from millis())
      return;
    }
    // A move: the same rows, in another order; the moved block on screen
    // (else the nearest) kept in view, so a far one never takes the list
    // away. A playlist Undo toast up goes: its record went with the write.
    list_.refreshAll();
    uint32_t first = 0, last = 0;
    if (!list_.visibleRows(&first, &last)) first = last = up ? r.lo : r.hi;
    list_.revealRow(playlistedit::revealAfterMove(ed->ticks, up, r.lo, r.hi, first, last));
    drawEditBar();
    if (toast_.up() && toast_.undoesPlaylist()) {
      const int was = toast_.bottom();
      toast_.hide();
      uncover(was);
      Serial.println("[ui] playlists: the toast's Undo went with the move (its record did)");
    }
    return;
  }
  Serial.printf("[ui] playlists: edit: %s not done: %s\n", act, playlist::editedName(r.what));
  switch (r.what) {
    case W::Nothing:
    case W::NoDoc:
      input_.missBuzz();
      return;
    case W::Refused:  // (the fence, the card held)
    case W::Stale:    // (the doc is another index's)
      toast(tr(S::library_updating_wait), false, QueueModel::kNone, millis());
      return;
    case W::NoMemory:
      toast(tr(S::toast_no_memory), false, QueueModel::kNone, millis());
      return;
    case W::Changed:
    case W::Missing:
    case W::Bad:
    case W::NotWhole: {
      // Read again by the caller (the editor reconciled, or ended): most
      // often the same card mounted again and nothing changed, so the tap
      // is asked again; "Can't read" only when it no longer reads.
      const playlist::Doc* const d = host_.playlistDoc();
      if (d && d->id == r.id) {
        input_.missBuzz();
        Serial.println("[ui] playlists: edit: read again (the card was mounted again, or the file changed): tap "
                       "again");
      } else {
        toast(tr(S::playlist_cant_read), false, QueueModel::kNone, millis());
      }
      return;
    }
    default:  // NoStore, CardFailed, Failed (a write's re-read was the caller's)
      warn(tr(S::playlist_not_saved), millis());
      return;
  }
}

// ---- the More sheet ----

void Ui::openEditMore() {
  const PlaylistEditor* const ed = plEditor_;
  const playlist::Doc* const d = host_.playlistDoc();
  if (!ed || !d || d->id != ed->id || !started_ || suspended_ || page_ != &libraryPage_ || !isPlaylist(nav_.top())) {
    return;
  }
  // (Rename… stays under: a row that left would draw the whole screen again
  // when its pad opened over the page.)
  const char* const rows[2] = {tr(S::playlist_rename), tr(S::playlist_delete)};
  openSheet(page_, d->name, rows, 2, nullptr, -1, /*danger=*/1);
  // (Asked after the open: openSheet() first closes a sheet up, whose -1
  // would clear it. The editor read again: that close answers its owner.)
  if (PlaylistEditor* const now = plEditor_) now->ask = PlaylistEditor::Ask::More;
  Serial.println("[ui] playlists: edit: the More sheet (Rename..., Delete playlist...)");
}

}  // namespace ui
