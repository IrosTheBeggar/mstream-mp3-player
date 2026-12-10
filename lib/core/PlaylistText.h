// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstddef>
#include <cstdint>

#include "ByteStream.h"
#include "QueueModel.h"
#include "TextFit.h"
#include "TrackCatalog.h"

// A playlist made on the player as text: /.player/playlists/<8 hex>.txt
// (lib/core PlaylistFiles names and lists them), queue.txt's grammar
// (lib/core QueueText) with a magic of its own, so neither is taken for the
// other, and the playlist's name at the end of its header:
//
//   mstream-playlist 1 <tracks> <seconds> <untimed> <seq> <name>
//   /music/Daft Punk/Discovery/01 - One More Time.mp3
//   /music/Kavinsky/OutRun/08 - Nightcall.mp3
//
// `tracks` is the lines that follow, exactly (more, fewer, or a read the
// card failed: not whole, and nothing of it used); `seconds` the lengths
// known at its last write, added up, and `untimed` how many weren't known
// ("92+ min"); `seq` the store-wide count at its last add or its create
// (tracks or none): edits, renames and deletes keep it (the playlist
// picker orders by it: the last added to first, among the playlists that
// hold tracks). The name runs to the line's end: UTF-8, its control
// characters read as spaces, at most kNameBytes - 1 bytes (a longer one
// cut at a character boundary, however long its line). Each line is an
// absolute card path as TrackCatalog::path() gives it; one the library
// doesn't list (an empty one, one too long, a path the index lacks, a
// built-in's "tone:") is hidden, and kept in the file. Here: the header,
// a playlist read whole into one block (its page: each line's place kept,
// for an edit's byte copy), a cut create's tmp checked whole, the line
// under a playlist's name ("24 tracks · 92 min"), and the outcomes an
// edit and an Undo log. Portable, host-tested (test_playlist_text).
namespace playlist {

inline constexpr uint32_t kMaxTracks = QueueModel::kMaxEntries;  // 5,000: what Play can queue
inline constexpr uint32_t kMaxPlaylists = 200;                   // <id>.txt files in the folder
static_assert(kMaxPlaylists <= 256, "the picker's order is a byte a playlist");
inline constexpr size_t kNameBytes = 64;          // a name as held: 63 bytes at most (a typed one 24), NUL
inline constexpr uint32_t kIdMask = 0x7FFFFFFFu;  // ids 1..2^31-1; the high bit: step 3's mStream copies
inline constexpr const char* kFolder = "/.player/playlists";

// One playlist as the folder's listing has it (its header line): 80 B.
struct Entry {
  uint32_t id = 0;
  uint32_t seq = 0;      // the store-wide count at its last add or its create (tracks or none):
                         // edits, renames and deletes keep it (the playlist picker's order among
                         // those holding tracks: Catalogue::recent)
  uint32_t seconds = 0;  // the lengths known at its last write, added up
  uint16_t tracks = 0;   // its lines
  uint16_t untimed = 0;  // lines whose length wasn't known then
  char name[kNameBytes] = "";
};
static_assert(sizeof(Entry) == 80, "a listed playlist is 80 B");

// The listing: this header, then `count` entries A-Z (textfold::compare), then their order by
// `seq` (recent), one block.
struct Catalogue {
  uint32_t count = 0;   // listed
  uint32_t files = 0;   // <8 hex>.txt in the folder (listed, bad, unread, past the cap)
  uint32_t bad = 0;     // headers that aren't a version-1 playlist's
  uint32_t unread = 0;  // files the card failed to read
  uint32_t maxSeq = 0;
  uint32_t bytes = 0;  // the block's size
  Entry* entries = nullptr;
  // The entries' places (indexes into entries), the playlist picker's order: the last added to
  // first (seq descending among those holding tracks), then the rest A-Z (one holding no tracks,
  // never added to or emptied by a Remove or an add's Undo, or one with seq 0: the lower place
  // first). In the same block after the entries, a byte each (kMaxPlaylists fits one). nullptr
  // only when the first pass counted no <id>.txt (the block has no room for entries); a list of 0
  // whose files were all bad or unread still has one, its bytes 0: read it by `count`.
  uint8_t* recent = nullptr;
  const Entry* find(uint32_t id) const;  // nullptr: not listed
};

// One playlist read whole (its page, a Playlists row's sheet): one block, the Doc, then its ids,
// each line's place and each row's line.
struct Doc {
  uint32_t id = 0, seq = 0;
  uint64_t stamp = 0;    // LibraryIndex::buildStamp() its ids are of
  uint32_t lines = 0;    // the header's count, and the file's lines (a whole file)
  uint32_t shown = 0;    // lines that are library tracks: ids[0..shown), each < the index's trackCount()
  uint32_t hidden = 0;   // lines that aren't (empty, too long, not in the library, a tone:): kept in the file
  uint32_t knownS = 0;   // of the shown ones: the lengths known, added up
  uint32_t untimed = 0;  // ... and how many aren't known
  uint32_t bytes = 0;    // the block's size
  uint32_t fileBytes = 0;  // the file's size as read (at[lines])
  uint32_t* ids = nullptr;
  // Where each line is: at[k] the byte where body line k starts (at[0]: the header line's bytes, its
  // "\r\n" in), at[lines] the file's size. An edit copies the file's own bytes by these (never an id
  // turned back into a path); a line too long for the reader is counted whole.
  uint32_t* at = nullptr;
  // Row r's body line (0-based), ascending: the lines it skips are the hidden ones.
  uint16_t* line = nullptr;
  char name[kNameBytes] = "";
};
static_assert(sizeof(Doc) % 8 == 0, "the ids after it stay aligned");
static_assert(kMaxTracks <= 0xFFFF, "a row's line is a uint16_t");
// One doc's block for `tracks` lines: the Doc, ids[tracks], at[tracks + 1], line[tracks].
size_t docBytes(uint32_t tracks);
// A Doc made in `block` (docBytes(tracks) bytes), its three arrays pointed into it, `bytes` set; the
// rest zero. The read's and an edit's (lib/core PlaylistRewrite) one layout.
Doc* placeDoc(void* block, uint32_t tracks);

enum class Opened : uint8_t { Ok, NoStore, Refused, Missing, Bad, NotWhole, CardFailed, NoMemory };
// "ok", "no store", "refused", "missing", "not a playlist's", "not whole", "the card failed", "no memory"
const char* openedName(Opened o);

// A create's outcome (UiHost::playlistCreate()).
struct Made {
  enum class What : uint8_t { Ok, NoStore, Refused, Taken, Full, NoStash, Stale, Bad, CardFailed, NoMemory, Failed };
  What what = What::Failed;
  uint32_t id = 0, tracks = 0, tones = 0, unknown = 0, seconds = 0, untimed = 0, seq = 0, bytes = 0;
  uint32_t header = 0;  // its header line's bytes (the picker's New's Undo checks the file is as made)
};
// "ok", "no store", "refused", "in use", "full", "no stash", "another index's", "not a name",
// "the card failed", "no memory", "a write failed"
const char* madeName(Made::What w);

// An add's outcome (UiHost::playlistAdd(): the picker's pick, the console's Ya). "n of m": added of offered.
struct Added {
  enum class What : uint8_t { Ok, Already, Full, Nothing, NoStore, Refused, NoStash, Stale, Missing, Bad,
                              NotWhole, CardFailed, NoMemory, Failed };
  What what = What::Failed;
  bool touched = false;   // the folder's files may have changed (its tmp was prepared): a held list is stale
  uint32_t id = 0;
  uint32_t offered = 0;   // m: the item's whole count
  uint32_t added = 0;     // n: the lines appended
  uint32_t already = 0;   // stash entries whose path is one of its lines
  uint32_t tones = 0, unknown = 0;  // left out as create() leaves them (test tones; ids with no path)
  uint32_t capped = 0;    // left out past kMaxTracks (the item's own past 5,000 too: offered - stashed)
  uint32_t tracks = 0, seconds = 0, untimed = 0, seq = 0, bytes = 0;  // the file after (Ok), before (Already, Full)
  uint32_t twins = 0;     // a failed swap settled by quarantining the tmp (Ok all the same: the log)
  char name[kNameBytes] = "";  // its name as its header has it, trimmed: the toast's
};
// "ok", "already in it", "full", "nothing to add", "no store", "refused", "no tracks stashed",
// "another index's", "missing", "not a playlist's", "not whole", "the card failed", "no memory",
// "a write failed"
const char* addedName(Added::What w);
// An edit's outcome (UiHost::playlistRemove/Move/Rename/Delete(): the edit bar, the rename pad's Save,
// the delete dialog; the console's Yx, Ym, Yr, Yd).
struct Edited {
  enum class What : uint8_t { Ok, Nothing, Same, Taken, NoStore, Refused, NoDoc, Stale, Changed, Missing, Bad,
                              NotWhole, CardFailed, NoMemory, Failed };
  What what = What::Failed;
  bool touched = false;  // the folder's files may have changed (a tmp prepared, a name moved): news
  uint32_t id = 0;
  uint32_t rows = 0;          // rows removed, or places a move changed
  uint32_t lo = 0, hi = 0;    // a move: the first and last place it changed
  uint32_t tracks = 0, seconds = 0, untimed = 0, seq = 0, bytes = 0;  // the file after (Ok)
  uint32_t hidden = 0;        // lines the library doesn't list, kept
  uint32_t twins = 0;         // a failed swap settled by a quarantine (Ok all the same)
  uint32_t other = 0;         // Taken: the playlist that has the name
};
// "ok", "nothing to do", "the same name", "in use", "no store", "refused", "not the page's playlist",
// "another index's", "changed since it was read", "missing", "not a playlist's", "not whole",
// "the card failed", "no memory", "a write failed"
const char* editedName(Edited::What w);
// What the store's one Undo record puts back (lib/core PlaylistUndo).
enum class UndoKind : uint8_t { None, Add, Made, Rename, Remove, Delete };
// "nothing", "an add", "a new playlist", "a rename", "a remove", "a delete"
const char* undoKindName(UndoKind k);
// A change's Undo's outcome (UiHost::playlistUndo(): the toast's Undo, the console's Yu: an add, a new
// playlist, a rename, a remove, a delete).
enum class Undid : uint8_t { Ok, Nothing, Changed, Missing, NoStore, Refused, CardFailed, NoMemory, Failed };
// "ok", "nothing to undo", "changed since", "missing", "no store", "refused", "the card failed", "no
// memory", "a write failed"
const char* undidName(Undid u);

// A track's length in seconds (0: not known): the DurationBook's, else the catalog's hint.
using SecondsFn = uint32_t (*)(void* ctx, uint32_t id);

// Everything a read or a write needs beside its file: PSRAM on the device (the store's per call).
struct Work {
  char chunk[256];
  char line[TrackCatalog::kMaxPath + 2];  // a path line and its "\r"; a longer one is `overflow`
  char path[TrackCatalog::kMaxPath];      // a path built for a write
  uint8_t out[4096];                      // a write's gather buffer (tagstore::kWriteAlign pieces)
};

// The header: "mstream-playlist 1 <tracks> <seconds> <untimed> <seq> <name>".
struct Header {
  uint32_t tracks = 0, seconds = 0, untimed = 0, seq = 0;
  char name[kNameBytes] = "";
};
// The first line (without its "\r\n"). False: not a version-1 playlist's header (another
// magic, version 2 or later, a field missing or not plain digits, a number past
// 4,294,967,295, tracks past kMaxTracks, untimed past tracks, a name of spaces only).
bool parseHeader(const char* line, Header* h);
// The line and its "\n". False: the sink failed, or the name is empty, starts or ends with a
// space, holds a control character, or is kNameBytes long or more.
bool writeHeader(const Header& h, ByteSink& out);

// The page's read (into one block from the hooks: docBytes(h.tracks), room for exactly the
// header's count of lines; never a store past it; nullptr hooks: malloc). Ok: *out the block,
// its name, seq, lines and counts set, and each line's place (at[], fileBytes) and each row's
// line (line[]) for an edit's byte copy (id and stamp are the caller's). Else nothing held.
// `lines`: the lines read before the read stopped (the header's `said` + 1: a line past the
// count ended it); `said`: the header's count (0 when there is no header).
struct Read {
  Opened got = Opened::Bad;
  uint32_t lines = 0, shown = 0, hidden = 0;
  uint32_t said = 0;
};
Read readDoc(ByteSource& in, const TrackCatalog& catalog, SecondsFn seconds, void* ctx, Work& w,
             MemorySink::AllocFn alloc, MemorySink::FreeFn release, Doc** out);
// A tmp left by a cut create, checked whole (tagstore::settle()'s TmpCheck): the header, then
// exactly its lines, the last one ended by its "\n" (as create() writes every line: a write cut
// in a line's middle is no whole file, though its count may hold). Failed: the card failed a
// read (no verdict).
enum class Check : uint8_t { Whole, Torn, Failed };
Check check(ByteSource& in, Work& w);
// "24 tracks · 92 min": the count (library.tracks_n, grouped), then queueview::appendTime(), in
// `room` px of `*small`: whole when it fits, else the count alone ("5 000 morceaux"), never the count
// cut (librarytext::albumHeader()'s rule: a part dropped, not cut). `small` null: whole (logs).
// Returns the length written.
size_t subText(const textfit::Font* small, int room, uint32_t tracks, uint32_t knownS, uint32_t untimed, char* buf,
               size_t size);

}  // namespace playlist
