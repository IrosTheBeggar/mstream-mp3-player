// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// Host tests for the playlists' folder (lib/core PlaylistFiles; the
// playlists step 2a), on a card in memory that can lose its power at any
// step (CutFs, FaultFs) and on the host FatFs model (ChaN's FatFs as the
// Core2 builds it, test/support/FatModel.h):
// - no folder: nothing listed, no block; a create makes it;
// - a create: the file's bytes exactly its header and paths, listed back
//   with its counts; seq counted up; A-Z by textfold's order (and 200 names
//   in the index sort's bad case, as a std::sort with the same order gives
//   them); test tones and ids with no path left out and counted, an
//   unlisted queue entry written by its path; a name in use refused (ASCII
//   case-blind); the 201st refused; a random id that is listed, or whose
//   file or a kept tmp of it is there, drawn again; a full card leaving
//   nothing (a write, a sync, a close refused), a refused rename its tmp;
// - a power cut at every step of a create, the card as the next boot finds
//   it three ways: a listing shows no playlist or the whole one, never a
//   torn one, and no chain another name uses is freed;
// - a listing settling a cut create's tmp (whole: promoted; torn: removed);
//   counting headers that aren't a playlist's and files the card failed;
//   a header line past the line buffer listed, its name cut; ignoring
//   twins and other names; capped at 200, the block exactly that;
// - a playlist read whole by its id; missing, not whole, the card failing
//   (on its open, and on a read after every line but the last's end);
// - the tile's count, one pass with no file opened; names in any case.
// Run: pio test -e native -f test_playlist_files
#include "../support/FatModel.h"
#include "../support/FatModelFs.h"
#include "../support/CutFs.h"
#include "../support/FaultFs.h"

#include <unity.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "LibraryIndex.h"
#include "PlaylistFiles.h"
#include "PlaylistText.h"
#include "TextFold.h"
#include "TrackCatalog.h"

