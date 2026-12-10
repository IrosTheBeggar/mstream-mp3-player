// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#include "PlaylistFiles.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

#include "PlaylistIo.h"
#include "PlaylistName.h"
#include "TextFold.h"
#include "TextLines.h"

namespace playlistfiles {

namespace {

using playlist::Added;
using playlist::Catalogue;
using playlist::Entry;
using playlist::Made;
using playlist::Undid;
using tagstore::Fs;
using io::FileSink;
using io::Held;
using io::nextSeq;
using io::PlaylistCheck;
using io::readHeader;

void* heapAlloc(size_t n) { return std::malloc(n); }
void heapFree(void* p) { std::free(p); }

// The leftover tmps a listing settles: a few (a cut write leaves one; the rest wait for the
// next listing).
constexpr int kMaxTmps = 4;
// The deleted playlists' files a listing purges: a few (a delete leaves one; the rest wait for
// the next listing).
constexpr int kMaxDels = 4;
// A file name as the folder's are read: past 12 bytes it is none of them, cut or not.
constexpr size_t kNameRoom = 32;

int hexDigit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}
char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

Made made(Made::What what) {
  Made m;
  m.what = what;
  return m;
}

// FNV-1a 32 of a NUL-terminated path: an add finds its new tracks by an old line's text (every hit
// confirmed against the track's path, so a collision never drops one).
uint32_t fnv32(const char* s) {
  uint32_t h = 2166136261u;
  for (; *s; ++s) {
    h ^= static_cast<uint8_t>(*s);
    h *= 16777619u;
  }
  return h;
}

// One of an add's new tracks: its path's hash and its place in the ids; sorted by both.
struct Item {
  uint32_t hash;
  uint32_t at;
};
bool itemBefore(const Item& l, const Item& r) { return l.hash != r.hash ? l.hash < r.hash : l.at < r.at; }

// A bit a place in the ids (an add's: left out, as a test tone, one with no path or one already in it).
bool bitAt(const uint8_t* set, uint32_t i) { return (set[i >> 3] >> (i & 7)) & 1u; }
void setBit(uint8_t* set, uint32_t i) { set[i >> 3] = static_cast<uint8_t>(set[i >> 3] | (1u << (i & 7))); }

}  // namespace

namespace io {

bool swapIn(Fs& fs, const Paths& p, Held& held, FileSink& out, playlist::Work& w, uint32_t* bytes, uint32_t* twins) {
  const bool flushed = out.flush() && held.tmp->sync();
  *bytes = out.bytes();
  const bool closed = fs.close(held.tmp);
  held.tmp = nullptr;
  if (!flushed || !closed) {
    fs.remove(p.tmp);
    return false;
  }
  fs.close(held.old);
  held.old = nullptr;
  if (held.block) held.release(held.block);
  held.block = nullptr;
  const tagstore::Names names = p.names();
  if (tagstore::replace(fs, names)) return true;
  PlaylistCheck check(w);
  const tagstore::Settled s = tagstore::settle(fs, names, &check);
  if (s.what == tagstore::Settle::Quarantined) *twins = s.twins ? s.twins : 1;
  return s.what == tagstore::Settle::Promoted || s.what == tagstore::Settle::Quarantined;
}

// (Its own frame: the .del's path stays off its callers'.)
__attribute__((noinline)) bool settleTrash(Fs& fs, const Paths& p, uint32_t id, bool* cardFailed) {
  *cardFailed = false;
  char del[40];
  if (!trashPath(id, del, sizeof(del))) return true;
  const Fs::Entry e = fs.entry(del);
  if (e.cardFailed) {
    *cardFailed = true;
    return false;
  }
  if (!e.there) return true;
  return tagstore::retire(fs, p.names(), del);
}

}  // namespace io

bool idOf(const char* fileName, uint32_t* id, Kind* kind) {
  *id = 0;
  *kind = Kind::Other;
  if (!fileName || std::strlen(fileName) != 12 || fileName[8] != '.') return false;
  uint32_t v = 0;
  for (int i = 0; i < 8; ++i) {
    const int d = hexDigit(fileName[i]);
    if (d < 0) return false;
    v = (v << 4) | static_cast<uint32_t>(d);
  }
  if (v == 0 || v > playlist::kIdMask) return false;
  const char e0 = lower(fileName[9]), e1 = lower(fileName[10]), e2 = lower(fileName[11]);
  Kind k;
  if (e0 == 't' && e1 == 'x' && e2 == 't') {
    k = Kind::Txt;
  } else if (e0 == 't' && e1 == 'm' && e2 == 'p') {
    k = Kind::Tmp;
  } else if (e0 == 'x' && e1 == 'l' && e2 >= '1' && e2 <= '9') {
    k = Kind::Twin;
  } else if (e0 == 'd' && e1 == 'e' && e2 == 'l') {
    k = Kind::Del;
  } else {
    return false;
  }
  *id = v;
  *kind = k;
  return true;
}

