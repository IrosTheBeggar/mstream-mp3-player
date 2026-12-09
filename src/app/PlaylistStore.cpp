// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#include "app/PlaylistStore.h"

#include <Arduino.h>
#include <esp_random.h>

#include <cstdio>
#include <cstring>
#include <new>

#include "TextLines.h"
#include "app/Library.h"
#include "app/Psram.h"
#include "storage/CardFat.h"
#include "storage/SectorDisk.h"
#include "ff.h"

namespace {

using playlist::Catalogue;
using playlist::Made;
using playlist::Opened;
using Got = playlistfiles::Listed::Got;

// A track's length for a playlist's header and its page: the one learned as it played
// (the DurationBook's), else the catalog's hint (QueueView's upNextTime() rule).
struct Lengths {
  const queueview::DurationBook& book;
  const TrackCatalog& catalog;
};
uint32_t secondsOf(void* ctx, uint32_t id) {
  const Lengths& l = *static_cast<const Lengths*>(ctx);
  const uint32_t s = l.book.seconds(id);
  return s ? s : (l.catalog.durationHintMs(id) + 500) / 1000;
}
// A new playlist's id draws: the hardware RNG.
uint32_t randomOf(void*) { return esp_random(); }

uint32_t msSince(uint32_t t0) { return (micros() - t0 + 500) / 1000; }
const char* plural(uint32_t n) { return n == 1 ? "" : "s"; }

// No card answers: FatFs's last mount found none, and none has since. Not asked then (each
// FatFs call would try the card's init again, ~0.6 s on the loop), as the card failed.
// sectordisk::cardOut() alone is true too while another card answers: the one state of it
// cardHeld leaves off is a remount whose identity couldn't be read while the boot holds the
// card jobs (main.cpp's stepCardGuard(): every write refused until the next restart, none made
// for it; no remount clears it). That card answers reads, so it is asked, as PlayHistory's flush
// tells the two apart (a Save fails at its write; pulled as well, each question tries the init).
bool noCardAnswers() { return sectordisk::cardOut() && !sectordisk::guard().foreign; }

// The log lines, each in a frame of its own (noinline): their buffers are never on the
// loop task's stack under a card call (a create's chain runs down to FatFs::rename's 600 B
// of paths and f_rename).

__attribute__((noinline)) void logListed(const Catalogue& c, const playlistfiles::Listed& got, uint32_t ms,
                                         const char* why) {
  char a[16], b[16];
  if (got.got == Got::NoFolder) {
    Serial.printf("[playlist] no playlists yet (no %s): %s B held (%s)\n", playlist::kFolder,
                  queueview::grouped(c.bytes, a, sizeof(a)), why);
    return;
  }
  // "(14 files: 1 not a playlist's, 1 unread)": what of the folder isn't listed.
  char files[128] = "";
  if (got.files != c.count) {
    int n = snprintf(files, sizeof(files), " (%lu files", static_cast<unsigned long>(got.files));
    const char* sep = ": ";
    const auto part = [&](uint32_t k, const char* what) {
      if (!k || n < 0 || static_cast<size_t>(n) >= sizeof(files)) return;
      n += snprintf(files + n, sizeof(files) - n, "%s%lu %s", sep, static_cast<unsigned long>(k), what);
      sep = ", ";
    };
    part(got.bad, "not a playlist's");
    part(got.unread, "unread");
    part(got.capped, "past the cap of 200");
    const uint32_t accounted = c.count + got.bad + got.unread + got.capped;
    part(got.files > accounted ? got.files - accounted : 0, "gone while listed");
    if (n >= 0 && static_cast<size_t>(n) < sizeof(files)) snprintf(files + n, sizeof(files) - n, ")");
  }
  Serial.printf("[playlist] listed %s playlist%s%s in %lu ms, %s B held (%s)\n",
                queueview::grouped(c.count, a, sizeof(a)), plural(c.count), files, static_cast<unsigned long>(ms),
                queueview::grouped(c.bytes, b, sizeof(b)), why);
}

__attribute__((noinline)) void logTmps(const playlistfiles::Listed& got) {
  Serial.printf("[playlist] cut creates' leftover tmps: %lu (up to 4 settled a listing), %lu promoted (whole); the "
                "others removed (torn) or kept (no verdict)\n",
                static_cast<unsigned long>(got.tmps), static_cast<unsigned long>(got.promoted));
}

__attribute__((noinline)) void logOpened(uint32_t id, const playlist::Doc& d, uint32_t ms) {
  char a[16], b[16], c[16], e[16];
  Serial.printf("[playlist] %08lx \"%s\": %s lines, %s shown, %s not in the library, read in %lu ms, %s B held\n",
                static_cast<unsigned long>(id), d.name, queueview::grouped(d.lines, a, sizeof(a)),
                queueview::grouped(d.shown, b, sizeof(b)), queueview::grouped(d.hidden, c, sizeof(c)),
                static_cast<unsigned long>(ms), queueview::grouped(d.bytes, e, sizeof(e)));
}

__attribute__((noinline)) void logNotOpened(uint32_t id, const playlist::Read& r, const char* refused, uint32_t ms) {
  char a[16], b[16];
  if (refused) {
    Serial.printf("[playlist] %08lx not read: %s\n", static_cast<unsigned long>(id), refused);
  } else if (r.got == Opened::NotWhole && r.lines > r.said) {
    Serial.printf("[playlist] %08lx not read: not whole (%s lines said, more there) in %lu ms\n",
                  static_cast<unsigned long>(id), queueview::grouped(r.said, a, sizeof(a)),
                  static_cast<unsigned long>(ms));
  } else if (r.got == Opened::NotWhole) {
    Serial.printf("[playlist] %08lx not read: not whole (%s lines said, %s there) in %lu ms\n",
                  static_cast<unsigned long>(id), queueview::grouped(r.said, a, sizeof(a)),
                  queueview::grouped(r.lines, b, sizeof(b)), static_cast<unsigned long>(ms));
  } else {
    Serial.printf("[playlist] %08lx not read: %s\n", static_cast<unsigned long>(id), playlist::openedName(r.got));
  }
}

__attribute__((noinline)) void logMade(const Made& m, const char* name, uint32_t of, uint32_t ms) {
  char a[16], b[16];
  // "(of 26: 2 test tones left out)": what of the stash isn't in it.
  char left[96] = "";
  if (m.tones || m.unknown) {
    int n = snprintf(left, sizeof(left), " (of %s: ", queueview::grouped(of, a, sizeof(a)));
    if (m.tones && n >= 0 && static_cast<size_t>(n) < sizeof(left)) {
      n += snprintf(left + n, sizeof(left) - n, "%lu test tone%s%s", static_cast<unsigned long>(m.tones),
                    plural(m.tones), m.unknown ? ", " : "");
    }
    if (m.unknown && n >= 0 && static_cast<size_t>(n) < sizeof(left)) {
      n += snprintf(left + n, sizeof(left) - n, "%lu with no path", static_cast<unsigned long>(m.unknown));
    }
    if (n >= 0 && static_cast<size_t>(n) < sizeof(left)) snprintf(left + n, sizeof(left) - n, " left out)");
  }
  // ", 92 min" (Queue's rule: minutes rounded up, "h min" past 99, "+" when some aren't known).
  char time[32] = "";
  if (m.seconds) {
    const uint32_t mins = (m.seconds + 59) / 60;
    const char* more = m.untimed ? "+" : "";
    if (mins > 99) {
      snprintf(time, sizeof(time), ", %lu h %lu%s min", static_cast<unsigned long>(mins / 60),
               static_cast<unsigned long>(mins % 60), more);
    } else {
      snprintf(time, sizeof(time), ", %lu%s min", static_cast<unsigned long>(mins), more);
    }
  }
  char tracks[32];
  if (m.tracks) {
    snprintf(tracks, sizeof(tracks), "%s track%s", queueview::grouped(m.tracks, b, sizeof(b)), plural(m.tracks));
  } else {
    snprintf(tracks, sizeof(tracks), "empty");
  }
  Serial.printf("[playlist] made %08lx \"%s\": %s%s%s, seq %lu, %s B, in %lu ms\n", static_cast<unsigned long>(m.id),
                name, tracks, left, time, static_cast<unsigned long>(m.seq), queueview::grouped(m.bytes, a, sizeof(a)),
                static_cast<unsigned long>(ms));
}

__attribute__((noinline)) void logNotMade(const Made& m, const char* name, const char* refused) {
  if (m.what == Made::What::Taken) {
    Serial.printf("[playlist] not made: \"%s\" is in use (%08lx)\n", name, static_cast<unsigned long>(m.id));
    return;
  }
  const char* why = refused;
  if (!why) {
    switch (m.what) {
      case Made::What::Full: why = "full (200)"; break;
      case Made::What::NoStash: why = "no tracks stashed"; break;
      case Made::What::Stale: why = "the stash is another index's"; break;
      default: why = playlist::madeName(m.what); break;
    }
  }
  Serial.printf("[playlist] not made: %s (\"%s\")\n", why, name);
}

// "e Road trip" and "eRoad trip" alike: the name after the form's letter.
const char* nameAfter(const char* a) {
  while (*a == ' ') ++a;
  return a;
}

// Exactly 8 hex digits, nothing after: a playlist's id (Y<8 hex>).
bool hexId(const char* a, uint32_t* id) {
  uint32_t v = 0;
  for (int i = 0; i < 8; ++i) {
    const char c = a[i];
    int d;
    if (c >= '0' && c <= '9') {
      d = c - '0';
    } else if (c >= 'a' && c <= 'f') {
      d = c - 'a' + 10;
    } else if (c >= 'A' && c <= 'F') {
      d = c - 'A' + 10;
    } else {
      return false;
    }
    v = (v << 4) | static_cast<uint32_t>(d);
  }
  if (a[8]) return false;
  *id = v;
  return true;
}

}  // namespace

