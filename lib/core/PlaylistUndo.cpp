// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#include "PlaylistUndo.h"

#include <cstdlib>

namespace playlistfiles {

namespace {

void* heapAlloc(size_t n) { return std::malloc(n); }
void heapFree(void* p) { std::free(p); }

// A Remove's block for n rows: at[n], ids[n], lines[n] (10 B a row).
size_t rowsBytes(uint32_t n) {
  return static_cast<size_t>(n) * (sizeof(uint32_t) + sizeof(uint32_t) + sizeof(uint16_t));
}

}  // namespace

UndoSlot::UndoSlot(MemorySink::AllocFn alloc, MemorySink::FreeFn release)
    : alloc_(alloc ? alloc : heapAlloc), free_(release ? release : heapFree) {}

UndoSlot::~UndoSlot() {
  cancel();
  drop();
}

bool UndoSlot::drop() {
  const bool was = u_.kind != playlist::UndoKind::None;
  if (block_) free_(block_);
  block_ = nullptr;
  blockBytes_ = 0;
  u_ = Undo();
  return was;
}

void UndoSlot::set(const Undo& u) {
  drop();
  u_ = u;
  u_.removed = 0;
  u_.at = u_.ids = nullptr;
  u_.lines = nullptr;
}

bool UndoSlot::reserve(uint32_t n) {
  cancel();
  if (n == 0) return false;
  const size_t bytes = rowsBytes(n);
  void* block = alloc_(bytes);
  if (!block) return false;
  pendingBlock_ = block;
  pendingBytes_ = static_cast<uint32_t>(bytes);
  p_.kind = playlist::UndoKind::Remove;
  p_.removed = n;
  // The places first, then the ids (both 4-aligned in the block), then the lines.
  p_.at = static_cast<uint32_t*>(block);
  p_.ids = p_.at + n;
  p_.lines = reinterpret_cast<uint16_t*>(p_.ids + n);
  return true;
}

void UndoSlot::commit() {
  if (!pendingBlock_) return;
  drop();
  u_ = p_;
  block_ = pendingBlock_;
  blockBytes_ = pendingBytes_;
  p_ = Undo();
  pendingBlock_ = nullptr;
  pendingBytes_ = 0;
}

void UndoSlot::cancel() {
  if (pendingBlock_) free_(pendingBlock_);
  pendingBlock_ = nullptr;
  pendingBytes_ = 0;
  p_ = Undo();
}

UndoSlot::Asked UndoSlot::ask(uint32_t id, uint32_t remounts, uint64_t stamp) const {
  using playlist::UndoKind;
  if (u_.kind == UndoKind::None || (id != 0 && id != u_.id)) return Asked::Nothing;
  if (u_.kind != UndoKind::Delete && remounts != u_.remounts) return Asked::Changed;
  if (u_.kind == UndoKind::Remove && stamp != u_.stamp) return Asked::Changed;
  return Asked::Go;
}

bool UndoSlot::answered(playlist::Undid u) {
  const bool keep = u_.kind == playlist::UndoKind::Delete &&
                    (u == playlist::Undid::CardFailed || u == playlist::Undid::Failed);
  if (!keep) drop();
  return keep;
}

bool fillRemoveUndo(const playlist::Doc& old, const playlist::Doc& fresh, const BitSet& removed, Undo& u) {
  const uint32_t n = removed.count();
  if (removed.size() != old.shown || n == 0 || n > old.lines || old.lines - n != fresh.lines) return false;
  if (!old.ids || !old.line || !fresh.at || !u.at || !u.ids || !u.lines) return false;
  // Checked whole before anything of `u` is written: each removed row's line, j removed lines before it,
  // is a line of the new file (or its end).
  uint32_t j = 0;
  for (uint32_t r = 0; r < old.shown; ++r) {
    if (!removed.get(r)) continue;
    if (old.line[r] < j || old.line[r] - j > fresh.lines) return false;
    ++j;
  }
  j = 0;
  for (uint32_t r = 0; r < old.shown; ++r) {
    if (!removed.get(r)) continue;
    u.lines[j] = old.line[r];
    u.ids[j] = old.ids[r];
    u.at[j] = fresh.at[old.line[r] - j];
    ++j;
  }
  u.kind = playlist::UndoKind::Remove;
  u.id = old.id;
  u.stamp = old.stamp;
  u.removed = n;
  return true;
}

}  // namespace playlistfiles
