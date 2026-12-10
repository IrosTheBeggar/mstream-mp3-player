// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstddef>
#include <cstdint>

#include "PlaylistText.h"
#include "TagStore.h"

// The playlists' folder on the card, /.player/playlists (lib/core
// PlaylistText has a file's text): one file a playlist, named by its id,
// "0000002a.txt" (8 lowercase hex digits: a short name, one directory entry;
// the name is in the header, so any name needs no escaping), the id random
// and kept for life. The folder listed A-Z and in the playlist picker's
// order by seq (each file's header read, a cut write's tmp settled by
// docs/METADATA.md 2.12.6's rule, its twins counted: the card wants a disk
// check), its playlist files counted with no file opened (the view tile's
// count), one playlist read whole, a new one written (its tmp, synced, then
// renamed: a cut at any step leaves no playlist or the whole one), one added
// to and its add taken back, or edited (lib/core PlaylistRewrite), each a
// rewrite through its tmp, synced, then tagstore::replace(): the old file
// removed or moved to a twin, 2.12.6; a cut at any step leaves the old file
// or the whole new one; one deleted: put aside as <id>.del (a rename) and
// back by its Undo, every other <id>.del purged by the next listing
// (2.12.6's retire()). The write parts these share are lib/core
// PlaylistIo's. Every block from the caller's hooks (app/PlaylistStore:
// PSRAM), every buffer in its playlist::Work; the tests run it over the host
// FatFs model and CutFs. Portable, host-tested (test_playlist_files).
namespace playlistfiles {

// A folder's entries: f_opendir/f_readdir on the card (app/PlaylistStore's, over its own PSRAM
// FF_DIR and FILINFO: never cardfat::FatCard's, the card worker's); a model's in the tests.
class Dir {
public:
  enum class Open : uint8_t { Ok, Missing, Error };
  enum class Next : uint8_t { Entry, End, Error };
  virtual Open open(const char* folder) = 0;
  virtual Next next(char* name, size_t size) = 0;  // a file's name (folders and "."/".." skipped)
  virtual void close() = 0;
  virtual bool make(const char* folder) = 0;  // created if missing (f_mkdir; FR_EXIST is fine)

protected:
  ~Dir() = default;
};

enum class Kind : uint8_t { Txt, Tmp, Twin, Del, Other };
// "0000002a.txt" (any case: a computer may have upper-cased it) → 0x2a and Txt; ".tmp", ".xl1"-".xl9",
// ".del" (a deleted playlist put aside for its Undo). False: not one of the folder's (Other): not 8 hex
// digits, id 0, or past kIdMask.
bool idOf(const char* fileName, uint32_t* id, Kind* kind);
struct Paths {
  char path[40], tmp[40], stem[36];  // "/.player/playlists/0000002a.txt", ".tmp", the stem
  tagstore::Names names() const { return {path, tmp, stem}; }
};
bool paths(uint32_t id, Paths* out);  // lowercase hex, 8 digits (false: id 0 or past kIdMask)
// "/.player/playlists/0000002a.del" (false: id 0, past kIdMask, or no room). Not in Paths: those are on
// many frames, 40 B more each.
bool trashPath(uint32_t id, char* out, size_t size);

struct Listed {
  enum class Got : uint8_t { Ok, NoFolder, CardFailed, NoMemory } got = Got::Ok;
  uint32_t files = 0, listed = 0, bad = 0, unread = 0, capped = 0, tmps = 0, promoted = 0;
  // <id>.xl1-.xl9 names left once the tmps are settled (the card wants a disk check): counted by
  // pass 2 and kept once it has read the folder whole, so 0 in any listing not Ok (NoMemory,
  // CardFailed, a read failing mid-pass included).
  uint32_t twins = 0;
  // <id>.del files seen (the one kept for the Undo too), and those this listing purged (removed, or
  // moved to a twin when a cut rename left one on a playlist's chain).
  uint32_t trash = 0, purged = 0;
};
// The folder's playlists, A-Z, into one block from the hooks (nullptr: malloc). Ok: *out the
// block, `count` 0 or more (an empty folder's too); else *out nullptr (NoFolder: no
// /.player/playlists yet, no playlists). Pass 1 counts <id>.txt and notes up to 4 leftover
// <id>.tmp; each is settled by 2.12.6's rule (tagstore::settle() with a TmpCheck over check():
// alone and whole, promoted; beside its <id>.txt (a cut add's or Undo's, before its swap),
// removed unchecked: the old file stands; torn, removed; on the file's chain, moved to a twin;
// no verdict, kept; and that id's twins that share no chain any more removed). Pass 1 also
// counts the <id>.del files (deleted playlists put aside for their Undo) and notes up to 4 but
// `keep` (the store's Undo record's, when it is a delete: 0 none); after the settles each is
// purged by tagstore::retire() (removed; on a chain its <id>.txt, its tmp or a twin still
// uses, moved to a twin instead, so no chain in use is freed: on its <id>.txt's, a cut rename's
// (a delete's or its Undo's), the playlist stands; on a twin's only, a trashed file that shared
// it, the playlist is gone, its bytes left in the twins until a disk check), the rest left for
// the next listing, so too one whose retire fails (the listing goes on). Pass 2 reads each
// header (its first line) into an Entry, at most kMaxPlaylists listed (the rest `capped`), and
// counts the twins (a cut rename's or a purge's; no other twin is collected: a disk check frees
// them). Sorted by a heap sort (loops: a few frames on the loop task's stack, whatever the
// names), textfold::compare(), ties by id; then the picker's order (Catalogue::recent) by the
// same sort.
Listed list(tagstore::Fs& fs, Dir& dir, playlist::Work& w, MemorySink::AllocFn alloc, MemorySink::FreeFn release,
            playlist::Catalogue** out, uint32_t keep = 0);
// The <id>.txt files (the view tile's count): one pass, no file opened. False: the card failed.
// A missing folder: 0.
bool count(Dir& dir, uint32_t* n);
// One playlist read whole (readDoc()), `stamp` noted in it. Missing: no such file (or id 0).
playlist::Read load(tagstore::Fs& fs, uint32_t id, const TrackCatalog& catalog, playlist::SecondsFn seconds,
                    void* ctx, uint64_t stamp, playlist::Work& w, MemorySink::AllocFn alloc,
                    MemorySink::FreeFn release, playlist::Doc** out);
// A new playlist named `name` with `ids` (n may be 0), against a listing made just before (`listed`;
// nullptr: the folder is missing). The ids' built-in tracks (test tones) left out and counted
// (`tones`), so too those with no path (`unknown`); an unlisted one (TrackCatalog::kUnlisted)
// written by its kept path. Never Ok without the whole file on the card under its name. Taken:
// `id` is the listed playlist's that has the name (takenBy(): the store's line). Ok: `header`
// its header line's bytes (the picker's New's Undo checks the file is as made).
using RandomFn = uint32_t (*)(void* ctx);
playlist::Made create(tagstore::Fs& fs, Dir& dir, const playlist::Catalogue* listed, const char* name,
                      const uint32_t* ids, uint32_t n, const TrackCatalog& catalog, playlist::SecondsFn seconds,
                      void* sctx, RandomFn random, void* rctx, playlist::Work& w);
// The listed playlist (other than `except`) whose name is `name` (ASCII letters case-blind, playlistname::
// sameName(), both trimmed: a computer's " Road trip" is "Road trip"); 0: none. `listed` null: 0.
uint32_t takenBy(const playlist::Catalogue* listed, const char* name, uint32_t except);

// What puts an add back (the store keeps the last one: the toast's Undo, the console's Yu): 40 B.
struct AddUndo {
  uint32_t id = 0;  // 0: none
  uint32_t oldTracks = 0, oldSeconds = 0, oldUntimed = 0, oldSeq = 0;  // the header the add found
  uint32_t oldBody = 0;    // the old lines' bytes as the add copied them (the last one's "\n" ensured)
  uint32_t newHeader = 0;  // the add's header line's bytes, its "\n" in
  uint32_t newBytes = 0, newSeq = 0, newTracks = 0;  // the file as the add left it
};
static_assert(sizeof(AddUndo) == 40, "an add's Undo is 40 B");
// `ids` (n, the stash: its first 5,000 of `offered`) appended to playlist `id`: a stream copy (its
// header new, its lines kept byte for byte, those the library doesn't list too), the ids whose path
// is one of its lines left out (exact bytes: TrackCatalog::path() against each line; every hash hit
// confirmed, so a collision never drops a track), then as many as fit under kMaxTracks, in the ids'
// order; test tones and ids with no path left out and counted (create()'s rule; two of one new
// track both go, as create() keeps them). Written aside (<id>.tmp, synced) and swapped in by
// tagstore::replace(): 2.12.6's rule for a rewrite (the old file removed, or moved to a twin when it
// shares a twin's chain). `listed`: a listing made before (its maxSeq; nullptr: none). Nothing
// written on any outcome but Ok, or Failed, CardFailed and Bad after the tmp was prepared
// (`touched`; Bad: a tmp written and removed, the file left as it was); never Ok without the whole
// new file under its name. `undo` (optional): what puts it back.
playlist::Added add(tagstore::Fs& fs, const playlist::Catalogue* listed, uint32_t id, const uint32_t* ids, uint32_t n,
                    uint32_t offered, const TrackCatalog& catalog, playlist::SecondsFn seconds, void* sctx,
                    playlist::Work& w, MemorySink::AllocFn alloc, MemorySink::FreeFn release, AddUndo* undo);
// The add `u` taken back: if <id>.txt is still as it left it (its size, its header's length, seq and
// count), rewritten as its old header and exactly its old body's bytes, through the tmp and
// replace() (the add's way; cut-safe the same). `bytes`: the file's size after (Ok). Changed: the
// file left as it is (nothing written, but when the copied body's line count is what differs: a
// tmp prepared, written and removed). `name`: the name to write (a rename's Undo: valid, else
// Failed with nothing written); nullptr: the file's (an add's).
playlist::Undid undoAdd(tagstore::Fs& fs, const AddUndo& u, playlist::Work& w, uint32_t* bytes,
                        const char* name = nullptr);

// Playlist `id` put aside for its Undo: any leftover <id>.tmp settled first (prepareTmp(): a whole tmp
// left alone beside a trashed file would be promoted by the next listing: the playlist back), a stale
// <id>.del retired, then <id>.txt renamed <id>.del (the purge's, unless the Undo record keeps it).
// Ok; Missing (no <id>.txt); CardFailed (a question the card failed, or prepareTmp() couldn't settle
// a leftover <id>.tmp: its remove or its move to a twin refused, or no twin name free); Failed (a
// rename or retire refused; a rename cut half way leaves both names on one chain: the .del retired at
// once, to a twin, so the playlist stands and no later replace() frees its chain; that retire tried
// once: when refused, the .del stays on the chain until the next write's settleTrash() or a listing).
// `touched` once prepareTmp() ran.
playlist::Edited trash(tagstore::Fs& fs, uint32_t id);
// A delete taken back: <id>.del renamed <id>.txt (its bytes, seq and so its place as they were).
// Changed: an <id>.txt is there (nothing done); Missing: no <id>.del; CardFailed; Failed. A rename
// cut half way (both names on one chain): the .del retired at once, Ok (the playlist is back);
// Failed when that retire is refused (the playlist back, both names on one chain, the record kept:
// the next write's settleTrash() retires the .del, or a listing once the record goes, as a later
// Undo answered Changed drops it).
playlist::Undid untrash(tagstore::Fs& fs, uint32_t id);
// The picker's New taken back: if <id>.txt is as it was made (`made`'s new*: its size, its header's
// length, seq and count), trash()ed (no record: the next listing purges it). Changed otherwise.
playlist::Undid unmake(tagstore::Fs& fs, const AddUndo& made, playlist::Work& w);

}  // namespace playlistfiles