// The folder through FatFs on the loop task: its own FF_DIR and FILINFO (PSRAM, made for
// the call: never cardfat::FatCard's, the card worker's).
struct PlaylistStore::FatDir final : public playlistfiles::Dir {
  explicit FatDir(Library& library) : library_(library) {}
  ~FatDir() { close(); }
  Open open(const char* folder) override {
    char p[48];
    if (!cardfat::fatPath(folder, p, sizeof(p))) return Open::Error;
    const FRESULT r = f_opendir(&dir_, p);
    if (r == FR_OK) {
      open_ = true;
      return Open::Ok;
    }
    return r == FR_NO_PATH || r == FR_NO_FILE ? Open::Missing : Open::Error;
  }
  Next next(char* name, size_t size) override {
    for (;;) {
      if (f_readdir(&dir_, &info_) != FR_OK) return Next::Error;
      if (!info_.fname[0]) return Next::End;
      if (info_.fattrib & AM_DIR) continue;
      snprintf(name, size, "%s", info_.fname);  // (cut when it doesn't fit: none of the folder's then)
      return Next::Entry;
    }
  }
  void close() override {
    if (!open_) return;
    f_closedir(&dir_);
    open_ = false;
  }
  bool make(const char* folder) override {
    library_.storage().stateDir();  // /.player
    cardfat::FatFs* fs = library_.fatfs();
    return fs && fs->ensureDir(folder);
  }

private:
  Library& library_;
  FF_DIR dir_;
  FILINFO info_;
  bool open_ = false;
};

