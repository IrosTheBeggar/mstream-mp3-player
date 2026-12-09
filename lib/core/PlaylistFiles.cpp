// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#include "PlaylistFiles.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

#include "PlaylistName.h"
#include "TextFold.h"
#include "TextLines.h"

namespace playlistfiles {

namespace {

using playlist::Catalogue;
using playlist::Entry;
using playlist::Made;
using tagstore::Fs;

void* heapAlloc(size_t n) { return std::malloc(n); }
void heapFree(void* p) { std::free(p); }

// The leftover tmps a listing settles: a few (a cut create leaves one; the rest wait for the
// next listing).
constexpr int kMaxTmps = 4;
// A file name as the folder's are read: past 12 bytes it is none of them, cut or not.
constexpr size_t kNameRoom = 32;

int hexDigit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}
char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

// settle()'s check of a cut create's tmp: whole when its header and exactly its lines are
// there (playlist::check()). A read the card failed, or records that are damaged, is no
// verdict: the tmp may be the playlist's only copy.
class PlaylistCheck final : public tagstore::TmpCheck {
public:
  explicit PlaylistCheck(playlist::Work& w) : w_(w) {}
  Verdict check(Fs& fs, const char* tmp) override {
    bool cardFailed = false;
    tagstore::File* f = fs.openRead(tmp, &cardFailed);
    if (!f) return cardFailed ? Verdict::Unknown : Verdict::Torn;
    tagstore::FileIn in(*f);
    const playlist::Check c = playlist::check(in, w_);
    const bool damaged = f->damaged();
    fs.close(f);
    if (c == playlist::Check::Whole) return Verdict::Whole;
    return c == playlist::Check::Failed || damaged ? Verdict::Unknown : Verdict::Torn;
  }

private:
  playlist::Work& w_;
};

// A new file's bytes, gathered in the caller's buffer and written a full buffer at a time at
// its offset: with a 4 KB buffer each write starts on a 4 KB boundary of the file and ends on
// the next (tagstore::writePiece()'s rule), one 8-sector card write.
class FileSink final : public ByteSink {
public:
  FileSink(tagstore::File& f, uint8_t* buf, size_t cap) : f_(f), buf_(buf), cap_(cap) {}
  bool write(const void* data, size_t n) override {
    if (failed_) return false;
    const auto* p = static_cast<const uint8_t*>(data);
    while (n) {
      const size_t k = n < cap_ - used_ ? n : cap_ - used_;
      std::memcpy(buf_ + used_, p, k);
      used_ += k;
      p += k;
      n -= k;
      if (used_ == cap_ && !flush()) return false;
    }
    return true;
  }
  // What is gathered, written.
  bool flush() {
    if (failed_) return false;
    if (used_ == 0) return true;
    if (!f_.write(at_, buf_, static_cast<uint32_t>(used_))) {
      failed_ = true;
      return false;
    }
    at_ += static_cast<uint32_t>(used_);
    used_ = 0;
    return true;
  }
  uint32_t bytes() const { return at_ + static_cast<uint32_t>(used_); }

private:
  tagstore::File& f_;
  uint8_t* buf_;
  size_t cap_;
  size_t used_ = 0;
  uint32_t at_ = 0;
  bool failed_ = false;
};

// A header read off a file's first line. False: none (`failed`: the card failed the read).
bool readHeader(Fs& fs, const char* path, playlist::Work& w, playlist::Header* h, bool* failed, bool* gone) {
  *failed = *gone = false;
  bool cardFailed = false;
  tagstore::File* f = fs.openRead(path, &cardFailed);
  if (!f) {
    *failed = cardFailed;
    *gone = !cardFailed;
    return false;
  }
  tagstore::FileIn in(*f);
  textlines::LineReader lines(in, w.chunk, sizeof(w.chunk), w.line, sizeof(w.line));
  char* line = nullptr;
  bool overflow = false;
  // (A line past the buffer: its first 257 bytes, the name cut there as playlist::readDoc()'s.)
  const bool got = lines.next(&line, &overflow) && playlist::parseHeader(line, h);
  *failed = !got && in.failed();
  fs.close(f);
  return got;
}

Made made(Made::What what) {
  Made m;
  m.what = what;
  return m;
}

}  // namespace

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

