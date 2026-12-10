// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// The playlist picker's side of the Ui (docs/ARCHITECTURE.md "Playlists";
// the playlists design's step 2b): its way in (a hold sheet's
// "+ Playlist…", Now Playing's "Add to playlist…", the Queue's Save as a
// playlist…: the item stashed in the host's store, the picker pushed once
// the sheet's answer is done), the edge that keeps it transient (no tab
// keeps one, nor its stash), a pick and the add's toast, the Undo of a
// playlist's last change (an add, the picker's New, a rename, a remove, a
// delete), the library update's memory check's give-back, and the
// console's forms for them. Members of ui::Ui in a file of their own, as
// ui/UiPlaylists.cpp (the name pad, its Save, the news pass). The picker's
// page is LibraryPage's (PageKind::PlaylistPick); every block it reads is
// the host's (app/PlaylistStore's, PSRAM), read anew at each act, never
// kept.
#include "ui/Ui.h"
#include <M5Unified.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "LibraryText.h"
#include "TrackCatalog.h"
#include "UiStrings.h"
#include "UiText.h"
#include "ui/Fonts.h"
#include "ui/Theme.h"

namespace ui {

using uistr::S;

namespace {

// uiYt's item: the playing track stashed for the picker as Now Playing's
// Add to playlist… stashes it (its title: "…, 1 track"), refused where
// that menu refuses (a line saying why). True: stashed, the picker due
// (Ui::pickPlaylist(), whose own refusals say why). (A frame of its own:
// the title's 96 B are never under the picker's listing.)
__attribute__((noinline)) bool stashPlaying(Ui& ui) {
  const AppState& s = ui.state();
  const LibraryIndex* index = ui.library().index();
  const char* no = s.current < 0                                                   ? "nothing is playing"
                   : TrackCatalog::isBuiltin(s.trackId)                            ? "a built-in track"
                   : !index || !index->ready() || s.trackId >= index->trackCount() ? "the Library isn't ready"
                   : ui.browsingSynthetic()                                        ? "a synthetic library (uil)"
                                                                                   : nullptr;
  if (no) {
    Serial.printf("[ui] playlists: uiYt: refused (%s)\n", no);
    return false;
  }
  char t[96];
  ui.player().catalog().title(s.trackId, t, sizeof(t));
  Serial.printf("[ui] playlists: uiYt: \"%s\" (track %lu) to a playlist\n", t, static_cast<unsigned long>(s.trackId));
  const uint32_t one = s.trackId;
  return ui.pickPlaylist(IdView::of(&one, 1), t);  // (its line: "<title>, 1 track")
}

// The store's Undo record, for the Undo's lines (each a frame of its own,
// off the Undo's card chain). What it puts back when it is playlist `id`'s
// (the toast's change), else "another change" (the store answers Nothing).
__attribute__((noinline)) const char* undoKindOf(const UiHost& host, uint32_t id) {
  uint32_t of = 0;
  const playlist::UndoKind k = host.playlistUndoKind(&of);
  return of == id ? playlist::undoKindName(k) : "another change";
}
// A delete of `id` still recorded after its Undo's amber answer (CardFailed
// or Failed): no card answered before the call, or the rename back failed
// (its .del the only copy; or, a rename cut half way whose retire was
// refused, the playlist back with its .del on the same chain). Yu tries
// again: untrash() answers Changed, nothing done, once <id>.txt is there.
__attribute__((noinline)) bool deleteKept(const UiHost& host, uint32_t id) {
  uint32_t of = 0;
  return host.playlistUndoKind(&of) == playlist::UndoKind::Delete && of == id;
}
// The record is the making of playlist `id` (the picker's New): its Undo,
// answered Ok, takes that playlist away (put aside as a delete is).
__attribute__((noinline)) bool madeOf(const UiHost& host, uint32_t id) {
  uint32_t of = 0;
  return host.playlistUndoKind(&of) == playlist::UndoKind::Made && of == id;
}
// The picker's New taken back: playlist `id`'s page out of the Library
// tab's stack wherever it isn't the page on screen (that one closes by
// back()): its row opened under the New's toast, then another tab shown, or
// the picker pushed over it. The pages above it are kept, so the tab shows
// its top as it was left and its ‹ skips the gone playlist, never "Can't
// read this playlist". (Its leave() ran when it was covered or its tab
// left: nothing of it is held. A picker over it moves down a level: the
// Undo's news pass, next, enters it again at its new place.) How many
// went. (Off the Undo's card chain.)
__attribute__((noinline)) int dropGonePages(NavModel& nav, uint32_t id) {
  const NavModel::Tab lib = NavModel::Tab::Library;
  const int depth = nav.depth(lib);
  const int below = nav.tab() == lib ? depth - 1 : depth;  // (the page on screen never taken here)
  int kept = 1;  // (a root is never a playlist's page)
  for (int k = 1; k < depth; ++k) {
    const NavModel::PageRef p = nav.at(lib, k);
    if (k < below && p.kind == static_cast<uint8_t>(PageKind::Playlist) && p.id == id) continue;
    nav.at(lib, kept++) = p;
  }
  // (Its own entries, moved down in place: replaceAboveRoot() cuts the depth.)
  if (kept < depth) nav.replaceAboveRoot(lib, &nav.at(lib, 1), kept - 1);
  return depth - kept;
}

}  // namespace

// ---- the way in ----

bool Ui::pickPlaylist(const IdView& ids, const char* label) {
  if (!started_ || suspended_ || ids.count == 0) return false;
  if (state_.libraryFenced) {
    Serial.println("[ui] playlists: + Playlist...: refused (the library is updating)");
    toast(tr(S::library_updating_wait), false);
    return false;
  }
  if (!host_.playlistsAvailable()) {
    Serial.println("[ui] playlists: + Playlist...: refused (no store: the card's FatFs or PSRAM)");
    warn(tr(S::playlist_not_saved));
    return false;
  }
  const uint32_t n = ids.count < playlist::kMaxTracks ? ids.count : playlist::kMaxTracks;
  // The item's name and its whole count, made for the header's room
  // ("Discovery, 14 tracks"; a track's "Lanterns Over the Water, 1 track").
  // (128: the store's label room, kLabelBytes.)
  char line[128];
  librarytext::holdTitle(Fonts::instance().fit(Font::Small), uitext::kPickTitleW, label ? label : "", ids.count, line,
                         sizeof(line));
  uint32_t* s = host_.playlistStash(n, ids.count, line);
  if (!s) {
    // The store dropped the stash held before it failed: a picker up
    // (uiYt over it) has no item left.
    dropPlaylistPick("its item went with the failed stash");
    toast(tr(S::toast_no_memory), false);  // (its [playlist] line says why)
    return false;
  }
  for (uint32_t k = 0; k < n; ++k) s[k] = ids[k];
  pickDue_ = true;
  return true;
}

bool Ui::openPlaylistPick() {
  pickDue_ = false;
  const uint32_t n = host_.playlistStashed();
  if (!n) return false;
  if (!started_ || suspended_) {
    host_.playlistStashDrop("the UI isn't up");
    return false;
  }
  if (state_.libraryFenced) {
    host_.playlistStashDrop("the library is updating");
    toast(tr(S::library_updating_wait), false);
    return false;
  }
  push(ref(PageKind::PlaylistPick));
  // The settle, as a sheet's (route()): the finger that opened it, coming
  // back, lands on a playlist row, and a pick writes the card. Stamped
  // after the push, so its listing's time doesn't use up the window.
  sheetOpenedMs_ = millis();
  Serial.printf("[ui] playlists: the picker for \"%s\" (%lu tracks) over %s\n", host_.playlistStashLabel(),
                static_cast<unsigned long>(n), NavModel::name(nav_.tab()));
  return true;
}

void Ui::playlistPickEdge() {
  const auto pick = static_cast<uint8_t>(PageKind::PlaylistPick);
  const uint8_t popped = nav_.popTopsOf(pick);  // (every tab but the current one)
  for (int t = 0; t < NavModel::kTabs; ++t) {
    if (!(popped & (1u << t))) continue;
    Serial.printf("[ui] playlists: the picker left the %s tab (no tab keeps one)\n",
                  NavModel::name(static_cast<NavModel::Tab>(t)));
  }
  if (nav_.top().kind != pick && host_.playlistStashed()) host_.playlistStashDrop("the picker closed");
}

// ---- a pick, and the add's toast ----

__attribute__((noinline)) void Ui::playlistPicked(uint32_t id) {
  const playlist::Added a = host_.playlistAdd(id);  // (its [playlist] line)
  // The add's news (the list it freed, a page of it closed) is the page
  // under's to read as it enters (back()'s showTop()); taken here, the next
  // pass's news pass would read it again.
  (void)host_.playlistsTakeNews();
  if (playlistPickShown()) back();  // the picker goes, whatever the add said (the canvas's pick())
  playlistAdded(a);
}

__attribute__((noinline)) void Ui::playlistAdded(const playlist::Added& a) {
  using W = playlist::Added::What;
  char t[128];
  // The notes' time counts from now: the add's card work and the page
  // under's re-entry (back()) ran since nowMs_ was read. (The toast with
  // Undo takes its own clock: playlistToast().)
  const uint32_t at = millis();
  switch (a.what) {
    case W::Ok:
      if (a.added >= a.offered) {
        trnf(t, sizeof(t), S::playlist_added_to, a.added, a.added, a.name);
      } else {
        trnf(t, sizeof(t), S::playlist_added_some, a.added, a.added, a.offered, a.name);
      }
      playlistToast(t, a.id, /*view=*/true, /*undo=*/true);
      return;
    case W::Already:
      trf(t, sizeof(t), S::playlist_already_in, a.name);
      warn(t, at);
      return;
    case W::Full:
      trnf(t, sizeof(t), S::playlist_tracks_full, playlist::kMaxTracks, playlist::kMaxTracks);
      warn(t, at);
      return;
    case W::Nothing:
      warn(tr(S::now_playing_builtin_not_in_library), at);  // (test tones alone: queued from the console)
      return;
    case W::Refused:
    case W::Stale:
    case W::NoStash: toast(tr(S::library_updating_wait), false, QueueModel::kNone, at); return;
    case W::NoMemory: toast(tr(S::toast_no_memory), false, QueueModel::kNone, at); return;
    case W::Missing:
    case W::Bad:
    case W::NotWhole: toast(tr(S::playlist_cant_read), false, QueueModel::kNone, at); return;
    default: warn(tr(S::playlist_not_saved), at); return;  // NoStore, CardFailed, Failed
  }
}

// ---- a playlist change's Undo ----

// The toast's Undo of a playlist's last change (an add, the picker's New, a
// rename, a remove, a delete: the store's one record, whichever it is).
__attribute__((noinline)) void Ui::undoPlaylistAdd(int was) {
  const uint32_t id = viewKey_;
  const char* const kind = undoKindOf(host_, id);  // (what it undoes, for the lines)
  const bool made = madeOf(host_, id);  // (read before the store's answer uses the record)
  const playlist::Undid u = host_.playlistUndo(id);  // (its [playlist] line)
  using U = playlist::Undid;
  if (u == U::Refused || u == U::NoMemory) {
    // Refused before any card call (the fence, the card held, no memory):
    // the store kept the record, so the toast stays with its Undo for the
    // rest of its time, drawn unpressed (the sleep toast's refused tap), and
    // a tap after the fence lifts can still take the change back (but a
    // remove's: the fence dropped its record, so that tap answers Nothing to
    // undo). (The buzz alone, no tick: the tap's tick waits for the store's
    // answer.)
    toast_.draw(0);
    input_.missBuzz();
    Serial.printf("[ui] undo: playlist %08lx (%s): refused (%s): the toast stays, its Undo still offered\n",
                  static_cast<unsigned long>(id), kind,
                  u == U::NoMemory ? "no memory" : state_.libraryFenced ? "the library is updating" : "the card held");
    return;
  }
  tick();  // (it acted: the tap's tick, after the card work)
  viewKey_ = QueueModel::kNone;
  const bool kept = (u == U::CardFailed || u == U::Failed) && deleteKept(host_, id);
  Serial.printf("[ui] undo: playlist %08lx (%s): %s%s\n", static_cast<unsigned long>(id), kind, playlist::undidName(u),
                kept ? " (its record kept: Yu tries again once the card answers)" : "");
  // The store's news (a rewrite, a rename back or aside: the held list
  // freed, a page of it closed) read now, so a shown Playlists view,
  // playlist page or picker reads anew before the answer's time starts.
  // A new playlist's Undo with that playlist's page shown (opened from its
  // row under the toast): the page goes, as the delete's does, and the
  // Playlists view under it lists anew as back() enters it (not "Can't
  // read this playlist" for a playlist taken away on purpose). Its page
  // anywhere else on the Library tab (that tab left, or the picker over
  // it) is taken out of the stack, so a return there never lands on it.
  if (u == U::Ok && made && started_ && !suspended_ && page_ == &libraryPage_ &&
      nav_.top().kind == static_cast<uint8_t>(PageKind::Playlist) && nav_.top().id == id) {
    Serial.printf("[ui] undo: playlist %08lx: its page closed (the playlist is gone)\n",
                  static_cast<unsigned long>(id));
    (void)host_.playlistsTakeNews();
    back();
  } else {
    if (u == U::Ok && made && dropGonePages(nav_, id)) {
      Serial.printf("[ui] undo: playlist %08lx: its page taken off the Library tab's stack (the playlist is gone)\n",
                    static_cast<unsigned long>(id));
    }
    playlistsNewsPass("the Undo");
  }
  const bool amber = u == U::NoStore || u == U::CardFailed || u == U::Failed;
  const S text = u == U::Ok ? S::toast_undone
                 : amber    ? S::playlist_not_saved
                            : S::toast_nothing_to_undo;  // Nothing, Changed, Missing
  // (millis(): the card work and the news pass ran since nowMs_ was read;
  // its 1.8 s count from now.)
  toast_.show(tr(text), false, false, amber ? col::AMBER : accent(), millis());
  uncover(was);
  // What Auto DJ held for this toast shows once the answer goes, not over
  // it (not undone(): the queue didn't change).
  djNews_.afterToast();
}

// ---- the picker's item gone under it (the memory check, a failed stash) ----

void Ui::dropPlaylistPick(const char* why) {
  if (!started_ || suspended_ || !playlistPickShown() || host_.playlistStashed()) return;
  Serial.printf("[ui] playlists: the picker closed: %s\n", why);
  (void)host_.playlistsTakeNews();  // (the page under enters anew)
  back();  // (a pad over it closed by back()'s closeModal(); dark: drawn at the wake)
}

// ---- the console's forms ----

// uiYt: the playing track to a playlist, as Now Playing's Add to
// playlist… (the picker over the tab shown); uiYp: the picker's item and
// its rows in its order (the New playlist row 0 while it shows); uiYp<8
// hex>: that row picked, as its tap (exactly 8 hex digits; refused unless
// the picker's list holds it); uiYpn: its New playlist row (the name pad
// over it); uiYx: its ✕; uiYu: the toast's Undo as its tap, only when it is
// a playlist change's. Each of the picker's needs it up (uiYq, uiYt, or
// "+ Playlist…" first). Ui::command() asks here after edit mode's forms
// (playlistEditCommand()) and before playlistsCommand(): none of these
// letters is a hex digit, so uiY<8 hex> is never taken.
// False: not one of these forms (playlistsCommand()'s help).
bool Ui::playlistPickCommand(const char* a) {
  const char c = a[0];
  const bool hexId = c == 'p' && std::strlen(a + 1) == 8 && std::strspn(a + 1, "0123456789abcdefABCDEF") == 8;
  const bool form = ((c == 't' || c == 'x' || c == 'u' || c == 'p') && !a[1]) || (c == 'p' && a[1] == 'n' && !a[2]) ||
                    hexId;
  if (!form) return false;
  const char* drawn = dark_ ? " (in the dark: drawn at the wake)" : "";
  if (c == 't') {
    if (stashPlaying(*this)) openPlaylistPick();  // (its lines: up, or why not)
    return true;
  }
  if (c == 'u') {
    if (!toast_.up() || !toast_.undoesPlaylist()) {
      Serial.println("[ui] playlists: uiYu: no playlist change's Undo on the toast");
      return true;
    }
    undoPlaylistAdd(toast_.bottom());  // (its lines: the store's, the answer's; its tick or buzz)
    return true;
  }
  if (!playlistPickShown()) {
    Serial.printf("[ui] playlists: uiY%s: no picker up (uiYq, uiYt, or + Playlist... first)\n", a);
    return true;
  }
  if (c == 'x') {
    Serial.printf("[ui] playlists: uiYx: the picker's X%s\n", drawn);
    tick();
    back();  // (the edge drops its stash)
    return true;
  }
  if (a[1] == 'n') {
    tick();
    openNamePad(NamePad::For::FromPicker);  // (its lines: up, or why not)
    return true;
  }
  const playlist::Catalogue* list = host_.playlists();
  if (hexId) {
    const uint32_t id = static_cast<uint32_t>(std::strtoul(a + 1, nullptr, 16));
    if (!list || !list->find(id)) {
      Serial.printf("[ui] playlists: uiYp%s: not in the picker's list\n", a + 1);
      return true;
    }
    tick();
    playlistPicked(id);  // (its lines: the store's, the toast's)
    return true;
  }
  const uint32_t stashed = host_.playlistStashed();
  Serial.printf("[ui] playlists: uiYp: the picker over %s, its item \"%s\" (%lu of %lu tracks)%s\n",
                NavModel::name(nav_.tab()), host_.playlistStashLabel(), static_cast<unsigned long>(stashed),
                static_cast<unsigned long>(host_.playlistStashOffered()), drawn);
  if (host_.playlistsAvailable()) Serial.println("[ui] playlists:   0 New playlist");
  if (!list) {
    Serial.println("[ui] playlists:   (no list held: the card held, failed or out, or no memory)");
    return true;
  }
  if (!list->count) Serial.println("[ui] playlists:   (no playlists yet)");
  for (uint32_t k = 0; k < list->count; ++k) {
    const playlist::Entry& e = list->entries[list->recent ? list->recent[k] : k];
    Serial.printf("[ui] playlists: %3lu %08lx \"%s\" %u track%s, seq %lu\n", static_cast<unsigned long>(k + 1),
                  static_cast<unsigned long>(e.id), e.name, static_cast<unsigned>(e.tracks), e.tracks == 1 ? "" : "s",
                  static_cast<unsigned long>(e.seq));
  }
  return true;
}

}  // namespace ui
