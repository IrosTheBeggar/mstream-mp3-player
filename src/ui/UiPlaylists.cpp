// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// The Ui's side of the playlists (docs/ARCHITECTURE.md "Playlists"; the
// playlists design's step 2a): the name pad's open, close and Save
// (ui/NamePad), the toasts a Save says and their View, the store's news
// read under a shown Playlists view or playlist's page, and the console's
// uiY. Members of ui::Ui, in a file of their own beside ui/Ui.cpp (as
// ui/UiConsole.cpp holds Ui::command()). Every block they read is the
// host's (app/PlaylistStore's, PSRAM), read anew at each act, never kept.
#include "ui/Ui.h"
#include <M5Unified.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "PlaylistName.h"
#include "SearchLayout.h"
#include "UiStrings.h"
#include "app/Psram.h"
#include "ui/Gfx.h"
#include "ui/Overlays.h"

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

}  // namespace

// ---- the name pad ----

bool Ui::openNamePad(NamePad::For what) {
  const bool fromQueue = what == NamePad::For::FromQueue;
  if (!started_ || suspended_) {
    if (fromQueue) host_.playlistStashDrop("the UI isn't up");
    Serial.println("[ui] playlists: the name pad: not opened (the UI isn't on screen)");
    return false;
  }
  // Behind the update's fence, or with no store (the flash fallback, no
  // PSRAM at boot): nothing could be made, so no pad.
  const bool fenced = state_.libraryFenced;
  if (fenced || !host_.playlistsAvailable()) {
    if (fromQueue) host_.playlistStashDrop(fenced ? "the library is updating" : "no store");
    Serial.printf("[ui] playlists: the name pad: refused (%s)\n",
                  fenced ? "the library is updating" : "no store: the card's FatFs or PSRAM");
    if (fenced) {
      toast(tr(S::library_updating_wait), false);
    } else {
      warn(tr(S::playlist_not_saved));
    }
    return false;
  }
  // A pad already up goes first, with its own stash and list (so a caller
  // that stashes has closed any pad before it did: the More sheet was the
  // modal there; uiYq closes first). The coach cards go too, not marked
  // seen (showDance()'s way): they and the pad share the overlays' panel,
  // and under the coach's picture the pad's touches would type and Save
  // unseen (only the console's uiYn and uiYq get here under them: they
  // take every touch). A toast up goes too, its Undo with it: its rows are
  // the pad's header (openFilters()'s way).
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
  // listing a Save): the Playlists root's when it shows, else read now and
  // given back at the close. Its Save checks against it (the store's
  // create() lists only when none is held). None (the card held or
  // failed): 1, and the Save says why.
  const bool held = host_.playlists() != nullptr;
  const playlist::Catalogue* c = held ? host_.playlists() : host_.playlistsList("the name pad");
  const uint16_t n = playlistname::defaultNumber(c, defaultNameOf, nullptr);
  const bool owns = !held && c != nullptr;
  names_ = psramNew<NamePad>();
  if (!names_) {
    Serial.println("[ui] playlists: the name pad: NO MEMORY for it");
    if (fromQueue) host_.playlistStashDrop("no memory for the name pad");
    if (owns) host_.playlistsRelease("no memory for the name pad");
    if (closed) repaintUnder();
    toast(tr(S::toast_no_memory), false);
    return false;
  }
  sheetOpenedMs_ = millis();  // (the settle, as a sheet's: a double tap on what opened it)
  names_->open(what, n, accent(), owns);
  applyCover();
  names_->draw();
  char def[32];
  defaultNameOf(n, def, sizeof(def), nullptr);
  if (fromQueue) {
    Serial.printf("[ui] playlists: the name pad (the queue's %lu tracks), its default \"%s\"\n",
                  static_cast<unsigned long>(host_.playlistStashed()), def);
  } else {
    Serial.printf("[ui] playlists: the name pad (a new playlist), its default \"%s\"\n", def);
  }
  return true;
}