bool paths(uint32_t id, Paths* out) {
  if (!out || id == 0 || id > playlist::kIdMask) return false;
  const unsigned long v = id;
  const int s = std::snprintf(out->stem, sizeof(out->stem), "%s/%08lx", playlist::kFolder, v);
  const int p = std::snprintf(out->path, sizeof(out->path), "%s/%08lx.txt", playlist::kFolder, v);
  const int t = std::snprintf(out->tmp, sizeof(out->tmp), "%s/%08lx.tmp", playlist::kFolder, v);
  return s > 0 && static_cast<size_t>(s) < sizeof(out->stem) && p > 0 && static_cast<size_t>(p) < sizeof(out->path) &&
         t > 0 && static_cast<size_t>(t) < sizeof(out->tmp);
}

bool trashPath(uint32_t id, char* out, size_t size) {
  if (!out || size == 0 || id == 0 || id > playlist::kIdMask) return false;
  const unsigned long v = id;
  const int k = std::snprintf(out, size, "%s/%08lx.del", playlist::kFolder, v);
  return k > 0 && static_cast<size_t>(k) < size;
}

Listed list(Fs& fs, Dir& dir, playlist::Work& w, MemorySink::AllocFn alloc, MemorySink::FreeFn release,
            Catalogue** out, uint32_t keep) {
  Listed r;
  *out = nullptr;
  if (!alloc) alloc = heapAlloc;
  if (!release) release = heapFree;
  char name[kNameRoom];
  uint32_t id = 0;
  Kind kind = Kind::Other;

  // Pass 1: the playlists counted, the leftover tmps and the deleted playlists' files noted.
  const Dir::Open opened = dir.open(playlist::kFolder);
  if (opened != Dir::Open::Ok) {
    r.got = opened == Dir::Open::Missing ? Listed::Got::NoFolder : Listed::Got::CardFailed;
    return r;
  }
  uint32_t tmps[kMaxTmps], dels[kMaxDels];
  int noted = 0, trashed = 0;
  for (;;) {
    const Dir::Next got = dir.next(name, sizeof(name));
    if (got == Dir::Next::End) break;
    if (got == Dir::Next::Error) {
      dir.close();
      r.got = Listed::Got::CardFailed;
      return r;
    }
    if (!idOf(name, &id, &kind)) continue;
    if (kind == Kind::Txt) {
      ++r.files;
    } else if (kind == Kind::Tmp) {
      ++r.tmps;
      if (noted < kMaxTmps) tmps[noted++] = id;
    } else if (kind == Kind::Del) {
      ++r.trash;
      if (id != keep && trashed < kMaxDels) dels[trashed++] = id;
    }
  }
  dir.close();

  // A cut write's tmp, settled (2.12.6): alone and whole, it is the playlist; beside its
  // <id>.txt, removed (the old file stands).
  PlaylistCheck check(w);
  for (int i = 0; i < noted; ++i) {
    Paths p;
    if (!paths(tmps[i], &p)) continue;
    const tagstore::Settled s = tagstore::settle(fs, p.names(), &check);
    if (s.what == tagstore::Settle::Unread) {
      r.got = Listed::Got::CardFailed;
      return r;
    }
    if (s.what == tagstore::Settle::Promoted) {
      ++r.files;
      ++r.promoted;
    }
  }

  // A deleted playlist's file, purged once no Undo can want it: removed, or moved to a twin when
  // it shares a chain still in use (a cut rename left it on its playlist's: the playlist stands;
  // a trashed file that shared a twin's: gone, its bytes left in the twins for a disk check). One
  // whose retire fails waits for the next listing; this one goes on. (Its path in the Work's path
  // buffer, idle here.)
  for (int i = 0; i < trashed; ++i) {
    Paths p;
    if (!paths(dels[i], &p) || !trashPath(dels[i], w.path, sizeof(w.path))) continue;
    if (tagstore::retire(fs, p.names(), w.path)) ++r.purged;
  }

  // One block: the listing's header, then room for every playlist up to the cap, then a byte
  // each for the picker's order.
  const uint32_t n = r.files < playlist::kMaxPlaylists ? r.files : playlist::kMaxPlaylists;
  const size_t bytes = sizeof(Catalogue) + static_cast<size_t>(n) * (sizeof(Entry) + 1);
  void* block = alloc(bytes);
  if (!block) {
    r.got = Listed::Got::NoMemory;
    return r;
  }
  Catalogue* c = new (block) Catalogue();
  c->entries = reinterpret_cast<Entry*>(static_cast<uint8_t*>(block) + sizeof(Catalogue));
  for (uint32_t i = 0; i < n; ++i) new (&c->entries[i]) Entry();
  if (n) {
    c->recent = reinterpret_cast<uint8_t*>(c->entries + n);
    std::memset(c->recent, 0, n);
  }

  // Pass 2: each playlist's header, and the twins counted: after the settles, which may have made
  // one (a tmp on the file's chain) or collected some (those sharing no chain any more).
  if (dir.open(playlist::kFolder) != Dir::Open::Ok) {
    release(block);
    r.got = Listed::Got::CardFailed;
    return r;
  }
  uint32_t twins = 0;  // (the result's only once the folder is read whole)
  for (;;) {
    const Dir::Next got = dir.next(name, sizeof(name));
    if (got == Dir::Next::End) break;
    if (got == Dir::Next::Error) {
      dir.close();
      release(block);
      r.got = Listed::Got::CardFailed;
      return r;
    }
    if (!idOf(name, &id, &kind)) continue;
    if (kind == Kind::Twin) ++twins;  // (a cut rename's or a purge's: a disk check frees them)
    if (kind != Kind::Txt) continue;
    if (r.listed == n) {
      ++r.capped;
      continue;
    }
    Paths p;
    if (!paths(id, &p)) continue;
    playlist::Header h;
    bool failed = false, gone = false;
    if (!readHeader(fs, p.path, w, &h, &failed, &gone)) {
      if (failed) {
        ++r.unread;
      } else if (!gone) {
        ++r.bad;
      }
      continue;  // (gone since pass 1: nothing)
    }
    Entry& e = c->entries[r.listed++];
    e.id = id;
    e.seq = h.seq;
    e.seconds = h.seconds;
    e.tracks = static_cast<uint16_t>(h.tracks);  // (<= kMaxTracks)
    e.untimed = static_cast<uint16_t>(h.untimed);
    std::memcpy(e.name, h.name, sizeof(e.name));
  }
  dir.close();
  r.twins = twins;

  // A-Z by a heap sort: loops, a few frames whatever the names (std::sort's introsort
  // recursion runs up to 2 lg n frames deep on the loop task's 8 KB stack). Ties by id, so
  // the order is total and any sort gives it.
  const auto before = [](const Entry& a, const Entry& b) {
    const int k = textfold::compare(a.name, b.name);
    return k != 0 ? k < 0 : a.id < b.id;
  };
  std::make_heap(c->entries, c->entries + r.listed, before);
  std::sort_heap(c->entries, c->entries + r.listed, before);
  // The playlist picker's order, by the same sort: the last added to first, seq descending among
  // the playlists holding tracks; an empty one (never added to, or emptied by a Remove: an edit
  // keeps its seq) or one of seq 0 (a computer's) keys 0, so they come after, by place (A-Z).
  // (An add's Undo puts its old seq and count back: a playlist it empties returns to the A-Z
  // part, as does one a Remove empties.)
  for (uint32_t i = 0; i < r.listed; ++i) c->recent[i] = static_cast<uint8_t>(i);
  const auto later = [c](uint8_t a, uint8_t b) {
    const playlist::Entry& ea = c->entries[a];
    const playlist::Entry& eb = c->entries[b];
    const uint32_t sa = ea.tracks ? ea.seq : 0, sb = eb.tracks ? eb.seq : 0;
    return sa != sb ? sa > sb : a < b;
  };
  std::make_heap(c->recent, c->recent + r.listed, later);
  std::sort_heap(c->recent, c->recent + r.listed, later);
  for (uint32_t i = 0; i < r.listed; ++i) {
    if (c->entries[i].seq > c->maxSeq) c->maxSeq = c->entries[i].seq;
  }
  c->count = r.listed;
  c->files = r.files;
  c->bad = r.bad;
  c->unread = r.unread;
  c->bytes = static_cast<uint32_t>(bytes);
  *out = c;
  r.got = Listed::Got::Ok;
  return r;
}

