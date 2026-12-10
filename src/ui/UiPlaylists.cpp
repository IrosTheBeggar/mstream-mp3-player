// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// The Ui's side of the playlists (docs/ARCHITECTURE.md "Playlists"; the
// playlists design): the name pad's open, close and Save (ui/NamePad: a new
// playlist, from the playlist picker's New playlist row, its item added, or
// a playlist's rename), the toasts a Save, an add or a rename says and
// their View (and their Undo: ui/UiPlaylistPick.cpp's), the store's news
// read under a shown Playlists view, playlist's page or picker, and the
// console's uiY. The picker's own members (its way in, its edge, a pick, a
// change's Undo) are ui/UiPlaylistPick.cpp's; a playlist page's edit mode
// is ui/UiPlaylistEdit.cpp's and ui/UiPlaylistEditMore.cpp's. Members of
// ui::Ui, in a file of their own beside ui/Ui.cpp (as ui/UiConsole.cpp
// holds Ui::command()). Every block they read is the host's
// (app/PlaylistStore's, PSRAM), read anew at each act, never kept.
#include "ui/Ui.h"
#include <M5Unified.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "LibraryText.h"
#include "PlaylistName.h"
#include "SearchLayout.h"
#include "UiStrings.h"
#include "UiText.h"
#include "app/Psram.h"
#include "ui/Fonts.h"
#include "ui/Gfx.h"
#include "ui/Overlays.h"
#include "ui/PlaylistEditor.h"