namespace {

namespace pf = playlistfiles;
using playlist::Made;

// ---- the hooks: a counting heap ----
struct Heap {
  static int live;
  static size_t lastBytes;
  static void* alloc(size_t bytes) {
    ++live;
    lastBytes = bytes;
    return std::malloc(bytes);
  }
  static void release(void* p) {
    if (!p) return;
    --live;
    std::free(p);
  }
};
int Heap::live = 0;
size_t Heap::lastBytes = 0;

playlist::Work gWork;

// ---- the folder over CutFs: the names it holds under /.player/playlists/ ----
class CutDir final : public pf::Dir {
public:
  explicit CutDir(cutfs::CutFs& fs, bool there = false) : fs_(fs), there_(there) {}
  Open open(const char* folder) override {
    ++opens;
    if (!there_) return Open::Missing;
    names_.clear();
    const std::string prefix = std::string(folder) + "/";
    for (const std::string& n : fs_.names()) {
      if (n.compare(0, prefix.size(), prefix) != 0) continue;
      const std::string rest = n.substr(prefix.size());
      if (rest.find('/') == std::string::npos) names_.push_back(rest);
    }
    at_ = 0;
    return Open::Ok;
  }
  Next next(char* name, size_t size) override {
    if (failNext >= 0 && nexts++ == failNext) return Next::Error;
    if (at_ >= names_.size()) return Next::End;
    std::snprintf(name, size, "%s", names_[at_++].c_str());
    return Next::Entry;
  }
  void close() override {}
  bool make(const char*) override {
    there_ = true;
    return true;
  }
  int opens = 0;
  long failNext = -1, nexts = 0;

private:
  cutfs::CutFs& fs_;
  bool there_;
  std::vector<std::string> names_;
  size_t at_ = 0;
};

// ---- the folder over the FatFs model ----
class ModelDir final : public pf::Dir {
public:
  Open open(const char* folder) override {
    ++opens;
    const FRESULT r = f_opendir(&dir_, fatmodel::path(0, folder[0] == '/' ? folder + 1 : folder).c_str());
    return r == FR_OK ? Open::Ok : r == FR_NO_PATH || r == FR_NO_FILE ? Open::Missing : Open::Error;
  }
  Next next(char* name, size_t size) override {
    ++nexts;
    for (;;) {
      if (f_readdir(&dir_, &info_) != FR_OK) return Next::Error;
      if (info_.fname[0] == 0) return Next::End;
      if (info_.fattrib & AM_DIR) continue;
      std::snprintf(name, size, "%s", info_.fname);
      return Next::Entry;
    }
  }
  void close() override { f_closedir(&dir_); }
  bool make(const char* folder) override {
    const FRESULT r = f_mkdir(fatmodel::path(0, folder[0] == '/' ? folder + 1 : folder).c_str());
    return r == FR_OK || r == FR_EXIST;
  }
  int opens = 0, nexts = 0;  // the calls made of it (the tile's count: one pass)

private:
  DIR dir_;
  FILINFO info_;
};

// A 4 GB FAT32 card (16 KB clusters) with /.player on it.
FATFS gFatFs;  // (static: a failed assertion jumps past ~FatCard, and FatFs keeps this pointer)
struct FatCard {
  fatmodel::RamDisk disk{8388608u};
  FatCard() {
    fatmodel::Drive& d = fatmodel::drive(0);
    d = fatmodel::Drive{};
    d.disk = &disk;
    TEST_ASSERT_EQUAL_INT(FR_OK, fatmodel::format(0, 16384));
    TEST_ASSERT_EQUAL_INT(FR_OK, fatmodel::mount(0, &gFatFs));
    TEST_ASSERT_EQUAL_INT(FR_OK, f_mkdir("0:/.player"));
  }
  ~FatCard() {
    f_mount(nullptr, "0:", 0);
    fatmodel::drive(0) = fatmodel::Drive{};
  }
};

// ---- the library ----
const char* const kFiles[] = {
    "/music/Daft Punk/Discovery/01 - One More Time.mp3",
    "/music/Daft Punk/Discovery/02 - Aerodynamic.mp3",
    "/music/Daft Punk/Discovery/03 - Digital Love.mp3",
    "/music/Kavinsky/OutRun/08 - Nightcall.mp3",
    "/music/Émilie Simon/Végétal/10 - Le voyage de Pénélope.mp3",
    "/music/Root Track.flac",
};

struct Library {
  LibraryIndex idx;
  TrackCatalog catalog{&idx};
  Library() {
    TEST_ASSERT_TRUE(idx.begin("/music"));
    for (const char* f : kFiles) TEST_ASSERT_EQUAL_INT(0, static_cast<int>(idx.addFile(f)));
    TEST_ASSERT_TRUE(idx.finish());
  }
  uint32_t id(int k) const { return catalog.find(kFiles[k]); }
};

std::map<uint32_t, uint32_t> gSeconds;
uint32_t secondsOf(void*, uint32_t id) {
  auto it = gSeconds.find(id);
  return it == gSeconds.end() ? 0 : it->second;
}

// The random ids a create draws, in order (0 past them).
struct Draws {
  std::vector<uint32_t> v;
  size_t at = 0;
  static uint32_t next(void* ctx) {
    auto* d = static_cast<Draws*>(ctx);
    return d->at < d->v.size() ? d->v[d->at++] : 0;
  }
};

std::string pathOf(uint32_t id) {
  pf::Paths p;
  TEST_ASSERT_TRUE(pf::paths(id, &p));
  return p.path;
}

std::vector<uint8_t> bytesOf(const std::string& s) { return std::vector<uint8_t>(s.begin(), s.end()); }

std::string header(uint32_t tracks, uint32_t seconds, uint32_t untimed, uint32_t seq, const char* name) {
  char line[256];
  std::snprintf(line, sizeof(line), "mstream-playlist 1 %u %u %u %u %s\n", static_cast<unsigned>(tracks),
                static_cast<unsigned>(seconds), static_cast<unsigned>(untimed), static_cast<unsigned>(seq), name);
  return line;
}

// A file's bytes through the file interface (either card).
std::string fileText(tagstore::Fs& fs, const std::string& path) {
  bool cardFailed = false;
  tagstore::File* f = fs.openRead(path.c_str(), &cardFailed);
  if (!f) return "(none)";
  std::string s(f->size(), '\0');
  if (!s.empty()) TEST_ASSERT_TRUE(f->read(0, &s[0], f->size()));
  fs.close(f);
  return s;
}

// The names under the folder (CutFs).
std::vector<std::string> folderNames(const cutfs::CutFs& fs) {
  std::vector<std::string> v;
  for (const std::string& n : fs.names()) {
    if (n.compare(0, 19, "/.player/playlists/") == 0) v.push_back(n.substr(19));
  }
  return v;
}

pf::Listed listOf(tagstore::Fs& fs, pf::Dir& dir, playlist::Catalogue** c) {
  return pf::list(fs, dir, gWork, Heap::alloc, Heap::release, c);
}

Made createIn(tagstore::Fs& fs, pf::Dir& dir, const playlist::Catalogue* listed, const char* name,
              const std::vector<uint32_t>& ids, const TrackCatalog& catalog, Draws& draws) {
  return pf::create(fs, dir, listed, name, ids.data(), static_cast<uint32_t>(ids.size()), catalog, secondsOf,
                    nullptr, Draws::next, &draws, gWork);
}

// 200 (or n) playlists put on the card directly, tiny headers, ids 1..n.
void putPlaylists(cutfs::CutFs& fs, uint32_t n) {
  for (uint32_t i = 1; i <= n; ++i) {
    char name[16];
    std::snprintf(name, sizeof(name), "P%03u", static_cast<unsigned>(i));
    fs.put(pathOf(i), bytesOf(header(0, 0, 0, i, name)));
  }
}

// Create and list on either card: the bytes, the listing, a second create.
void createThenList(tagstore::Fs& fs, pf::Dir& dir) {
  Library lib;
  gSeconds[lib.id(0)] = 100;
  gSeconds[lib.id(1)] = 200;
  playlist::Catalogue* c = nullptr;
  pf::Listed got = listOf(fs, dir, &c);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(pf::Listed::Got::NoFolder), static_cast<int>(got.got));
  TEST_ASSERT_NULL(c);
  Draws draws{{0x2a}};
  const Made m = createIn(fs, dir, nullptr, "Road trip", {lib.id(0), lib.id(3), lib.id(1)}, lib.catalog, draws);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::Ok), static_cast<int>(m.what));
  TEST_ASSERT_EQUAL_UINT32(0x2a, m.id);
  TEST_ASSERT_EQUAL_UINT32(3, m.tracks);
  TEST_ASSERT_EQUAL_UINT32(300, m.seconds);
  TEST_ASSERT_EQUAL_UINT32(1, m.untimed);
  TEST_ASSERT_EQUAL_UINT32(1, m.seq);
  const std::string want = header(3, 300, 1, 1, "Road trip") + kFiles[0] + "\n" + kFiles[3] + "\n" + kFiles[1] + "\n";
  TEST_ASSERT_EQUAL_STRING(want.c_str(), fileText(fs, "/.player/playlists/0000002a.txt").c_str());
  TEST_ASSERT_EQUAL_UINT32(want.size(), m.bytes);
  TEST_ASSERT_EQUAL_STRING("(none)", fileText(fs, "/.player/playlists/0000002a.tmp").c_str());

  got = listOf(fs, dir, &c);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(pf::Listed::Got::Ok), static_cast<int>(got.got));
  TEST_ASSERT_NOT_NULL(c);
  TEST_ASSERT_EQUAL_UINT32(1, c->count);
  TEST_ASSERT_EQUAL_UINT32(1, c->files);
  TEST_ASSERT_EQUAL_UINT32(0x2a, c->entries[0].id);
  TEST_ASSERT_EQUAL_UINT32(3, c->entries[0].tracks);
  TEST_ASSERT_EQUAL_UINT32(300, c->entries[0].seconds);
  TEST_ASSERT_EQUAL_UINT32(1, c->entries[0].untimed);
  TEST_ASSERT_EQUAL_UINT32(1, c->entries[0].seq);
  TEST_ASSERT_EQUAL_STRING("Road trip", c->entries[0].name);
  TEST_ASSERT_EQUAL_UINT32(1, c->maxSeq);
  TEST_ASSERT_EQUAL_UINT32(sizeof(playlist::Catalogue) + sizeof(playlist::Entry), c->bytes);

  // A second, empty: seq 2; listed A-Z after it.
  Draws more{{0x2b}};
  const Made m2 = createIn(fs, dir, c, "Kitchen", {}, lib.catalog, more);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::Ok), static_cast<int>(m2.what));
  TEST_ASSERT_EQUAL_UINT32(2, m2.seq);
  TEST_ASSERT_EQUAL_UINT32(0, m2.tracks);
  TEST_ASSERT_EQUAL_STRING(header(0, 0, 0, 2, "Kitchen").c_str(),
                           fileText(fs, "/.player/playlists/0000002b.txt").c_str());
  Heap::release(c);
  got = listOf(fs, dir, &c);
  TEST_ASSERT_EQUAL_UINT32(2, c->count);
  TEST_ASSERT_EQUAL_STRING("Kitchen", c->entries[0].name);
  TEST_ASSERT_EQUAL_STRING("Road trip", c->entries[1].name);
  TEST_ASSERT_EQUAL_UINT32(2, c->maxSeq);
  Heap::release(c);
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

}  // namespace