bool count(Dir& dir, uint32_t* n) {
  *n = 0;
  const Dir::Open opened = dir.open(playlist::kFolder);
  if (opened == Dir::Open::Missing) return true;
  if (opened == Dir::Open::Error) return false;
  char name[kNameRoom];
  uint32_t id = 0, files = 0;
  Kind kind = Kind::Other;
  for (;;) {
    const Dir::Next got = dir.next(name, sizeof(name));
    if (got == Dir::Next::End) break;
    if (got == Dir::Next::Error) {
      dir.close();
      return false;
    }
    if (idOf(name, &id, &kind) && kind == Kind::Txt) ++files;
  }
  dir.close();
  *n = files;
  return true;
}

playlist::Read load(Fs& fs, uint32_t id, const TrackCatalog& catalog, playlist::SecondsFn seconds, void* ctx,
                    uint64_t stamp, playlist::Work& w, MemorySink::AllocFn alloc, MemorySink::FreeFn release,
                    playlist::Doc** out) {
  playlist::Read r;
  *out = nullptr;
  Paths p;
  if (!paths(id, &p)) {
    r.got = playlist::Opened::Missing;
    return r;
  }
  bool cardFailed = false;
  tagstore::File* f = fs.openRead(p.path, &cardFailed);
  if (!f) {
    r.got = cardFailed ? playlist::Opened::CardFailed : playlist::Opened::Missing;
    return r;
  }
  tagstore::FileIn in(*f);
  r = playlist::readDoc(in, catalog, seconds, ctx, w, alloc, release, out);
  fs.close(f);
  if (*out) {
    (*out)->id = id;
    (*out)->stamp = stamp;
  }
  return r;
}