PlaylistStore::PlaylistStore(Library& library, const queueview::DurationBook& durations)
    : library_(library), durations_(durations) {}

bool PlaylistStore::available() const { return library_.fatfs() && cardfat::ready(); }

const char* PlaylistStore::refusal(bool held) const {
  if (!available()) return "no store (no card FatFs)";
  if (held) return "the card held";
  if (!library_.index()) return "the fence";
  return nullptr;
}

playlist::Catalogue* PlaylistStore::listNow(const char* why, playlistfiles::Listed* got) {
  *got = playlistfiles::Listed();
  playlist::Work* w = psramNew<playlist::Work>();
  FatDir* d = w ? psramNew<FatDir>(library_) : nullptr;
  if (!d) {
    psramDelete(w);
    got->got = Got::NoMemory;
    Serial.printf("[playlist] not listed: no memory (%s)\n", why);
    return nullptr;
  }
  const uint32_t t0 = micros();
  Catalogue* c = nullptr;
  *got = playlistfiles::list(*library_.fatfs(), *d, *w, psramAlloc, psramFree, &c);
  psramDelete(d);
  psramDelete(w);
  if (got->got == Got::NoFolder) {
    // No /.player/playlists yet: no playlists, a list of 0 (the view's zero look, not "Nothing here").
    void* block = psramAlloc(sizeof(Catalogue));
    if (block) {
      c = new (block) Catalogue();
      c->bytes = sizeof(Catalogue);
      c->entries = reinterpret_cast<playlist::Entry*>(static_cast<uint8_t*>(block) + sizeof(Catalogue));
    } else {
      got->got = Got::NoMemory;
    }
  }
  const uint32_t ms = msSince(t0);
  if (got->tmps) logTmps(*got);
  if (!c) {
    Serial.printf("[playlist] not listed: %s in %lu ms (%s)\n",
                  got->got == Got::NoMemory ? "no memory" : "the card failed", static_cast<unsigned long>(ms), why);
    return nullptr;
  }
  logListed(*c, *got, ms, why);
  // A tmp promoted beside a held list (the console's Y: list() and create() list only when
  // none is held): the held one lacks that playlist. The shown view reads again.
  if (got->promoted && cat_ && cat_ != c) {
    Serial.printf("[playlist] the held list given back (%u B): a listing found a playlist it lacks\n",
                  static_cast<unsigned>(cat_->bytes));
    psramFree(cat_);
    cat_ = nullptr;
    news_ = true;
  }
  if (const LibraryIndex* index = library_.index()) {
    count_ = static_cast<int32_t>(got->files);
    countStamp_ = index->buildStamp();
  }
  return c;
}