void setUp() {
  Heap::live = 0;
  Heap::lastBytes = 0;
  gSeconds.clear();
}
void tearDown() {}

void test_no_folder_lists_nothing() {
  {
    cutfs::CutFs fs;
    CutDir dir(fs);
    playlist::Catalogue before;
    playlist::Catalogue* c = &before;  // overwritten
    const pf::Listed got = listOf(fs, dir, &c);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(pf::Listed::Got::NoFolder), static_cast<int>(got.got));
    TEST_ASSERT_NULL(c);
    TEST_ASSERT_EQUAL_INT(0, Heap::live);
    uint32_t n = 7;
    TEST_ASSERT_TRUE(pf::count(dir, &n));
    TEST_ASSERT_EQUAL_UINT32(0, n);
  }
  {
    FatCard card;
    fatmodel::ModelFs fs;
    ModelDir dir;
    playlist::Catalogue* c = nullptr;
    const pf::Listed got = listOf(fs, dir, &c);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(pf::Listed::Got::NoFolder), static_cast<int>(got.got));
    TEST_ASSERT_NULL(c);
    TEST_ASSERT_EQUAL_INT(0, Heap::live);
    // A folder made and empty: a listing of none (its block, the count 0).
    TEST_ASSERT_TRUE(dir.make(playlist::kFolder));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(pf::Listed::Got::Ok), static_cast<int>(listOf(fs, dir, &c).got));
    TEST_ASSERT_NOT_NULL(c);
    TEST_ASSERT_EQUAL_UINT32(0, c->count);
    TEST_ASSERT_EQUAL_UINT32(sizeof(playlist::Catalogue), c->bytes);
    Heap::release(c);
    TEST_ASSERT_EQUAL_INT(0, Heap::live);
  }
}

void test_create_then_list() {
  {
    cutfs::CutFs fs;
    CutDir dir(fs);
    createThenList(fs, dir);
    TEST_ASSERT_TRUE(fs.violations.empty());
  }
  {
    FatCard card;
    fatmodel::ModelFs fs;
    ModelDir dir;
    createThenList(fs, dir);
  }
}

void test_create_sorts_a_to_z() {
  Library lib;
  cutfs::CutFs fs;
  CutDir dir(fs);
  Draws draws{{1, 2, 3, 4}};
  const char* const names[] = {"beta", "Alpha", "\xC3\x89mile", "zeta"};
  for (const char* n : names) {
    TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::Ok),
                          static_cast<int>(createIn(fs, dir, nullptr, n, {}, lib.catalog, draws).what));
  }
  playlist::Catalogue* c = nullptr;
  listOf(fs, dir, &c);
  TEST_ASSERT_EQUAL_UINT32(4, c->count);
  TEST_ASSERT_EQUAL_STRING("Alpha", c->entries[0].name);
  TEST_ASSERT_EQUAL_STRING("beta", c->entries[1].name);
  TEST_ASSERT_EQUAL_STRING("\xC3\x89mile", c->entries[2].name);
  TEST_ASSERT_EQUAL_STRING("zeta", c->entries[3].name);
  Heap::release(c);

  // 200 in the index sort's bad case (IdSort.h): byte-sorted names in the folder's order,
  // then a tail of lowercase and accented ones; and two names alike but for their ids.
  cutfs::CutFs big;
  CutDir bigDir(big, true);
  std::vector<playlist::Entry> want;
  for (uint32_t i = 1; i <= 200; ++i) {
    char name[32];
    if (i <= 150) {
      std::snprintf(name, sizeof(name), "%c%03u Mix", 'A' + static_cast<int>((i - 1) / 6), static_cast<unsigned>(i));
    } else if (i % 2) {
      std::snprintf(name, sizeof(name), "%c%03u mix", 'a' + static_cast<int>((i - 151) % 26), static_cast<unsigned>(i));
    } else {
      std::snprintf(name, sizeof(name), "\xC3\xA9%03u mix", static_cast<unsigned>(i % 7));  // "é00N mix": some alike
    }
    big.put(pathOf(i), bytesOf(header(0, 0, 0, i, name)));
    playlist::Entry e;
    e.id = i;
    std::snprintf(e.name, sizeof(e.name), "%s", name);
    want.push_back(e);
  }
  std::sort(want.begin(), want.end(), [](const playlist::Entry& a, const playlist::Entry& b) {
    const int k = textfold::compare(a.name, b.name);
    return k != 0 ? k < 0 : a.id < b.id;
  });
  const pf::Listed got = listOf(big, bigDir, &c);
  TEST_ASSERT_EQUAL_UINT32(200, got.listed);
  TEST_ASSERT_EQUAL_UINT32(200, c->count);
  for (uint32_t i = 0; i < 200; ++i) {
    TEST_ASSERT_EQUAL_UINT32(want[i].id, c->entries[i].id);
    TEST_ASSERT_EQUAL_STRING(want[i].name, c->entries[i].name);
  }
  Heap::release(c);
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

