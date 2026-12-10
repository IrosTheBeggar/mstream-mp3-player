// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstddef>
#include <cstdint>

#include "BitSet.h"
#include "ByteStream.h"
#include "PlaylistFiles.h"
#include "PlaylistText.h"
#include "PlaylistUndo.h"
#include "TagStore.h"
#include "TrackCatalog.h"

// A playlist edited on the card (a page's Remove, ▲ / ▼, a rename) by one
// rewrite: the new file is runs of the old file's own bytes copied by offset
// (the doc's line map: never an id turned back into a path), in the new
// order, a line the library doesn't list moving with the row it preceded
// (staying where it was when that row goes), every line ending in "\n" (a
// tmp without its last one is torn: a cut between replace()'s remove and its
// rename would lose the playlist); its header new (the count, the time less
// the removed rows', the seq kept: an edit is no add, the name trimmed or
// new); written aside and swapped in by 2.12.6's rule (PlaylistIo's
// swapIn()); the doc of the new file built as it is written (equal to a read
// of it: the tests' property). And the Undo record's writes: a remove's (its
// rows written back at their places, canonically), and the dispatch for
// every kind. Portable, host-tested (test_playlist_rewrite).
namespace playlistfiles {

struct Rewrite {
  const uint16_t* order = nullptr;  // the kept rows in their new order (nullptr: every row as it is)
  uint32_t m = 0;                   // how many (ignored with order nullptr: the doc's shown)
  const BitSet* removed = nullptr;  // a Remove's ticks (order then ascending)
  const char* name = nullptr;       // a new name, valid and trimmed (nullptr: the file's, trimmed)
};

// The edit `r` written to playlist old.id if <id>.txt is as `old` read it (its size, its header line's
// bytes, count, seq and name; each copied run's newlines, and its last byte a "\n" but at the file's
// end). Ok: *fresh the new file's doc (a block from the hooks: the caller's), `file` (optional) the
// header before and the file after (an Undo's record). Nothing: no name, nothing removed and the order
// the rows' own. Same: a rename to the name it has (nothing written). Failed with nothing written (not
// `touched`): the caller's inputs disagree (the counts, the order, a Remove's ticks, the doc's map, no
// `fresh`), or a cut rename's <id>.del beside it couldn't be retired (io::settleTrash(): its own
// question answered, then tagstore::retire() answered false: its remove or rename refused, no twin
// name free, or one of its own questions the card failed, retire() doesn't say which; nothing of the
// playlist written).
// Changed / Missing / Bad / CardFailed / NoMemory / Failed before the tmp: nothing written; after it
// (`touched`): the tmp removed, the old file stands, or the swap's settle decided (Failed). Never Ok
// without the whole new file under its name.
playlist::Edited rewrite(tagstore::Fs& fs, const playlist::Doc& old, const Rewrite& r, playlist::SecondsFn seconds,
                         void* sctx, playlist::Work& w, MemorySink::AllocFn alloc, MemorySink::FreeFn release,
                         playlist::Doc** fresh, AddUndo* file);

// A remove taken back: if <id>.txt is as the Remove left it (u.file's new*), rewritten with the header before
// (u.file's old*) and each removed row's path (catalog.path(), the index the caller checked is u.stamp's)
// put back before the byte it held, the rest copied byte for byte. Changed: a copied run's newlines aren't
// what the record says, or it ends inside a line (the tmp removed); or the record doesn't hold together.
// Failed before the tmp: a cut rename's <id>.del beside it couldn't be retired (io::settleTrash()).
playlist::Undid undoRemove(tagstore::Fs& fs, const Undo& u, const TrackCatalog& catalog, playlist::Work& w,
                           uint32_t* bytes);

// The record's Undo, by its kind: undoAdd() (an add), undoAdd(name) (a rename), unmake() (the picker's
// New), untrash() (a delete), undoRemove() (a remove). None: Nothing. `bytes` (optional): the file's
// size after (0 for the New and the delete).
playlist::Undid undoChange(tagstore::Fs& fs, const Undo& u, const TrackCatalog& catalog, playlist::Work& w,
                           uint32_t* bytes);

}  // namespace playlistfiles