Listed list(Fs& fs, Dir& dir, playlist::Work& w, MemorySink::AllocFn alloc, MemorySink::FreeFn release,
            Catalogue** out) {
  Listed r;
  *out = nullptr;
  if (!alloc) alloc = heapAlloc;
  if (!release) release = heapFree;
  char name[kNameRoom];
  uint32_t id = 0;
  Kind kind = Kind::Other;

  // Pass 1: the playlists counted, the leftover tmps noted.
  const Dir::Open opened = dir.open(playlist::kFolder);
  if (opened != Dir::Open::Ok) {
    r.got = opened == Dir::Open::Missing ? Listed::Got::NoFolder : Listed::Got::CardFailed;
    return r;
  }
  uint32_t tmps[kMaxTmps];
  int noted = 0;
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
    }
  }
  dir.close();

  // A cut create's tmp, settled (2.12.6): whole, it is the playlist.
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

  // One block: the listing's header, then room for every playlist up to the cap.
  const uint32_t n = r.files < playlist::kMaxPlaylists ? r.files : playlist::kMaxPlaylists;
  const size_t bytes = sizeof(Catalogue) + static_cast<size_t>(n) * sizeof(Entry);
  void* block = alloc(bytes);
  if (!block) {
    r.got = Listed::Got::NoMemory;
    return r;
  }
  Catalogue* c = new (block) Catalogue();
  c->entries = reinterpret_cast<Entry*>(static_cast<uint8_t*>(block) + sizeof(Catalogue));
  for (uint32_t i = 0; i < n; ++i) new (&c->entries[i]) Entry();

  // Pass 2: each playlist's header.
  if (dir.open(playlist::kFolder) != Dir::Open::Ok) {
    release(block);
    r.got = Listed::Got::CardFailed;
    return r;
  }
  for (;;) {
    const Dir::Next got = dir.next(name, sizeof(name));
    if (got == Dir::Next::End) break;
    if (got == Dir::Next::Error) {
      dir.close();
      release(block);
      r.got = Listed::Got::CardFailed;
      return r;
    }
    if (!idOf(name, &id, &kind) || kind != Kind::Txt) continue;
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

  // A-Z by a heap sort: loops, a few frames whatever the names (std::sort's introsort
  // recursion runs up to 2 lg n frames deep on the loop task's 8 KB stack). Ties by id, so
  // the order is total and any sort gives it.
  const auto before = [](const Entry& a, const Entry& b) {
    const int k = textfold::compare(a.name, b.name);
    return k != 0 ? k < 0 : a.id < b.id;
  };
  std::make_heap(c->entries, c->entries + r.listed, before);
  std::sort_heap(c->entries, c->entries + r.listed, before);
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
  for (uint32_t i = 0; listed && listed->entries && i < listed->count; ++i) {
    if (playlistname::sameName(listed->entries[i].name, name)) {
      Made m = made(Made::What::Taken);
      m.id = listed->entries[i].id;
      return m;
    }
  }
  if (listed && listed->files >= playlist::kMaxPlaylists) return made(Made::What::Full);
  if (!dir.make(playlist::kFolder)) return made(Made::What::CardFailed);

  // Its id: random, never 0, a listed one's or one a file has: its <id>.txt (a header the
  // listing couldn't read, one past its cap) or its <id>.tmp (one a listing kept: no verdict,
  // a refused rename, past the 4 it settles), which may be a playlist's only copy and which
  // prepareTmp() below would remove.
  Paths p;
  uint32_t id = 0;
  for (int draw = 0; draw < 16 && id == 0; ++draw) {
    const uint32_t v = (random ? random(rctx) : 0) & playlist::kIdMask;
    if (v == 0 || (listed && listed->find(v)) || !paths(v, &p)) continue;
    const Fs::Entry e = fs.entry(p.path);
    if (e.cardFailed) return made(Made::What::CardFailed);
    if (e.there) continue;
    const Fs::Entry t = fs.entry(p.tmp);
    if (t.cardFailed) return made(Made::What::CardFailed);
    if (!t.there) id = v;
  }
  if (id == 0) return made(Made::What::Failed);

  // What it holds: a test tone left out, so too an id with no path; an unlisted one by its path.
  Made m;
  m.seq = (listed ? listed->maxSeq : 0) + 1;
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
  if (m.tracks > playlist::kMaxTracks) return made(Made::What::Failed);  // (never: a stash is the queue's)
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
  return m;
}

}  // namespace playlistfiles