void test_create_leaves_tones_and_unknowns_out() {
  Library lib;
  TrackCatalog::Unlisted unlisted;
  const char* kept = "/music/Elsewhere/Kept/01 - By Its Path.mp3";
  const uint32_t byPath = unlisted.add(kept);
  TEST_ASSERT_TRUE(byPath >= TrackCatalog::kUnlisted);
  lib.catalog.setUnlisted(&unlisted);
  cutfs::CutFs fs;
  CutDir dir(fs);
  Draws draws{{0x51}};
  const uint32_t tone = TrackCatalog::kBuiltin;  // "tone:440"
  TEST_ASSERT_TRUE(TrackCatalog::isBuiltin(tone));
  const uint32_t noPath = 12345;  // not the library's, not built in, not unlisted
  gSeconds[lib.id(2)] = 60;
  const Made m = createIn(fs, dir, nullptr, "Mixed", {lib.id(2), tone, noPath, byPath}, lib.catalog, draws);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::Ok), static_cast<int>(m.what));
  TEST_ASSERT_EQUAL_UINT32(2, m.tracks);
  TEST_ASSERT_EQUAL_UINT32(1, m.tones);
  TEST_ASSERT_EQUAL_UINT32(1, m.unknown);
  TEST_ASSERT_EQUAL_UINT32(60, m.seconds);
  TEST_ASSERT_EQUAL_UINT32(1, m.untimed);  // the kept one's length isn't known
  const std::string want = header(2, 60, 1, 1, "Mixed") + kFiles[2] + "\n" + kept + "\n";
  TEST_ASSERT_EQUAL_STRING(want.c_str(), fileText(fs, pathOf(0x51)).c_str());
}

void test_create_refuses_a_name_in_use() {
  Library lib;
  cutfs::CutFs fs;
  CutDir dir(fs);
  Draws draws{{0x1f, 0x20, 0x21}};
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::Ok),
                        static_cast<int>(createIn(fs, dir, nullptr, "Road trip", {}, lib.catalog, draws).what));
  playlist::Catalogue* c = nullptr;
  listOf(fs, dir, &c);
  const Made taken = createIn(fs, dir, c, "road TRIP", {lib.id(0)}, lib.catalog, draws);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::Taken), static_cast<int>(taken.what));
  TEST_ASSERT_EQUAL_UINT32(0x1f, taken.id);  // the one that has the name
  TEST_ASSERT_EQUAL_UINT32(1, folderNames(fs).size());
  TEST_ASSERT_EQUAL_UINT32(1, draws.at);  // no id drawn for it
  const Made other = createIn(fs, dir, c, "R\xC3\xB3" "ad trip", {}, lib.catalog, draws);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::Ok), static_cast<int>(other.what));
  TEST_ASSERT_EQUAL_UINT32(2, folderNames(fs).size());
  // Names the store doesn't write.
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::Bad),
                        static_cast<int>(createIn(fs, dir, c, " Road", {}, lib.catalog, draws).what));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::Bad),
                        static_cast<int>(createIn(fs, dir, c, "", {}, lib.catalog, draws).what));
  Heap::release(c);
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

void test_create_refuses_past_200() {
  Library lib;
  cutfs::CutFs fs;
  CutDir dir(fs, true);
  putPlaylists(fs, 200);
  playlist::Catalogue* c = nullptr;
  listOf(fs, dir, &c);
  TEST_ASSERT_EQUAL_UINT32(200, c->files);
  Draws draws{{0x1000}};
  const Made m = createIn(fs, dir, c, "One more", {}, lib.catalog, draws);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::Full), static_cast<int>(m.what));
  TEST_ASSERT_EQUAL_UINT32(200, folderNames(fs).size());
  Heap::release(c);
  // 199: the 200th is made.
  cutfs::CutFs fewer;
  CutDir fewerDir(fewer, true);
  putPlaylists(fewer, 199);
  listOf(fewer, fewerDir, &c);
  Draws again{{0x1000}};
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::Ok),
                        static_cast<int>(createIn(fewer, fewerDir, c, "One more", {}, lib.catalog, again).what));
  Heap::release(c);
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

void test_create_draws_another_id() {
  Library lib;
  cutfs::CutFs fs;
  CutDir dir(fs, true);
  fs.put(pathOf(0x10), bytesOf(header(0, 0, 0, 1, "Listed")));
  fs.put(pathOf(0x20), bytesOf("not a playlist's header\n"));
  playlist::Catalogue* c = nullptr;
  const pf::Listed got = listOf(fs, dir, &c);
  TEST_ASSERT_EQUAL_UINT32(1, got.listed);
  TEST_ASSERT_EQUAL_UINT32(1, got.bad);
  // 0, a listed id, an id whose file is there (its header bad), then a free one (the high
  // bit masked off: step 3's).
  Draws draws{{0, 0x10, 0x80000020u, 0x80000030u}};
  const Made m = createIn(fs, dir, c, "New", {}, lib.catalog, draws);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::Ok), static_cast<int>(m.what));
  TEST_ASSERT_EQUAL_UINT32(0x30, m.id);
  TEST_ASSERT_EQUAL_UINT32(4, draws.at);
  TEST_ASSERT_EQUAL_STRING("not a playlist's header\n", fileText(fs, pathOf(0x20)).c_str());  // untouched
  // An id with no <id>.txt but its <id>.tmp (a listing kept it: no verdict, a refused rename,
  // past the 4 it settles; maybe a playlist's only copy): drawn again, the tmp untouched.
  const std::string kept = header(1, 0, 0, 2, "Kept") + kFiles[0] + "\n";
  fs.put("/.player/playlists/00000050.tmp", bytesOf(kept));
  Draws past{{0x50, 0x60}};
  const Made beside = createIn(fs, dir, c, "Beside", {}, lib.catalog, past);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::Ok), static_cast<int>(beside.what));
  TEST_ASSERT_EQUAL_UINT32(0x60, beside.id);
  TEST_ASSERT_EQUAL_UINT32(2, past.at);
  TEST_ASSERT_EQUAL_STRING(kept.c_str(), fileText(fs, "/.player/playlists/00000050.tmp").c_str());
  TEST_ASSERT_EQUAL_STRING("(none)", fileText(fs, pathOf(0x50)).c_str());
  // 16 draws, each taken: no id.
  Draws taken{std::vector<uint32_t>(16, 0x10)};
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::Failed),
                        static_cast<int>(createIn(fs, dir, c, "Newer", {}, lib.catalog, taken).what));
  TEST_ASSERT_EQUAL_UINT32(16, taken.at);
  // A question of the card it fails: nothing written.
  faultfs::FaultFs faulty(fs);
  faulty.noEntry.fail = 1;
  Draws one{{0x40}};
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::CardFailed),
                        static_cast<int>(createIn(faulty, dir, c, "Newest", {}, lib.catalog, one).what));
  TEST_ASSERT_EQUAL_STRING("(none)", fileText(fs, pathOf(0x40)).c_str());
  // ... and the tmp's question (the .txt's answered): the same.
  faulty.noEntry.skip = 1;
  faulty.noEntry.fail = 1;
  Draws two{{0x40}};
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::CardFailed),
                        static_cast<int>(createIn(faulty, dir, c, "Newest", {}, lib.catalog, two).what));
  TEST_ASSERT_EQUAL_STRING("(none)", fileText(fs, pathOf(0x40)).c_str());
  Heap::release(c);
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

