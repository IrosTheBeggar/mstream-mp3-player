// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstddef>
#include <cstdint>

#include "BitSet.h"
#include "ByteStream.h"
#include "PlaylistFiles.h"
#include "PlaylistText.h"

// The store's one Undo record, the last change's (an add, the picker's New,
// a rename, a remove, a delete), and the slot that keeps it: every write
// that reached the card drops it first and then sets its own, so an Undo
// never takes back what a later write left (an add's or a remove's identity
// check passes after a move that keeps the seq: PlaylistRewrite's test); its
// Undo's answer drops it, but a delete's that failed during its call (its
// .del perhaps the only copy; or a half rename back, the playlist back with
// its .del on its chain). Its block (a remove's rows, filled by
// fillRemoveUndo()) from the slot's hooks. Portable, host-tested
// (test_playlist_rewrite).
namespace playlistfiles {

struct Undo {
  playlist::UndoKind kind = playlist::UndoKind::None;
  uint32_t id = 0;
  uint32_t remounts = 0;  // the card's mount it was made on (sectordisk's count: the store's)
  uint32_t removed = 0;   // Remove: how many rows (the arrays below); here, in the 4 B before stamp
  uint64_t stamp = 0;     // Remove: the index whose ids it keeps
  // Add: 2b's record. Made: the file as made (new*: its size, its header line's bytes, seq, count;
  // old* 0, there was no file before). Rename, Remove: the file as the change left it (new*) and the
  // header before it (old*); Rename: oldBody = newBytes - newHeader.
  AddUndo file;
  char name[playlist::kNameBytes] = "";  // Rename: the name before (trimmed)
  // Remove: each removed row, by its line in the file before (ascending): its place in the file as the
  // Remove left it (the byte its line goes back before), its track, that line. In the block.
  uint32_t* at = nullptr;
  uint32_t* ids = nullptr;
  uint16_t* lines = nullptr;
};
// (Pointer-aware: 144 B on the ESP32, 152 on a 64-bit host, where the three pointers are 8 B; the
// native suites include this header.)
static_assert(sizeof(void*) != 4 || sizeof(Undo) <= 144, "a record is 144 B on the device (PSRAM: the store's, twice)");
static_assert(sizeof(Undo) <= 160, "a record is small");

class UndoSlot {
public:
  // The hooks the block comes from (nullptr: malloc).
  UndoSlot(MemorySink::AllocFn alloc, MemorySink::FreeFn release);
  ~UndoSlot();
  UndoSlot(const UndoSlot&) = delete;
  UndoSlot& operator=(const UndoSlot&) = delete;

  const Undo& record() const { return u_; }
  playlist::UndoKind kind() const { return u_.kind; }
  uint32_t id() const { return u_.kind == playlist::UndoKind::None ? 0 : u_.id; }
  // The record goes (its block freed). True: there was one.
  bool drop();
  // A record with no block (Add, Made, Rename, Delete): the one before dropped. (Its arrays and
  // `removed` are cleared: a record given here never points into a block.)
  void set(const Undo& u);
  // A Remove's: a pending record with room for `n` rows (its arrays pointed into a new block), the record
  // before it kept until commit(); false: no memory, or `n` 0 (nothing pending). A pending one before it
  // is cancelled.
  bool reserve(uint32_t n);
  Undo& pending() { return p_; }
  void commit();  // the pending record becomes the record (the one before dropped); none pending: nothing
  void cancel();  // the pending block freed
  enum class Asked : uint8_t { Go, Nothing, Changed };
  // The toast's Undo (`id`: its playlist) or Yu (`id` 0: any): Nothing (none, another id); Changed (a
  // mount since it was made, but for a Delete: a rename back is safe whatever happened; a Remove made
  // over another index: its ids name other tracks now); else Go.
  Asked ask(uint32_t id, uint32_t remounts, uint64_t stamp) const;
  // The record after its Undo asked the card (undoChange()'s answer `u`): dropped, but a Delete's kept
  // on CardFailed and Failed (its <id>.del may be the only copy: the listings keep it while the record
  // names it; or, a rename cut half way whose retire was refused, the playlist is back with its .del on
  // the same chain). A second try is safe: untrash() answers Changed, nothing done, once <id>.txt is
  // there. True: kept.
  bool answered(playlist::Undid u);
  size_t heldBytes() const { return blockBytes_; }  // the record's block (counted in the memory check)

private:
  MemorySink::AllocFn alloc_;
  MemorySink::FreeFn free_;
  Undo u_, p_;
  void* block_ = nullptr;
  void* pendingBlock_ = nullptr;
  uint32_t blockBytes_ = 0, pendingBytes_ = 0;
};

// A Remove's record filled from the doc before (`old`), the new file's (`fresh`) and the removed rows
// (`removed`, over old.shown): for the j-th removed row r, ascending: lines[j] = old.line[r], ids[j] =
// old.ids[r], at[j] = fresh.at[lines[j] - j] (the byte the line that followed it starts at in the new
// file: j removed lines precede it; fresh.at[fresh.lines] is the file's end); kind Remove, id, stamp =
// old.stamp, removed. `u`'s arrays have room for removed.count() (UndoSlot::reserve()); remounts and
// file are the caller's. False: the counts disagree (removed's size not old.shown; old.lines - count
// not fresh.lines; a line index past fresh.lines), none removed, or an array missing: `u` untouched.
bool fillRemoveUndo(const playlist::Doc& old, const playlist::Doc& fresh, const BitSet& removed, Undo& u);

}  // namespace playlistfiles