Made create(Fs& fs, Dir& dir, const Catalogue* listed, const char* name, const uint32_t* ids, uint32_t n,
            const TrackCatalog& catalog, playlist::SecondsFn seconds, void* sctx, RandomFn random, void* rctx,
            playlist::Work& w) {
  if (!playlistname::valid(name)) return made(Made::What::Bad);
  // "Name in use": the listed playlist's id noted (the store's line).
  const uint32_t other = takenBy(listed, name, 0);
  if (other) {
    Made m = made(Made::What::Taken);
    m.id = other;
    return m;
  }
  if (listed && listed->files >= playlist::kMaxPlaylists) return made(Made::What::Full);
  if (!dir.make(playlist::kFolder)) return made(Made::What::CardFailed);

  // Its id: random, never 0, a listed one's or one a file has: its <id>.txt (a header the
  // listing couldn't read, one past its cap), its <id>.tmp (one a listing kept: no verdict,
  // a refused rename, past the 4 it settles), which may be a playlist's only copy and which
  // prepareTmp() below would remove, or its <id>.del (a deleted playlist's file, kept for its
  // Undo or not yet purged: its id isn't free). (The .del's path in the Work's path buffer,
  // idle until the tracks below.)
  Paths p;
  uint32_t id = 0;
  for (int draw = 0; draw < 16 && id == 0; ++draw) {
    const uint32_t v = (random ? random(rctx) : 0) & playlist::kIdMask;
    if (v == 0 || (listed && listed->find(v)) || !paths(v, &p) || !trashPath(v, w.path, sizeof(w.path))) continue;
    const Fs::Entry e = fs.entry(p.path);
    if (e.cardFailed) return made(Made::What::CardFailed);
    if (e.there) continue;
    const Fs::Entry t = fs.entry(p.tmp);
    if (t.cardFailed) return made(Made::What::CardFailed);
    if (t.there) continue;
    const Fs::Entry d = fs.entry(w.path);
    if (d.cardFailed) return made(Made::What::CardFailed);
    if (!d.there) id = v;
  }
  if (id == 0) return made(Made::What::Failed);

  // What it holds: a test tone left out, so too an id with no path; an unlisted one by its path.
  Made m;
  m.seq = nextSeq(listed ? listed->maxSeq : 0);
  for (uint32_t i = 0; i < n; ++i) {
    const uint32_t t = ids[i];
    if (TrackCatalog::isBuiltin(t)) {
      ++m.tones;
    } else if (catalog.path(t, w.path, sizeof(w.path)) == 0) {
      ++m.unknown;
    } else {
      ++m.tracks;
      const uint32_t s = seconds ? seconds(sctx, t) : 0;
      if (s) {
        m.seconds += s;
      } else {
        ++m.untimed;
      }
    }
  }
  if (m.tracks > playlist::kMaxTracks) return made(Made::What::Failed);  // (never: a stash holds 5,000 at most)
  playlist::Header h;
  h.tracks = m.tracks;
  h.seconds = m.seconds;
  h.untimed = m.untimed;
  h.seq = m.seq;
  std::memcpy(h.name, name, std::strlen(name) + 1);  // (valid(): under kNameBytes)

  // The tmp, written whole and synced, then renamed: a cut leaves no playlist, or the tmp a
  // listing settles (whole: promoted).
  const tagstore::Names names = p.names();
  if (!tagstore::prepareTmp(fs, names)) return made(Made::What::CardFailed);
  tagstore::File* f = fs.open(p.tmp, Fs::Mode::Create);
  if (!f) return made(Made::What::Failed);
  FileSink out(*f, w.out, sizeof(w.out));
  bool ok = playlist::writeHeader(h, out);
  const uint32_t newHeader = out.bytes();
  uint32_t written = 0;
  for (uint32_t i = 0; ok && i < n; ++i) {
    const uint32_t t = ids[i];
    if (TrackCatalog::isBuiltin(t)) continue;
    const size_t len = catalog.path(t, w.path, sizeof(w.path));
    if (len == 0) continue;
    ok = out.write(w.path, len) && out.write("\n", 1);
    ++written;
  }
  if (!ok || written != m.tracks) {
    fs.close(f);
    fs.remove(p.tmp);
    return made(Made::What::Failed);
  }
  const bool flushed = out.flush() && f->sync();
  const uint32_t bytes = out.bytes();
  // (FatFs's close reports a sync that failed: no size check needed.)
  const bool closed = fs.close(f);
  if (!flushed || !closed) {
    fs.remove(p.tmp);
    return made(Made::What::Failed);
  }
  if (!tagstore::replace(fs, names)) return made(Made::What::Failed);  // (the tmp stays: the next listing settles it)
  m.what = Made::What::Ok;
  m.id = id;
  m.bytes = bytes;
  m.header = newHeader;
  return m;
}