const playlist::Catalogue* PlaylistStore::list(const char* why, bool held) {
  if (const char* no = refusal(held)) {
    Serial.printf("[playlist] not listed: %s (%s)\n", no, why);
    return nullptr;
  }
  if (cat_) return cat_;
  // No card answering (noCardAnswers(): not another card answering): not asked, as the card failed.
  if (noCardAnswers()) {
    Serial.printf("[playlist] not listed: no card answers (%s)\n", why);
    return nullptr;
  }
  playlistfiles::Listed got;
  cat_ = listNow(why, &got);
  return cat_;
}

void PlaylistStore::release(const char* why) {
  if (!cat_) return;
  char a[16];
  Serial.printf("[playlist] the list given back (%s B): %s\n", queueview::grouped(cat_->bytes, a, sizeof(a)), why);
  psramFree(cat_);
  cat_ = nullptr;
}

bool PlaylistStore::count(uint32_t* n, bool held) {
  if (refusal(held)) return false;  // (no line: the tiles ask at every touch while they are up)
  if (cat_) {
    *n = cat_->count;
    return true;
  }
  const uint64_t stamp = library_.index()->buildStamp();
  if (count_ >= 0 && countStamp_ == stamp) {
    *n = static_cast<uint32_t>(count_);
    return true;
  }
  // No card answering (noCardAnswers()): not asked. A pass that failed for this index on this
  // mount: not made again (no line).
  if (noCardAnswers()) return false;
  const uint32_t remounts = sectordisk::guard().remounts;
  if (count_ == kCountFailed && countStamp_ == stamp && countRemounts_ == remounts) return false;
  const auto failed = [&] {
    count_ = kCountFailed;
    countStamp_ = stamp;
    countRemounts_ = remounts;
    return false;
  };
  FatDir* d = psramNew<FatDir>(library_);
  if (!d) {
    Serial.println("[playlist] the view tile's count: not known (no memory)");
    return failed();
  }
  const uint32_t t0 = micros();
  uint32_t files = 0;
  const bool ok = playlistfiles::count(*d, &files);
  psramDelete(d);
  const uint32_t ms = msSince(t0);
  if (!ok) {
    Serial.printf("[playlist] the view tile's count: not known (the card failed) in %lu ms\n",
                  static_cast<unsigned long>(ms));
    return failed();
  }
  count_ = static_cast<int32_t>(files);
  countStamp_ = stamp;
  char a[16];
  Serial.printf("[playlist] %s file%s in %s (the view tile's count) in %lu ms\n",
                queueview::grouped(files, a, sizeof(a)), plural(files), playlist::kFolder,
                static_cast<unsigned long>(ms));
  *n = files;
  return true;
}