void test_create_on_a_full_card() {
  Library lib;
  cutfs::CutFs fs;
  CutDir dir(fs, true);
  fs.refuse = true;
  Draws draws{{0x2a}};
  const Made m = createIn(fs, dir, nullptr, "Road trip", {lib.id(0), lib.id(1)}, lib.catalog, draws);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::Failed), static_cast<int>(m.what));
  TEST_ASSERT_EQUAL_UINT32(0, folderNames(fs).size());  // no tmp, no txt
  // A write, a sync, a close the card refuses (k 0-2): the tmp removed, nothing left. A rename
  // it refuses (k 3): the whole tmp kept.
  fs.refuse = false;
  for (int k = 0; k < 4; ++k) {
    faultfs::FaultFs faulty(fs);
    if (k == 0) faulty.noWrite.fail = 1;
    if (k == 1) faulty.noSync.fail = 1;
    if (k == 2) faulty.noClose.fail = 1;
    if (k == 3) faulty.noRename.fail = 1;
    Draws d{{0x2a}};
    const Made r = createIn(faulty, dir, nullptr, "Road trip", {lib.id(0), lib.id(1)}, lib.catalog, d);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::Failed), static_cast<int>(r.what));
    if (k < 3) {
      TEST_ASSERT_EQUAL_UINT32(0, folderNames(fs).size());
    } else {
      // The rename refused: the whole tmp stays, and the next listing promotes it.
      TEST_ASSERT_EQUAL_UINT32(1, folderNames(fs).size());
      playlist::Catalogue* c = nullptr;
      const pf::Listed got = listOf(fs, dir, &c);
      TEST_ASSERT_EQUAL_UINT32(1, got.promoted);
      TEST_ASSERT_EQUAL_UINT32(1, c->count);
      TEST_ASSERT_EQUAL_UINT32(0x2a, c->entries[0].id);
      Heap::release(c);
    }
  }
  TEST_ASSERT_TRUE(fs.violations.empty());
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// A power cut at every step of a create (open, the writes, the sync, the rename's two
// directory writes), the card as the next boot finds it three ways: a listing shows no
// playlist or the whole new one, never a torn one; no chain another name uses is freed;
// no tmp is left after it.
void test_create_cut_at_every_step() {
  Library lib;
  const cutfs::Variant variants[] = {cutfs::Variant::InOrder, cutfs::Variant::LoseUnsynced, cutfs::Variant::Torn};
  // Three tracks (one 4 KB piece), and 300 (several).
  std::vector<std::vector<uint32_t>> lists = {{lib.id(0), lib.id(3), lib.id(1)}, {}};
  for (int i = 0; i < 300; ++i) lists[1].push_back(lib.id(i % 6));
  for (const std::vector<uint32_t>& ids : lists) {
    // The steps of a whole create.
    long steps = 0;
    {
      cutfs::CutFs fs;
      CutDir dir(fs, true);
      Draws draws{{0x2a}};
      TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::Ok),
                            static_cast<int>(createIn(fs, dir, nullptr, "Road trip", ids, lib.catalog, draws).what));
      steps = fs.steps;
    }
    TEST_ASSERT_TRUE(steps >= 5);
    int whole = 0, none = 0;
    for (long k = 1; k <= steps; ++k) {
      cutfs::CutFs fs;
      CutDir dir(fs, true);
      fs.cutAt = k;
      Draws draws{{0x2a}};
      const Made m = createIn(fs, dir, nullptr, "Road trip", ids, lib.catalog, draws);
      TEST_ASSERT_TRUE(m.what != Made::What::Ok);
      for (cutfs::Variant v : variants) {
        cutfs::CutFs next = fs.reboot(v);
        CutDir nextDir(next, true);
        playlist::Catalogue* c = nullptr;
        const pf::Listed got = listOf(next, nextDir, &c);
        TEST_ASSERT_EQUAL_INT(static_cast<int>(pf::Listed::Got::Ok), static_cast<int>(got.got));
        char msg[64];
        std::snprintf(msg, sizeof(msg), "cut at step %ld of %ld, variant %d", k, steps, static_cast<int>(v));
        TEST_ASSERT_TRUE_MESSAGE(c->count <= 1, msg);
        if (c->count == 1) {
          ++whole;
          TEST_ASSERT_EQUAL_UINT32_MESSAGE(0x2a, c->entries[0].id, msg);
          TEST_ASSERT_EQUAL_UINT32_MESSAGE(ids.size(), c->entries[0].tracks, msg);
          playlist::Doc* doc = nullptr;
          const playlist::Read r = pf::load(next, 0x2a, lib.catalog, secondsOf, nullptr, 7, gWork, Heap::alloc,
                                            Heap::release, &doc);
          TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(playlist::Opened::Ok), static_cast<int>(r.got), msg);
          TEST_ASSERT_EQUAL_UINT32_MESSAGE(ids.size(), doc->shown, msg);
          for (size_t i = 0; i < ids.size(); ++i) TEST_ASSERT_EQUAL_UINT32_MESSAGE(ids[i], doc->ids[i], msg);
          Heap::release(doc);
        } else {
          ++none;
        }
        for (const std::string& n : folderNames(next)) {
          TEST_ASSERT_TRUE_MESSAGE(n.size() < 4 || n.compare(n.size() - 4, 4, ".tmp") != 0, msg);
        }
        TEST_ASSERT_TRUE_MESSAGE(fs.violations.empty(), msg);
        TEST_ASSERT_TRUE_MESSAGE(next.violations.empty(), msg);
        Heap::release(c);
      }
    }
    TEST_ASSERT_TRUE(whole > 0);
    TEST_ASSERT_TRUE(none > 0);
  }
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