void Ui::closeNamePad(const char* why) {
  if (!names_) return;
  // (Save's Ok: the store consumed the stash and freed the list; these
  // find none and say nothing. A pad over the Playlists root doesn't own
  // the root's list: the root keeps it.)
  if (names_->what() == NamePad::For::FromQueue) host_.playlistStashDrop(why);
  if (names_->ownsList()) host_.playlistsRelease(why);
  if (panelOwner() == names_) setPanelOwner(nullptr);  // (the panel's picture is nobody's now)
  psramDelete(names_);
  names_ = nullptr;
  applyCover();
  Serial.printf("[ui] playlists: the name pad closed (%s)\n", why);
}

void Ui::savePlaylistName() {
  if (!names_) return;
  // (The pad's buffer's room: 2c's rename prefills up to 63 bytes.)
  char name[playlist::kNameBytes];
  playlistname::trimmed(names_->text(), name, sizeof(name));
  if (!name[0]) defaultNameOf(names_->defaultNumber(), name, sizeof(name), nullptr);
  const bool fromQueue = names_->what() == NamePad::For::FromQueue;
  const playlist::Made m = host_.playlistCreate(name, fromQueue);
  playlistSaved(m, name, fromQueue);
}

__attribute__((noinline)) void Ui::playlistSaved(const playlist::Made& m, const char* name, bool fromQueue) {
  using W = playlist::Made::What;
  char t[128];
  switch (m.what) {
    case W::Taken:
      // The pad stays, its text kept: another name, or ‹.
      trf(t, sizeof(t), S::playlist_name_taken, name);
      warn(t);
      return;
    case W::Ok:
      closeNamePad("saved");
      if (!fromQueue) {
        // New: its page over the Playlists root (the canvas's view
        // 'playlists', page id), "Made" over its name, no Undo. The
        // create's news (the list it freed), and any set before it, is
        // taken here: the page entered now reads anew, and the next pass's
        // news pass would only read the new playlist again.
        (void)host_.playlistsTakeNews();
        const NavModel::PageRef p = ref(PageKind::Playlist, m.id);
        showLibrary(LibrarySegment::Playlists, &p, 1);
        trf(t, sizeof(t), S::playlist_made, name);
        playlistToast(t, m.id, false);
      } else {
        // From the Queue: the Queue as it was, its selection mode ended.
        if (page_ == &queuePage_) queuePage_.endSelecting();
        repaintUnder();
        if (m.tracks) {
          trnf(t, sizeof(t), S::playlist_added_to, m.tracks, m.tracks, name);
        } else {
          trf(t, sizeof(t), S::playlist_made, name);  // (no track kept: test tones alone)
        }
        playlistToast(t, m.id, true);
      }
      return;
    case W::Full:
      closeNamePad("full");
      repaintUnder();
      trf(t, sizeof(t), S::playlist_full, playlist::kMaxPlaylists);
      warn(t);
      return;
    case W::Refused:  // (the fence, the card held)
    case W::Stale:    // (the stash's ids are another index's)
    case W::NoStash:
      closeNamePad("the library is updating");
      repaintUnder();
      toast(tr(S::library_updating_wait), false);
      return;
    case W::NoMemory:
      closeNamePad("no memory");
      repaintUnder();
      toast(tr(S::toast_no_memory), false);
      return;
    default:  // NoStore, Bad, CardFailed, Failed
      closeNamePad("not saved");
      repaintUnder();
      warn(tr(S::playlist_not_saved));
      return;
  }
}

// ---- the toasts and their View ----