playlist::Opened PlaylistStore::open(uint32_t id, bool held) {
  close("another playlist opened");  // (first, refused or not: never the old one in its place)
  playlist::Read r;
  if (const char* no = refusal(held)) {
    logNotOpened(id, r, no, 0);
    return available() ? Opened::Refused : Opened::NoStore;
  }
  if (noCardAnswers()) {  // (list()'s rule: not asked, as the card failed)
    logNotOpened(id, r, "no card answers", 0);
    return Opened::CardFailed;
  }
  playlist::Work* w = psramNew<playlist::Work>();
  if (!w) {
    r.got = Opened::NoMemory;
    logNotOpened(id, r, nullptr, 0);
    return r.got;
  }
  Lengths lengths{durations_, library_.catalog()};
  const uint32_t t0 = micros();
  playlist::Doc* d = nullptr;
  r = playlistfiles::load(*library_.fatfs(), id, library_.catalog(), secondsOf, &lengths,
                          library_.index()->buildStamp(), *w, psramAlloc, psramFree, &d);
  psramDelete(w);
  const uint32_t ms = msSince(t0);
  if (r.got != Opened::Ok || !d) {
    if (d) psramFree(d);  // (never: load() holds nothing but on Ok)
    logNotOpened(id, r, nullptr, ms);
    return r.got == Opened::Ok ? Opened::NoMemory : r.got;
  }
  doc_ = d;
  logOpened(id, *d, ms);
  return Opened::Ok;
}

void PlaylistStore::close(const char* why) {
  if (!doc_) return;
  char a[16];
  Serial.printf("[playlist] %08lx given back (%s B): %s\n", static_cast<unsigned long>(doc_->id),
                queueview::grouped(doc_->bytes, a, sizeof(a)), why);
  psramFree(doc_);
  doc_ = nullptr;
}

uint32_t* PlaylistStore::stash(uint32_t n) {
  dropStash("another stash");
  const char* no = !available()                        ? "no store (no card FatFs)"
                   : !library_.index()                  ? "the fence"
                   : n == 0 || n > playlist::kMaxTracks ? "not 1 to 5,000 tracks"
                                                        : nullptr;
  auto* ids = no ? nullptr : static_cast<uint32_t*>(psramAlloc(static_cast<size_t>(n) * sizeof(uint32_t)));
  char a[16], b[16];
  if (!ids) {
    Serial.printf("[playlist] the queue's %s tracks not stashed: %s\n", queueview::grouped(n, a, sizeof(a)),
                  no ? no : "no memory");
    return nullptr;
  }
  stash_ = ids;
  stashN_ = n;
  stashStamp_ = library_.index()->buildStamp();
  Serial.printf("[playlist] the queue's %s track%s stashed (%s B) for a new playlist\n",
                queueview::grouped(n, a, sizeof(a)), plural(n),
                queueview::grouped(n * static_cast<uint32_t>(sizeof(uint32_t)), b, sizeof(b)));
  return ids;
}

void PlaylistStore::dropStash(const char* why) {
  if (!stash_) return;
  char a[16], b[16];
  Serial.printf("[playlist] the stash given back (%s track%s, %s B): %s\n", queueview::grouped(stashN_, a, sizeof(a)),
                plural(stashN_), queueview::grouped(stashN_ * static_cast<uint32_t>(sizeof(uint32_t)), b, sizeof(b)),
                why);
  psramFree(stash_);
  stash_ = nullptr;
  stashN_ = 0;
  stashStamp_ = 0;
}

playlist::Made PlaylistStore::create(const char* name, bool fromStash, bool held) {
  const uint32_t t0 = micros();
  if (!name) name = "";
  Made m;
  const char* no = refusal(held);
  if (no) {
    m.what = available() ? Made::What::Refused : Made::What::NoStore;
  } else if (fromStash && !stash_) {
    m.what = Made::What::NoStash;
  } else if (fromStash && stashStamp_ != library_.index()->buildStamp()) {
    m.what = Made::What::Stale;
  } else if (noCardAnswers()) {  // (list()'s rule: not asked, as the card failed)
    m.what = Made::What::CardFailed;
    no = "no card answers";
  } else {
    // The listing it checks against: the held one (the Playlists view's, or the name pad's),
    // else one made for this call and freed by this call alone.
    Catalogue* fresh = nullptr;
    const Catalogue* listed = cat_;
    if (!listed) {
      playlistfiles::Listed got;
      fresh = listNow("a new playlist", &got);  // (no folder yet: a list of 0)
      listed = fresh;
      if (!fresh) m.what = got.got == Got::NoMemory ? Made::What::NoMemory : Made::What::CardFailed;
    }
    playlist::Work* w = listed ? psramNew<playlist::Work>() : nullptr;
    FatDir* d = w ? psramNew<FatDir>(library_) : nullptr;
    if (listed && !d) m.what = Made::What::NoMemory;
    if (d) {
      const uint32_t files = listed->files;
      Lengths lengths{durations_, library_.catalog()};
      m = playlistfiles::create(*library_.fatfs(), *d, listed, name, fromStash ? stash_ : nullptr,
                                fromStash ? stashN_ : 0, library_.catalog(), secondsOf, &lengths, randomOf, nullptr,
                                *w);
      if (m.what == Made::What::Ok) {
        count_ = static_cast<int32_t>(files + 1);
        countStamp_ = library_.index()->buildStamp();
      }
    }
    psramDelete(d);
    psramDelete(w);
    psramFree(fresh);  // (never cat_: a held list is freed below, once)
  }
  if (m.what != Made::What::Ok) {
    logNotMade(m, name, no);
    return m;  // (the stash stays: the pad keeps it for a retry after Taken; its close drops it)
  }
  const uint32_t of = fromStash ? stashN_ : 0;
  if (fromStash) {  // consumed
    psramFree(stash_);
    stash_ = nullptr;
    stashN_ = 0;
    stashStamp_ = 0;
  }
  if (cat_) {  // it lacks the new one: the shown view reads again
    psramFree(cat_);
    cat_ = nullptr;
    news_ = true;
  }
  logMade(m, name, of, msSince(t0));
  return m;
}

