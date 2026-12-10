// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// A playlist page's edit mode, part two (docs/ARCHITECTURE.md
// "Playlists"): the More sheet's answers (Rename…: the name pad in rename
// mode; Delete playlist…: the dialog), the delete (its file put aside, the
// page gone, "Deleted" with Undo) and the console's uiYe forms. Members of
// ui::Ui in a file of their own, as ui/UiPlaylistEdit.cpp (the editor's
// life, the bar, an edit's answer). The editor (ui/PlaylistEditor, PSRAM)
// is read again after every call that can free it.
#include "ui/Ui.h"
#include <M5Unified.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "LibraryText.h"
#include "PlaylistEdit.h"
#include "UiStrings.h"
#include "UiText.h"
#include "ui/Fonts.h"
#include "ui/PlaylistEditor.h"

namespace ui {

using uistr::S;

namespace {

bool isPlaylist(const NavModel::PageRef& p) { return p.kind == static_cast<uint8_t>(PageKind::Playlist); }

// uiYe's rows: "<a>" or "<a>-<b>", 1-based as the page numbers them, digits
// only. False: not that form.
bool parseRows(const char* f, uint32_t* from, uint32_t* to) {
  if (*f < '0' || *f > '9') return false;
  char* end = nullptr;
  const unsigned long a = std::strtoul(f, &end, 10);
  unsigned long b = a;
  if (*end == '-') {
    const char* const g = end + 1;
    if (*g < '0' || *g > '9') return false;
    b = std::strtoul(g, &end, 10);
  }
  if (*end || a == 0 || b < a) return false;
  *from = static_cast<uint32_t>(a);
  *to = static_cast<uint32_t>(b);
  return true;
}

}  // namespace

// ---- the More sheet's answers ----

void Ui::editSheetAnswer(int choice) {
  PlaylistEditor* const ed = plEditor_;
  if (!ed || ed->ask != PlaylistEditor::Ask::More) return;
  ed->ask = PlaylistEditor::Ask::None;
  if (choice == 0) {
    // The pad over the page: edit mode and its ticks stay under it.
    openRenamePad(ed->id);  // (its lines: up, or why not)
  } else if (choice == 1) {
    ed->ask = PlaylistEditor::Ask::Delete;
    askDeletePlaylist();
  } else {
    Serial.println("[ui] playlists: edit: the More sheet closed (nothing asked)");
  }
}

__attribute__((noinline)) void Ui::askDeletePlaylist() {
  PlaylistEditor* const ed = plEditor_;
  if (!ed) return;
  const playlist::Doc* const d = host_.playlistDoc();
  if (!d || d->id != ed->id) {
    ed->ask = PlaylistEditor::Ask::None;
    Serial.printf("[ui] playlists: delete %08lx: its playlist isn't read: not asked\n",
                  static_cast<unsigned long>(ed->id));
    return;
  }
  // "Delete Road trip?": the name cut to what the words leave, never the
  // words (a draw would cut ja's verb). The body counts the tracks its page
  // shows (the library's: they stay on the card), or says there are none.
  char title[96];
  char body[256];
  librarytext::nameIn(Fonts::instance().fit(Font::Bold), uitext::kDialogTitleW, S::playlist_delete_confirm_title,
                      d->name, title, sizeof(title));
  if (d->shown) {
    trnf(body, sizeof(body), S::playlist_delete_confirm_body, d->shown, uistr::grouped(d->shown));
  } else {
    trf(body, sizeof(body), S::playlist_no_tracks);
  }
  const char* const buttons[2] = {tr(S::dialog_cancel), tr(S::playlist_delete_confirm_button)};
  Serial.printf("[ui] playlists: delete %08lx \"%s\": asked\n", static_cast<unsigned long>(d->id), d->name);
  openDialog(page_, title, body, buttons, 2, /*danger=*/true);  // (its owner the page: LibraryPage::onDialog())
  // (The settle, as a sheet's: Delete lies under the More sheet's row, so a
  // double tap on the row would answer the dialog before it was read.)
  sheetOpenedMs_ = millis();
}

void Ui::editDialogAnswer(int button) {
  PlaylistEditor* const ed = plEditor_;
  if (!ed || ed->ask != PlaylistEditor::Ask::Delete) return;
  ed->ask = PlaylistEditor::Ask::None;
  const uint32_t id = ed->id;
  if (button != 1) {
    Serial.printf("[ui] playlists: delete %08lx: %s: kept\n", static_cast<unsigned long>(id),
                  button < 0 ? "the dialog closed" : "Cancel");
    return;
  }
  // (Its name copied for the toast: the delete closes the doc.)
  char name[playlist::kNameBytes];
  const playlist::Doc* const d = host_.playlistDoc();
  if (d && d->id == id) {
    std::memcpy(name, d->name, sizeof(name));
  } else {
    name[0] = '\0';
  }
  deletePlaylist(id, name);  // (nothing of the editor after it: its back() frees it)
}

// ---- the delete ----

__attribute__((noinline)) void Ui::deletePlaylist(uint32_t id, const char* name) {
  using W = playlist::Edited::What;
  const playlist::Edited r = host_.playlistDelete(id);  // (its [playlist] line)
  // (Its page is over the Playlists root: pushed from its row, or put there
  // by showLibrary().)
  const bool shown = started_ && !suspended_ && page_ == &libraryPage_ && isPlaylist(nav_.top()) && nav_.top().id == id;
  switch (r.what) {
    case W::Ok:
      // The store closed its doc and freed any list (news): taken here, and
      // the Playlists view lists anew as back() enters it (showTop()'s edge
      // ends edit mode; the listing purges every other .del).
      (void)host_.playlistsTakeNews();
      if (shown) back();
      playlistDeletedToast(name, id);
      return;
    case W::Missing:
      (void)host_.playlistsTakeNews();
      if (shown) back();
      toast(tr(S::playlist_cant_read), false, QueueModel::kNone, millis());
      return;
    case W::Refused:  // (the fence, the card held)
      toast(tr(S::library_updating_wait), false, QueueModel::kNone, millis());
      return;
    case W::NoMemory:
      toast(tr(S::toast_no_memory), false, QueueModel::kNone, millis());
      return;
    default:  // NoStore, CardFailed, Failed: edit mode stays while its playlist reads
      // (A rename aside that may have moved a name: the page reads what is
      // on the card, before the note; a re-read that finds no doc, as after
      // a card pulled mid-delete, ends edit mode: "Can't read this playlist".)
      if (r.touched) playlistsNewsPass("a delete that failed");
      warn(tr(S::playlist_not_deleted), millis());
      return;
  }
}

__attribute__((noinline)) void Ui::playlistDeletedToast(const char* name, uint32_t id) {
  char t[128];
  trf(t, sizeof(t), S::playlist_deleted, name);
  playlistToast(t, id, /*view=*/false, /*undo=*/true);  // (its 4 s from millis(): the listing ran)
}

// ---- the console's uiYe forms ----

// uiYe: the Edit pill's tap, or edit mode's ✕; uiYe<a>[-<b>]: rows a to b
// (1-based, as numbered) ticked or unticked as their taps; uiYea: All /
// None; uiYer: Remove; uiYeu / uiYed: ▲ / ▼; uiYem: the More sheet; uiYemr:
// its Rename… (the pad: uiYk, uiYs, uiYc); uiYemd: its Delete playlist…
// (the dialog); uiYemd1 / uiYemd0: the dialog's Delete / Cancel as their
// taps. Each needs a playlist's page shown, and all but uiYe edit mode. A
// sheet, dialog or pad up over the page goes first (its owner told, as a
// tap outside it), but for the dialog's buttons. Ui::command() asks
// here first: exactly 8 hex digits (an id may begin with an e) stay
// uiY<8 hex>'s, the page. False: not one of these forms.
bool Ui::playlistEditCommand(const char* a) {
  if (a[0] != 'e') return false;
  if (std::strlen(a) == 8 && std::strspn(a, "0123456789abcdefABCDEF") == 8) return false;
  const char* const f = a + 1;
  uint32_t from = 0, to = 0;
  const bool rows = parseRows(f, &from, &to);
  const bool dialogButton = f[0] == 'm' && f[1] == 'd' && (f[2] == '1' || f[2] == '0') && !f[3];
  const bool form = !f[0] || rows || dialogButton ||
                    ((f[0] == 'a' || f[0] == 'r' || f[0] == 'u' || f[0] == 'd' || f[0] == 'm') && !f[1]) ||
                    (f[0] == 'm' && (f[1] == 'r' || f[1] == 'd') && !f[2]);
  if (!form) {
    Serial.println("[ui] playlists: uiYe the Edit pill (or edit mode's X); uiYe<a>[-<b>] tick or untick rows "
                   "(1-based, as numbered); uiYea All/None; uiYer Remove; uiYeu/uiYed up/down; uiYem the More "
                   "sheet; uiYemr Rename... (the pad: uiYk, uiYk! empties it, uiYs, uiYc); uiYemd Delete "
                   "playlist... (the dialog); uiYemd1/uiYemd0 its Delete/Cancel (each on a playlist's page; a "
                   "sheet, dialog or pad up closed first, but for the dialog's buttons)");
    return true;
  }
  if (!started_ || suspended_ || page_ != &libraryPage_ || !isPlaylist(nav_.top())) {
    Serial.printf("[ui] playlists: uiY%s: no playlist's page shown (uiY<8 hex> first)\n", a);
    return true;
  }
  const char* const drawn = dark_ ? " (in the dark: drawn at the wake)" : "";
  if (dialogButton) {
    const PlaylistEditor* const ed = plEditor_;
    if (!dialog_.up() || !ed || ed->ask != PlaylistEditor::Ask::Delete) {
      Serial.printf("[ui] playlists: uiY%s: no delete dialog up (uiYemd first)\n", a);
      return true;
    }
    Serial.printf("[ui] playlists: uiY%s: the dialog's %s, as its tap%s\n", a, f[2] == '1' ? "Delete" : "Cancel",
                  drawn);
    answerDialog(f[2] == '1' ? 1 : 0, false, millis());  // (its tick; its owner the page)
    return true;
  }
  // (Its owner hears -1, as a tap outside it: an ask the editor held goes.)
  if (closeModal(true)) {
    repaintUnder();
    Serial.printf("[ui] playlists: uiY%s: the sheet, dialog or pad over the page closed first\n", a);
  }
  if (!f[0]) {
    Serial.printf("[ui] playlists: uiYe: %s, as its tap%s\n", plEditor_ ? "edit mode's X" : "the Edit pill", drawn);
    tick();
    if (plEditor_) {
      endPlaylistEdit("uiYe, as its X");
    } else {
      beginPlaylistEdit();  // (its lines: on, or why not)
    }
    return true;
  }
  PlaylistEditor* const ed = plEditor_;
  if (!ed) {
    Serial.printf("[ui] playlists: uiY%s: no edit mode (uiYe first)\n", a);
    return true;
  }
  const uint32_t n = ed->ticks.size();
  if (rows) {
    uint32_t toggled = 0;
    for (uint32_t r = from; r <= to && r <= n; ++r) {
      ed->ticks.toggle(r - 1);
      ++toggled;
    }
    if (!toggled) {
      Serial.printf("[ui] playlists: uiY%s: no such row (%lu rows)\n", a, static_cast<unsigned long>(n));
      return true;
    }
    tick();
    list_.refreshAll();
    editToggled();
    Serial.printf("[ui] playlists: uiY%s: %lu rows ticked or unticked as their taps: %lu of %lu ticked%s\n", a,
                  static_cast<unsigned long>(toggled), static_cast<unsigned long>(ed->ticks.count()),
                  static_cast<unsigned long>(n), drawn);
    return true;
  }
  switch (f[0]) {
    case 'a':
      if (!n) {
        Serial.printf("[ui] playlists: uiY%s: no rows to tick\n", a);
        return true;
      }
      tick();
      editAll();  // (its line)
      return true;
    case 'r':
      if (!ed->ticks.count()) {
        Serial.printf("[ui] playlists: uiY%s: nothing ticked\n", a);
        return true;
      }
      Serial.printf("[ui] playlists: uiY%s: Remove %lu, as its tap%s\n", a,
                    static_cast<unsigned long>(ed->ticks.count()), drawn);
      tick();
      editRemove();  // (its lines: the store's, the answer's)
      return true;
    case 'u':
    case 'd': {
      const bool up = f[0] == 'u';
      if (!playlistedit::canMove(ed->ticks, n, up)) {
        Serial.printf("[ui] playlists: uiY%s: nothing moves that way\n", a);
        return true;
      }
      Serial.printf("[ui] playlists: uiY%s: %s, as its tap%s\n", a, up ? "up" : "down", drawn);
      tick();
      editMove(up);  // (its lines: the store's, the answer's)
      return true;
    }
    default:  // 'm'
      tick();
      if (!f[1]) {
        openEditMore();  // (its line)
        return true;
      }
      // As the sheet's row: its answer, the sheet already gone.
      Serial.printf("[ui] playlists: uiY%s: the More sheet's %s, as its tap%s\n", a,
                    f[1] == 'r' ? "Rename..." : "Delete playlist...", drawn);
      ed->ask = PlaylistEditor::Ask::More;
      editSheetAnswer(f[1] == 'r' ? 0 : 1);  // (its lines)
      return true;
  }
}

}  // namespace ui