void Ui::playlistToast(const char* text, uint32_t id, bool view) {
  viewKey_ = view ? id : QueueModel::kNone;
  undoSwitchesDjOff_ = false;
  if (!started_ || suspended_) {
    Serial.printf("[ui] toast not shown (the UI isn't on screen): %s\n", text);
    return;
  }
  const int was = toast_.bottom();
  // (4 s with View: the canvas's 4,000 for a toast with a button.)
  const uint8_t look = static_cast<uint8_t>(Toast::kLookTwoLines | (view ? Toast::kLookPlaylist : 0));
  toast_.show(text, false, view, accent(), nowMs_, view ? 4000 : 0, look);
  uncover(was);
  if (view) {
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

void Ui::dropNamePadStash() {
  if (!names_ || names_->what() != NamePad::For::FromQueue || host_.playlistStashed() || !started_ || suspended_) {
    return;
  }
  closeNamePad("the library update's memory check took its tracks back");
  repaintUnder();
}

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
  // A name pad up over the Playlists root: the list the root's leave() gave
  // back may have been the pad's (made at its open, none held then), and
  // the one held now is the root's enter()'s. The pad's close mustn't give
  // it back under the root's layout (the root keeps its list).
  const NavModel::PageRef& top = nav_.top();
  if (names_ && top.kind == static_cast<uint8_t>(PageKind::Library) &&
      top.id == static_cast<uint32_t>(LibrarySegment::Playlists)) {
    names_->disownList();
  }
}

// ---- the console's uiY ----

// uiY: the playlists' state as it is (no wake, nothing read from the card:
// Ui::command() sends a bare uiY here before its own checks); uiYv: the
// Playlists view, as its tile picks it (saved); uiY<8 hex>: that
// playlist's page over the Playlists root, as the toast's View opens it
// (exactly 8 hex digits: else a letter form, 'c' the pad's ‹); uiYn: the
// name pad for a new playlist, as the New playlist row opens it; uiYq: the
// name pad for the whole queue, as More… > Save as a playlist… with nothing
// ticked; uiYk<keys>: the pad's keys pressed as taps press them (a-z in any
// case, '_' the space: the console's line loses a trailing space; '<'
// delete), each ticking or buzzing as a tap does; uiYs: its Save; uiYc: its
// ‹. The data's own forms (a file's check, a create with no pad, the
// memory check's give-back) are the top-level Y's (main.cpp, app/PlaylistStore).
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
    if (names_) {
      Serial.printf("[ui] playlists: the name pad up (%s), its text \"%s\", its default number %u%s\n",
                    names_->what() == NamePad::For::FromQueue ? "the queue's tracks" : "a new playlist",
                    names_->text(), static_cast<unsigned>(names_->defaultNumber()),
                    names_->ownsList() ? ", the list its open read (given back at its close)" : "");
    } else {
      Serial.println("[ui] playlists: no name pad up");
    }
    const NavModel::PageRef& top = nav_.top();
    const bool aPlaylist = top.kind == static_cast<uint8_t>(PageKind::Playlist);
    const char* what = !started_ || suspended_                                    ? " (the UI isn't on screen)"
                       : page_ != &libraryPage_ || !libraryPage_.showsPlaylists() ? ""
                       : aPlaylist                                                ? ": a playlist's page"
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
    // A pad up goes first: openNamePad()'s own close would come after this
    // stash was made, and that pad's close would drop it (the new pad's
    // Save: NoStash).
    if (closeModal(true)) repaintUnder();
    uint32_t* ids = host_.playlistStash(size);
    if (!ids) {
      Serial.printf("[ui] playlists: uiYq: the queue's %lu tracks not stashed (no store, no index or no memory)\n",
                    static_cast<unsigned long>(size));
      return;
    }
    for (uint32_t p = 0; p < size; ++p) ids[p] = queue_.trackAt(p);
    Serial.printf("[ui] playlists: uiYq: the whole queue stashed (%lu tracks)\n", static_cast<unsigned long>(size));
    openNamePad(NamePad::For::FromQueue);
    return;
  }
  if ((a[0] == 'k' || ((a[0] == 's' || a[0] == 'c') && !a[1])) && !names_) {
    Serial.printf("[ui] playlists: uiY%c: no name pad up (uiYn or uiYq first)\n", a[0]);
    return;
  }
  if (a[0] == 'k') {
    for (const char* k = a + 1; *k; ++k) {
      const char ch = *k >= 'A' && *k <= 'Z' ? static_cast<char>(*k - 'A' + 'a') : *k;
      const int key = ch == '<'                ? searchlayout::kDeleteKey
                      : ch == '_'              ? searchlayout::kSpaceKey
                      : ch >= 'a' && ch <= 'z' ? searchlayout::keyOf(ch)
                                               : -1;
      if (key < 0) {
        Serial.printf("[ui] playlists: uiYk: '%c' is no key (a-z, _ the space, < delete)\n", *k);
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
                 "page; uiYn the name pad for a new playlist; uiYq the name pad for the whole queue (as More... > "
                 "Save as a playlist...); uiYk<keys> its keys (a-z, _ the space, < delete); uiYs its Save; uiYc its "
                 "back key (the data's own forms: Y?)");
}

}  // namespace ui
