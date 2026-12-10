// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#include "app/PlaylistStore.h"

#include <Arduino.h>
#include <esp_random.h>

#include <cstdio>
#include <cstring>
#include <new>

#include "TextLines.h"
#include "UiStrings.h"
#include "app/Library.h"
#include "app/Psram.h"
#include "storage/CardFat.h"
#include "storage/SectorDisk.h"
#include "ff.h"

namespace {

using playlist::Added;
using playlist::Catalogue;
using playlist::Made;
using playlist::Opened;
using Got = playlistfiles::Listed::Got;

// A new playlist's id draws: the hardware RNG.
uint32_t randomOf(void*) { return esp_random(); }

const char* plural(uint32_t n) { return n == 1 ? "" : "s"; }

// The log lines, each in a frame of its own (noinline): their buffers are never on the
// loop task's stack under a card call (a create's chain runs down to FatFs::rename's 600 B
// of paths and f_rename).

__attribute__((noinline)) void logListed(const Catalogue& c, const playlistfiles::Listed& got, uint32_t ms,
                                         const char* why, uint32_t keep) {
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
  // "(2 deleted playlists' files purged, 1 kept for its Undo)": the <id>.del files (a delete puts a
  // playlist aside; the Undo's record keeps one), the rest left for the next listing (past 4 a
  // listing, or a retire the card refused).
  char trash[112] = "";
  if (got.trash) {
    const uint32_t kept = keep && got.trash > got.purged ? 1 : 0;
    const uint32_t left = got.trash - got.purged - kept;
    char more[48] = "";
    if (left) snprintf(more, sizeof(more), ", %lu left for the next listing", static_cast<unsigned long>(left));
    snprintf(trash, sizeof(trash), " (%lu deleted %s purged%s%s)", static_cast<unsigned long>(got.purged),
             got.purged == 1 ? "playlist's file" : "playlists' files", kept ? ", 1 kept for its Undo" : "", more);
  }
  Serial.printf("[playlist] listed %s playlist%s%s%s in %lu ms, %s B held (%s)\n",
                queueview::grouped(c.count, a, sizeof(a)), plural(c.count), files, trash,
                static_cast<unsigned long>(ms), queueview::grouped(c.bytes, b, sizeof(b)), why);
}

__attribute__((noinline)) void logTmps(const playlistfiles::Listed& got) {
  Serial.printf("[playlist] cut writes' leftover tmps: %lu (up to 4 settled a listing), %lu promoted (whole, no "
                "txt); the others removed (torn, or beside their txt: the old file kept), moved to a twin, or kept "
                "(no verdict)\n",
                static_cast<unsigned long>(got.tmps), static_cast<unsigned long>(got.promoted));
}

// A rename cut half way (a Save's, an add's or an Undo's swap) leaves the tmp and its file on one
// chain, the new file's; a settle moves the tmp's name to a twin (.xl1-.xl9, 2.12.6), and a later
// rewrite moves a file that shares a twin's chain to the next twin. So a twin is a second name on a
// chain (cross-linked), not a stale copy: counted at each listing once its tmps are settled (a settle
// removes that id's twins sharing no chain any more), the rest not collected (a disk check on a
// computer frees them).
__attribute__((noinline)) void logTwins(const playlistfiles::Listed& got) {
  Serial.printf("[playlist] %lu twin%s (.xl1-.xl9) in the folder: a cut rename's names on a shared chain "
                "(cross-linked with a playlist's file or another twin); the card wants a disk check (not "
                "collected)\n",
                static_cast<unsigned long>(got.twins), plural(got.twins));
}

// ", 92 min" (Queue's rule: minutes rounded up, "h min" past 99, "+" when some aren't known);
// "" with no time known.
void timeOf(uint32_t seconds, uint32_t untimed, char* out, size_t size) {
  out[0] = 0;
  if (!seconds) return;
  const uint32_t mins = (seconds + 59) / 60;
  const char* more = untimed ? "+" : "";
  if (mins > 99) {
    snprintf(out, size, ", %lu h %lu%s min", static_cast<unsigned long>(mins / 60),
             static_cast<unsigned long>(mins % 60), more);
  } else {
    snprintf(out, size, ", %lu%s min", static_cast<unsigned long>(mins), more);
  }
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
  char time[32];
  timeOf(m.seconds, m.untimed, time, sizeof(time));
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

__attribute__((noinline)) void logAdded(const Added& a, uint32_t ms) {
  char x[16], y[16], z[16];
  // "(3 already in it, 2 test tones left out)": what of the item didn't go in, and why.
  char left[160] = "";
  size_t at = 0;
  const auto part = [&](uint32_t k, const char* what) {
    if (!k || at >= sizeof(left)) return;
    char g[16];
    const int wrote = snprintf(left + at, sizeof(left) - at, "%s%s %s", at ? ", " : " (",
                               queueview::grouped(k, g, sizeof(g)), what);
    if (wrote > 0) at += static_cast<size_t>(wrote);
  };
  part(a.already, "already in it");
  const size_t kept = at;
  part(a.tones, a.tones == 1 ? "test tone" : "test tones");
  part(a.unknown, "with no path");
  part(a.capped, "past 5,000");
  if (at > kept && at < sizeof(left)) at += snprintf(left + at, sizeof(left) - at, " left out");
  if (at && at < sizeof(left)) snprintf(left + at, sizeof(left) - at, ")");
  char time[32];
  timeOf(a.seconds, a.untimed, time, sizeof(time));
  // A swap that failed, settled by moving the tmp's name aside to a twin (it shared the file's chain
  // after a rename that went half way): the file is the new one all the same.
  char twins[96] = "";
  if (a.twins) {
    snprintf(twins, sizeof(twins), " (the swap failed, the tmp settled: quarantined, %lu twin%s: the card wants a disk "
             "check)", static_cast<unsigned long>(a.twins), plural(a.twins));
  }
  char b[16];
  Serial.printf("[playlist] added to %08lx \"%s\": %s of %s%s, %s line%s now%s, seq %lu, %s B, in %lu ms%s\n",
                static_cast<unsigned long>(a.id), a.name, queueview::grouped(a.added, x, sizeof(x)),
                queueview::grouped(a.offered, y, sizeof(y)), left, queueview::grouped(a.tracks, z, sizeof(z)),
                plural(a.tracks), time, static_cast<unsigned long>(a.seq), queueview::grouped(a.bytes, b, sizeof(b)),
                static_cast<unsigned long>(ms), twins);
}

__attribute__((noinline)) void logNotAdded(const Added& a, uint32_t id, const char* refused) {
  char x[16], y[16];
  char why[96];
  const char* text = refused;
  if (!text) {
    text = why;
    switch (a.what) {
      case Added::What::Already:
        snprintf(why, sizeof(why), "already in it (%s of %s)", queueview::grouped(a.already, x, sizeof(x)),
                 queueview::grouped(a.offered, y, sizeof(y)));
        break;
      case Added::What::Full:
        snprintf(why, sizeof(why), "full (%s lines)", queueview::grouped(a.tracks, x, sizeof(x)));
        break;
      case Added::What::Nothing:
        if (a.tones && a.unknown) {
          snprintf(why, sizeof(why), "nothing to add (%lu test tone%s, %lu with no path)",
                   static_cast<unsigned long>(a.tones), plural(a.tones), static_cast<unsigned long>(a.unknown));
        } else if (a.tones || a.unknown) {
          snprintf(why, sizeof(why), "nothing to add (%lu %s)", static_cast<unsigned long>(a.tones + a.unknown),
                   a.unknown ? "with no path" : a.tones == 1 ? "test tone" : "test tones");
        } else {
          text = "nothing to add";
        }
        break;
      case Added::What::NoStash: text = "no tracks stashed"; break;
      case Added::What::Stale: text = "the stash is another index's"; break;
      default: text = playlist::addedName(a.what); break;
    }
  }
  const bool named = a.name[0] != 0;
  Serial.printf("[playlist] not added to %08lx%s%s%s: %s\n", static_cast<unsigned long>(id), named ? " \"" : "",
                a.name, named ? "\"" : "", text);
}

// An add refused before playlistfiles::add() was asked.
Added notAdded(uint32_t id, Added::What what, uint32_t offered) {
  Added a;
  a.what = what;
  a.id = id;
  a.offered = offered;
  return a;
}

// The console's Y: each listed playlist, the picker's order (its first 10) and the folder's counts.
__attribute__((noinline)) void logListing(const Catalogue& c, const playlistfiles::Listed& got) {
  for (uint32_t i = 0; i < c.count; ++i) {
    const playlist::Entry& e = c.entries[i];
    char s[16], untimed[24] = "";
    if (e.untimed) snprintf(untimed, sizeof(untimed), " (%u untimed)", static_cast<unsigned>(e.untimed));
    Serial.printf("[playlist]   %08lx  \"%s\"  %u track%s  %s s%s  seq %lu\n", static_cast<unsigned long>(e.id), e.name,
                  static_cast<unsigned>(e.tracks), plural(e.tracks), queueview::grouped(e.seconds, s, sizeof(s)),
                  untimed, static_cast<unsigned long>(e.seq));
  }
  // The picker's order (the last added to first, then A-Z), its first 10.
  if (c.count && c.recent) {
    char order[120];
    size_t at = 0;
    const uint32_t shown = c.count < 10 ? c.count : 10;
    for (uint32_t k = 0; k < shown && at < sizeof(order); ++k) {
      const int wrote = snprintf(order + at, sizeof(order) - at, "%s%08lx", k ? ", " : "",
                                 static_cast<unsigned long>(c.entries[c.recent[k]].id));
      if (wrote > 0) at += static_cast<size_t>(wrote);
    }
    Serial.printf("[playlist] the picker's order: %s%s\n", order, c.count > shown ? ", ..." : "");
  }
  Serial.printf("[playlist] %lu files: %lu listed, %lu not a playlist's, %lu unread, %lu past the cap; %lu leftover "
                "tmps (%lu promoted); %lu twins (a disk check frees them); the highest seq %lu\n",
                static_cast<unsigned long>(got.files), static_cast<unsigned long>(c.count),
                static_cast<unsigned long>(got.bad), static_cast<unsigned long>(got.unread),
                static_cast<unsigned long>(got.capped), static_cast<unsigned long>(got.tmps),
                static_cast<unsigned long>(got.promoted), static_cast<unsigned long>(got.twins),
                static_cast<unsigned long>(c.maxSeq));
}

// "e Road trip" and "eRoad trip" alike: the name after the form's letter.
const char* nameAfter(const char* a) {
  while (*a == ' ') ++a;
  return a;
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
    : library_(library), durations_(durations), slot_(psramAlloc, psramFree) {}

uint32_t PlaylistStore::secondsOf(void* store, uint32_t id) {
  const PlaylistStore& s = *static_cast<const PlaylistStore*>(store);
  const uint32_t known = s.durations_.seconds(id);
  return known ? known : (s.library_.catalog().durationHintMs(id) + 500) / 1000;
}

uint32_t PlaylistStore::msSince(uint32_t t0) { return (micros() - t0 + 500) / 1000; }

// No card answers: FatFs's last mount found none, and none has since. Not asked then (each
// FatFs call would try the card's init again, ~0.6 s on the loop), as the card failed.
// sectordisk::cardOut() alone is true too while another card answers: the one state of it
// cardHeld leaves off is a remount whose identity couldn't be read while the boot holds the
// card jobs (main.cpp's stepCardGuard(): every write refused until the next restart, none made
// for it; no remount clears it). That card answers reads, so it is asked, as PlayHistory's flush
// tells the two apart (a Save fails at its write; pulled as well, each question tries the init).
bool PlaylistStore::noCardAnswers() { return sectordisk::cardOut() && !sectordisk::guard().foreign; }

uint32_t PlaylistStore::remountsNow() { return sectordisk::guard().remounts; }

bool PlaylistStore::available() const { return library_.fatfs() && cardfat::ready(); }

bool PlaylistStore::hexId(const char* a, uint32_t* id) {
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
  // (A delete's record keeps its <id>.del from the purge: its Undo renames it back.)
  const uint32_t keep = slot_.kind() == playlist::UndoKind::Delete ? slot_.id() : 0;
  *got = playlistfiles::list(*library_.fatfs(), *d, *w, psramAlloc, psramFree, &c, keep);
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
  if (got->twins) logTwins(*got);
  if (!c) {
    Serial.printf("[playlist] not listed: %s in %lu ms (%s)\n",
                  got->got == Got::NoMemory ? "no memory" : "the card failed", static_cast<unsigned long>(ms), why);
    return nullptr;
  }
  logListed(*c, *got, ms, why, keep);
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
  const uint32_t t0 = micros();
  playlist::Doc* d = nullptr;
  r = playlistfiles::load(*library_.fatfs(), id, library_.catalog(), secondsOf, this, library_.index()->buildStamp(),
                          *w, psramAlloc, psramFree, &d);
  psramDelete(w);
  const uint32_t ms = msSince(t0);
  if (r.got != Opened::Ok || !d) {
    if (d) psramFree(d);  // (never: load() holds nothing but on Ok)
    logNotOpened(id, r, nullptr, ms);
    return r.got == Opened::Ok ? Opened::NoMemory : r.got;
  }
  doc_ = d;
  docRemounts_ = remountsNow();  // (an edit of it on another mount reads it again first)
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

uint32_t* PlaylistStore::stash(uint32_t n, uint32_t offered, const char* label) {
  dropStash("another stash");
  const char* no = !available()                        ? "no store (no card FatFs)"
                   : !library_.index()                  ? "the fence"
                   : n == 0 || n > playlist::kMaxTracks ? "not 1 to 5,000 tracks"
                                                        : nullptr;
  auto* ids = no ? nullptr : static_cast<uint32_t*>(psramAlloc(static_cast<size_t>(n) * sizeof(uint32_t)));
  char a[16], b[16];
  if (!ids) {
    Serial.printf("[playlist] the picker's %s track%s not stashed: %s\n", queueview::grouped(n, a, sizeof(a)),
                  plural(n), no ? no : "no memory");
    return nullptr;
  }
  stash_ = ids;
  stashN_ = n;
  stashStamp_ = library_.index()->buildStamp();
  stashOffered_ = offered > n ? offered : n;
  uistr::copy(stashLabel_, sizeof(stashLabel_), label ? label : "");
  // "(of 19,443: the first 5,000)": an item past the cap, its first 5,000 stashed.
  char of[48] = "";
  if (stashOffered_ > n) {
    char c[16];
    snprintf(of, sizeof(of), " (of %s: the first %s)", queueview::grouped(stashOffered_, c, sizeof(c)),
             queueview::grouped(n, a, sizeof(a)));
  }
  Serial.printf("[playlist] %s track%s stashed (%s B) for the picker: \"%s\"%s\n", queueview::grouped(n, a, sizeof(a)),
                plural(n), queueview::grouped(n * static_cast<uint32_t>(sizeof(uint32_t)), b, sizeof(b)), stashLabel_,
                of);
  return ids;
}

void PlaylistStore::dropStash(const char* why) {
  if (!stash_) return;
  char a[16], b[16];
  Serial.printf("[playlist] the stash given back (%s track%s, %s B): %s\n", queueview::grouped(stashN_, a, sizeof(a)),
                plural(stashN_), queueview::grouped(stashN_ * static_cast<uint32_t>(sizeof(uint32_t)), b, sizeof(b)),
                why);
  freeStash();
}

void PlaylistStore::freeStash() {
  psramFree(stash_);
  stash_ = nullptr;
  stashN_ = 0;
  stashStamp_ = 0;
  stashLabel_[0] = 0;
  stashOffered_ = 0;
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
      m = playlistfiles::create(*library_.fatfs(), *d, listed, name, fromStash ? stash_ : nullptr,
                                fromStash ? stashN_ : 0, library_.catalog(), secondsOf, this, randomOf, nullptr, *w);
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
    return m;  // (the stash stays: the picker keeps it for a retry after Taken; its close drops it)
  }
  // The last change's Undo: the picker's New (and the console's Yn) can be taken back while the file
  // is as made; a new empty one (the Playlists view's New, Ye) has none, and drops the one before.
  if (fromStash) {
    setMadeUndo(m.id, m.header, m.bytes, m.seq, m.tracks);  // (scalars: no reference to m off this frame)
  } else {
    slot_.drop();
  }
  const uint32_t of = fromStash ? stashN_ : 0;
  if (fromStash) freeStash();  // consumed
  if (cat_) {  // it lacks the new one: the shown view reads again
    psramFree(cat_);
    cat_ = nullptr;
    news_ = true;
  }
  logMade(m, name, of, msSince(t0));
  return m;
}

playlist::Added PlaylistStore::add(uint32_t id, bool cardHeld) {
  const uint32_t t0 = micros();
  // Refused before the add is asked (Ok: not refused).
  Added::What what = Added::What::Ok;
  const char* no = refusal(cardHeld);
  if (no) {
    what = available() ? Added::What::Refused : Added::What::NoStore;
  } else if (!stash_) {
    what = Added::What::NoStash;
  } else if (stashStamp_ != library_.index()->buildStamp()) {
    what = Added::What::Stale;
  } else if (noCardAnswers()) {  // (list()'s rule: not asked, as the card failed)
    what = Added::What::CardFailed;
    no = "no card answers";
  }
  // The listing whose highest seq the add's passes: the held one (the picker's, or a pad's), else
  // one made for this call and freed by this call alone.
  Catalogue* fresh = nullptr;
  const Catalogue* listed = cat_;
  if (what == Added::What::Ok && !listed) {
    playlistfiles::Listed got;
    fresh = listNow("an add", &got);  // (no folder yet: a list of 0, and the add finds no file)
    listed = fresh;
    if (!fresh) what = got.got == Got::NoMemory ? Added::What::NoMemory : Added::What::CardFailed;
  }
  playlist::Work* w = what == Added::What::Ok ? psramNew<playlist::Work>() : nullptr;
  if (what == Added::What::Ok && !w) what = Added::What::NoMemory;
  playlistfiles::AddUndo rec;
  // (One result, made in place by whichever answers: no copy of it in this frame.)
  Added a = w ? playlistfiles::add(*library_.fatfs(), listed, id, stash_, stashN_, stashOffered_, library_.catalog(),
                                   secondsOf, this, *w, psramAlloc, psramFree, &rec)
              : notAdded(id, what, stashOffered_);
  psramDelete(w);
  psramFree(fresh);  // (never cat_: a held list is freed below, once)
  const bool ok = a.what == Added::What::Ok;
  if (ok) {
    // The Undo's record: this add's, on this mount.
    setUndo(playlist::UndoKind::Add, id, &rec, nullptr);
    logAdded(a, msSince(t0));
    freeStash();  // consumed
  } else {
    // The file may have changed (its tmp was prepared): a record of before it is dropped. (Already,
    // Full, Nothing and the refusals keep the stash: the picker's close drops it.)
    if (a.touched) slot_.drop();
    logNotAdded(a, id, no);
  }
  // The folder may have changed (its tmp was prepared, or the file is gone), so the held list
  // lacks the change. On Ok, a held page of that playlist also reads the new file.
  if (ok || a.touched || a.what == Added::What::Missing) changed(ok ? id : 0, "an add changed the folder");
  return a;
}

void PlaylistStore::changed(uint32_t id, const char* why) {
  release(why);
  if (doc_ && id && doc_->id == id) close(why);
  news_ = true;
}

size_t PlaylistStore::heldBytes() const {
  return (cat_ ? cat_->bytes : 0) + (doc_ ? doc_->bytes : 0) + static_cast<size_t>(stashN_) * sizeof(uint32_t) +
         slot_.heldBytes();
}

size_t PlaylistStore::giveBack() {
  const size_t bytes = heldBytes();
  if (!bytes) return 0;
  char what[80] = "";
  int n = 0;
  const auto add = [&](bool held, const char* name) {
    if (!held || n < 0 || static_cast<size_t>(n) >= sizeof(what)) return;
    n += snprintf(what + n, sizeof(what) - n, "%s%s", n ? ", " : "", name);
  };
  add(cat_ != nullptr, "the list");
  add(doc_ != nullptr, "a playlist");
  add(stash_ != nullptr, "the picker's item");
  add(slot_.heldBytes() != 0, "the last remove's Undo");
  psramFree(cat_);
  psramFree(doc_);
  cat_ = nullptr;
  doc_ = nullptr;
  freeStash();
  if (slot_.heldBytes()) slot_.drop();  // (a remove's record is its block; the others have none: kept)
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
                   "whole or not; Yn<name> a new playlist of the whole queue's tracks; Ye<name> a new empty one; "
                   "Ya<8 hex> the whole queue (its first 5,000) added to that playlist; Yx<8 hex> <rows> those rows "
                   "removed (1-based, as its page numbers them: 3, 3-7, 1,4,9); Ym<8 hex> <rows> u|d those rows "
                   "moved one place up or down; Yr<8 hex> <name> renamed; Yd<8 hex> deleted (put aside: Yu puts it "
                   "back); Yu the last change's Undo; Yg the library update's memory check's give-back of the "
                   "playlists' blocks; Y? this list");
    return;
  }
  if (a[0] == 'u' && !a[1]) {  // (before the checks below: its own line says why it can't)
    undo(0, held);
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
  // The edits (editCommand()'s parse, off this frame). Yd is exactly 9 characters: "d" is a hex digit,
  // so Y and 8 hex digits that begin with it are one file's dump.
  if (a[0] == 'x' || a[0] == 'm' || a[0] == 'r' || (a[0] == 'd' && std::strlen(a) == 9)) {
    editCommand(a, held);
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
    logListing(*c, got);
    psramFree(c);
  }
  logHeld();
}

// What the store holds now, and the last change's Undo.
void PlaylistStore::logHeld() const {
  if (!heldBytes()) {
    Serial.println("[playlist] held now: nothing");
  } else {
    char l[16], d[16], s[16], u[16], all[16];
    // The picker's item: ', of 14: "Discovery, 14 tracks"'.
    char item[24 + kLabelBytes] = "";
    if (stash_) {
      char o[16];
      snprintf(item, sizeof(item), ", of %s: \"%s\"", queueview::grouped(stashOffered_, o, sizeof(o)), stashLabel_);
    }
    Serial.printf("[playlist] held now: the list %s B (%lu listed), a playlist %s B (%08lx), the stash %s B (%lu "
                  "tracks%s), the last remove's Undo %s B: %s B in all\n",
                  queueview::grouped(cat_ ? cat_->bytes : 0, l, sizeof(l)),
                  static_cast<unsigned long>(cat_ ? cat_->count : 0),
                  queueview::grouped(doc_ ? doc_->bytes : 0, d, sizeof(d)),
                  static_cast<unsigned long>(doc_ ? doc_->id : 0),
                  queueview::grouped(stashN_ * static_cast<uint32_t>(sizeof(uint32_t)), s, sizeof(s)),
                  static_cast<unsigned long>(stashN_), item,
                  queueview::grouped(static_cast<uint32_t>(slot_.heldBytes()), u, sizeof(u)),
                  queueview::grouped(static_cast<uint32_t>(heldBytes()), all, sizeof(all)));
  }
  // The last change's record, by its kind ("Yu finds it changed": made on an earlier mount, but a
  // delete's, whose rename back is safe whatever happened since).
  const playlistfiles::Undo& r = slot_.record();
  const unsigned long id = static_cast<unsigned long>(r.id);
  const char* earlier = r.kind != playlist::UndoKind::Delete && remountsNow() != r.remounts
                            ? " (made on an earlier mount: Yu finds it changed)"
                            : "";
  switch (r.kind) {
    case playlist::UndoKind::Add:
      Serial.printf("[playlist] the last change: an add to %08lx, %lu -> %lu lines, seq %lu (Yu undoes it)%s\n", id,
                    static_cast<unsigned long>(r.file.oldTracks), static_cast<unsigned long>(r.file.newTracks),
                    static_cast<unsigned long>(r.file.newSeq), earlier);
      break;
    case playlist::UndoKind::Made:
      Serial.printf("[playlist] the last change: a new playlist %08lx, %lu lines (Yu deletes it)%s\n", id,
                    static_cast<unsigned long>(r.file.newTracks), earlier);
      break;
    case playlist::UndoKind::Rename:
      Serial.printf("[playlist] the last change: a rename of %08lx (\"%s\" before) (Yu undoes it)%s\n", id, r.name,
                    earlier);
      break;
    case playlist::UndoKind::Remove: {
      char b[16];
      Serial.printf("[playlist] the last change: a remove of %08lx, %lu row%s (%s B) (Yu undoes it)%s\n", id,
                    static_cast<unsigned long>(r.removed), plural(r.removed),
                    queueview::grouped(static_cast<uint32_t>(slot_.heldBytes()), b, sizeof(b)), earlier);
      break;
    }
    case playlist::UndoKind::Delete:
      Serial.printf("[playlist] the last change: a delete of %08lx (its .del kept; Yu puts it back)\n", id);
      break;
    case playlist::UndoKind::None:
    default: Serial.println("[playlist] no change to undo"); break;
  }
}