size_t PlaylistStore::heldBytes() const {
  return (cat_ ? cat_->bytes : 0) + (doc_ ? doc_->bytes : 0) + static_cast<size_t>(stashN_) * sizeof(uint32_t);
}

size_t PlaylistStore::giveBack() {
  const size_t bytes = heldBytes();
  if (!bytes) return 0;
  char what[48] = "";
  int n = 0;
  const auto add = [&](bool held, const char* name) {
    if (!held || n < 0 || static_cast<size_t>(n) >= sizeof(what)) return;
    n += snprintf(what + n, sizeof(what) - n, "%s%s", n ? ", " : "", name);
  };
  add(cat_ != nullptr, "the list");
  add(doc_ != nullptr, "a playlist");
  add(stash_ != nullptr, "the stash");
  psramFree(cat_);
  psramFree(doc_);
  psramFree(stash_);
  cat_ = nullptr;
  doc_ = nullptr;
  stash_ = nullptr;
  stashN_ = 0;
  stashStamp_ = 0;
  news_ = true;
  char a[16];
  Serial.printf("[playlist] the library update's memory check: %s B given back (%s)\n",
                queueview::grouped(static_cast<uint32_t>(bytes), a, sizeof(a)), what);
  return bytes;
}

bool PlaylistStore::takeNews() {
  const bool news = news_;
  news_ = false;
  return news;
}

void PlaylistStore::dump(uint32_t id) {
  playlistfiles::Paths p;
  if (!playlistfiles::paths(id, &p)) {
    Serial.printf("[playlist] %08lx: not a playlist's id (1 to 7fffffff)\n", static_cast<unsigned long>(id));
    return;
  }
  playlist::Work* w = psramNew<playlist::Work>();
  if (!w) {
    Serial.println("[playlist] no memory for the read");
    return;
  }
  cardfat::FatFs& fs = *library_.fatfs();
  bool cardFailed = false;
  tagstore::File* f = fs.openRead(p.path, &cardFailed);
  if (!f) {
    Serial.printf("[playlist] %s: %s\n", p.path, cardFailed ? "the card failed" : "not there");
    psramDelete(w);
    return;
  }
  const uint32_t size = f->size();
  {
    tagstore::FileIn in(*f);
    textlines::LineReader lines(in, w->chunk, sizeof(w->chunk), w->line, sizeof(w->line));
    char* line = nullptr;
    bool overflow = false;
    for (int k = 0; k <= 10 && lines.next(&line, &overflow); ++k) {
      if (k > 0) {
        Serial.printf("[playlist]   %2d %s%s\n", k, line, overflow ? " (too long: cut)" : "");
        continue;
      }
      playlist::Header h;
      // (A long one is read as playlist::readDoc(), check() and the listing read it: its first
      // 257 bytes, the name cut there.)
      if (!playlist::parseHeader(line, &h)) {
        Serial.printf("[playlist] %s: not a playlist's header: \"%s\"%s\n", p.path, line, overflow ? " (cut)" : "");
        continue;
      }
      char a[16];
      Serial.printf("[playlist] %s: \"%s\", %lu track%s, %s s (%lu untimed), seq %lu%s\n", p.path, h.name,
                    static_cast<unsigned long>(h.tracks), plural(h.tracks), queueview::grouped(h.seconds, a, sizeof(a)),
                    static_cast<unsigned long>(h.untimed), static_cast<unsigned long>(h.seq),
                    overflow ? " (its line cut at 257 B)" : "");
    }
    if (in.failed()) Serial.println("[playlist]   (the card failed a read)");
  }
  fs.close(f);
  // Whole or not: one file, its lines counted against its header (a short call).
  const char* verdict = "the card failed";
  f = fs.openRead(p.path, &cardFailed);
  if (f) {
    tagstore::FileIn in(*f);
    const playlist::Check c = playlist::check(in, *w);
    verdict = c == playlist::Check::Whole  ? "whole"
              : c == playlist::Check::Torn ? "NOT whole (its lines don't match its header)"
                                           : "no verdict (the card failed a read)";
    fs.close(f);
  } else if (!cardFailed) {
    verdict = "gone";
  }
  psramDelete(w);
  char a[16];
  Serial.printf("[playlist] %s: %s B, %s\n", p.path, queueview::grouped(size, a, sizeof(a)), verdict);
}

