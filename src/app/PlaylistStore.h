// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstddef>
#include <cstdint>

#include "PlaylistFiles.h"
#include "PlaylistText.h"
#include "QueueView.h"

class Library;

// This player's playlists on the card, /.player/playlists/<8 hex>.txt (the
// playlists design's steps 2a and 2b; lib/core PlaylistText has a file's
// text, PlaylistFiles the folder's rules): the firmware's side, the UI's
// through UiHost (main.cpp's MainUiHost forwards) and the console's Y.
//   - Everything it holds is PSRAM, made on the listener's own navigation
//     and given back at its end: the list (the Playlists view's or the
//     playlist picker's, while it shows, or the name pad's for the pad's
//     life), one playlist read whole (its page, or a Playlists row's sheet
//     for the act), the picker's item (the ids "+ Playlist…", Now Playing's
//     "Add to playlist…" or the Queue's "Save as a playlist…" stashed, with
//     the picker's line under its title and the item's whole count: until
//     an add or the pad's Save takes them, or the picker closes). Each
//     block is counted in the library update's memory check (heldBytes():
//     main.cpp's alsoFreed) and given back by it (giveBack(): main.cpp's
//     updateGiveBack(), and the console's Yg); a block taken back under a
//     page, or a folder changed under it, is news (takeNews(): the Ui's
//     news pass reads again). The last add's Undo is a record of the
//     object's (40 B), no block: kept until it is used or another add
//     replaces it.
//   - Every read and write is synchronous, on the loop task, through the
//     card's FatFs (cardfat::FatFs, FF_FS_REENTRANT: the card worker's
//     calls interleave under the volume's lock), with a [playlist] line and
//     its time:
//       [playlist] listed 12 playlists (14 files: 1 not a playlist's, 1 unread) in 38 ms,
//         1,166 B held (the Playlists view)
//       [playlist] made 0000002a "Road trip": 24 tracks (of 26: 2 test tones left out),
//         92 min, seq 7, 3,112 B, in 41 ms
//       [playlist] added to 0000002a "Road trip": 9 of 14 (3 already in it, 2 test tones
//         left out), 33 lines now, 1 h 41+ min, seq 12, 3,880 B, in 64 ms
//     Its buffers (a line, a chunk, a path, a write's 4 KB gather) and the
//     folder's FF_DIR and FILINFO are PSRAM made for each call (the loop
//     task's 8 KB stack holds the deep chains under Ui::route).
//   - Refused, in each call that asks the card: no store (the flash
//     fallback: no card FatFs), the card held (main.cpp's cardHeld: another
//     card in the slot, the guard's restart under way), the library
//     update's fence (no index: a playlist's ids are the index's; the
//     console's Y may still list the headers).
//   - Not asked while no card answers (sectordisk::cardOut() with the
//     guard's foreign unset: FatFs's last mount found none, and none has
//     since; each FatFs call would try the card's init again, ~0.6 s on
//     the loop): list(), open(), create() and count() answer as the card
//     failed, with no card call (a list or a playlist held still shows).
//     A card put back is seen at the next remount, another reader's (a
//     track's start); the console's Y and Y<8 hex> still ask (a remount,
//     if it is back). cardOut() is true as well while another card
//     answers; of that, cardHeld leaves off only a remount whose identity
//     couldn't be read while the boot holds the card jobs (main.cpp's
//     stepCardGuard(), until the next restart: no remount clears it):
//     that card is asked, as it answers reads (a Save fails at its write:
//     the guard refuses every write to it).
//   - A write is a new playlist (its tmp, synced, then renamed), or an add
//     to one or that add's Undo, each a rewrite of its file (its tmp,
//     synced, then tagstore::replace(): the old file removed, or moved to a
//     twin when it shares a twin's chain, docs/METADATA.md 2.12.6), all at
//     the tap: a cut at any step leaves the old file or the whole new one,
//     and nothing is ever unsaved: no flush, no fence hook.
// Loop task only.
class PlaylistStore {
public:
  PlaylistStore(Library& library, const queueview::DurationBook& durations);
  // The card's FatFs (not the flash fallback): playlists can be read and made.
  bool available() const;
  // `held`: main.cpp's cardHeld (the card's swap, a guard restart): every card question refused.
  // The list, read now (its line) unless one is held. Null: refused, the card failed or no card
  // answers, no memory. No folder yet: a list of 0.
  const playlist::Catalogue* list(const char* why, bool held);
  const playlist::Catalogue* listed() const { return cat_; }
  // The list given back (its line); nothing held: nothing, no line.
  void release(const char* why);
  // How many <id>.txt (the view tile's count): the held list's, else one pass over the
  // folder's names (no file opened), kept until a create or another index. False: not known.
  // A pass that failed isn't made again (nor its line) until the card's next mount, a listing,
  // a create or another index; none while no card answers (each FatFs call would try the
  // card's init again): the tiles ask at every touch while they are up.
  bool count(uint32_t* n, bool held);
  // One playlist read whole now, replacing one held (given back first).
  playlist::Opened open(uint32_t id, bool held);
  const playlist::Doc* doc() const { return doc_; }
  void close(const char* why);
  // The playlist picker's item: a block of exactly `n` ids (1 to playlist::kMaxTracks: the
  // caller takes the first 5,000 of a bigger item) for the caller to fill at once, the live
  // index's buildStamp() noted with it; `offered` its whole count (0: n), the "m" of "Added n
  // of m"; `label` the picker's line under its title (copied, cut at a character boundary). A
  // stash held is dropped first. Null: no store, no index, n 0 or past 5,000, no memory.
  uint32_t* stash(uint32_t n, uint32_t offered = 0, const char* label = "");
  uint32_t stashed() const { return stashN_; }
  const char* stashLabel() const { return stashLabel_; }  // "" with none
  uint32_t stashOffered() const { return stashOffered_; }  // 0 with none
  void dropStash(const char* why);
  // A new playlist named `name`, empty or with the stash's tracks (consumed on Ok), checked
  // against the held list (only this store writes the folder while the card is in, so it is
  // current), else a listing made for this call. Its line.
  playlist::Made create(const char* name, bool fromStash, bool held);
  // The stash appended to playlist `id` (playlistfiles::add()), against the list held (cat_: the
  // picker's, or a pad's) or one made for this call. `cardHeld`: main.cpp's (refused, as every
  // call). Its line. Ok: the stash consumed, the record kept for the Undo, and a held page of that
  // playlist closed. Ok, a touched failure or Missing: the held list freed (news), since the folder
  // may have changed.
  playlist::Added add(uint32_t id, bool cardHeld);
  // The last add's Undo (`id` the toast's playlist; 0: whichever add the record is: the console's
  // Yu). Refused as every call; Nothing with no record or another id's; Changed on another mount
  // or a file not as the add left it. The record goes once playlistfiles::undoAdd() has run, or with
  // another mount's Changed (no Undo can pass that check again); any other answer before a card
  // call keeps it: after the fence or no memory, the toast's Undo or Yu can run it again; the
  // card's return after no card answering is a remount, which answers Changed. Its line.
  playlist::Undid undoAdd(uint32_t id, bool cardHeld);
  // Exactly 8 hex digits, nothing after: a playlist's id (the console's Y<8 hex>, main's Ya<8 hex>).
  static bool hexId(const char* a, uint32_t* id);
  // The library update's memory check (main.cpp): what is held, and all of it given back now.
  size_t heldBytes() const;
  size_t giveBack();
  // True once each time a block the UI showed was taken back or the folder changed under it.
  bool takeNews();
  // The console's Y (app/SerialConsole.h lists the forms; Yn, Ya and Yg are main.cpp's).
  void command(const char* arg, bool held);

private:
  struct FatDir;  // playlistfiles::Dir over a PSRAM FF_DIR + FILINFO (f_opendir/f_readdir, cardfat::fatPath)
  // Why a card question is refused now (nullptr: it isn't).
  const char* refusal(bool held) const;
  // A listing made now into a new block, its [playlist] line (null: the card failed or no memory, in
  // *got); not held: list() holds it, create() and the console free it.
  playlist::Catalogue* listNow(const char* why, playlistfiles::Listed* got);
  // The console's Y<8 hex>: one file's header, its first lines, whole or not.
  void dump(uint32_t id);
  // The console's Y's last lines: what is held now, and the last add's Undo (its buffers in a frame
  // of their own, never under command()'s card calls).
  __attribute__((noinline)) void logHeld() const;
  // The stash's block freed and its fields cleared (no line: the caller's says why).
  void freeStash();
  // The folder changed (an add, its Undo): the held list freed (it lacks the change) and a held
  // page of playlist `id` closed, news either way (the shown view or page reads again).
  void changed(uint32_t id, const char* why);
  Library& library_;
  const queueview::DurationBook& durations_;
  playlist::Catalogue* cat_ = nullptr;
  playlist::Doc* doc_ = nullptr;
  uint32_t* stash_ = nullptr;
  uint32_t stashN_ = 0;
  uint64_t stashStamp_ = 0;
  int32_t count_ = -1;          // the tile's count (-1: not known; kCountFailed: a pass failed)
  uint64_t countStamp_ = 0;     // ... for this index
  uint32_t countRemounts_ = 0;  // ... a failed pass's: on this mount (sectordisk's remounts)
  static constexpr int32_t kCountFailed = -2;
  bool news_ = false;
  // The picker's line under its title, as the stash's maker gave it (128: any line its header's
  // room takes), and the item's whole count (the stash holds its first 5,000).
  static constexpr size_t kLabelBytes = 128;
  char stashLabel_[kLabelBytes] = "";
  uint32_t stashOffered_ = 0;
  // The last add's Undo (id 0: none), and the card's mount it was made on (sectordisk's
  // remounts: another mount may be another card, or the same one written by a computer).
  playlistfiles::AddUndo undo_;
  uint32_t undoRemounts_ = 0;
};