void test_listing_settles_a_cut_create() {
  Library lib;
  cutfs::CutFs fs;
  CutDir dir(fs, true);
  const std::string body = std::string(kFiles[0]) + "\n" + kFiles[1] + "\n";
  fs.put("/.player/playlists/0000002a.tmp", bytesOf(header(2, 0, 0, 4, "Whole") + body));
  fs.put("/.player/playlists/0000002b.tmp", bytesOf(header(3, 0, 0, 5, "Torn") + body));
  playlist::Catalogue* c = nullptr;
  const pf::Listed got = listOf(fs, dir, &c);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(pf::Listed::Got::Ok), static_cast<int>(got.got));
  TEST_ASSERT_EQUAL_UINT32(2, got.tmps);
  TEST_ASSERT_EQUAL_UINT32(1, got.promoted);
  TEST_ASSERT_EQUAL_UINT32(1, got.files);
  TEST_ASSERT_EQUAL_UINT32(1, c->count);
  TEST_ASSERT_EQUAL_UINT32(0x2a, c->entries[0].id);
  TEST_ASSERT_EQUAL_STRING("Whole", c->entries[0].name);
  const std::vector<std::string> left = folderNames(fs);
  TEST_ASSERT_EQUAL_UINT32(1, left.size());
  TEST_ASSERT_EQUAL_STRING("0000002a.txt", left[0].c_str());
  Heap::release(c);
  // A tmp the card fails to read: no verdict, kept for the next listing.
  fs.put("/.player/playlists/0000002c.tmp", bytesOf(header(2, 0, 0, 6, "Unread") + body));
  faultfs::FaultFs faulty(fs);
  faulty.badPath = "/.player/playlists/0000002c.tmp";
  faulty.badTo = 1 << 20;
  faulty.bad.fail = -1;
  const pf::Listed again = listOf(faulty, dir, &c);
  TEST_ASSERT_EQUAL_UINT32(0, again.promoted);
  TEST_ASSERT_EQUAL_UINT32(1, c->count);
  TEST_ASSERT_EQUAL_UINT32(2, folderNames(fs).size());  // the tmp kept
  Heap::release(c);
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

void test_listing_counts_bad_and_unread() {
  cutfs::CutFs fs;
  CutDir dir(fs, true);
  fs.put(pathOf(1), bytesOf(header(0, 0, 0, 1, "Good")));
  fs.put(pathOf(2), bytesOf("mstream-queue 1 0 -1 0\n"));
  fs.put(pathOf(3), bytesOf(header(0, 0, 0, 3, "Unread")));
  fs.put("/.player/playlists/00000001.xl1", bytesOf(header(0, 0, 0, 9, "Twin")));
  fs.put("/.player/playlists/notes.txt", bytesOf(header(0, 0, 0, 9, "Other")));
  fs.put("/.player/playlists/00000004.bak", bytesOf(header(0, 0, 0, 9, "Other")));
  fs.put("/.player/playlists/00000000.txt", bytesOf(header(0, 0, 0, 9, "Zero")));
  faultfs::FaultFs faulty(fs);
  faulty.badPath = pathOf(3);
  faulty.badTo = 1 << 20;
  faulty.bad.fail = -1;
  playlist::Catalogue* c = nullptr;
  const pf::Listed got = listOf(faulty, dir, &c);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(pf::Listed::Got::Ok), static_cast<int>(got.got));
  TEST_ASSERT_EQUAL_UINT32(3, got.files);
  TEST_ASSERT_EQUAL_UINT32(1, got.listed);
  TEST_ASSERT_EQUAL_UINT32(1, got.bad);
  TEST_ASSERT_EQUAL_UINT32(1, got.unread);
  TEST_ASSERT_EQUAL_UINT32(3, c->files);
  TEST_ASSERT_EQUAL_UINT32(1, c->count);
  TEST_ASSERT_EQUAL_UINT32(1, c->bad);
  TEST_ASSERT_EQUAL_UINT32(1, c->unread);
  TEST_ASSERT_EQUAL_STRING("Good", c->entries[0].name);
  Heap::release(c);
  // The folder's reading failing: the card failed, nothing held.
  dir.nexts = 0;
  dir.failNext = 2;
  TEST_ASSERT_EQUAL_INT(static_cast<int>(pf::Listed::Got::CardFailed), static_cast<int>(listOf(fs, dir, &c).got));
  TEST_ASSERT_NULL(c);
  dir.nexts = 0;
  dir.failNext = 10;  // in pass 2
  TEST_ASSERT_EQUAL_INT(static_cast<int>(pf::Listed::Got::CardFailed), static_cast<int>(listOf(fs, dir, &c).got));
  TEST_ASSERT_NULL(c);
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// A header line longer than the line buffer (a computer's 80-letter name: 267 bytes): listed,
// its name cut to 63 bytes as any long one, not counted bad.
void test_listing_reads_a_long_header() {
  cutfs::CutFs fs;
  CutDir dir(fs, true);
  std::string name;
  for (int i = 0; i < 80; ++i) name += "\xE4\xB8\xAD";  // 中
  const std::string head = "mstream-playlist 1 1 0 0 1 " + name + "\n";  // (header()'s buffer is 256)
  TEST_ASSERT_TRUE(head.size() > sizeof(gWork.line));
  fs.put(pathOf(0x2a), bytesOf(head + kFiles[0] + "\n"));
  playlist::Catalogue* c = nullptr;
  const pf::Listed got = listOf(fs, dir, &c);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(pf::Listed::Got::Ok), static_cast<int>(got.got));
  TEST_ASSERT_EQUAL_UINT32(1, got.listed);
  TEST_ASSERT_EQUAL_UINT32(0, got.bad);
  TEST_ASSERT_EQUAL_UINT32(1, c->entries[0].tracks);
  TEST_ASSERT_EQUAL_STRING(name.substr(0, 63).c_str(), c->entries[0].name);
  Heap::release(c);
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