void PlaylistStore::command(const char* arg, bool held) {
  const char* a = arg ? arg : "";
  if (a[0] == '?') {
    Serial.println("[playlist] Y the list read now from the card; Y<8 hex> one file: its header, its first 10 lines, "
                   "whole or not; Yn<name> a new playlist of the whole queue's tracks; Ye<name> a new empty one; Yg "
                   "the library update's memory check's give-back of the playlists' blocks; Y? this list");
    return;
  }
  if (!available()) {
    Serial.println("[playlist] no card FatFs (the flash fallback): no playlists");
    return;
  }
  if (held) {
    Serial.println("[playlist] the card is held (another card in the slot, or the guard's restart under way): Y waits");
    return;
  }
  uint32_t id = 0;
  if (hexId(a, &id)) {
    dump(id);
    return;
  }
  if (a[0] == 'e') {
    create(nameAfter(a + 1), false, held);
    return;
  }
  if (a[0]) {
    Serial.println("[playlist] Y? lists the forms");
    return;
  }
  // Y: a listing now into a block of its own (behind the fence too: headers only), freed after.
  playlistfiles::Listed got;
  if (Catalogue* c = listNow("the console's Y", &got)) {
    for (uint32_t i = 0; i < c->count; ++i) {
      const playlist::Entry& e = c->entries[i];
      char s[16], untimed[24] = "";
      if (e.untimed) snprintf(untimed, sizeof(untimed), " (%u untimed)", static_cast<unsigned>(e.untimed));
      Serial.printf("[playlist]   %08lx  \"%s\"  %u track%s  %s s%s  seq %lu\n", static_cast<unsigned long>(e.id),
                    e.name, static_cast<unsigned>(e.tracks), plural(e.tracks),
                    queueview::grouped(e.seconds, s, sizeof(s)), untimed, static_cast<unsigned long>(e.seq));
    }
    Serial.printf("[playlist] %lu files: %lu listed, %lu not a playlist's, %lu unread, %lu past the cap; %lu leftover "
                  "tmps (%lu promoted); the highest seq %lu\n",
                  static_cast<unsigned long>(got.files), static_cast<unsigned long>(c->count),
                  static_cast<unsigned long>(got.bad), static_cast<unsigned long>(got.unread),
                  static_cast<unsigned long>(got.capped), static_cast<unsigned long>(got.tmps),
                  static_cast<unsigned long>(got.promoted), static_cast<unsigned long>(c->maxSeq));
    psramFree(c);
  }
  // What the store holds now.
  if (!heldBytes()) {
    Serial.println("[playlist] held now: nothing");
    return;
  }
  char l[16], d[16], s[16], all[16];
  Serial.printf("[playlist] held now: the list %s B (%lu listed), a playlist %s B (%08lx), the stash %s B (%lu "
                "tracks): %s B in all\n",
                queueview::grouped(cat_ ? cat_->bytes : 0, l, sizeof(l)),
                static_cast<unsigned long>(cat_ ? cat_->count : 0),
                queueview::grouped(doc_ ? doc_->bytes : 0, d, sizeof(d)),
                static_cast<unsigned long>(doc_ ? doc_->id : 0),
                queueview::grouped(stashN_ * static_cast<uint32_t>(sizeof(uint32_t)), s, sizeof(s)),
                static_cast<unsigned long>(stashN_),
                queueview::grouped(static_cast<uint32_t>(heldBytes()), all, sizeof(all)));
}