uint32_t takenBy(const Catalogue* listed, const char* name, uint32_t except) {
  if (!listed || !listed->entries || !name) return 0;
  char want[playlist::kNameBytes];
  if (playlistname::trimmed(name, want, sizeof(want)) == 0) return 0;
  char have[playlist::kNameBytes];
  for (uint32_t i = 0; i < listed->count; ++i) {
    const Entry& e = listed->entries[i];
    if (e.id == except) continue;
    playlistname::trimmed(e.name, have, sizeof(have));
    if (playlistname::sameName(have, want)) return e.id;
  }
  return 0;
}

Added add(Fs& fs, const Catalogue* listed, uint32_t id, const uint32_t* ids, uint32_t n, uint32_t offered,
          const TrackCatalog& catalog, playlist::SecondsFn seconds, void* sctx, playlist::Work& w,
          MemorySink::AllocFn alloc, MemorySink::FreeFn release, AddUndo* undo) {
  Added a;
  a.id = id;
  a.offered = offered < n ? n : offered;
  if (!alloc) alloc = heapAlloc;
  if (!release) release = heapFree;
  Paths p;
  if (!paths(id, &p)) {
    a.what = Added::What::Missing;
    return a;
  }
  if (n == 0 || !ids) {
    a.what = Added::What::Nothing;
    return a;
  }

  // The new tracks' table, before any card call: one block sized for them all, an Item for each
  // id with a path (sorted by its hash), then a bit for each id: left out (a test tone, no path,
  // or found among the old lines).
  Held held(fs, p.tmp, release);
  const size_t setBytes = (static_cast<size_t>(n) + 7) / 8;
  held.block = alloc(static_cast<size_t>(n) * sizeof(Item) + setBytes);
  if (!held.block) {
    a.what = Added::What::NoMemory;
    return a;
  }
  Item* items = static_cast<Item*>(held.block);
  uint8_t* skip = reinterpret_cast<uint8_t*>(items + n);
  std::memset(skip, 0, setBytes);
  uint32_t k = 0;
  for (uint32_t i = 0; i < n; ++i) {
    const uint32_t t = ids[i];
    if (TrackCatalog::isBuiltin(t)) {
      ++a.tones;
      setBit(skip, i);
    } else if (catalog.path(t, w.path, sizeof(w.path)) == 0) {
      ++a.unknown;
      setBit(skip, i);
    } else {
      items[k++] = Item{fnv32(w.path), i};
    }
  }
  if (k == 0) {
    a.what = Added::What::Nothing;
    return a;
  }
  std::make_heap(items, items + k, itemBefore);  // (loops, as list()'s sort)
  std::sort_heap(items, items + k, itemBefore);

  // The old file, open until the swap: read twice (its lines looked up, then copied), never written.
  // (Opened before any prepareTmp(): with the txt missing and a whole tmp its only copy,
  // prepareTmp() would remove it.)
  bool cardFailed = false;
  held.old = fs.openRead(p.path, &cardFailed);
  if (!held.old) {
    a.what = cardFailed ? Added::What::CardFailed : Added::What::Missing;
    return a;
  }
  tagstore::File& x = *held.old;

  // Pass A, read only, 4 KB at a time through the gather buffer (idle until pass B): the header,
  // then each line looked up among the new tracks. A file the page couldn't read is never
  // rewritten.
  playlist::Header h;
  uint32_t hdr = 0;
  {
    tagstore::FileIn in(x);
    textlines::LineReader lines(in, reinterpret_cast<char*>(w.out), sizeof(w.out), w.line, sizeof(w.line));
    char* line = nullptr;
    bool overflow = false;
    // (A header line past the line buffer: its first 257 bytes, its name cut there, as the listing's.)
    if (!lines.next(&line, &overflow) || !playlist::parseHeader(line, &h)) {
      a.what = in.failed() ? Added::What::CardFailed : Added::What::Bad;
      return a;
    }
    hdr = static_cast<uint32_t>(lines.consumed());
    playlistname::trimmed(h.name, a.name, sizeof(a.name));
    if (!playlistname::valid(a.name)) {
      a.what = Added::What::Bad;
      return a;
    }
    uint32_t read = 0;
    while (lines.next(&line, &overflow)) {
      if (read == h.tracks) {  // a line past the count
        a.what = Added::What::NotWhole;
        return a;
      }
      ++read;
      if (overflow || !line[0]) continue;  // (no track's path)
      // Every new track of the line's hash not yet found, its path against the line's bytes: two
      // of one track both found.
      const uint32_t hash = fnv32(line);
      for (const Item* it = std::lower_bound(items, items + k, Item{hash, 0}, itemBefore);
           it != items + k && it->hash == hash; ++it) {
        if (bitAt(skip, it->at)) continue;
        if (catalog.path(ids[it->at], w.path, sizeof(w.path)) && std::strcmp(line, w.path) == 0) {
          setBit(skip, it->at);
          ++a.already;
        }
      }
    }
    // A read the card failed, or records damaged, may look like fewer lines: said first.
    if (in.failed() || x.damaged() || read != h.tracks) {
      a.what = in.failed()    ? Added::What::CardFailed
               : x.damaged() ? Added::What::Bad
                             : Added::What::NotWhole;
      return a;
    }
  }

  // What goes in: the new tracks not found, as many as fit under kMaxTracks; none, nothing
  // written (no seq moved).
  const uint32_t toAdd = k - a.already;
  const uint32_t room = playlist::kMaxTracks - h.tracks;  // (parseHeader(): tracks <= kMaxTracks)
  a.added = toAdd < room ? toAdd : room;
  a.capped = (toAdd - a.added) + (a.offered - n);
  if (a.added == 0) {
    a.what = toAdd ? Added::What::Full : Added::What::Already;
    a.tracks = h.tracks;
    a.seconds = h.seconds;
    a.untimed = h.untimed;
    a.seq = h.seq;
    a.bytes = x.size();
    return a;
  }
  uint64_t knownS = 0;
  uint32_t addUntimed = 0;
  for (uint32_t i = 0, left = a.added; i < n && left; ++i) {
    if (bitAt(skip, i)) continue;
    --left;
    const uint32_t s = seconds ? seconds(sctx, ids[i]) : 0;
    if (s) {
      knownS += s;
    } else {
      ++addUntimed;
    }
  }

  // The new header, in the same Header: the old lines' time carried (not looked up again), the
  // seq past every listed one and the file's own, the name trimmed.
  const uint32_t oldTracks = h.tracks, oldSeconds = h.seconds, oldUntimed = h.untimed, oldSeq = h.seq;
  h.tracks = oldTracks + a.added;
  const uint64_t sum = oldSeconds + knownS;
  h.seconds = sum > 0xFFFFFFFFull ? 0xFFFFFFFFu : static_cast<uint32_t>(sum);
  h.untimed = oldUntimed + addUntimed;
  h.seq = nextSeq(listed && listed->maxSeq > oldSeq ? listed->maxSeq : oldSeq);
  std::memcpy(h.name, a.name, sizeof(h.name));

  // A cut rename's <id>.del beside it, retired first (io::settleTrash()): nothing written yet.
  cardFailed = false;
  if (!io::settleTrash(fs, p, id, &cardFailed)) {
    a.what = cardFailed ? Added::What::CardFailed : Added::What::Failed;
    return a;
  }

  // Pass B: the tmp, its header new, the old body byte for byte (its last line's "\n" ensured: a
  // listing calls a tmp without it torn), then the new tracks' paths in the ids' order.
  a.touched = true;
  if (!tagstore::prepareTmp(fs, p.names())) {
    a.what = Added::What::CardFailed;
    return a;
  }
  held.tmp = fs.open(p.tmp, Fs::Mode::Create);
  if (!held.tmp) {
    a.what = Added::What::Failed;
    return a;
  }
  FileSink out(*held.tmp, w.out, sizeof(w.out));
  if (!playlist::writeHeader(h, out)) {
    a.what = Added::What::Failed;
    return a;
  }
  const uint32_t newHeader = out.bytes();
  const uint32_t body = x.size() - hdr;
  uint32_t newlines = 0;
  uint8_t last = '\n';
  const FileSink::Copied copied = out.copy(x, hdr, body, &newlines, &last);
  if (copied != FileSink::Copied::Ok) {
    a.what = copied == FileSink::Copied::ReadFailed ? Added::What::CardFailed
             : copied == FileSink::Copied::Damaged  ? Added::What::Bad
                                                    : Added::What::Failed;
    return a;
  }
  const bool ensured = body > 0 && last != '\n';
  // (Lines that aren't the count now: a computer writing to it during the call.)
  if ((ensured && !out.write("\n", 1)) || newlines + (ensured ? 1u : 0u) != oldTracks) {
    a.what = Added::What::Failed;
    return a;
  }
  uint32_t written = 0;
  bool ok = true;
  for (uint32_t i = 0; ok && i < n && written < a.added; ++i) {
    if (bitAt(skip, i)) continue;
    const size_t len = catalog.path(ids[i], w.path, sizeof(w.path));
    ok = len > 0 && out.write(w.path, len) && out.write("\n", 1);
    ++written;
  }
  if (!ok || written != a.added) {
    a.what = Added::What::Failed;
    return a;
  }

  // Whole: swapped in.
  uint32_t bytes = 0;
  if (!swapIn(fs, p, held, out, w, &bytes, &a.twins)) {
    a.what = Added::What::Failed;
    return a;
  }
  a.what = Added::What::Ok;
  a.tracks = h.tracks;
  a.seconds = h.seconds;
  a.untimed = h.untimed;
  a.seq = h.seq;
  a.bytes = bytes;
  if (undo) {
    AddUndo u;
    u.id = id;
    u.oldTracks = oldTracks;
    u.oldSeconds = oldSeconds;
    u.oldUntimed = oldUntimed;
    u.oldSeq = oldSeq;
    u.oldBody = body + (ensured ? 1u : 0u);
    u.newHeader = newHeader;
    u.newBytes = bytes;
    u.newSeq = h.seq;
    u.newTracks = h.tracks;
    *undo = u;
  }
  return a;
}