void test_listing_caps_at_200() {
  cutfs::CutFs fs;
  CutDir dir(fs, true);
  putPlaylists(fs, 210);
  playlist::Catalogue* c = nullptr;
  const pf::Listed got = listOf(fs, dir, &c);
  TEST_ASSERT_EQUAL_UINT32(210, got.files);
  TEST_ASSERT_EQUAL_UINT32(200, got.listed);
  TEST_ASSERT_EQUAL_UINT32(10, got.capped);
  TEST_ASSERT_EQUAL_UINT32(200, c->count);
  TEST_ASSERT_EQUAL_UINT32(210, c->files);
  TEST_ASSERT_EQUAL_UINT32(sizeof(playlist::Catalogue) + 200 * sizeof(playlist::Entry), Heap::lastBytes);
  TEST_ASSERT_EQUAL_UINT32(sizeof(playlist::Catalogue) + 200 * sizeof(playlist::Entry), c->bytes);
  Heap::release(c);
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

void test_load_reads_whole() {
  Library lib;
  cutfs::CutFs fs;
  CutDir dir(fs);
  Draws draws{{0x2a}};
  gSeconds[lib.id(4)] = 30;
  createIn(fs, dir, nullptr, "Road trip", {lib.id(4), lib.id(5)}, lib.catalog, draws);
  playlist::Doc* doc = nullptr;
  const playlist::Read r =
      pf::load(fs, 0x2a, lib.catalog, secondsOf, nullptr, 0x1234, gWork, Heap::alloc, Heap::release, &doc);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Opened::Ok), static_cast<int>(r.got));
  TEST_ASSERT_EQUAL_UINT32(0x2a, doc->id);
  TEST_ASSERT_EQUAL_UINT64(0x1234, doc->stamp);
  TEST_ASSERT_EQUAL_UINT32(1, doc->seq);
  TEST_ASSERT_EQUAL_UINT32(2, doc->shown);
  TEST_ASSERT_EQUAL_UINT32(lib.id(4), doc->ids[0]);
  TEST_ASSERT_EQUAL_UINT32(lib.id(5), doc->ids[1]);
  TEST_ASSERT_EQUAL_UINT32(30, doc->knownS);
  TEST_ASSERT_EQUAL_UINT32(1, doc->untimed);
  TEST_ASSERT_EQUAL_STRING("Road trip", doc->name);
  TEST_ASSERT_EQUAL_UINT32(sizeof(playlist::Doc) + 2 * 4, doc->bytes);
  Heap::release(doc);
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

void test_load_missing() {
  Library lib;
  cutfs::CutFs fs;
  playlist::Doc* doc = nullptr;
  playlist::Read r = pf::load(fs, 0x2a, lib.catalog, secondsOf, nullptr, 0, gWork, Heap::alloc, Heap::release, &doc);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Opened::Missing), static_cast<int>(r.got));
  TEST_ASSERT_NULL(doc);
  r = pf::load(fs, 0, lib.catalog, secondsOf, nullptr, 0, gWork, Heap::alloc, Heap::release, &doc);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Opened::Missing), static_cast<int>(r.got));
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

void test_load_not_whole() {
  Library lib;
  cutfs::CutFs fs;
  fs.put(pathOf(0x2a), bytesOf(header(3, 0, 0, 1, "Short") + kFiles[0] + "\n"));
  fs.put(pathOf(0x2b), bytesOf("not a playlist\n"));
  playlist::Doc* doc = nullptr;
  playlist::Read r = pf::load(fs, 0x2a, lib.catalog, secondsOf, nullptr, 0, gWork, Heap::alloc, Heap::release, &doc);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Opened::NotWhole), static_cast<int>(r.got));
  TEST_ASSERT_EQUAL_UINT32(1, r.lines);
  TEST_ASSERT_EQUAL_UINT32(3, r.said);
  TEST_ASSERT_NULL(doc);
  r = pf::load(fs, 0x2b, lib.catalog, secondsOf, nullptr, 0, gWork, Heap::alloc, Heap::release, &doc);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Opened::Bad), static_cast<int>(r.got));
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

