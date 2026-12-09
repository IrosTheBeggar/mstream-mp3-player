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
// renamed: a cut at any step leaves no playlist or the whole one), and one
// added to and its add taken back (each a rewrite through its tmp, synced,
// then tagstore::replace(): the old file removed or moved to a twin,
// 2.12.6; a cut at any step leaves the old file or the whole new one).
// Every block from the caller's hooks (app/PlaylistStore: PSRAM), every
// buffer in its playlist::Work; the tests run it over the host FatFs model
// and CutFs. Portable, host-tested (test_playlist_files).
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

enum class Kind : uint8_t { Txt, Tmp, Twin, Other };
// "0000002a.txt" (any case: a computer may have upper-cased it) → 0x2a and Txt; ".tmp", ".xl1"-".xl9".
// False: not one of the folder's (Other): not 8 hex digits, id 0, or past kIdMask.
bool idOf(const char* fileName, uint32_t* id, Kind* kind);
struct Paths {
  char path[40], tmp[40], stem[36];  // "/.player/playlists/0000002a.txt", ".tmp", the stem
  tagstore::Names names() const { return {path, tmp, stem}; }
};
bool paths(uint32_t id, Paths* out);  // lowercase hex, 8 digits (false: id 0 or past kIdMask)

struct Listed {
  enum class Got : uint8_t { Ok, NoFolder, CardFailed, NoMemory } got = Got::Ok;
  uint32_t files = 0, listed = 0, bad = 0, unread = 0, capped = 0, tmps = 0, promoted = 0;
  // <id>.xl1-.xl9 names left once the tmps are settled (the card wants a disk check): counted by
  // pass 2 and kept once it has read the folder whole, so 0 in any listing not Ok (NoMemory,
  // CardFailed, a read failing mid-pass included).
  uint32_t twins = 0;
};
// The folder's playlists, A-Z, into one block from the hooks (nullptr: malloc). Ok: *out the
// block, `count` 0 or more (an empty folder's too); else *out nullptr (NoFolder: no
// /.player/playlists yet, no playlists). Pass 1 counts <id>.txt and notes up to 4 leftover
// <id>.tmp; each is settled by 2.12.6's rule (tagstore::settle() with a TmpCheck over check():
// alone and whole, promoted; beside its <id>.txt (a cut add's or Undo's, before its swap),
// removed unchecked: the old file stands; torn, removed; on the file's chain, moved to a twin;
// no verdict, kept; and that id's twins that share no chain any more removed); pass 2 reads
// each header (its first line) into an Entry, at most kMaxPlaylists listed (the rest
// `capped`), and counts the twins a cut rename left (no other twin is collected: a disk check
// frees them). Sorted by a heap sort (loops: a few frames on the loop task's stack, whatever
// the names), textfold::compare(), ties by id; then the picker's order (Catalogue::recent) by
// the same sort.
Listed list(tagstore::Fs& fs, Dir& dir, playlist::Work& w, MemorySink::AllocFn alloc, MemorySink::FreeFn release,
            playlist::Catalogue** out);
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
// `id` is the listed playlist's that has the name (the store's line).
using RandomFn = uint32_t (*)(void* ctx);
playlist::Made create(tagstore::Fs& fs, Dir& dir, const playlist::Catalogue* listed, const char* name,
                      const uint32_t* ids, uint32_t n, const TrackCatalog& catalog, playlist::SecondsFn seconds,
                      void* sctx, RandomFn random, void* rctx, playlist::Work& w);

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
// tmp prepared, written and removed).
playlist::Undid undoAdd(tagstore::Fs& fs, const AddUndo& u, playlist::Work& w, uint32_t* bytes);

}  // namespace playlistfiles