Undid undoAdd(Fs& fs, const AddUndo& u, playlist::Work& w, uint32_t* bytes, const char* name) {
  if (bytes) *bytes = 0;
  Paths p;
  if (u.id == 0 || !paths(u.id, &p)) return Undid::Nothing;
  if (name && !playlistname::valid(name)) return Undid::Failed;
  Held held(fs, p.tmp, nullptr);
  bool cardFailed = false;
  held.old = fs.openRead(p.path, &cardFailed);
  if (!held.old) return cardFailed ? Undid::CardFailed : Undid::Missing;
  tagstore::File& x = *held.old;
  // As the add (or a rename) left it: its size, then its header's length, seq and count. A later
  // add moves the seq, or the size once the seq is at its top; a remove lowers the size and the
  // count, which this catches. A move, or a rename to a name of the same length, keeps the seq,
  // the size, the header's length and the count, so this check can't catch them (PlaylistRewrite's
  // test). The guard is the store's UndoSlot, which drops the record at every write
  // (PlaylistUndo.h).
  if (x.size() != u.newBytes || static_cast<uint64_t>(u.newHeader) + u.oldBody > u.newBytes) return Undid::Changed;
  playlist::Header h;
  {
    tagstore::FileIn in(x);
    textlines::LineReader lines(in, w.chunk, sizeof(w.chunk), w.line, sizeof(w.line));
    char* line = nullptr;
    bool overflow = false;
    if (!lines.next(&line, &overflow) || !playlist::parseHeader(line, &h)) {
      return in.failed() ? Undid::CardFailed : Undid::Changed;
    }
    if (lines.consumed() != u.newHeader || h.seq != u.newSeq || h.tracks != u.newTracks) return Undid::Changed;
  }
  // A cut rename's <id>.del beside it, retired first (io::settleTrash()): nothing written yet.
  cardFailed = false;
  if (!io::settleTrash(fs, p, u.id, &cardFailed)) return cardFailed ? Undid::CardFailed : Undid::Failed;

  // The tmp: the old header (its name the file's, or `name`), then exactly the old body's bytes,
  // swapped in as the add's was.
  if (!tagstore::prepareTmp(fs, p.names())) return Undid::CardFailed;
  held.tmp = fs.open(p.tmp, Fs::Mode::Create);
  if (!held.tmp) return Undid::Failed;
  h.tracks = u.oldTracks;
  h.seconds = u.oldSeconds;
  h.untimed = u.oldUntimed;
  h.seq = u.oldSeq;
  if (name) std::memcpy(h.name, name, std::strlen(name) + 1);  // (valid(): under kNameBytes)
  FileSink out(*held.tmp, w.out, sizeof(w.out));
  if (!playlist::writeHeader(h, out)) return Undid::Failed;
  uint32_t newlines = 0;
  uint8_t last = '\n';
  const FileSink::Copied copied = out.copy(x, u.newHeader, u.oldBody, &newlines, &last);
  if (copied == FileSink::Copied::ReadFailed) return Undid::CardFailed;
  if (copied != FileSink::Copied::Ok) return Undid::Failed;
  if (newlines != u.oldTracks || (u.oldBody && last != '\n')) return Undid::Changed;
  uint32_t size = 0, twins = 0;
  if (!swapIn(fs, p, held, out, w, &size, &twins)) return Undid::Failed;
  if (bytes) *bytes = size;
  return Undid::Ok;
}