void test_load_card_failed() {
  Library lib;
  cutfs::CutFs fs;
  // 285 bytes: the first 256-byte read holds the header, four whole lines and the fifth's
  // start; the second, of its end, fails.
  std::string text = header(5, 0, 0, 1, "Five");
  for (int k = 0; k < 5; ++k) text += std::string(kFiles[k]) + "\n";
  TEST_ASSERT_TRUE(text.size() - 4 > sizeof(gWork.chunk));
  TEST_ASSERT_TRUE(text.size() - std::strlen(kFiles[4]) - 1 < sizeof(gWork.chunk));
  fs.put(pathOf(0x2a), bytesOf(text));
  playlist::Doc* doc = nullptr;
  {
    faultfs::FaultFs faulty(fs);  // a read of its last bytes fails
    faulty.badPath = pathOf(0x2a);
    faulty.badFrom = static_cast<uint32_t>(text.size() - 4);
    faulty.badTo = static_cast<uint32_t>(text.size());
    faulty.bad.fail = -1;
    const playlist::Read r =
        pf::load(faulty, 0x2a, lib.catalog, secondsOf, nullptr, 0, gWork, Heap::alloc, Heap::release, &doc);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Opened::CardFailed), static_cast<int>(r.got));
    // Past the header: every line counted (the last one cut by the failed read), so only the
    // read's failure says the file wasn't read whole.
    TEST_ASSERT_EQUAL_UINT32(5, r.said);
    TEST_ASSERT_EQUAL_UINT32(5, r.lines);
    TEST_ASSERT_NULL(doc);
  }
  {
    fs.faultPrefix = pathOf(0x2a);  // its open fails
    fs.faultFrom = 0;
    const playlist::Read r =
        pf::load(fs, 0x2a, lib.catalog, secondsOf, nullptr, 0, gWork, Heap::alloc, Heap::release, &doc);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Opened::CardFailed), static_cast<int>(r.got));
    TEST_ASSERT_NULL(doc);
  }
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// The view tile's count: the folder's names, no file opened.
void test_count_is_one_pass() {
  Library lib;
  FatCard card;
  fatmodel::ModelFs fs;
  ModelDir dir;
  for (uint32_t i = 1; i <= 5; ++i) {
    Draws draws{{i}};
    char name[16];
    std::snprintf(name, sizeof(name), "List %u", static_cast<unsigned>(i));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::Ok),
                          static_cast<int>(createIn(fs, dir, nullptr, name, {lib.id(0)}, lib.catalog, draws).what));
  }
  // One pass: the folder opened once, its names read once (5 and the end). No
  // file opened: count() takes no Fs (its signature says so).
  dir.opens = dir.nexts = 0;
  uint32_t n = 0;
  TEST_ASSERT_TRUE(pf::count(dir, &n));
  TEST_ASSERT_EQUAL_UINT32(5, n);
  TEST_ASSERT_EQUAL_INT(1, dir.opens);
  TEST_ASSERT_EQUAL_INT(6, dir.nexts);
  // The folder's reading failing: not known.
  cutfs::CutFs cut;
  CutDir cutDir(cut, true);
  putPlaylists(cut, 3);
  cutDir.failNext = 1;
  TEST_ASSERT_FALSE(pf::count(cutDir, &n));
  TEST_ASSERT_EQUAL_INT(1, cutDir.opens);
  cutDir.failNext = -1;
  TEST_ASSERT_TRUE(pf::count(cutDir, &n));
  TEST_ASSERT_EQUAL_UINT32(3, n);
  TEST_ASSERT_EQUAL_INT(2, cutDir.opens);
}

void test_names_any_case() {
  uint32_t id = 0;
  pf::Kind kind = pf::Kind::Other;
  TEST_ASSERT_TRUE(pf::idOf("0000002A.TXT", &id, &kind));
  TEST_ASSERT_EQUAL_UINT32(0x2a, id);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(pf::Kind::Txt), static_cast<int>(kind));
  TEST_ASSERT_TRUE(pf::idOf("7fffffff.tmp", &id, &kind));
  TEST_ASSERT_EQUAL_UINT32(0x7fffffff, id);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(pf::Kind::Tmp), static_cast<int>(kind));
  TEST_ASSERT_TRUE(pf::idOf("0000002a.XL9", &id, &kind));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(pf::Kind::Twin), static_cast<int>(kind));
  const char* const others[] = {"80000000.txt", "00000000.txt", "0000002a.xl0", "0000002g.txt", "000002a.txt",
                                "0000002a.txt.bak", "0000002a_txt", "notes.txt", ""};
  for (const char* o : others) {
    TEST_ASSERT_FALSE_MESSAGE(pf::idOf(o, &id, &kind), o);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(pf::Kind::Other), static_cast<int>(kind));
  }
  pf::Paths p;
  TEST_ASSERT_TRUE(pf::paths(0x2a, &p));
  TEST_ASSERT_EQUAL_STRING("/.player/playlists/0000002a.txt", p.path);
  TEST_ASSERT_EQUAL_STRING("/.player/playlists/0000002a.tmp", p.tmp);
  TEST_ASSERT_EQUAL_STRING("/.player/playlists/0000002a", p.stem);
  TEST_ASSERT_TRUE(pf::paths(0x7fffffff, &p));
  TEST_ASSERT_EQUAL_STRING("/.player/playlists/7fffffff.txt", p.path);
  TEST_ASSERT_FALSE(pf::paths(0, &p));
  TEST_ASSERT_FALSE(pf::paths(0x80000000u, &p));

  // On FAT: a computer's upper-cased name, listed by its id and read.
  FatCard card;
  fatmodel::ModelFs fs;
  ModelDir dir;
  TEST_ASSERT_TRUE(dir.make(playlist::kFolder));
  tagstore::File* f = fs.open("/.player/playlists/0000002A.TXT", tagstore::Fs::Mode::Create);
  TEST_ASSERT_NOT_NULL(f);
  const std::string h = header(0, 0, 0, 3, "Shouting");
  TEST_ASSERT_TRUE(f->write(0, h.data(), static_cast<uint32_t>(h.size())));
  TEST_ASSERT_TRUE(fs.close(f));
  playlist::Catalogue* c = nullptr;
  const pf::Listed got = listOf(fs, dir, &c);
  TEST_ASSERT_EQUAL_UINT32(1, got.listed);
  TEST_ASSERT_EQUAL_UINT32(0x2a, c->entries[0].id);
  TEST_ASSERT_EQUAL_STRING("Shouting", c->entries[0].name);
  Heap::release(c);
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_no_folder_lists_nothing);
  RUN_TEST(test_create_then_list);
  RUN_TEST(test_create_sorts_a_to_z);
  RUN_TEST(test_create_leaves_tones_and_unknowns_out);
  RUN_TEST(test_create_refuses_a_name_in_use);
  RUN_TEST(test_create_refuses_past_200);
  RUN_TEST(test_create_draws_another_id);
  RUN_TEST(test_create_on_a_full_card);
  RUN_TEST(test_create_cut_at_every_step);
  RUN_TEST(test_listing_settles_a_cut_create);
  RUN_TEST(test_listing_counts_bad_and_unread);
  RUN_TEST(test_listing_reads_a_long_header);
  RUN_TEST(test_listing_caps_at_200);
  RUN_TEST(test_load_reads_whole);
  RUN_TEST(test_load_missing);
  RUN_TEST(test_load_not_whole);
  RUN_TEST(test_load_card_failed);
  RUN_TEST(test_count_is_one_pass);
  RUN_TEST(test_names_any_case);
  return UNITY_END();
}
