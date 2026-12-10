// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#include "PlaylistRewrite.h"

#include <cstdlib>
#include <cstring>

#include "PlaylistEdit.h"
#include "PlaylistIo.h"
#include "PlaylistName.h"
#include "TextLines.h"

namespace playlistfiles {

namespace {

using playlist::Edited;
using playlist::Undid;
using tagstore::Fs;
using io::FileSink;
using io::Held;

void* heapAlloc(size_t n) { return std::malloc(n); }
void heapFree(void* p) { std::free(p); }

Edited& answer(Edited& e, Edited::What what) {
  e.what = what;
  return e;
}

// The new doc's block until it is handed over: given back on every way out but Ok.
struct FreshBlock {
  MemorySink::FreeFn release;
  void* block = nullptr;
  ~FreshBlock() {
    if (block) release(block);
  }
};

// The dry run's: the runs counted, nothing copied.
bool countRun(void*, uint32_t, uint32_t) { return true; }

// The runs' copy: each run of old lines written at the tmp's end, each line's new place noted in the new doc.
struct Copying {
  FileSink& out;
  tagstore::File& x;
  const playlist::Doc& old;
  playlist::Doc& d;
  uint32_t tracks;        // the new file's lines
  uint32_t newLine = 0;   // the new file's lines written
  Edited::What status = Edited::What::Ok;
};

bool copyRun(void* ctx, uint32_t first, uint32_t count) {
  Copying& c = *static_cast<Copying*>(ctx);
  const uint32_t from = c.old.at[first], to = c.old.at[first + count];
  // (The doc's map out of order, or more lines than the new file has: the caller's.)
  if (to < from || count > c.tracks - c.newLine) {
    c.status = Edited::What::Failed;
    return false;
  }
  const uint32_t base = c.out.bytes();
  for (uint32_t j = 0; j < count; ++j) c.d.at[c.newLine + j] = base + (c.old.at[first + j] - from);
  uint32_t newlines = 0;
  uint8_t last = 0;
  const FileSink::Copied got = c.out.copy(c.x, from, to - from, &newlines, &last);
  if (got != FileSink::Copied::Ok) {
    c.status = got == FileSink::Copied::ReadFailed ? Edited::What::CardFailed
               : got == FileSink::Copied::Damaged  ? Edited::What::Bad
                                                   : Edited::What::Failed;
    return false;
  }
  // Each line whole: a "\n" a line, the run's last byte one. Only the file's last line may lack it,
  // which is written here (a tmp without it is torn: lost at a cut between replace()'s two steps).
  // Anything else: the offsets aren't the file's (a computer changed it, its size and header kept).
  if (first + count == c.old.lines && last != '\n') {
    if (newlines + 1 != count) {
      c.status = Edited::What::Changed;
      return false;
    }
    if (!c.out.write("\n", 1)) {
      c.status = Edited::What::Failed;
      return false;
    }
  } else if (newlines != count || last != '\n') {
    c.status = Edited::What::Changed;
    return false;
  }
  c.newLine += count;
  return true;
}

// The file's bytes [from, to) copied whole: `lines` lines, each ended by its "\n", but the file's last
// (`atEnd`), whose missing "\n" is written. Ok, or what stopped it (Changed: the places aren't the file's).
Undid copyLines(FileSink& out, tagstore::File& x, uint32_t from, uint32_t to, uint32_t lines, bool atEnd) {
  if (to == from) return lines == 0 ? Undid::Ok : Undid::Changed;
  uint32_t newlines = 0;
  uint8_t last = 0;
  const FileSink::Copied got = out.copy(x, from, to - from, &newlines, &last);
  if (got == FileSink::Copied::ReadFailed) return Undid::CardFailed;
  if (got != FileSink::Copied::Ok) return Undid::Failed;
  if (atEnd && last != '\n') {
    if (newlines + 1 != lines) return Undid::Changed;
    return out.write("\n", 1) ? Undid::Ok : Undid::Failed;
  }
  return newlines == lines && last == '\n' ? Undid::Ok : Undid::Changed;
}

}  // namespace

Edited rewrite(Fs& fs, const playlist::Doc& old, const Rewrite& r, playlist::SecondsFn seconds, void* sctx,
               playlist::Work& w, MemorySink::AllocFn alloc, MemorySink::FreeFn release, playlist::Doc** fresh,
               AddUndo* file) {
  using What = Edited::What;
  Edited e;
  e.id = old.id;
  if (!fresh) return answer(e, What::Failed);
  *fresh = nullptr;
  if (!alloc) alloc = heapAlloc;
  if (!release) release = heapFree;

  // The inputs, before any card call (a caller's mistake writes nothing): the counts, the doc's map,
  // then the runs themselves in a dry run (the order, a Remove's ticks, each row's line).
  const uint32_t m = r.order ? r.m : old.shown;
  const uint32_t removedN = r.removed ? r.removed->count() : 0;
  const uint64_t accounted = static_cast<uint64_t>(m) + removedN;
  if ((r.removed ? accounted : m) != old.shown || old.shown > old.lines || !old.at ||
      (old.shown && (!old.ids || !old.line)) || old.at[old.lines] != old.fileBytes) {
    return answer(e, What::Failed);
  }
  if (!r.name && removedN == 0) {
    bool same = true;
    for (uint32_t i = 0; same && r.order && i < m; ++i) same = r.order[i] == i;
    if (same) return answer(e, What::Nothing);
  }
  const uint32_t tracks = old.lines - removedN;
  if (playlistedit::runs(old.line, old.shown, old.lines, r.order, m, r.removed, nullptr, countRun, nullptr) !=
      tracks) {
    return answer(e, What::Failed);
  }

  Paths p;
  if (!paths(old.id, &p)) return answer(e, What::Missing);
  // The old file, open until the swap (before any prepareTmp(): with the txt missing and a whole tmp
  // its only copy, prepareTmp() would remove it).
  Held held(fs, p.tmp, nullptr);
  bool cardFailed = false;
  held.old = fs.openRead(p.path, &cardFailed);
  if (!held.old) return answer(e, cardFailed ? What::CardFailed : What::Missing);
  tagstore::File& x = *held.old;

  // As the page read it: its size, then its header line's bytes, count, seq and name.
  if (x.size() != old.fileBytes) return answer(e, What::Changed);
  playlist::Header h;
  {
    tagstore::FileIn in(x);
    textlines::LineReader lines(in, w.chunk, sizeof(w.chunk), w.line, sizeof(w.line));
    char* line = nullptr;
    bool overflow = false;
    // (A header line past the line buffer: its first 257 bytes, its name cut there, as the page's read.)
    if (!lines.next(&line, &overflow) || !playlist::parseHeader(line, &h)) {
      return answer(e, in.failed() ? What::CardFailed : What::Changed);
    }
    if (lines.consumed() != old.at[0] || h.tracks != old.lines || h.seq != old.seq ||
        std::strcmp(h.name, old.name) != 0) {
      return answer(e, What::Changed);
    }
  }

  // The name: the new one, or the file's trimmed (a computer's header comes back canonical). (Trimmed
  // into the Work's path buffer, idle in a rewrite: off this frame.)
  char* trimmedName = w.path;
  playlistname::trimmed(h.name, trimmedName, playlist::kNameBytes);
  if (r.name) {
    if (!playlistname::valid(r.name)) return answer(e, What::Bad);
    if (!r.order && removedN == 0 && std::strcmp(trimmedName, r.name) == 0) return answer(e, What::Same);
    std::memcpy(h.name, r.name, std::strlen(r.name) + 1);  // (valid(): under kNameBytes)
  } else {
    if (!playlistname::valid(trimmedName)) return answer(e, What::Bad);
    std::memcpy(h.name, trimmedName, sizeof(h.name));
  }

  // The header's numbers, in the same Header: the count; the removed rows' lengths taken off the time
  // (looked up now; one not known takes one off the untimed), saturating; the seq kept (no add).
  const uint32_t oldTracks = h.tracks, oldSeconds = h.seconds, oldUntimed = h.untimed;
  h.tracks = tracks;
  for (uint32_t row = 0; r.removed && row < old.shown; ++row) {
    if (!r.removed->get(row)) continue;
    const uint32_t s = seconds ? seconds(sctx, old.ids[row]) : 0;
    if (s) {
      h.seconds -= s < h.seconds ? s : h.seconds;
    } else if (h.untimed) {
      --h.untimed;
    }
  }
  if (h.untimed > h.tracks) h.untimed = h.tracks;

  // The new file's doc, filled as it is written: a block of its own, never Held's (swapIn() gives
  // that back before its replace(), and this one goes to the caller after it).
  FreshBlock block{release};
  block.block = alloc(playlist::docBytes(tracks));
  if (!block.block) return answer(e, What::NoMemory);
  playlist::Doc* d = playlist::placeDoc(block.block, tracks);
  // A move's order: each place a different row (the new doc's line[] the tally, before the runs fill it).
  if (r.order && !r.removed) {
    std::memset(d->line, 0, static_cast<size_t>(m) * sizeof(uint16_t));
    for (uint32_t i = 0; i < m; ++i) {
      if (d->line[r.order[i]]++) return answer(e, What::Failed);
    }
  }

  // A cut rename's <id>.del beside it, retired first (io::settleTrash()): nothing written yet.
  cardFailed = false;
  if (!io::settleTrash(fs, p, old.id, &cardFailed)) return answer(e, cardFailed ? What::CardFailed : What::Failed);

  // The tmp: the header, then the runs of the old file's bytes, each line's place noted.
  e.touched = true;
  if (!tagstore::prepareTmp(fs, p.names())) return answer(e, What::CardFailed);
  held.tmp = fs.open(p.tmp, Fs::Mode::Create);
  if (!held.tmp) return answer(e, What::Failed);
  FileSink out(*held.tmp, w.out, sizeof(w.out));
  if (!playlist::writeHeader(h, out)) return answer(e, What::Failed);
  const uint32_t newHeader = out.bytes();
  d->at[0] = newHeader;
  Copying copying{out, x, old, *d, tracks};
  const uint32_t emitted =
      playlistedit::runs(old.line, old.shown, old.lines, r.order, m, r.removed, d->line, copyRun, &copying);
  if (emitted != tracks) return answer(e, copying.status != What::Ok ? copying.status : What::Failed);
  d->at[tracks] = out.bytes();

  // Whole: swapped in.
  uint32_t bytes = 0;
  if (!io::swapIn(fs, p, held, out, w, &bytes, &e.twins)) return answer(e, What::Failed);

  d->id = old.id;
  d->seq = h.seq;
  d->stamp = old.stamp;
  d->lines = tracks;
  d->shown = m;
  d->hidden = tracks - m;
  d->fileBytes = bytes;
  uint32_t knownS = 0, untimed = 0;
  for (uint32_t i = 0; i < m; ++i) {
    const uint32_t t = old.ids[r.order ? r.order[i] : i];
    d->ids[i] = t;
    const uint32_t s = seconds ? seconds(sctx, t) : 0;
    if (s) {
      knownS += s;
    } else {
      ++untimed;
    }
  }
  d->knownS = knownS;
  d->untimed = untimed;
  std::memcpy(d->name, h.name, sizeof(d->name));
  *fresh = d;
  block.block = nullptr;
  if (file) {
    AddUndo f;
    f.id = old.id;
    f.oldTracks = oldTracks;
    f.oldSeconds = oldSeconds;
    f.oldUntimed = oldUntimed;
    f.oldSeq = h.seq;
    f.oldBody = bytes - newHeader;
    f.newHeader = newHeader;
    f.newBytes = bytes;
    f.newSeq = h.seq;
    f.newTracks = tracks;
    *file = f;
  }
  e.what = What::Ok;
  e.rows = removedN;
  e.tracks = tracks;
  e.seconds = h.seconds;
  e.untimed = h.untimed;
  e.seq = h.seq;
  e.bytes = bytes;
  e.hidden = tracks - m;
  return e;
}

Undid undoRemove(Fs& fs, const Undo& u, const TrackCatalog& catalog, playlist::Work& w, uint32_t* bytes) {
  if (bytes) *bytes = 0;
  Paths p;
  if (u.id == 0 || !paths(u.id, &p)) return Undid::Nothing;
  const AddUndo& f = u.file;
  // The record holds together: rows removed, the count before them theirs and the file's, their lines
  // ascending, each place inside the file as the Remove left it and none before the one ahead of it.
  if (u.removed == 0 || !u.at || !u.ids || !u.lines ||
      static_cast<uint64_t>(f.newTracks) + u.removed != f.oldTracks || f.newHeader > f.newBytes) {
    return Undid::Changed;
  }
  for (uint32_t j = 0; j < u.removed; ++j) {
    if (u.lines[j] >= f.oldTracks || (j && u.lines[j] <= u.lines[j - 1]) || u.at[j] < f.newHeader ||
        u.at[j] > f.newBytes || (j && u.at[j] < u.at[j - 1])) {
      return Undid::Changed;
    }
  }
  Held held(fs, p.tmp, nullptr);
  bool cardFailed = false;
  held.old = fs.openRead(p.path, &cardFailed);
  if (!held.old) return cardFailed ? Undid::CardFailed : Undid::Missing;
  tagstore::File& x = *held.old;
  // As the Remove left it: its size, then its header's length, seq and count.
  if (x.size() != f.newBytes) return Undid::Changed;
  playlist::Header h;
  {
    tagstore::FileIn in(x);
    textlines::LineReader lines(in, w.chunk, sizeof(w.chunk), w.line, sizeof(w.line));
    char* line = nullptr;
    bool overflow = false;
    if (!lines.next(&line, &overflow) || !playlist::parseHeader(line, &h)) {
      return in.failed() ? Undid::CardFailed : Undid::Changed;
    }
    if (lines.consumed() != f.newHeader || h.seq != f.newSeq || h.tracks != f.newTracks) return Undid::Changed;
  }
  // A cut rename's <id>.del beside it, retired first (io::settleTrash()): nothing written yet.
  cardFailed = false;
  if (!io::settleTrash(fs, p, u.id, &cardFailed)) return cardFailed ? Undid::CardFailed : Undid::Failed;

  // The tmp: the header before (its name the file's, trimmed: through the path buffer, idle until the
  // rows), then the file's own lines with each removed row's path back at its place.
  if (!tagstore::prepareTmp(fs, p.names())) return Undid::CardFailed;
  held.tmp = fs.open(p.tmp, Fs::Mode::Create);
  if (!held.tmp) return Undid::Failed;
  playlistname::trimmed(h.name, w.path, sizeof(w.path));
  std::memcpy(h.name, w.path, sizeof(h.name));
  h.tracks = f.oldTracks;
  h.seconds = f.oldSeconds;
  h.untimed = f.oldUntimed < f.oldTracks ? f.oldUntimed : f.oldTracks;
  h.seq = f.oldSeq;
  FileSink out(*held.tmp, w.out, sizeof(w.out));
  if (!playlist::writeHeader(h, out)) return Undid::Failed;
  uint32_t prev = f.newHeader, prevLines = 0;
  for (uint32_t j = 0;; ++j) {
    const bool tail = j == u.removed;
    const uint32_t to = tail ? f.newBytes : u.at[j];
    const uint32_t upTo = tail ? f.newTracks : u.lines[j] - j;  // the file's lines before this place
    const Undid copied = copyLines(out, x, prev, to, upTo - prevLines, to == f.newBytes);
    if (copied != Undid::Ok) return copied;
    if (tail) break;
    const size_t len = catalog.path(u.ids[j], w.path, sizeof(w.path));
    if (len == 0 || !out.write(w.path, len) || !out.write("\n", 1)) return Undid::Failed;
    prev = to;
    prevLines = upTo;
  }
  uint32_t size = 0, twins = 0;
  if (!io::swapIn(fs, p, held, out, w, &size, &twins)) return Undid::Failed;
  if (bytes) *bytes = size;
  return Undid::Ok;
}

Undid undoChange(Fs& fs, const Undo& u, const TrackCatalog& catalog, playlist::Work& w, uint32_t* bytes) {
  using playlist::UndoKind;
  if (bytes) *bytes = 0;
  switch (u.kind) {
    case UndoKind::Add:
      return undoAdd(fs, u.file, w, bytes);
    case UndoKind::Rename:
      return undoAdd(fs, u.file, w, bytes, u.name);
    case UndoKind::Made:
      return unmake(fs, u.file, w);
    case UndoKind::Delete:
      return untrash(fs, u.id);
    case UndoKind::Remove:
      return undoRemove(fs, u, catalog, w, bytes);
    default:
      return Undid::Nothing;
  }
}

}  // namespace playlistfiles