playlist::Edited trash(Fs& fs, uint32_t id) {
  using What = playlist::Edited::What;
  playlist::Edited e;
  e.id = id;
  Paths p;
  if (!paths(id, &p)) {
    e.what = What::Missing;
    return e;
  }
  char del[40];
  if (!trashPath(id, del, sizeof(del))) {
    e.what = What::Failed;
    return e;
  }
  const Fs::Entry x = fs.entry(p.path);
  if (x.cardFailed || !x.there) {
    e.what = x.cardFailed ? What::CardFailed : What::Missing;
    return e;
  }
  // A leftover tmp first: left alone beside the trashed file, a whole one would be promoted by the
  // next listing (the playlist back); then a stale .del (the rename refuses a name that is there).
  e.touched = true;
  const tagstore::Names names = p.names();
  if (!tagstore::prepareTmp(fs, names)) {
    e.what = What::CardFailed;
    return e;
  }
  const Fs::Entry stale = fs.entry(del);
  if (stale.cardFailed) {
    e.what = What::CardFailed;
    return e;
  }
  if (stale.there && !tagstore::retire(fs, names, del)) {
    e.what = What::Failed;
    return e;
  }
  e.what = What::Ok;
  if (fs.rename(p.path, del)) return e;
  // The rename refused: where did it stop? Both names (cut between its two directory writes, one
  // chain): the .del retired at once (to a twin: the playlist stands, and no later replace() frees
  // the chain it names). Only the .del: done after all (the Undo renames it back).
  const Fs::Entry txt = fs.entry(p.path);
  const Fs::Entry now = fs.entry(del);
  if (txt.cardFailed || now.cardFailed) {
    e.what = What::CardFailed;
  } else if (txt.there && now.there) {
    tagstore::retire(fs, names, del);
    e.what = What::Failed;
  } else if (!now.there) {
    e.what = What::Failed;
  }
  return e;
}