namespace ui {

using uistr::S;

namespace {

// The default name of number `n` ("Playlist 5", in the UI's language):
// playlistname::defaultNumber()'s NameOf, the pad's log line and Save's
// name with nothing typed. (A frame of its own: its format's argument is
// never on the loop task's 8 KB stack under the create's card calls.)
__attribute__((noinline)) size_t defaultNameOf(uint16_t n, char* out, size_t size, void* ctx) {
  (void)ctx;
  return trf(out, size, S::playlist_name_default, n);
}

// uiYq's item: the whole queue (its first 5,000) stashed for the playlist
// picker, its line "Queue, 16 tracks" made for the picker's header
// (uitext::kPickTitleW), as More… > Save as a playlist… with nothing
// ticked. False: not stashed (the store's line says why). (A frame of its
// own: its line's 128 B are never under the picker's listing.)
__attribute__((noinline)) bool stashQueue(UiHost& host, const QueueModel& q, uint32_t size) {
  char line[128];
  librarytext::holdTitle(Fonts::instance().fit(Font::Small), uitext::kPickTitleW, tr(S::queue_title), size, line,
                         sizeof(line));
  const uint32_t n = size < playlist::kMaxTracks ? size : playlist::kMaxTracks;
  uint32_t* ids = host.playlistStash(n, size, line);
  if (!ids) return false;
  for (uint32_t p = 0; p < n; ++p) ids[p] = q.trackAt(p);
  return true;
}

// A rename's name (trimmed) is the stored one's, trimmed, byte for byte
// ("ROAD TRIP" for "Road trip" is a change). (No copy of the stored name:
// the rename's frame stays small under its card work.)
bool sameTrimmed(const char* stored, const char* name) {
  while (*stored == ' ') ++stored;
  size_t n = std::strlen(stored);
  while (n && stored[n - 1] == ' ') --n;
  return n == std::strlen(name) && std::memcmp(stored, name, n) == 0;
}

}  // namespace

// ---- the name pad ----

// (Rename's caller, openRenamePad(), prefills it, draws it and says its
// line: here New's and FromPicker's are drawn and said.)
bool Ui::openNamePad(NamePad::For what) {
  // (Refused, the picker keeps its item: its stash is the picker's, never
  // the pad's.)
  const bool fromPicker = what == NamePad::For::FromPicker;
  if (!started_ || suspended_) {
    Serial.println("[ui] playlists: the name pad: not opened (the UI isn't on screen)");
    return false;
  }
  // Behind the update's fence, or with no store (the flash fallback, no
  // PSRAM at boot): nothing could be made, so no pad.
  const bool fenced = state_.libraryFenced;
  if (fenced || !host_.playlistsAvailable()) {
    Serial.printf("[ui] playlists: the name pad: refused (%s)\n",
                  fenced ? "the library is updating" : "no store: the card's FatFs or PSRAM");
    if (fenced) {
      toast(tr(S::library_updating_wait), false);
    } else {
      warn(tr(S::playlist_not_saved));
    }
    return false;
  }
  // A pad already up goes first, with its own list. The coach cards go
  // too, not marked seen (showDance()'s way): they and the pad share the
  // overlays' panel, and under the coach's picture the pad's touches would
  // type and Save unseen (only the console's forms get here under them:
  // they take every touch). A toast up goes too, its Undo with it: its rows
  // are the pad's header (openFilters()'s way).
  endPageTouch();
  bool closed = closeModal(true);
  if (coach_.up()) {
    coach_.close();  // shown again at the next boot
    applyCover();
    closed = true;  // (no pad made: repaintUnder() draws the page in their place)
  }
  if (toast_.up()) {
    if (toast_.undo()) queue_.dropUndo();
    toast_.hide();
    applyCover();
  }
  // The default name's number, from the list held for the pad's life (one
  // listing a Save): the Playlists root's or the picker's when it shows,
  // else read now and given back at the close. Its Save checks against it
  // (the store's create() lists only when none is held). None (the card
  // held or failed): 1, and the Save says why.
  const bool held = host_.playlists() != nullptr;
  const playlist::Catalogue* c = held ? host_.playlists() : host_.playlistsList("the name pad");
  const uint16_t n = playlistname::defaultNumber(c, defaultNameOf, nullptr);
  const bool owns = !held && c != nullptr;
  names_ = psramNew<NamePad>();
  if (!names_) {
    Serial.println("[ui] playlists: the name pad: NO MEMORY for it");
    if (owns) host_.playlistsRelease("no memory for the name pad");
    if (closed) repaintUnder();
    toast(tr(S::toast_no_memory), false);
    return false;
  }
  sheetOpenedMs_ = millis();  // (the settle, as a sheet's: a double tap on what opened it)
  names_->open(what, n, accent(), owns);
  applyCover();
  if (what == NamePad::For::Rename) return true;  // (prefilled, then drawn: openRenamePad())
  names_->draw();
  char def[32];
  defaultNameOf(n, def, sizeof(def), nullptr);
  if (fromPicker) {
    Serial.printf("[ui] playlists: the name pad (the picker's item: %lu tracks), its default \"%s\"\n",
                  static_cast<unsigned long>(host_.playlistStashed()), def);
  } else {
    Serial.printf("[ui] playlists: the name pad (a new playlist), its default \"%s\"\n", def);
  }
  return true;
}

bool Ui::openRenamePad(uint32_t id) {
  const playlist::Doc* const d = host_.playlistDoc();
  if (!d || d->id != id) {
    toast(tr(S::playlist_cant_read), false);
    Serial.printf("[ui] playlists: rename: playlist %08lx isn't read: no pad\n", static_cast<unsigned long>(id));
    return false;
  }
  // (Its name copied first: no block of the host's is kept across the pad's
  // open, which lists the playlists, a page here holding none.)
  char name[playlist::kNameBytes];
  std::memcpy(name, d->name, sizeof(name));
  if (!openNamePad(NamePad::For::Rename)) return false;  // (its refusals: the fence, no store, no memory)
  names_->prefill(name, id);
  names_->draw();
  Serial.printf("[ui] playlists: the name pad (a rename of %08lx \"%s\")\n", static_cast<unsigned long>(id),
                names_->text());
  return true;
}

void Ui::closeNamePad(const char* why) {
  if (!names_) return;
  // (Save's Ok: the store freed the list; the release finds none. Over the
  // picker or the Playlists root, the list is theirs: the pad doesn't own
  // it.)
  if (names_->ownsList()) host_.playlistsRelease(why);
  if (panelOwner() == names_) setPanelOwner(nullptr);  // (the panel's picture is nobody's now)
  psramDelete(names_);
  names_ = nullptr;
  applyCover();
  Serial.printf("[ui] playlists: the name pad closed (%s)\n", why);
}

void Ui::savePlaylistName() {
  if (!names_) return;
  // (A rename's Save has a frame of its own: this one stays the create's.)
  if (names_->what() == NamePad::For::Rename) {
    renameFromPad();
    return;
  }
  // (The pad's buffer's room: a rename prefills up to 63 bytes.)
  char name[playlist::kNameBytes];
  playlistname::trimmed(names_->text(), name, sizeof(name));
  if (!name[0]) defaultNameOf(names_->defaultNumber(), name, sizeof(name), nullptr);
  const bool fromPicker = names_->what() == NamePad::For::FromPicker;
  // (The item's whole count, read before the create consumes the stash.)
  const uint32_t offered = fromPicker ? host_.playlistStashOffered() : 0;
  const playlist::Made m = host_.playlistCreate(name, fromPicker);
  playlistSaved(m, name, fromPicker, offered);
}

__attribute__((noinline)) void Ui::playlistSaved(const playlist::Made& m, const char* name, bool fromPicker,
                                                 uint32_t offered) {
  using W = playlist::Made::What;
  char t[128];
  switch (m.what) {
    case W::Taken:
      // The pad stays, its text kept: another name, or ‹.
      trf(t, sizeof(t), S::playlist_name_taken, name);
      warn(t);
      return;
    case W::Ok: {
      closeNamePad("saved");
      // The create's news (the list it freed), and any set before it, is
      // taken here: the page entered now reads anew, and the next pass's
      // news pass would only read the new playlist again.
      (void)host_.playlistsTakeNews();
      if (!fromPicker) {
        // New: its page over the Playlists root (the canvas's view
        // 'playlists', page id), "Made" over its name, no Undo.
        const NavModel::PageRef p = ref(PageKind::Playlist, m.id);
        showLibrary(LibrarySegment::Playlists, &p, 1);
        trf(t, sizeof(t), S::playlist_made, name);
        playlistToast(t, m.id, false);
        return;
      }
      // From the picker: it goes (its stash consumed), the page under it
      // entered anew. (No picker: the page the pad covered, drawn again.)
      if (playlistPickShown()) {
        back();
      } else {
        repaintUnder();
      }
      const uint32_t of = offered > m.tracks ? offered : m.tracks;
      if (!m.tracks) {
        trf(t, sizeof(t), S::playlist_made, name);  // (nothing could go in: test tones alone)
      } else if (m.tracks >= of) {
        trnf(t, sizeof(t), S::playlist_added_to, m.tracks, m.tracks, name);
      } else {
        trnf(t, sizeof(t), S::playlist_added_some, m.tracks, m.tracks, of, name);
      }
      // View, and Undo: it deletes the new playlist if it is as it was made
      // (the store's Made record). (Its 4 s from millis(): the create and
      // the page under's re-entry ran since nowMs_ was read.)
      playlistToast(t, m.id, /*view=*/true, /*undo=*/true);
      return;
    }
    case W::Full:
      closeNamePad("full");
      repaintUnder();
      trf(t, sizeof(t), S::playlist_full, playlist::kMaxPlaylists);
      warn(t, millis());  // (after a listing the create may have run, as Ok's)
      return;
    case W::Refused:  // (the fence, the card held)
    case W::Stale:    // (the stash's ids are another index's)
    case W::NoStash:
      closeNamePad("the library is updating");
      // (The picker's item is another index's now, or gone: the picker
      // goes too.)
      if (fromPicker && playlistPickShown()) {
        back();
      } else {
        repaintUnder();
      }
      toast(tr(S::library_updating_wait), false, QueueModel::kNone, millis());  // (after the re-entry, as Ok's)
      return;
    case W::NoMemory:
      closeNamePad("no memory");
      repaintUnder();
      toast(tr(S::toast_no_memory), false, QueueModel::kNone, millis());  // (as Full's)
      return;
    default:  // NoStore, Bad, CardFailed, Failed
      closeNamePad("not saved");
      repaintUnder();
      warn(tr(S::playlist_not_saved), millis());  // (after the create's card work, as Ok's)
      return;
  }
}

// ---- a rename ----

__attribute__((noinline)) void Ui::renameFromPad() {
  using W = playlist::Edited::What;
  if (!names_) return;
  if (!names_->saves()) {
    // (uiYs's way here: a tap on Save is refused by the pad itself.)
    input_.missBuzz();
    Serial.println("[ui] playlists: rename: the field is empty: nothing saved");
    return;
  }
  char name[playlist::kNameBytes];
  playlistname::trimmed(names_->text(), name, sizeof(name));
  const uint32_t id = names_->id();
  const playlist::Doc* const d = host_.playlistDoc();
  if (d && d->id == id && sameTrimmed(d->name, name)) {
    closeNamePad("unchanged");
    repaintUnder();
    Serial.println("[ui] playlists: rename: the name unchanged: nothing written");
    return;
  }
  const playlist::Edited r = host_.playlistRename(id, name);  // (its [playlist] line)
  // The page reads what is on the card now, under the pad (nothing drawn),
  // before any text: the answer's frame does no card work.
  if (readsAgain(r)) {
    playlistsNewsPass(r.what == W::Failed || r.what == W::CardFailed ? "a rename's write failed"
                                                                      : "a rename found the file changed");
  }
  playlistRenamed(r, name);
}

__attribute__((noinline)) void Ui::playlistRenamed(const playlist::Edited& r, const char* name) {
  using W = playlist::Edited::What;
  char t[128];
  switch (r.what) {
    case W::Taken:
      // The pad stays, its text kept: another name, or ‹.
      trf(t, sizeof(t), S::playlist_name_taken, name);
      warn(t);
      return;
    case W::Same:
      closeNamePad("the same name");
      repaintUnder();
      return;
    case W::Ok:
      closeNamePad("renamed");
      // The store swapped the renamed file's doc in place (the page's: its
      // header reads the new name, edit mode and its ticks kept); the list
      // it freed is the only news, taken here.
      (void)host_.playlistsTakeNews();
      repaintUnder();
      trf(t, sizeof(t), S::playlist_renamed, name);
      playlistToast(t, r.id, /*view=*/false, /*undo=*/true);  // (its 4 s from millis())
      return;
    case W::Refused:  // (the fence, the card held)
    case W::Stale:
      closeNamePad("the library is updating");
      repaintUnder();
      toast(tr(S::library_updating_wait), false, QueueModel::kNone, millis());
      return;
    case W::Changed:
    case W::Missing:
    case W::NotWhole: {
      // Read again by the caller: most often the same card mounted again and
      // nothing changed, so the pad stays for Save again; "Can't read" only
      // when it no longer reads.
      const playlist::Doc* const d = host_.playlistDoc();
      if (d && d->id == r.id) {
        input_.missBuzz();
        Serial.println("[ui] playlists: rename: the playlist was read again (the card was mounted again, or the file "
                       "changed): Save again");
        return;
      }
      closeNamePad("its playlist can't be read");
      repaintUnder();
      toast(tr(S::playlist_cant_read), false, QueueModel::kNone, millis());
      return;
    }
    case W::NoMemory:
      closeNamePad("no memory");
      repaintUnder();
      toast(tr(S::toast_no_memory), false, QueueModel::kNone, millis());
      return;
    default:  // NoStore, Bad, CardFailed, Failed (a write's re-read was the caller's)
      closeNamePad("not renamed");
      repaintUnder();
      warn(tr(S::playlist_not_saved), millis());
      return;
  }
}

// ---- the toasts and their View ----

void Ui::playlistToast(const char* text, uint32_t id, bool view, bool undo, uint32_t atMs) {
  viewKey_ = view || undo ? id : QueueModel::kNone;
  undoSwitchesDjOff_ = false;
  if (!started_ || suspended_) {
    Serial.printf("[ui] toast not shown (the UI isn't on screen): %s\n", text);
    return;
  }
  const int was = toast_.bottom();
  // (4 s with a button: the canvas's 4,000. A toast with a change's Undo
  // counts them from now: the change, about 1.1 s near 5,000 lines, and the
  // page under's re-entry, a Playlists root's listing 0.4-1 s, ran since
  // nowMs_ was read; one without, from `atMs` when the caller read the
  // clock after such work, else nowMs_.)
  const uint8_t look = static_cast<uint8_t>(Toast::kLookTwoLines | (view ? Toast::kLookPlaylist : 0) |
                                            (undo ? Toast::kLookPlaylistUndo : 0));
  toast_.show(text, undo, view, accent(), undo ? millis() : atMs ? atMs : nowMs_, view || undo ? 4000 : 0, look);
  uncover(was);
  if (undo && view) {
    Serial.printf("[ui] toast: %s (Undo, View: playlist %08lx)\n", text, static_cast<unsigned long>(id));
  } else if (undo) {
    Serial.printf("[ui] toast: %s (Undo: playlist %08lx)\n", text, static_cast<unsigned long>(id));
  } else if (view) {
    Serial.printf("[ui] toast: %s (View: playlist %08lx)\n", text, static_cast<unsigned long>(id));
  } else {
    Serial.printf("[ui] toast: %s\n", text);
  }
}

void Ui::viewPlaylist(uint32_t id) {
  Serial.printf("[ui] toast's View: playlist %08lx\n", static_cast<unsigned long>(id));
  const NavModel::PageRef p = ref(PageKind::Playlist, id);
  showLibrary(LibrarySegment::Playlists, &p, 1);
}

// ---- the library update's memory check, the store's news ----

void Ui::playlistsNewsPass(const char* why) {
  // (Taken whatever shows: a page entered later reads anew anyway.)
  if (!host_.playlistsTakeNews()) return;
  if (!started_ || suspended_ || page_ != &libraryPage_ || !libraryPage_.showsPlaylists()) return;
  Serial.printf("[ui] playlists: read again under the page (%s)\n", why);
  // leave() gives back whatever is still held, so enter() lists or opens
  // anew in every case (behind the fence nothing) and attaches the list
  // afresh: the row count and the rail are the new block's. Its header is
  // enter()'s. Under a modal nothing is drawn (repaintUnder() draws the
  // page whole when it goes; a wake's redrawAll() draws it from the new
  // layout), as statsEnter().
  page_->leave();
  const bool was = gfx::dark();
  if (modalUp()) gfx::setDark(true);
  page_->enter(nav_.top());
  gfx::setDark(was);
  // A name pad up over the Playlists root or the picker: the list the
  // page's leave() gave back may have been the pad's (made at its open, none
  // held then), and the one held now is the page's enter()'s. The pad's
  // close mustn't give it back under the page's layout (the page keeps its
  // list).
  if (names_ && libraryPage_.listsPlaylists()) names_->disownList();
}

// ---- the console's uiY ----

// uiY: the playlists' state as it is (no wake, nothing read from the card:
// Ui::command() sends a bare uiY here before its own checks), the picker,
// edit mode, the toast's Undo owner and the store's last change among it;
// uiYv: the Playlists view, as its tile picks it (saved); uiY<8 hex>: that
// playlist's page over the Playlists root, as the toast's View opens it
// (exactly 8 hex digits: else a letter form, 'c' the pad's ‹); uiYn: the
// name pad for a new playlist, as the New playlist row opens it; uiYq: the
// playlist picker for the whole queue, as More… > Save as a playlist… with
// nothing ticked; uiYk<keys>: the pad's keys pressed as taps press them
// (a-z in any case, '_' the space: the console's line loses a trailing
// space; '<' delete; '!' delete's hold, the field emptied), each ticking or
// buzzing as a tap does; uiYs: its Save (a rename's too); uiYc: its ‹. Edit
// mode's forms (uiYe…) are Ui::playlistEditCommand()'s
// (ui/UiPlaylistEditMore.cpp), then the picker's own (uiYp, uiYp<8 hex>,
// uiYpn, uiYx, uiYu, uiYt) Ui::playlistPickCommand()'s
// (ui/UiPlaylistPick.cpp), both asked first. The data's own forms (a
// file's check, a create, an add, an edit, a rename or a delete with no
// page, the last change's Undo, the memory check's give-back) are the
// top-level Y's (main.cpp, app/PlaylistStore).
void Ui::playlistsCommand(const char* a) {
  if (!a[0]) {
    const playlist::Catalogue* c = host_.playlists();
    const playlist::Doc* d = host_.playlistDoc();
    const char* store = host_.playlistsAvailable() ? "a store" : "NO STORE (no card FatFs, or no PSRAM at boot)";
    const unsigned long stashed = host_.playlistStashed();
    if (c) {
      Serial.printf("[ui] playlists: %s; the list held: %lu listed of %lu files (%lu bad, %lu unread), %lu B; the "
                    "stash: %lu tracks\n",
                    store, static_cast<unsigned long>(c->count), static_cast<unsigned long>(c->files),
                    static_cast<unsigned long>(c->bad), static_cast<unsigned long>(c->unread),
                    static_cast<unsigned long>(c->bytes), stashed);
    } else {
      Serial.printf("[ui] playlists: %s; no list held; the stash: %lu tracks\n", store, stashed);
    }
    if (d) {
      Serial.printf("[ui] playlists: held: %08lx \"%s\", %lu lines (%lu shown, %lu hidden), %lu B\n",
                    static_cast<unsigned long>(d->id), d->name, static_cast<unsigned long>(d->lines),
                    static_cast<unsigned long>(d->shown), static_cast<unsigned long>(d->hidden),
                    static_cast<unsigned long>(d->bytes));
    } else {
      Serial.println("[ui] playlists: no playlist held");
    }
    if (names_ && names_->what() == NamePad::For::Rename) {
      Serial.printf("[ui] playlists: the name pad up (a rename of %08lx), its text \"%s\"%s\n",
                    static_cast<unsigned long>(names_->id()), names_->text(),
                    names_->ownsList() ? ", the list its open read (given back at its close)" : "");
    } else if (names_) {
      Serial.printf("[ui] playlists: the name pad up (%s), its text \"%s\", its default number %u%s\n",
                    names_->what() == NamePad::For::FromPicker ? "the picker's item" : "a new playlist",
                    names_->text(), static_cast<unsigned>(names_->defaultNumber()),
                    names_->ownsList() ? ", the list its open read (given back at its close)" : "");
    } else {
      Serial.println("[ui] playlists: no name pad up");
    }
    if (playlistPickShown()) {
      Serial.printf("[ui] playlists: the picker: up over %s, its item \"%s\" (%lu of %lu tracks)\n",
                    NavModel::name(nav_.tab()), host_.playlistStashLabel(), stashed,
                    static_cast<unsigned long>(host_.playlistStashOffered()));
    } else {
      Serial.println("[ui] playlists: no picker up");
    }
    if (const PlaylistEditor* const ed = plEditor_) {
      Serial.printf("[ui] playlists: edit mode on %08lx: %lu of %lu ticked (seq %lu)\n",
                    static_cast<unsigned long>(ed->id), static_cast<unsigned long>(ed->ticks.count()),
                    static_cast<unsigned long>(ed->ticks.size()), static_cast<unsigned long>(ed->seq));
    } else {
      Serial.println("[ui] playlists: no edit mode");
    }
    // (Whose Undo the toast offers, by offersUndo() and undoesPlaylist():
    // its undo() is the queue's alone.)
    if (!toast_.up() || !toast_.offersUndo()) {
      Serial.println("[ui] playlists: the toast's Undo: none");
    } else if (toast_.undoesPlaylist()) {
      Serial.printf("[ui] playlists: the toast's Undo: a playlist's last change (%08lx)\n",
                    static_cast<unsigned long>(viewKey_));
    } else {
      Serial.println("[ui] playlists: the toast's Undo: the queue's");
    }
    // (The store's one record: what the toast's Undo, or Yu, would put back.)
    uint32_t of = 0;
    const playlist::UndoKind k = host_.playlistUndoKind(&of);
    if (k == playlist::UndoKind::None) {
      Serial.println("[ui] playlists: no change to undo");
    } else {
      Serial.printf("[ui] playlists: the last change: %s (playlist %08lx)\n", playlist::undoKindName(k),
                    static_cast<unsigned long>(of));
    }
    const NavModel::PageRef& top = nav_.top();
    const bool aPlaylist = top.kind == static_cast<uint8_t>(PageKind::Playlist);
    const char* what = !started_ || suspended_                                    ? " (the UI isn't on screen)"
                       : page_ != &libraryPage_ || !libraryPage_.showsPlaylists() ? ""
                       : aPlaylist                                                ? ": a playlist's page"
                       : playlistPickShown()                                      ? ": the playlist picker"
                                                                                  : ": the Playlists view";
    if (aPlaylist) {
      Serial.printf("[ui] playlists: shown: %s %s %08lx%s\n", NavModel::name(nav_.tab()), pageKindName(top.kind),
                    static_cast<unsigned long>(top.id), what);
    } else {
      Serial.printf("[ui] playlists: shown: %s %s (%lu)%s\n", NavModel::name(nav_.tab()), pageKindName(top.kind),
                    static_cast<unsigned long>(top.id), what);
    }
    return;
  }
  const char* drawn = dark_ ? " (in the dark: drawn at the wake)" : "";
  if (a[0] == 'v' && !a[1]) {
    showTab(NavModel::Tab::Library);
    toRoot();
    if (page_ != &libraryPage_) {
      Serial.println("[ui] playlists: uiYv: the Library's root isn't up");
      return;
    }
    libraryPage_.pickView(LibrarySegment::Playlists);
    Serial.printf("[ui] playlists: uiYv: the Playlists view, as its tile picks it (saved)%s\n", drawn);
    return;
  }
  if (std::strlen(a) == 8 && std::strspn(a, "0123456789abcdefABCDEF") == 8) {
    const uint32_t id = static_cast<uint32_t>(std::strtoul(a, nullptr, 16));
    Serial.printf("[ui] playlists: uiY%s: playlist %08lx's page over the Playlists root, as the toast's View opens "
                  "it%s\n",
                  a, static_cast<unsigned long>(id), drawn);
    const NavModel::PageRef p = ref(PageKind::Playlist, id);
    showLibrary(LibrarySegment::Playlists, &p, 1);
    return;
  }
  if (a[0] == 'n' && !a[1]) {
    openNamePad(NamePad::For::New);  // (its lines: up, or why not)
    return;
  }
  if (a[0] == 'q' && !a[1]) {
    // Behind the update's fence the queue's memory is the build's: not read.
    if (state_.libraryFenced) {
      Serial.println("[ui] playlists: uiYq: refused (the library is updating: the queue is the build's)");
      return;
    }
    const uint32_t size = queue_.size();
    if (!size) {
      Serial.println("[ui] playlists: uiYq: the queue is empty");
      return;
    }
    // (A pad or a picker up stays until the push: the pad never drops the
    // stash, and a picker on top is replaced by this one. A stash that
    // fails has dropped the one held first: a picker up loses its item and
    // closes.)
    if (!stashQueue(host_, queue_, size)) {
      Serial.printf("[ui] playlists: uiYq: the queue's %lu tracks not stashed (no store, no index or no memory)\n",
                    static_cast<unsigned long>(size));
      dropPlaylistPick("its item went with the failed stash");
      return;
    }
    Serial.printf("[ui] playlists: uiYq: the whole queue stashed (%lu tracks): the picker\n",
                  static_cast<unsigned long>(size));
    openPlaylistPick();  // (its lines: up, or why not)
    return;
  }
  if ((a[0] == 'k' || ((a[0] == 's' || a[0] == 'c') && !a[1])) && !names_) {
    Serial.printf("[ui] playlists: uiY%c: no name pad up (uiYn, or uiYpn over the picker, first)\n", a[0]);
    return;
  }
  if (a[0] == 'k') {
    for (const char* k = a + 1; *k; ++k) {
      if (*k == '!') {
        // Delete's hold, as its long press empties the field.
        if (names_->hold() == NamePad::Did::Typed) {
          tick();
        } else {
          input_.missBuzz();
          Serial.println("[ui] playlists: uiYk: '!' refused (nothing to empty)");
        }
        continue;
      }
      const char ch = *k >= 'A' && *k <= 'Z' ? static_cast<char>(*k - 'A' + 'a') : *k;
      const int key = ch == '<'                ? searchlayout::kDeleteKey
                      : ch == '_'              ? searchlayout::kSpaceKey
                      : ch >= 'a' && ch <= 'z' ? searchlayout::keyOf(ch)
                                               : -1;
      if (key < 0) {
        Serial.printf("[ui] playlists: uiYk: '%c' is no key (a-z, _ the space, < delete, ! delete's hold)\n", *k);
        continue;
      }
      const NamePad::Did did = names_->key(key);
      if (did == NamePad::Did::Typed) {
        tick();
      } else if (did == NamePad::Did::Refused) {
        input_.missBuzz();
        Serial.printf("[ui] playlists: uiYk: '%c' refused (a space where none goes, 24 bytes full, or nothing to "
                      "delete)\n",
                      *k);
      }
    }
    Serial.printf("[ui] playlists: uiYk: the field \"%s\"%s\n", names_->text(), drawn);
    return;
  }
  if (a[0] == 's' && !a[1]) {
    tick();
    savePlaylistName();  // (its lines: the store's, the pad's, the toast's)
    return;
  }
  if (a[0] == 'c' && !a[1]) {
    tick();
    closeNamePad("cancelled: uiYc, as its back key");
    repaintUnder();
    return;
  }
  Serial.println("[ui] uiY: the playlists (no wake); uiYv the Playlists view (as its tile); uiY<8 hex> a playlist's "
                 "page; uiYn the name pad for a new playlist; uiYq the playlist picker for the whole queue (as "
                 "More... > Save as a playlist...); uiYt the playing track to a playlist (as Now Playing's Add to "
                 "playlist...); uiYp the picker's rows; uiYp<8 hex> pick that one; uiYpn its New playlist (the name "
                 "pad); uiYx its X; uiYu the toast's Undo (a playlist change's); uiYk<keys> the name pad's keys (a-z, "
                 "_ the space, < delete, ! empties it: delete's hold); uiYs its Save (a new playlist, or a rename); "
                 "uiYc its back key; uiYe a playlist page's edit mode (its Edit pill; uiYe? its forms: rows, All, "
                 "Remove, up, down, the More sheet's Rename... and Delete playlist...) (the data's own forms: Y?)");
}

}  // namespace ui
