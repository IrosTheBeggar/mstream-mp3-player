// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstddef>
#include <cstdint>

#include "BitSet.h"
#include "PlaylistFiles.h"
#include "PlaylistText.h"
#include "PlaylistUndo.h"
#include "QueueView.h"

class Library;

// This player's playlists on the card, /.player/playlists/<8 hex>.txt (the
// playlists design's steps 2a, 2b and 2c; lib/core PlaylistText has a
// file's text, PlaylistFiles the folder's rules, PlaylistRewrite an edit's
// and PlaylistUndo the Undo's record): the firmware's side, the UI's
// through UiHost (main.cpp's MainUiHost forwards) and the console's Y. Its
// edits, their Undo and the console's edit forms are PlaylistStoreEdits.cpp.
//   - Everything it holds is PSRAM, made on the listener's own navigation
//     and given back at its end, but one block (a remove's Undo rows,
//     below): the list (the Playlists view's or the playlist picker's,
//     while it shows, or the name pad's for the pad's life), one playlist
//     read whole (its page, or a Playlists row's sheet for the act; each
//     line's place kept, 10 B a line, for an edit's byte copy), the
//     picker's item (the ids "+ Playlist…", Now Playing's
//     "Add to playlist…" or the Queue's "Save as a playlist…" stashed, with
//     the picker's line under its title and the item's whole count: until
//     an add or the pad's Save takes them, or the picker closes). Each
//     block is counted in the library update's memory check (heldBytes():
//     main.cpp's alsoFreed) and given back by it (giveBack(): main.cpp's
//     updateGiveBack(), and the console's Yg); a block taken back under a
//     page, or a folder changed under it, is news (takeNews(): the Ui's
//     news pass reads again). The last change's Undo is one record (lib/core
//     PlaylistUndo: an add, the picker's New, a rename, a remove, a
//     delete): every write that reached the card replaces or drops it, its
//     Undo uses it; a remove's rows are a block (10 B a row, up to 50 KB),
//     kept past its page until the next change that reaches the card, its
//     Undo, an Undo asked on another mount or index, the memory check's
//     give-back or the library update's fence (fenced()), and counted by
//     the memory check; the others have none.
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
//       [playlist] removed 3 from 0000002a "Road trip": 24 -> 21 lines (2 not in the
//         library kept), seq 7 kept, 1,872 B, its Undo kept (30 B), in 63 ms
//       [playlist] deleted 0000002a "Road trip": put aside as 0000002a.del (its Undo
//         kept), in 18 ms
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
//     to one, an edit of one (a page's Remove, ▲ / ▼, a rename) or such a
//     change's Undo, each a rewrite of its file (its tmp, synced, then
//     tagstore::replace(): the old file removed, or moved to a twin when it
//     shares a twin's chain, docs/METADATA.md 2.12.6), or a delete or the
//     Undo of the picker's New: the file renamed <id>.del (trash()), a
//     delete's back by its Undo (a rename again), purged by the next listing
//     but for the one the Undo's record keeps (2.12.6's retire()). All at
//     the tap: a cut at any step leaves the old file or the whole new one,
//     and nothing is ever unsaved: no flush (the fence's hook only drops a
//     remove's Undo record, its block).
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
  // folder's names (no file opened), kept until a create, a delete, a delete's or a new
  // playlist's Undo, or another index. False: not known. A pass that failed isn't made again
  // (nor its line) until the card's next mount, a listing, a create, a delete, such an Undo or
  // another index; none while no card answers (each FatFs call would try the card's init
  // again): the tiles ask at every touch while they are up.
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
  // The shown page's edits (PlaylistStoreEdits.cpp), each written now through lib/core
  // PlaylistRewrite against the held doc (`id` its playlist; `ticks` over its shown rows): refused as
  // every call; NoDoc (not the held doc's id), Stale (another index's doc, or ticks of another
  // size), Changed (the card mounted again since the doc was read: it is closed, the page reads
  // again), CardFailed (no card answers), Nothing (no ticks; a move that changes nothing). Ok: the
  // held doc replaced by the new file's (no news for the page; a held list freed: news), the Undo's
  // record a remove's (its block reserved first: NoMemory, nothing written, without it), or dropped
  // by a move (the ticks follow their rows). Touched but not Ok, or a file not as read: the record
  // dropped (touched), the doc closed (the page reads again). Its line.
  playlist::Edited remove(uint32_t id, const BitSet& ticks, bool cardHeld);
  playlist::Edited move(uint32_t id, BitSet& ticks, bool up, bool cardHeld);
  // Playlist `id` renamed (`name` trimmed; Bad: not a name), "in use" against the held list (the
  // rename pad's) else a listing made for the call (its own id excepted: Taken, `other`); the held
  // doc's if it is that playlist (Changed on another mount), else one read for the call. Same: the
  // name it has, nothing written. Ok: the record a rename's (the old name back), a held doc of it
  // replaced by the renamed file's, a held list freed (news). Its line.
  playlist::Edited rename(uint32_t id, const char* name, bool cardHeld);
  // Playlist `id` put aside (playlistfiles::trash(): <id>.txt renamed <id>.del). Ok: the record a
  // delete's (its .del kept from the listings' purge while it lasts), a held doc of it closed, the
  // held list freed (news). Its line.
  playlist::Edited erase(uint32_t id, bool cardHeld);
  // The last change's Undo (`id` the toast's playlist; 0: whichever: Yu). Refused as every call; Nothing with
  // no record or another id's; Changed on another mount (but a delete's) or another index (a remove's), the
  // record dropped. The record goes once the card was asked (but a delete's, kept on CardFailed or Failed
  // during its call: its .del perhaps the only copy, or a half rename back the playlist back with its .del
  // on its chain, Yu tries again); any other answer before a card call keeps it.
  // Its line.
  playlist::Undid undo(uint32_t id, bool cardHeld);
  // What the record is, `*id` its playlist (None, 0: none).
  playlist::UndoKind undoKind(uint32_t* id) const;
  // The library update's fence (main.cpp's enterFence()): a remove's Undo record, whose block the memory
  // check counted as given back (heldBytes(), in its alsoFreed), dropped; after the build its ids would be
  // another index's anyway. The other records have no block and are kept.
  void fenced();
  // Exactly 8 hex digits, nothing after: a playlist's id (the console's Y<8 hex>, main's Ya<8 hex>).
  static bool hexId(const char* a, uint32_t* id);
  // The library update's memory check (main.cpp): what is held, and all of it given back now.
  size_t heldBytes() const;
  size_t giveBack();
  // True once each time a block the UI showed was taken back or the folder changed under it.
  bool takeNews();
  // The console's Y (app/SerialConsole.h lists the forms; Yn, Ya and Yg are main.cpp's; the edit
  // forms Yx, Ym, Yr and Yd are editCommand()'s).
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
  // The console's Y's last lines: what is held now, and the last change's Undo (its buffers in a
  // frame of their own, never under command()'s card calls).
  __attribute__((noinline)) void logHeld() const;
  // The console's Yx, Ym, Yr and Yd: the id and the rows parsed (its buffers off command()'s frame),
  // the edit made, and the doc closed after (changed()): a shown page of it reads again, so the
  // console's edits never leave the doc swapped in place under a page.
  __attribute__((noinline)) void editCommand(const char* a, bool held);
  // Why the held doc's edit can't be made now (nullptr: it can), its answer in *what: refused,
  // NoDoc, Stale, Changed (the doc closed: the page reads again), CardFailed.
  const char* editRefused(uint32_t id, const BitSet& ticks, bool held, playlist::Edited::What* what);
  // The Undo's record set to a change with no block (an add, a rename, a delete: `file` and `oldName`
  // as the kind has them), or to the picker's New as made (its id, header line's bytes, size, seq and
  // count), on this mount; built in a frame of its own (144 B), never on a write's.
  __attribute__((noinline)) void setUndo(playlist::UndoKind kind, uint32_t id, const playlistfiles::AddUndo* file,
                                         const char* oldName);
  __attribute__((noinline)) void setMadeUndo(uint32_t id, uint32_t header, uint32_t bytes, uint32_t seq,
                                             uint32_t tracks);
  // A track's length for a playlist's header and its page (playlist::SecondsFn, `store` this): the one
  // learned as it played (the DurationBook's), else the catalog's hint (QueueView's upNextTime() rule).
  static uint32_t secondsOf(void* store, uint32_t id);
  // No card answers (PlaylistStore.cpp: not asked then, as the card failed).
  static bool noCardAnswers();
  // The card's mount now (sectordisk's remounts), read in a frame of its own: sectordisk::guard()'s
  // copy (about 50 B) is never on a frame that then asks the card.
  __attribute__((noinline)) static uint32_t remountsNow();
  static uint32_t msSince(uint32_t t0);
  // The stash's block freed and its fields cleared (no line: the caller's says why).
  void freeStash();
  // The folder changed (an add, an edit, a delete, an Undo): the held list freed (it lacks the change)
  // and a held page of playlist `id` closed, news either way (the shown view or page reads again).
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
  // The card's mount the held doc was read on (sectordisk's remounts: another mount may be another
  // card, or the same one written by a computer: an edit then reads again first).
  uint32_t docRemounts_ = 0;
  // The last change's Undo (lib/core PlaylistUndo; its block, a remove's, PSRAM), each record on the
  // mount it was made on.
  playlistfiles::UndoSlot slot_;
};