Undid untrash(Fs& fs, uint32_t id) {
  Paths p;
  char del[40];
  if (!paths(id, &p) || !trashPath(id, del, sizeof(del))) return Undid::Nothing;
  const Fs::Entry x = fs.entry(p.path);
  if (x.cardFailed) return Undid::CardFailed;
  if (x.there) return Undid::Changed;
  const Fs::Entry d = fs.entry(del);
  if (d.cardFailed) return Undid::CardFailed;
  if (!d.there) return Undid::Missing;
  if (fs.rename(del, p.path)) return Undid::Ok;
  // The rename refused: both names (cut half way, one chain): the playlist is back, its old name
  // retired (to a twin). Only <id>.txt: done after all.
  const Fs::Entry txt = fs.entry(p.path);
  const Fs::Entry now = fs.entry(del);
  if (txt.cardFailed || now.cardFailed) return Undid::CardFailed;
  if (txt.there && now.there) return tagstore::retire(fs, p.names(), del) ? Undid::Ok : Undid::Failed;
  return txt.there ? Undid::Ok : Undid::Failed;
}

namespace {

// unmake()'s check that the file is as it was made (its size, then its header's length, seq and
// count): Ok, or the answer. Its own frame, its header and reader gone before trash() runs.
__attribute__((noinline)) Undid asMade(Fs& fs, const AddUndo& made, playlist::Work& w) {
  Paths p;
  if (made.id == 0 || !paths(made.id, &p)) return Undid::Nothing;
  bool cardFailed = false;
  tagstore::File* f = fs.openRead(p.path, &cardFailed);
  if (!f) return cardFailed ? Undid::CardFailed : Undid::Missing;
  Undid u = Undid::Ok;
  if (f->size() != made.newBytes) {
    u = Undid::Changed;
  } else {
    tagstore::FileIn in(*f);
    textlines::LineReader lines(in, w.chunk, sizeof(w.chunk), w.line, sizeof(w.line));
    char* line = nullptr;
    bool overflow = false;
    playlist::Header h;
    if (!lines.next(&line, &overflow) || !playlist::parseHeader(line, &h)) {
      u = in.failed() ? Undid::CardFailed : Undid::Changed;
    } else if (lines.consumed() != made.newHeader || h.seq != made.newSeq || h.tracks != made.newTracks) {
      u = Undid::Changed;
    }
  }
  fs.close(f);
  return u;
}

}  // namespace

Undid unmake(Fs& fs, const AddUndo& made, playlist::Work& w) {
  const Undid u = asMade(fs, made, w);
  if (u != Undid::Ok) return u;
  switch (trash(fs, made.id).what) {
    case playlist::Edited::What::Ok:
      return Undid::Ok;
    case playlist::Edited::What::Missing:
      return Undid::Missing;
    case playlist::Edited::What::CardFailed:
      return Undid::CardFailed;
    default:
      return Undid::Failed;
  }
}

}  // namespace playlistfiles
