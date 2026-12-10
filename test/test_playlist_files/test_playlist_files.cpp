// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// Host tests for the playlists' folder (lib/core PlaylistFiles; the
// playlists steps 2a, 2b and 2c), on a card in memory that can lose its power at any
// step (CutFs, FaultFs) and on the host FatFs model (ChaN's FatFs as the
// Core2 builds it, test/support/FatModel.h), over test/support/PlaylistFixtures.h:
// - no folder: nothing listed, no block; a create makes it;
// - a create: the file's bytes exactly its header and paths, listed back
//   with its counts; seq counted up; A-Z by textfold's order (and 200 names
//   in the index sort's bad case, as a std::sort with the same order gives
//   them); test tones and ids with no path left out and counted, an
//   unlisted queue entry written by its path; a name in use refused (ASCII
//   case-blind, both names trimmed: takenBy(), its own id excepted); the
//   201st refused; a random id that is listed, or whose file, a kept tmp or
//   a deleted playlist's .del of it is there, drawn again; its header's
//   length reported; a full card leaving nothing (a write, a sync, a close
//   refused), a refused rename its tmp;
// - a power cut at every step of a create, the card as the next boot finds
//   it three ways: a listing shows no playlist or the whole one, never a
//   torn one, and no chain another name uses is freed;
// - a listing settling a cut create's tmp (whole: promoted; torn: removed);
//   counting headers that aren't a playlist's and files the card failed;
//   a header line past the line buffer listed, its name cut; ignoring
//   other names, counting twins; capped at 200, the block exactly that;
//   the playlist picker's order (the last added to first among those
//   holding tracks, then the rest A-Z);
// - a playlist read whole by its id; missing, not whole, the card failing
//   (on its open, and on a read after every line but the last's end);
// - the tile's count, one pass with no file opened; names in any case;
// - an add: the old file's bytes kept (lines the library doesn't list,
//   "\r\n", a long line, no last "\n": one added), a new header and seq, the
//   new paths after; tracks already in it left out by their exact path (a
//   forced hash collision never drops one), repeats of a new one both in;
//   the 5,000 cap; nothing new or tones only: nothing written; a file it
//   can't read refused before any write; a computer's header rewritten
//   canonical; a failing card (each call refused in turn) leaving the old
//   file or the whole new one; a power cut at every step, a twin's chain
//   included, the next boot finding the old file or the new one, whole; a
//   leftover tmp settled first;
// - its Undo: the file byte for byte as before (no cluster lost on FAT), only
//   while the file is as the add left it; a cut at every step and a failing
//   card leaving the added file or the restored one, whole; a name written in
//   place of the file's (a rename's Undo);
// - a delete: the file put aside as <id>.del (a leftover tmp settled first, a
//   stale .del retired) and back by its Undo byte for byte (no cluster lost
//   on FAT); the listings purge every .del but the one the Undo record keeps
//   (4 a listing; one on its playlist's chain moved to a twin; one whose
//   retire fails left); a cut at every step of either, three ways: the
//   playlist whole, or gone (or its .del kept), never a chain freed; a
//   failing card, a rename cut half way settled at once; such a half rename
//   (or a computer's .del) beside a live file retired by the next write
//   before any listing (on FAT: the free clusters as the files' chains say);
//   the picker's New taken back only while the file is as made.
// Run: pio test -e native -f test_playlist_files
#include "../support/PlaylistFixtures.h"

#include <unity.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "LibraryIndex.h"
#include "PlaylistFiles.h"
#include "PlaylistText.h"
#include "TextFold.h"
#include "TrackCatalog.h"

using namespace plfix;

namespace {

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
  TEST_ASSERT_EQUAL_UINT32(sizeof(playlist::Catalogue) + sizeof(playlist::Entry) + 1, c->bytes);
  TEST_ASSERT_EQUAL_UINT8(0, c->recent[0]);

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

// FNV-1a 32 (the add's lookup hash, for a collision made on purpose).
uint32_t fnv32(const std::string& s) {
  uint32_t h = 2166136261u;
  for (const char ch : s) {
    h ^= static_cast<uint8_t>(ch);
    h *= 16777619u;
  }
  return h;
}

// Two paths with one FNV-1a 32 hash: a birthday search over "/music/c/<n>.mp3" (about 2^17 names).
std::pair<std::string, std::string> collidingPaths() {
  std::unordered_map<uint32_t, uint32_t> seen;
  char p[40];
  for (uint32_t n = 0; n < (1u << 22); ++n) {
    std::snprintf(p, sizeof(p), "/music/c/%u.mp3", static_cast<unsigned>(n));
    const uint32_t h = fnv32(p);
    const auto it = seen.find(h);
    if (it != seen.end()) {
      char q[40];
      std::snprintf(q, sizeof(q), "/music/c/%u.mp3", static_cast<unsigned>(it->second));
      return {q, p};
    }
    seen.emplace(h, n);
  }
  TEST_FAIL_MESSAGE("no two names of one hash");
  return {};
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
    TEST_ASSERT_NULL(c->recent);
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
  TEST_ASSERT_EQUAL_UINT32(1, got.twins);  // 00000001.xl1: counted, not listed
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
  // Failing after pass 2 read the twin: no part count of them reported.
  dir.nexts = 0;
  dir.failNext = 11;
  const pf::Listed cut = listOf(fs, dir, &c);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(pf::Listed::Got::CardFailed), static_cast<int>(cut.got));
  TEST_ASSERT_EQUAL_UINT32(0, cut.twins);
  TEST_ASSERT_NULL(c);
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
  // A folder of bad files only: a list of 0 that still has the picker's order (its byte 0).
  cutfs::CutFs badOnly;
  CutDir badDir(badOnly, true);
  badOnly.put(pathOf(2), bytesOf("mstream-queue 1 0 -1 0\n"));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(pf::Listed::Got::Ok), static_cast<int>(listOf(badOnly, badDir, &c).got));
  TEST_ASSERT_EQUAL_UINT32(0, c->count);
  TEST_ASSERT_EQUAL_UINT32(1, c->bad);
  TEST_ASSERT_NOT_NULL(c->recent);
  Heap::release(c);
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
  TEST_ASSERT_EQUAL_UINT32(sizeof(playlist::Catalogue) + 200 * (sizeof(playlist::Entry) + 1), Heap::lastBytes);
  TEST_ASSERT_EQUAL_UINT32(sizeof(playlist::Catalogue) + 200 * (sizeof(playlist::Entry) + 1), c->bytes);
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
  TEST_ASSERT_EQUAL_UINT32(playlist::docBytes(2), doc->bytes);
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
  // A deleted playlist put aside for its Undo.
  for (const char* del : {"0000002a.del", "0000002A.DEL"}) {
    id = 0;
    TEST_ASSERT_TRUE_MESSAGE(pf::idOf(del, &id, &kind), del);
    TEST_ASSERT_EQUAL_UINT32(0x2a, id);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(pf::Kind::Del), static_cast<int>(kind));
  }
  char del[40];
  TEST_ASSERT_TRUE(pf::trashPath(0x2a, del, sizeof(del)));
  TEST_ASSERT_EQUAL_STRING("/.player/playlists/0000002a.del", del);
  TEST_ASSERT_FALSE(pf::trashPath(0, del, sizeof(del)));
  TEST_ASSERT_FALSE(pf::trashPath(0x80000000u, del, sizeof(del)));
  TEST_ASSERT_FALSE(pf::trashPath(0x2a, del, 31));  // no room for its NUL
  const char* const others[] = {"80000000.txt", "00000000.txt", "0000002a.xl0", "0000002g.txt", "000002a.txt",
                                "0000002a.txt.bak", "0000002a_txt", "notes.txt", "",
                                "0000002a.dell", "0000002a.de", "00000000.del"};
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

// ---- the playlist picker's order ----

// The last added to first (seq descending among the playlists holding tracks), then the rest A-Z:
// an empty playlist, whatever its seq, and a computer's of seq 0 after every one added to.
void test_listing_orders_recent() {
  Library lib;
  cutfs::CutFs fs;
  CutDir dir(fs, true);
  struct Put {
    uint32_t id, seq, tracks;
    const char* name;
  };
  const Put puts[] = {{1, 3, 2, "Kitchen"}, {2, 9, 5, "Road trip"}, {3, 1, 1, "Alpha"},
                      {4, 9, 3, "Morning"}, {5, 0, 4, "Zed"},       {6, 12, 0, "Beach"}};
  for (const Put& q : puts) {
    std::string text = header(q.tracks, 0, q.tracks, q.seq, q.name);
    for (uint32_t i = 0; i < q.tracks; ++i) text += std::string(kFiles[i % 6]) + "\n";
    fs.put(pathOf(q.id), bytesOf(text));
  }
  fs.put("/.player/playlists/00000001.xl1", bytesOf(header(0, 0, 0, 2, "Twin")));
  playlist::Catalogue* c = nullptr;
  pf::Listed got = listOf(fs, dir, &c);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(pf::Listed::Got::Ok), static_cast<int>(got.got));
  TEST_ASSERT_EQUAL_UINT32(6, c->count);
  TEST_ASSERT_EQUAL_UINT32(1, got.twins);  // counted, not listed
  TEST_ASSERT_EQUAL_UINT32(6, got.files);
  TEST_ASSERT_EQUAL_UINT32(sizeof(playlist::Catalogue) + 6 * (sizeof(playlist::Entry) + 1), c->bytes);
  TEST_ASSERT_TRUE(c->recent == reinterpret_cast<uint8_t*>(c->entries + 6));  // in the block, after the entries
  const char* const want[] = {"Morning", "Road trip", "Kitchen", "Alpha", "Beach", "Zed"};
  for (int i = 0; i < 6; ++i) TEST_ASSERT_EQUAL_STRING(want[i], c->entries[c->recent[i]].name);
  TEST_ASSERT_EQUAL_STRING("Alpha", c->entries[0].name);  // the entries themselves A-Z
  TEST_ASSERT_EQUAL_UINT32(12, c->maxSeq);

  // An add to the empty one: it was added to last, so it comes first.
  const Added a = addTo(fs, c, 6, {lib.id(0)}, lib.catalog);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Added::What::Ok), static_cast<int>(a.what));
  TEST_ASSERT_EQUAL_UINT32(13, a.seq);
  Heap::release(c);
  got = listOf(fs, dir, &c);
  TEST_ASSERT_EQUAL_STRING("Beach", c->entries[c->recent[0]].name);
  TEST_ASSERT_EQUAL_STRING("Morning", c->entries[c->recent[1]].name);
  TEST_ASSERT_EQUAL_STRING("Zed", c->entries[c->recent[5]].name);
  Heap::release(c);
  TEST_ASSERT_TRUE(fs.violations.empty());
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// ---- an add ----

// The old file's bytes kept (every odd line), the new header (count, time, seq past the listing's),
// the new paths after: on either card.
void addAppends(tagstore::Fs& fs, pf::Dir& dir, cutfs::CutFs* cut) {
  Library lib;
  gSeconds[lib.id(0)] = 100;  // id(3)'s not known
  const std::string body = oddBody();
  const std::string old = header(6, 500, 3, 2, "Road trip") + body;
  if (cut) {
    cut->put(pathOf(0x2a), bytesOf(old));
    cut->put(pathOf(0x2b), bytesOf(header(0, 0, 0, 4, "Kitchen")));
  } else {
    TEST_ASSERT_TRUE(dir.make(playlist::kFolder));
    writeFile(fs, pathOf(0x2a), old);
    writeFile(fs, pathOf(0x2b), header(0, 0, 0, 4, "Kitchen"));
  }
  playlist::Catalogue* c = nullptr;
  listOf(fs, dir, &c);
  TEST_ASSERT_EQUAL_UINT32(2, c->count);
  TEST_ASSERT_EQUAL_UINT32(4, c->maxSeq);
  if (cut) cut->peakOpen = cut->openNow;
  pf::AddUndo u;
  const Added a = addTo(fs, c, 0x2a, {lib.id(0), lib.id(3)}, lib.catalog, &u);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Added::What::Ok), static_cast<int>(a.what));
  TEST_ASSERT_EQUAL_UINT32(0x2a, a.id);
  TEST_ASSERT_TRUE(a.touched);
  TEST_ASSERT_EQUAL_UINT32(2, a.offered);
  TEST_ASSERT_EQUAL_UINT32(2, a.added);
  TEST_ASSERT_EQUAL_UINT32(0, a.already);
  TEST_ASSERT_EQUAL_UINT32(0, a.tones);
  TEST_ASSERT_EQUAL_UINT32(0, a.unknown);
  TEST_ASSERT_EQUAL_UINT32(0, a.capped);
  TEST_ASSERT_EQUAL_UINT32(0, a.twins);
  TEST_ASSERT_EQUAL_UINT32(8, a.tracks);
  TEST_ASSERT_EQUAL_UINT32(600, a.seconds);
  TEST_ASSERT_EQUAL_UINT32(4, a.untimed);
  TEST_ASSERT_EQUAL_UINT32(5, a.seq);  // past the listing's 4 (the file's own: 2)
  TEST_ASSERT_EQUAL_STRING("Road trip", a.name);
  const std::string head = header(8, 600, 4, 5, "Road trip");
  const std::string want = head + body + "\n" + kFiles[0] + "\n" + kFiles[3] + "\n";
  const std::string now = fileText(fs, pathOf(0x2a));
  TEST_ASSERT_TRUE(now == want);
  TEST_ASSERT_EQUAL_UINT32(want.size(), a.bytes);
  TEST_ASSERT_EQUAL_STRING("(none)", fileText(fs, "/.player/playlists/0000002a.tmp").c_str());
  if (cut) TEST_ASSERT_EQUAL_UINT32(2, cut->peakOpen);  // the old file read while the tmp is written
  // What puts it back.
  TEST_ASSERT_EQUAL_UINT32(0x2a, u.id);
  TEST_ASSERT_EQUAL_UINT32(6, u.oldTracks);
  TEST_ASSERT_EQUAL_UINT32(500, u.oldSeconds);
  TEST_ASSERT_EQUAL_UINT32(3, u.oldUntimed);
  TEST_ASSERT_EQUAL_UINT32(2, u.oldSeq);
  TEST_ASSERT_EQUAL_UINT32(body.size() + 1, u.oldBody);  // its last line's "\n" in
  TEST_ASSERT_EQUAL_UINT32(head.size(), u.newHeader);
  TEST_ASSERT_EQUAL_UINT32(want.size(), u.newBytes);
  TEST_ASSERT_EQUAL_UINT32(5, u.newSeq);
  TEST_ASSERT_EQUAL_UINT32(8, u.newTracks);
  // The page reads it whole: the old library tracks, then the two.
  playlist::Doc* doc = nullptr;
  const playlist::Read r =
      pf::load(fs, 0x2a, lib.catalog, secondsOf, nullptr, 0, gWork, Heap::alloc, Heap::release, &doc);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Opened::Ok), static_cast<int>(r.got));
  TEST_ASSERT_EQUAL_UINT32(8, doc->lines);
  TEST_ASSERT_EQUAL_UINT32(4, doc->shown);
  TEST_ASSERT_EQUAL_UINT32(4, doc->hidden);
  TEST_ASSERT_EQUAL_UINT32(lib.id(1), doc->ids[0]);
  TEST_ASSERT_EQUAL_UINT32(lib.id(2), doc->ids[1]);
  TEST_ASSERT_EQUAL_UINT32(lib.id(0), doc->ids[2]);
  TEST_ASSERT_EQUAL_UINT32(lib.id(3), doc->ids[3]);
  Heap::release(doc);
  Heap::release(c);
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

void test_add_appends() {
  {
    cutfs::CutFs fs;
    CutDir dir(fs, true);
    addAppends(fs, dir, &fs);
    TEST_ASSERT_TRUE(fs.violations.empty());
  }
  {
    FatCard card;
    fatmodel::ModelFs fs;
    ModelDir dir;
    addAppends(fs, dir, nullptr);
  }
}

// Tracks already in it left out by their exact path, in the ids' order; two of one new track
// both go. A hash collision never drops a track: every hit is the path's bytes.
void test_add_dedupes_by_path() {
  Library lib;
  cutfs::CutFs fs;
  CutDir dir(fs);
  Draws draws{{0x2a}};
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::Ok),
                        static_cast<int>(createIn(fs, dir, nullptr, "Mix", {lib.id(0), lib.id(3)}, lib.catalog,
                                                  draws).what));
  const Added a = addTo(fs, nullptr, 0x2a, {lib.id(0), lib.id(1), lib.id(1), lib.id(3), lib.id(2)}, lib.catalog);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Added::What::Ok), static_cast<int>(a.what));
  TEST_ASSERT_EQUAL_UINT32(3, a.added);
  TEST_ASSERT_EQUAL_UINT32(2, a.already);
  TEST_ASSERT_EQUAL_UINT32(5, a.offered);
  TEST_ASSERT_EQUAL_UINT32(5, a.tracks);
  const std::string want = header(5, 0, 5, 2, "Mix") + kFiles[0] + "\n" + kFiles[3] + "\n" + kFiles[1] + "\n" +
                           kFiles[1] + "\n" + kFiles[2] + "\n";
  TEST_ASSERT_EQUAL_STRING(want.c_str(), fileText(fs, pathOf(0x2a)).c_str());

  // Two paths of one hash: the one in the file found, the other added.
  const std::pair<std::string, std::string> two = collidingPaths();
  TEST_ASSERT_TRUE(two.first != two.second);
  TEST_ASSERT_EQUAL_UINT32(fnv32(two.first), fnv32(two.second));
  LibraryIndex idx;
  TrackCatalog catalog{&idx};
  TEST_ASSERT_TRUE(idx.begin("/music"));
  TEST_ASSERT_EQUAL_INT(0, static_cast<int>(idx.addFile(two.first.c_str())));
  TEST_ASSERT_EQUAL_INT(0, static_cast<int>(idx.addFile(two.second.c_str())));
  TEST_ASSERT_TRUE(idx.finish());
  const uint32_t first = catalog.find(two.first.c_str()), second = catalog.find(two.second.c_str());
  TEST_ASSERT_TRUE(first != TrackCatalog::kNone && second != TrackCatalog::kNone && first != second);
  const std::string holdsFirst = header(1, 0, 1, 1, "Collide") + two.first + "\n";
  fs.put(pathOf(0x31), bytesOf(holdsFirst));
  fs.put(pathOf(0x32), bytesOf(holdsFirst));
  const Added other = addTo(fs, nullptr, 0x31, {second}, catalog);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Added::What::Ok), static_cast<int>(other.what));
  TEST_ASSERT_EQUAL_UINT32(1, other.added);
  TEST_ASSERT_EQUAL_UINT32(0, other.already);
  TEST_ASSERT_EQUAL_STRING((header(2, 0, 2, 2, "Collide") + two.first + "\n" + two.second + "\n").c_str(),
                           fileText(fs, pathOf(0x31)).c_str());
  const Added both = addTo(fs, nullptr, 0x32, {first, second}, catalog);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Added::What::Ok), static_cast<int>(both.what));
  TEST_ASSERT_EQUAL_UINT32(1, both.added);
  TEST_ASSERT_EQUAL_UINT32(1, both.already);
  TEST_ASSERT_EQUAL_STRING((header(2, 0, 2, 2, "Collide") + two.first + "\n" + two.second + "\n").c_str(),
                           fileText(fs, pathOf(0x32)).c_str());
  TEST_ASSERT_TRUE(fs.violations.empty());
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// The 5,000 cap: as many as fit, the rest `capped` (with the item's own past what was stashed); a
// full playlist: nothing written.
void test_add_caps_at_5000() {
  Library lib;
  cutfs::CutFs fs;
  CutDir dir(fs, true);
  std::string body;
  for (int i = 0; i < 4998; ++i) body += std::string(kFiles[0]) + "\n";  // (a path again and again: allowed)
  fs.put(pathOf(0x2a), bytesOf(header(4998, 0, 4998, 1, "Big") + body));
  const std::vector<uint32_t> five = {lib.id(1), lib.id(2), lib.id(3), lib.id(4), lib.id(5)};
  const Added a = addTo(fs, nullptr, 0x2a, five, lib.catalog, nullptr, 7000);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Added::What::Ok), static_cast<int>(a.what));
  TEST_ASSERT_EQUAL_UINT32(2, a.added);
  TEST_ASSERT_EQUAL_UINT32(3 + 6995, a.capped);
  TEST_ASSERT_EQUAL_UINT32(7000, a.offered);
  TEST_ASSERT_EQUAL_UINT32(5000, a.tracks);
  const std::string want = header(5000, 0, 5000, 2, "Big") + body + kFiles[1] + "\n" + kFiles[2] + "\n";
  TEST_ASSERT_TRUE(fileText(fs, pathOf(0x2a)) == want);
  playlist::Doc* doc = nullptr;
  TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Opened::Ok),
                        static_cast<int>(pf::load(fs, 0x2a, lib.catalog, secondsOf, nullptr, 0, gWork, Heap::alloc,
                                                  Heap::release, &doc)
                                             .got));
  TEST_ASSERT_EQUAL_UINT32(5000, doc->lines);
  Heap::release(doc);

  // Full: nothing written, no tmp, its numbers as they are.
  fs.steps = 0;
  const Added full = addTo(fs, nullptr, 0x2a, five, lib.catalog);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Added::What::Full), static_cast<int>(full.what));
  TEST_ASSERT_EQUAL_UINT32(0, full.added);
  TEST_ASSERT_EQUAL_UINT32(3, full.capped);  // (two of the five are in it now)
  TEST_ASSERT_EQUAL_UINT32(2, full.already);
  TEST_ASSERT_EQUAL_UINT32(5000, full.tracks);
  TEST_ASSERT_EQUAL_UINT32(2, full.seq);
  TEST_ASSERT_EQUAL_UINT32(want.size(), full.bytes);
  TEST_ASSERT_FALSE(full.touched);
  TEST_ASSERT_EQUAL_INT(0, fs.steps);
  TEST_ASSERT_FALSE(hasTmp(fs));
  TEST_ASSERT_TRUE(fileText(fs, pathOf(0x2a)) == want);
  TEST_ASSERT_TRUE(fs.violations.empty());
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// Every track already in it: Already, nothing written (no seq moved). Tones only, ids with no
// path only: Nothing, and no card call at all.
void test_add_nothing_new_writes_nothing() {
  Library lib;
  cutfs::CutFs fs;
  CutDir dir(fs);
  Draws draws{{0x2a}};
  createIn(fs, dir, nullptr, "Mix", {lib.id(0), lib.id(3)}, lib.catalog, draws);
  const std::string before = fileText(fs, pathOf(0x2a));
  fs.steps = 0;
  const Added a = addTo(fs, nullptr, 0x2a, {lib.id(3), lib.id(0), lib.id(0)}, lib.catalog);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Added::What::Already), static_cast<int>(a.what));
  TEST_ASSERT_EQUAL_UINT32(3, a.already);
  TEST_ASSERT_EQUAL_UINT32(0, a.added);
  TEST_ASSERT_EQUAL_UINT32(0, a.capped);
  TEST_ASSERT_EQUAL_UINT32(1, a.seq);
  TEST_ASSERT_EQUAL_UINT32(2, a.tracks);
  TEST_ASSERT_EQUAL_UINT32(before.size(), a.bytes);
  TEST_ASSERT_EQUAL_STRING("Mix", a.name);
  TEST_ASSERT_FALSE(a.touched);
  TEST_ASSERT_EQUAL_INT(0, fs.steps);
  TEST_ASSERT_EQUAL_STRING(before.c_str(), fileText(fs, pathOf(0x2a)).c_str());
  const uint32_t opens = fs.opens;
  const uint32_t tone = TrackCatalog::kBuiltin;
  const Added tones = addTo(fs, nullptr, 0x2a, {tone, tone + 1}, lib.catalog);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Added::What::Nothing), static_cast<int>(tones.what));
  TEST_ASSERT_EQUAL_UINT32(2, tones.tones);
  const Added unknown = addTo(fs, nullptr, 0x2a, {12345, tone}, lib.catalog);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Added::What::Nothing), static_cast<int>(unknown.what));
  TEST_ASSERT_EQUAL_UINT32(1, unknown.unknown);
  TEST_ASSERT_EQUAL_UINT32(1, unknown.tones);
  const Added none = addTo(fs, nullptr, 0x2a, {}, lib.catalog);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Added::What::Nothing), static_cast<int>(none.what));
  TEST_ASSERT_EQUAL_UINT32(opens, fs.opens);  // no card call
  TEST_ASSERT_EQUAL_INT(0, fs.steps);
  TEST_ASSERT_EQUAL_STRING(before.c_str(), fileText(fs, pathOf(0x2a)).c_str());
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// A file the page couldn't read is never rewritten: another magic, more lines than it says or
// fewer, a read the card fails past the header, damaged records, no file; nothing written.
void test_add_refuses_what_it_cant_read() {
  Library lib;
  struct Case {
    const char* what;
    std::string text;  // "" with no file
    Added::What want;
  };
  std::string big = header(100, 0, 100, 1, "Big");
  for (int i = 0; i < 100; ++i) big += std::string(kFiles[i % 4]) + "\n";
  TEST_ASSERT_TRUE(big.size() > 4096 + 64);
  const Case cases[] = {
      {"another magic", "mstream-queue 1 0 -1 0\n" + std::string(kFiles[0]) + "\n", Added::What::Bad},
      {"more lines", header(1, 0, 1, 1, "More") + kFiles[0] + "\n" + kFiles[1] + "\n", Added::What::NotWhole},
      {"fewer lines", header(3, 0, 3, 1, "Fewer") + kFiles[0] + "\n", Added::What::NotWhole},
      {"a read the card fails", big, Added::What::CardFailed},
      {"damaged records", header(1, 0, 1, 1, "Damaged") + kFiles[0] + "\n", Added::What::Bad},
      {"no file", "", Added::What::Missing},
  };
  for (const Case& k : cases) {
    cutfs::CutFs cut;
    if (!k.text.empty()) cut.put(pathOf(0x2a), bytesOf(k.text));
    faultfs::FaultFs fs(cut);
    if (k.want == Added::What::CardFailed) {
      fs.badPath = pathOf(0x2a);  // the first 4 KB read whole (the header and its first lines), the next not
      fs.badFrom = 4096 + 32;
      fs.badTo = 1 << 20;
      fs.bad.fail = -1;
    }
    if (std::strcmp(k.what, "damaged records") == 0) cut.damagedPrefix = pathOf(0x2a);
    const Added a = addTo(fs, nullptr, 0x2a, {lib.id(5)}, lib.catalog);
    TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(k.want), static_cast<int>(a.what), k.what);
    TEST_ASSERT_FALSE_MESSAGE(a.touched, k.what);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, cut.steps, k.what);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, Heap::live, k.what);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, cut.openNow, k.what);
    if (!k.text.empty()) {
      cut.damagedPrefix.clear();
      TEST_ASSERT_TRUE_MESSAGE(fileText(cut, pathOf(0x2a)) == k.text, k.what);
    }
  }
}

// A computer's header (leading zeros, a tab, "\r\n", spaces at the name's ends) is rewritten
// canonical, its body byte for byte; a header line past the line buffer keeps its name cut.
void test_add_name_from_a_computer() {
  Library lib;
  {
    cutfs::CutFs fs;
    const std::string body = std::string(kFiles[0]) + "\n" + kFiles[1] + "\n";
    fs.put(pathOf(0x2a), bytesOf("mstream-playlist 1 00002 0 0 007  Road trip\t\r\n" + body));
    const Added a = addTo(fs, nullptr, 0x2a, {lib.id(2)}, lib.catalog);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(Added::What::Ok), static_cast<int>(a.what));
    TEST_ASSERT_EQUAL_STRING("Road trip", a.name);
    TEST_ASSERT_EQUAL_UINT32(8, a.seq);
    TEST_ASSERT_EQUAL_STRING((header(3, 0, 1, 8, "Road trip") + body + kFiles[2] + "\n").c_str(),
                             fileText(fs, pathOf(0x2a)).c_str());
  }
  {
    cutfs::CutFs fs;
    std::string name;
    for (int i = 0; i < 28; ++i) name += "Road trip ";  // 280 bytes
    const std::string head = "mstream-playlist 1 1 0 0 3 " + name + "\n";
    TEST_ASSERT_TRUE(head.size() > sizeof(gWork.line));
    fs.put(pathOf(0x2a), bytesOf(head + kFiles[0] + "\n"));
    const Added a = addTo(fs, nullptr, 0x2a, {lib.id(1)}, lib.catalog);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(Added::What::Ok), static_cast<int>(a.what));
    const std::string cut = name.substr(0, 63);
    TEST_ASSERT_EQUAL_STRING(cut.c_str(), a.name);
    TEST_ASSERT_EQUAL_STRING((header(2, 0, 1, 4, cut.c_str()) + kFiles[0] + "\n" + kFiles[1] + "\n").c_str(),
                             fileText(fs, pathOf(0x2a)).c_str());
  }
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// seq: past the listing's highest and the file's own; with no listing, the file's own + 1. A
// computer's at the top (4,294,967,295) holds an add's and a create's there (never wrapped to 0,
// which would sort the playlist with those never added to).
void test_add_seq() {
  Library lib;
  cutfs::CutFs fs;
  CutDir dir(fs, true);
  fs.put(pathOf(0x2a), bytesOf(header(0, 0, 0, 1, "A")));
  fs.put(pathOf(0x2b), bytesOf(header(0, 0, 0, 9, "B")));
  playlist::Catalogue* c = nullptr;
  listOf(fs, dir, &c);
  TEST_ASSERT_EQUAL_UINT32(9, c->maxSeq);
  TEST_ASSERT_EQUAL_UINT32(10, addTo(fs, c, 0x2a, {lib.id(0)}, lib.catalog).seq);
  TEST_ASSERT_EQUAL_UINT32(11, addTo(fs, nullptr, 0x2a, {lib.id(1)}, lib.catalog).seq);
  TEST_ASSERT_EQUAL_UINT32(12, addTo(fs, c, 0x2a, {lib.id(2)}, lib.catalog).seq);  // (the listing's 9 is behind)
  Heap::release(c);

  fs.put(pathOf(0x2c), bytesOf(header(0, 0, 0, 0xFFFFFFFFu, "Y")));
  c = nullptr;
  listOf(fs, dir, &c);
  TEST_ASSERT_EQUAL_UINT32(0xFFFFFFFFu, c->maxSeq);
  TEST_ASSERT_EQUAL_UINT32(0xFFFFFFFFu, addTo(fs, c, 0x2a, {lib.id(3)}, lib.catalog).seq);
  TEST_ASSERT_EQUAL_UINT32(0xFFFFFFFFu, addTo(fs, nullptr, 0x2a, {lib.id(4)}, lib.catalog).seq);  // its own
  Draws draws{{0x2d}};
  const Made m = createIn(fs, dir, c, "New", {lib.id(0)}, lib.catalog, draws);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::Ok), static_cast<int>(m.what));
  TEST_ASSERT_EQUAL_UINT32(0xFFFFFFFFu, m.seq);
  Heap::release(c);
  // The picker's order: the two at the top tie, by place (A-Z), ahead of the empty ones.
  c = nullptr;
  listOf(fs, dir, &c);
  TEST_ASSERT_EQUAL_UINT32(4, c->count);
  const char* const want[] = {"A", "New", "B", "Y"};
  for (int i = 0; i < 4; ++i) TEST_ASSERT_EQUAL_STRING(want[i], c->entries[c->recent[i]].name);
  Heap::release(c);
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// A card that refuses one call at a time: the old file kept whole, or the whole new one (a swap
// settled at once); no tmp left but where a listing promotes it; no chain another name uses freed.
void test_add_on_a_failing_card() {
  Library lib;
  const std::string old = header(3, 0, 3, 1, "Road trip") + kFiles[0] + "\n" + kFiles[3] + "\n" + kFiles[1] + "\n";
  const std::string added = header(4, 0, 4, 2, "Road trip") + kFiles[0] + "\n" + kFiles[3] + "\n" + kFiles[1] +
                            "\n" + kFiles[2] + "\n";
  enum Knob { Entry, Create, Write, Sync, Close, Remove, RenameOnce, RenameAlways, HalfRename, Full, kKnobs };
  const char* const names[] = {"noEntry",  "noCreate",    "noWrite",           "noSync",      "noClose",
                               "noRemove", "noRename {0,1}", "noRename {0,-1}", "halfRename", "a full card"};
  for (int k = 0; k < kKnobs; ++k) {
    cutfs::CutFs cut;
    CutDir dir(cut, true);
    cut.put(pathOf(0x2a), bytesOf(old));
    faultfs::FaultFs fs(cut);
    if (k == Entry) {  // prepareTmp()'s question (after settleTrash()'s of the .del, answered)
      fs.noEntry.skip = 1;
      fs.noEntry.fail = 1;
    }
    if (k == Create) fs.noCreate.fail = 1;
    if (k == Write) fs.noWrite.fail = 1;
    if (k == Sync) fs.noSync.fail = 1;
    if (k == Close) fs.noClose.fail = 1;
    if (k == Remove) fs.noRemove.fail = 1;  // replace()'s remove of the old file
    if (k == RenameOnce) fs.noRename.fail = 1;  // the rename after the old file went
    if (k == RenameAlways) fs.noRename.fail = -1;
    if (k == HalfRename) fs.halfRename.fail = 1;
    if (k == Full) cut.refuse = true;
    const Added a = addTo(fs, nullptr, 0x2a, {lib.id(2)}, lib.catalog);
    cut.refuse = false;
    const char* msg = names[k];
    const std::vector<std::string> left = folderNames(cut);
    TEST_ASSERT_TRUE_MESSAGE(a.touched, msg);
    if (k == RenameOnce || k == HalfRename) {
      TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(Added::What::Ok), static_cast<int>(a.what), msg);
      TEST_ASSERT_TRUE_MESSAGE(fileText(cut, pathOf(0x2a)) == added, msg);
      TEST_ASSERT_EQUAL_UINT32_MESSAGE(added.size(), a.bytes, msg);
      if (k == HalfRename) {
        // The rename's new entry written, the old one not: the tmp quarantined, a twin of the file.
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, a.twins, msg);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(2, left.size(), msg);
        TEST_ASSERT_TRUE_MESSAGE(cut.shared(pathOf(0x2a), "/.player/playlists/0000002a.xl1"), msg);
      } else {
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, a.twins, msg);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, left.size(), msg);
      }
    } else if (k == RenameAlways) {
      // The old file gone, the whole tmp alone: the next listing promotes it (the new file).
      TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(Added::What::Failed), static_cast<int>(a.what), msg);
      TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, left.size(), msg);
      TEST_ASSERT_TRUE_MESSAGE(fileText(cut, "/.player/playlists/0000002a.tmp") == added, msg);
      playlist::Catalogue* c = nullptr;
      const pf::Listed got = listOf(cut, dir, &c);
      TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, got.promoted, msg);
      TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, c->count, msg);
      TEST_ASSERT_TRUE_MESSAGE(fileText(cut, pathOf(0x2a)) == added, msg);
      Heap::release(c);
    } else {
      const Added::What want = k == Entry ? Added::What::CardFailed : Added::What::Failed;
      TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(want), static_cast<int>(a.what), msg);
      TEST_ASSERT_TRUE_MESSAGE(fileText(cut, pathOf(0x2a)) == old, msg);
      TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, left.size(), msg);  // no tmp left
    }
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, cut.openNow, msg);
    TEST_ASSERT_TRUE_MESSAGE(cut.violations.empty(), msg);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, Heap::live, msg);
  }
}

// A power cut at every step of an add (prepareTmp()'s, the tmp's writes and sync, replace()'s
// remove or move to a twin and its rename's two directory writes), the card as the next boot finds
// it three ways: the listing shows the playlist whole, the old file or the new one, read whole; no
// tmp after it; no chain another name uses freed.
void test_add_cut_at_every_step() {
  Library lib;
  const cutfs::Variant variants[] = {cutfs::Variant::InOrder, cutfs::Variant::LoseUnsynced, cutfs::Variant::Torn};
  for (const Start& start : starts(lib)) {
    std::string old, added;
    long steps = 0;
    {
      cutfs::CutFs fs;
      start.put(fs, lib);
      old = fileText(fs, pathOf(0x2a));
      fs.steps = 0;
      TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(Added::What::Ok),
                                    static_cast<int>(addTo(fs, nullptr, 0x2a, start.ids, lib.catalog).what),
                                    start.what);
      added = fileText(fs, pathOf(0x2a));
      steps = fs.steps;
    }
    TEST_ASSERT_TRUE(old != added);
    TEST_ASSERT_TRUE_MESSAGE(steps >= 5, start.what);
    int oldSeen = 0, newSeen = 0;
    for (long k = 1; k <= steps; ++k) {
      cutfs::CutFs fs;
      start.put(fs, lib);
      fs.steps = 0;
      fs.cutAt = k;
      const Added a = addTo(fs, nullptr, 0x2a, start.ids, lib.catalog);
      char msg[96];
      std::snprintf(msg, sizeof(msg), "%s: cut at step %ld of %ld", start.what, k, steps);
      TEST_ASSERT_TRUE_MESSAGE(a.what != Added::What::Ok, msg);
      for (cutfs::Variant v : variants) {
        std::snprintf(msg, sizeof(msg), "%s: cut at step %ld of %ld, variant %d", start.what, k, steps,
                      static_cast<int>(v));
        cutfs::CutFs next = fs.reboot(v);
        CutDir nextDir(next, true);
        playlist::Catalogue* c = nullptr;
        const pf::Listed got = listOf(next, nextDir, &c);
        TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(pf::Listed::Got::Ok), static_cast<int>(got.got), msg);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, c->count, msg);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(0x2a, c->entries[0].id, msg);
        const std::string now = fileText(next, pathOf(0x2a));
        TEST_ASSERT_TRUE_MESSAGE(now == old || now == added, msg);
        if (now == old) {
          ++oldSeen;
        } else {
          ++newSeen;
        }
        playlist::Doc* doc = nullptr;
        const playlist::Read r =
            pf::load(next, 0x2a, lib.catalog, secondsOf, nullptr, 0, gWork, Heap::alloc, Heap::release, &doc);
        TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(playlist::Opened::Ok), static_cast<int>(r.got), msg);
        Heap::release(doc);
        TEST_ASSERT_FALSE_MESSAGE(hasTmp(next), msg);
        TEST_ASSERT_TRUE_MESSAGE(fs.violations.empty(), msg);
        TEST_ASSERT_TRUE_MESSAGE(next.violations.empty(), msg);
        Heap::release(c);
      }
    }
    TEST_ASSERT_TRUE_MESSAGE(oldSeen > 0, start.what);
    TEST_ASSERT_TRUE_MESSAGE(newSeen > 0, start.what);
  }
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// The old file on a twin's chain: the add moves it to the next twin (a rename frees nothing) and
// renames the tmp, a chain of its own; the next add removes it as any. Twins are counted at a
// listing, not collected there (not even once a disk check has copied the chains apart), but for
// a listing that settles a tmp of theirs: that settle removes those sharing no chain, and the
// count is what it left.
void test_add_over_a_twin() {
  Library lib;
  cutfs::CutFs fs;
  CutDir dir(fs, true);
  putSharingATwin(fs, lib);
  const std::string x = pathOf(0x2a), xl1 = "/.player/playlists/0000002a.xl1", xl2 = "/.player/playlists/0000002a.xl2";
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Added::What::Ok),
                        static_cast<int>(addTo(fs, nullptr, 0x2a, {lib.id(4)}, lib.catalog).what));
  TEST_ASSERT_EQUAL_UINT32(3, folderNames(fs).size());
  TEST_ASSERT_TRUE(fs.shared(xl1, xl2));
  TEST_ASSERT_FALSE(fs.shared(x, xl1));
  TEST_ASSERT_FALSE(fs.shared(x, xl2));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Added::What::Ok),
                        static_cast<int>(addTo(fs, nullptr, 0x2a, {lib.id(5)}, lib.catalog).what));
  const std::vector<std::string> left = folderNames(fs);
  TEST_ASSERT_EQUAL_UINT32(3, left.size());  // no .xl3
  TEST_ASSERT_TRUE(std::find(left.begin(), left.end(), "0000002a.xl3") == left.end());
  TEST_ASSERT_TRUE(fs.violations.empty());
  fs.diskCheck();
  playlist::Catalogue* c = nullptr;
  const pf::Listed got = listOf(fs, dir, &c);
  TEST_ASSERT_EQUAL_UINT32(2, got.twins);
  TEST_ASSERT_EQUAL_UINT32(1, got.listed);
  TEST_ASSERT_EQUAL_UINT32(3, folderNames(fs).size());
  TEST_ASSERT_EQUAL_UINT32(4, c->entries[0].tracks);
  Heap::release(c);
  // A cut add's torn tmp beside them: its settle removes it and the parted twins, none counted.
  fs.put("/.player/playlists/0000002a.tmp", bytesOf(header(9, 0, 9, 7, "Road trip")));
  c = nullptr;
  const pf::Listed settled = listOf(fs, dir, &c);
  TEST_ASSERT_EQUAL_UINT32(1, settled.tmps);
  TEST_ASSERT_EQUAL_UINT32(0, settled.promoted);
  TEST_ASSERT_EQUAL_UINT32(0, settled.twins);
  TEST_ASSERT_EQUAL_UINT32(1, settled.listed);
  const std::vector<std::string> only = folderNames(fs);
  TEST_ASSERT_EQUAL_UINT32(1, only.size());
  TEST_ASSERT_EQUAL_STRING("0000002a.txt", only[0].c_str());
  TEST_ASSERT_EQUAL_UINT32(4, c->entries[0].tracks);
  Heap::release(c);
  TEST_ASSERT_TRUE(fs.violations.empty());
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// A tmp left beside the file (a listing kept it, or none ran since a cut) is settled before the
// add writes its own: on another chain, removed; on the file's chain, moved to a twin.
void test_add_settles_a_leftover_tmp() {
  Library lib;
  for (int shared = 0; shared < 2; ++shared) {
    cutfs::CutFs fs;
    CutDir dir(fs, true);
    Draws draws{{0x2a}};
    createIn(fs, dir, nullptr, "Road trip", {lib.id(0), lib.id(3)}, lib.catalog, draws);
    const std::string tmp = "/.player/playlists/0000002a.tmp";
    if (shared) {
      fs.link(pathOf(0x2a), tmp);
    } else {
      fs.put(tmp, bytesOf(header(1, 0, 1, 7, "Other") + kFiles[5] + "\n"));
    }
    const Added a = addTo(fs, nullptr, 0x2a, {lib.id(2)}, lib.catalog);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(Added::What::Ok), static_cast<int>(a.what));
    TEST_ASSERT_EQUAL_STRING((header(3, 0, 3, 2, "Road trip") + kFiles[0] + "\n" + kFiles[3] + "\n" + kFiles[2] +
                              "\n").c_str(),
                             fileText(fs, pathOf(0x2a)).c_str());
    TEST_ASSERT_FALSE(hasTmp(fs));
    if (shared) {
      // The leftover moved to .xl1, on the old file's chain; the old file then moved to .xl2.
      TEST_ASSERT_EQUAL_UINT32(3, folderNames(fs).size());
      TEST_ASSERT_TRUE(fs.shared("/.player/playlists/0000002a.xl1", "/.player/playlists/0000002a.xl2"));
    } else {
      TEST_ASSERT_EQUAL_UINT32(1, folderNames(fs).size());
    }
    TEST_ASSERT_TRUE(fs.violations.empty());
  }
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// ---- an add's Undo ----

// The file back byte for byte (a file the player wrote), its seq and count the old ones; on FAT
// no cluster lost (`freeNow`: the volume's free clusters).
void undoRestores(tagstore::Fs& fs, pf::Dir& dir, const std::function<uint32_t()>& freeNow = nullptr) {
  Library lib;
  gSeconds[lib.id(2)] = 200;
  Draws draws{{0x2a}};
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::Ok),
                        static_cast<int>(createIn(fs, dir, nullptr, "Road trip", {lib.id(0), lib.id(3), lib.id(1)},
                                                  lib.catalog, draws).what));
  const std::string before = fileText(fs, pathOf(0x2a));
  const uint32_t freeBefore = freeNow ? freeNow() : 0;
  pf::AddUndo u;
  const Added a = addTo(fs, nullptr, 0x2a, {lib.id(2), lib.id(4)}, lib.catalog, &u);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Added::What::Ok), static_cast<int>(a.what));
  TEST_ASSERT_TRUE(fileText(fs, pathOf(0x2a)) != before);
  uint32_t bytes = 0;
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Undid::Ok), static_cast<int>(undoIn(fs, u, &bytes)));
  if (freeNow) TEST_ASSERT_EQUAL_UINT32(freeBefore, freeNow());
  TEST_ASSERT_EQUAL_UINT32(before.size(), bytes);
  TEST_ASSERT_EQUAL_STRING(before.c_str(), fileText(fs, pathOf(0x2a)).c_str());
  TEST_ASSERT_EQUAL_STRING("(none)", fileText(fs, "/.player/playlists/0000002a.tmp").c_str());
  playlist::Catalogue* c = nullptr;
  listOf(fs, dir, &c);
  TEST_ASSERT_EQUAL_UINT32(1, c->entries[0].seq);
  TEST_ASSERT_EQUAL_UINT32(3, c->entries[0].tracks);
  Heap::release(c);
  // Once taken back, the record's file is no more: a second Undo changes nothing.
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Undid::Changed), static_cast<int>(undoIn(fs, u)));
  TEST_ASSERT_EQUAL_STRING(before.c_str(), fileText(fs, pathOf(0x2a)).c_str());
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

void test_undo_add_restores() {
  {
    cutfs::CutFs fs;
    CutDir dir(fs);
    undoRestores(fs, dir);
    TEST_ASSERT_TRUE(fs.violations.empty());
  }
  {
    FatCard card;
    fatmodel::ModelFs fs;
    ModelDir dir;
    undoRestores(fs, dir, [] {
      DWORD n = 0;
      FATFS* vol = nullptr;
      TEST_ASSERT_EQUAL_INT(FR_OK, f_getfree("0:", &n, &vol));
      return static_cast<uint32_t>(n);
    });
  }
}

// Only while the file is as the add left it: a later add (its size), a size, a count, a seq alone
// changed (the size, the header's length and the count kept), the file gone: nothing written.
void test_undo_add_refuses_a_changed_file() {
  Library lib;
  for (int k = 0; k < 5; ++k) {
    cutfs::CutFs fs;
    CutDir dir(fs);
    Draws draws{{0x2a}};
    createIn(fs, dir, nullptr, "Road trip", {lib.id(0), lib.id(3)}, lib.catalog, draws);
    pf::AddUndo u;
    TEST_ASSERT_EQUAL_INT(static_cast<int>(Added::What::Ok),
                          static_cast<int>(addTo(fs, nullptr, 0x2a, {lib.id(1)}, lib.catalog, &u).what));
    Undid want = Undid::Changed;
    if (k == 0) {
      TEST_ASSERT_EQUAL_INT(static_cast<int>(Added::What::Ok),
                            static_cast<int>(addTo(fs, nullptr, 0x2a, {lib.id(2)}, lib.catalog).what));
    } else if (k == 1) {
      std::vector<uint8_t> b = fs.bytes(pathOf(0x2a));
      b.push_back('\n');
      fs.put(pathOf(0x2a), b);
    } else if (k == 2) {
      std::vector<uint8_t> b = fs.bytes(pathOf(0x2a));
      TEST_ASSERT_EQUAL_UINT8('3', b[19]);  // "mstream-playlist 1 3 0 3 ...": its count, one digit
      b[19] = '4';                          // (a header that still reads: untimed 3 of 4)
      fs.put(pathOf(0x2a), b);
    } else if (k == 3) {
      std::vector<uint8_t> b = fs.bytes(pathOf(0x2a));
      TEST_ASSERT_EQUAL_UINT8('2', b[25]);  // "mstream-playlist 1 3 0 3 2 Road trip": its seq, one digit
      b[25] = '3';
      fs.put(pathOf(0x2a), b);
    } else {
      TEST_ASSERT_TRUE(fs.remove(pathOf(0x2a).c_str()));
      want = Undid::Missing;
    }
    const std::string before = fileText(fs, pathOf(0x2a));
    fs.steps = 0;
    TEST_ASSERT_EQUAL_INT(static_cast<int>(want), static_cast<int>(undoIn(fs, u)));
    TEST_ASSERT_EQUAL_INT(0, fs.steps);
    TEST_ASSERT_TRUE(fileText(fs, pathOf(0x2a)) == before);
    TEST_ASSERT_FALSE(hasTmp(fs));
    TEST_ASSERT_EQUAL_UINT32(0, fs.openNow);
  }
  // No record: nothing to undo.
  cutfs::CutFs fs;
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Undid::Nothing), static_cast<int>(undoIn(fs, pf::AddUndo())));
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// A power cut at every step of an Undo: the added file or the restored one, whole.
void test_undo_add_cut_at_every_step() {
  Library lib;
  const cutfs::Variant variants[] = {cutfs::Variant::InOrder, cutfs::Variant::LoseUnsynced, cutfs::Variant::Torn};
  for (const Start& start : starts(lib)) {
    std::string old, added;
    long steps = 0;
    pf::AddUndo u;
    {
      cutfs::CutFs fs;
      start.put(fs, lib);
      old = fileText(fs, pathOf(0x2a));
      TEST_ASSERT_EQUAL_INT(static_cast<int>(Added::What::Ok),
                            static_cast<int>(addTo(fs, nullptr, 0x2a, start.ids, lib.catalog, &u).what));
      added = fileText(fs, pathOf(0x2a));
      fs.steps = 0;
      TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(Undid::Ok), static_cast<int>(undoIn(fs, u)), start.what);
      steps = fs.steps;
      // (A file a computer wrote, its last line without "\n", gets it back with the "\n" the add put.)
      old = old.back() == '\n' ? old : old + "\n";
      TEST_ASSERT_TRUE_MESSAGE(fileText(fs, pathOf(0x2a)) == old, start.what);
    }
    TEST_ASSERT_TRUE_MESSAGE(steps >= 5, start.what);
    int oldSeen = 0, newSeen = 0;
    for (long k = 1; k <= steps; ++k) {
      cutfs::CutFs fs;
      start.put(fs, lib);
      pf::AddUndo again;
      TEST_ASSERT_EQUAL_INT(static_cast<int>(Added::What::Ok),
                            static_cast<int>(addTo(fs, nullptr, 0x2a, start.ids, lib.catalog, &again).what));
      fs.steps = 0;
      fs.cutAt = k;
      char msg[96];
      std::snprintf(msg, sizeof(msg), "%s: cut at step %ld of %ld", start.what, k, steps);
      TEST_ASSERT_TRUE_MESSAGE(undoIn(fs, again) != Undid::Ok, msg);
      for (cutfs::Variant v : variants) {
        std::snprintf(msg, sizeof(msg), "%s: cut at step %ld of %ld, variant %d", start.what, k, steps,
                      static_cast<int>(v));
        cutfs::CutFs next = fs.reboot(v);
        CutDir nextDir(next, true);
        playlist::Catalogue* c = nullptr;
        const pf::Listed got = listOf(next, nextDir, &c);
        TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(pf::Listed::Got::Ok), static_cast<int>(got.got), msg);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, c->count, msg);
        const std::string now = fileText(next, pathOf(0x2a));
        TEST_ASSERT_TRUE_MESSAGE(now == old || now == added, msg);
        if (now == old) {
          ++oldSeen;
        } else {
          ++newSeen;
        }
        playlist::Doc* doc = nullptr;
        const playlist::Read r =
            pf::load(next, 0x2a, lib.catalog, secondsOf, nullptr, 0, gWork, Heap::alloc, Heap::release, &doc);
        TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(playlist::Opened::Ok), static_cast<int>(r.got), msg);
        Heap::release(doc);
        TEST_ASSERT_FALSE_MESSAGE(hasTmp(next), msg);
        TEST_ASSERT_TRUE_MESSAGE(fs.violations.empty(), msg);
        TEST_ASSERT_TRUE_MESSAGE(next.violations.empty(), msg);
        Heap::release(c);
      }
    }
    TEST_ASSERT_TRUE_MESSAGE(oldSeen > 0, start.what);
    TEST_ASSERT_TRUE_MESSAGE(newSeen > 0, start.what);
  }
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// A card that refuses the tmp: the added file kept; a rename refused once: the swap settled at once.
void test_undo_add_on_a_failing_card() {
  Library lib;
  for (int k = 0; k < 2; ++k) {
    cutfs::CutFs cut;
    CutDir dir(cut, true);
    Draws draws{{0x2a}};
    createIn(cut, dir, nullptr, "Road trip", {lib.id(0), lib.id(3)}, lib.catalog, draws);
    const std::string before = fileText(cut, pathOf(0x2a));
    pf::AddUndo u;
    TEST_ASSERT_EQUAL_INT(static_cast<int>(Added::What::Ok),
                          static_cast<int>(addTo(cut, nullptr, 0x2a, {lib.id(1)}, lib.catalog, &u).what));
    const std::string added = fileText(cut, pathOf(0x2a));
    faultfs::FaultFs fs(cut);
    if (k == 0) {
      fs.noCreate.fail = 1;
      TEST_ASSERT_EQUAL_INT(static_cast<int>(Undid::Failed), static_cast<int>(undoIn(fs, u)));
      TEST_ASSERT_TRUE(fileText(cut, pathOf(0x2a)) == added);
    } else {
      fs.noRename.fail = 1;
      TEST_ASSERT_EQUAL_INT(static_cast<int>(Undid::Ok), static_cast<int>(undoIn(fs, u)));
      TEST_ASSERT_EQUAL_STRING(before.c_str(), fileText(cut, pathOf(0x2a)).c_str());
    }
    TEST_ASSERT_EQUAL_UINT32(1, folderNames(cut).size());
    TEST_ASSERT_TRUE(cut.violations.empty());
  }
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// ---- a create's id and header; "name in use" ----

// A deleted playlist's file (kept for its Undo, or not yet purged): its id is never drawn (a new
// playlist there would make the purge or the Undo take the wrong file). The .del's question failing:
// nothing written.
void test_create_skips_a_trashed_id() {
  Library lib;
  cutfs::CutFs fs;
  CutDir dir(fs, true);
  const std::string trashed = header(1, 0, 1, 3, "Gone") + kFiles[0] + "\n";
  fs.put("/.player/playlists/0000002a.del", bytesOf(trashed));
  Draws draws{{0x2a, 0x2b}};
  const Made m = createIn(fs, dir, nullptr, "New", {}, lib.catalog, draws);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::Ok), static_cast<int>(m.what));
  TEST_ASSERT_EQUAL_UINT32(0x2b, m.id);
  TEST_ASSERT_EQUAL_UINT32(2, draws.at);
  TEST_ASSERT_EQUAL_STRING("(none)", fileText(fs, pathOf(0x2a)).c_str());
  TEST_ASSERT_EQUAL_STRING(trashed.c_str(), fileText(fs, "/.player/playlists/0000002a.del").c_str());
  // The .del's question (the .txt's and the .tmp's answered): CardFailed, nothing written.
  faultfs::FaultFs faulty(fs);
  faulty.noEntry.skip = 2;
  faulty.noEntry.fail = 1;
  Draws one{{0x40}};
  const long steps = fs.steps;
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::CardFailed),
                        static_cast<int>(createIn(faulty, dir, nullptr, "Newest", {}, lib.catalog, one).what));
  TEST_ASSERT_EQUAL_INT(steps, fs.steps);
  TEST_ASSERT_EQUAL_STRING("(none)", fileText(fs, pathOf(0x40)).c_str());
  TEST_ASSERT_EQUAL_STRING("(none)", fileText(fs, "/.player/playlists/00000040.tmp").c_str());
  TEST_ASSERT_TRUE(fs.violations.empty());
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// Made::header: the header line's bytes, its "\n" in (what the picker's New's Undo checks).
void test_create_reports_its_header() {
  Library lib;
  cutfs::CutFs fs;
  CutDir dir(fs, true);
  Draws draws{{0x2a, 0x2b}};
  const Made full = createIn(fs, dir, nullptr, "Road trip", {lib.id(0), lib.id(3)}, lib.catalog, draws);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::Ok), static_cast<int>(full.what));
  const std::string text = fileText(fs, pathOf(0x2a));
  TEST_ASSERT_EQUAL_UINT32(text.find('\n') + 1, full.header);
  TEST_ASSERT_EQUAL_UINT32(header(2, 0, 2, 1, "Road trip").size(), full.header);
  TEST_ASSERT_EQUAL_UINT32(text.size(), full.bytes);
  const Made empty = createIn(fs, dir, nullptr, "Kitchen", {}, lib.catalog, draws);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::Ok), static_cast<int>(empty.what));
  TEST_ASSERT_EQUAL_UINT32(header(0, 0, 0, 1, "Kitchen").size(), empty.header);
  TEST_ASSERT_EQUAL_UINT32(empty.header, empty.bytes);
  // Not Ok: none.
  Draws again{{0x2c}};
  TEST_ASSERT_EQUAL_UINT32(0, createIn(fs, dir, nullptr, " bad", {}, lib.catalog, again).header);
}

// The listed names and the asked one both trimmed (a computer's " Road trip" is "Road trip"), ASCII
// letters case-blind; its own id excepted (a rename). create()'s "in use" is the same helper.
void test_taken_by_trims_and_folds() {
  Library lib;
  cutfs::CutFs fs;
  CutDir dir(fs, true);
  fs.put(pathOf(0x10), bytesOf(header(0, 0, 0, 1, " Road trip")));  // a computer's: a space before it
  fs.put(pathOf(0x20), bytesOf(header(0, 0, 0, 2, "kitchen  ")));   // ... and two after
  fs.put(pathOf(0x30), bytesOf(header(0, 0, 0, 3, "Émilie")));
  playlist::Catalogue* c = nullptr;
  TEST_ASSERT_EQUAL_UINT32(3, listOf(fs, dir, &c).listed);
  TEST_ASSERT_EQUAL_UINT32(0x10, pf::takenBy(c, "Road trip", 0));
  TEST_ASSERT_EQUAL_UINT32(0x10, pf::takenBy(c, "road trip", 0));
  TEST_ASSERT_EQUAL_UINT32(0x10, pf::takenBy(c, "  ROAD TRIP ", 0));
  TEST_ASSERT_EQUAL_UINT32(0, pf::takenBy(c, "Road trip", 0x10));  // its own: no
  TEST_ASSERT_EQUAL_UINT32(0x10, pf::takenBy(c, "Road trip", 0x20));
  TEST_ASSERT_EQUAL_UINT32(0, pf::takenBy(c, "Road trips", 0));
  TEST_ASSERT_EQUAL_UINT32(0, pf::takenBy(c, "Road  trip", 0));
  TEST_ASSERT_EQUAL_UINT32(0x20, pf::takenBy(c, "Kitchen", 0));
  TEST_ASSERT_EQUAL_UINT32(0x30, pf::takenBy(c, "Émilie", 0));
  TEST_ASSERT_EQUAL_UINT32(0, pf::takenBy(c, "émilie", 0));  // (ASCII letters only)
  TEST_ASSERT_EQUAL_UINT32(0, pf::takenBy(c, "   ", 0));
  TEST_ASSERT_EQUAL_UINT32(0, pf::takenBy(c, nullptr, 0));
  TEST_ASSERT_EQUAL_UINT32(0, pf::takenBy(nullptr, "Road trip", 0));
  // create() refuses "ROAD TRIP" against the computer's " Road trip": no id drawn, nothing written.
  Draws draws{{0x2a}};
  const Made m = createIn(fs, dir, c, "ROAD TRIP", {}, lib.catalog, draws);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::Taken), static_cast<int>(m.what));
  TEST_ASSERT_EQUAL_UINT32(0x10, m.id);
  TEST_ASSERT_EQUAL_UINT32(0, draws.at);
  TEST_ASSERT_EQUAL_STRING("(none)", fileText(fs, pathOf(0x2a)).c_str());
  Heap::release(c);
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// ---- a delete: put aside, back by its Undo, purged by a listing ----

namespace {

const char* const kDel = "/.player/playlists/0000002a.del";
const char* const kTmp = "/.player/playlists/0000002a.tmp";

bool endsWith(const std::string& s, const char* tail) {
  const size_t n = std::strlen(tail);
  return s.size() >= n && s.compare(s.size() - n, n, tail) == 0;
}

// The folder's names ending in `tail` (CutFs).
size_t namesEnding(const cutfs::CutFs& fs, const char* tail) {
  size_t n = 0;
  for (const std::string& name : folderNames(fs)) n += endsWith(name, tail) ? 1 : 0;
  return n;
}

size_t twinsIn(const cutfs::CutFs& fs) {
  size_t n = 0;
  for (const std::string& name : folderNames(fs)) n += name.size() == 12 && name.compare(8, 3, ".xl") == 0 ? 1 : 0;
  return n;
}

// A create, trash() and untrash() on either card: the bytes back exactly, the .del kept by the
// listing the record keeps it for, the playlist listed again with its seq; no cluster lost.
void trashUntrash(tagstore::Fs& fs, pf::Dir& dir, const std::function<uint32_t()>& freeNow) {
  Library lib;
  Draws draws{{0x2a}};
  const Made m = createIn(fs, dir, nullptr, "Road trip", {lib.id(0), lib.id(3), lib.id(1)}, lib.catalog, draws);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::Ok), static_cast<int>(m.what));
  const std::string before = fileText(fs, pathOf(0x2a));
  const uint32_t freeBefore = freeNow ? freeNow() : 0;
  const playlist::Edited e = pf::trash(fs, 0x2a);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Edited::What::Ok), static_cast<int>(e.what));
  TEST_ASSERT_EQUAL_UINT32(0x2a, e.id);
  TEST_ASSERT_TRUE(e.touched);
  TEST_ASSERT_EQUAL_STRING("(none)", fileText(fs, pathOf(0x2a)).c_str());
  TEST_ASSERT_TRUE(fileText(fs, kDel) == before);
  // The listing the Undo record keeps it for: nothing listed, the .del kept.
  playlist::Catalogue* c = nullptr;
  pf::Listed got = listOf(fs, dir, &c, 0x2a);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(pf::Listed::Got::Ok), static_cast<int>(got.got));
  TEST_ASSERT_EQUAL_UINT32(0, c->count);
  TEST_ASSERT_EQUAL_UINT32(1, got.trash);
  TEST_ASSERT_EQUAL_UINT32(0, got.purged);
  TEST_ASSERT_TRUE(fileText(fs, kDel) == before);
  Heap::release(c);
  if (freeNow) TEST_ASSERT_EQUAL_UINT32(freeBefore, freeNow());
  // Back: byte for byte, listed with its seq (its place in the picker's order).
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Undid::Ok), static_cast<int>(pf::untrash(fs, 0x2a)));
  TEST_ASSERT_EQUAL_STRING(before.c_str(), fileText(fs, pathOf(0x2a)).c_str());
  TEST_ASSERT_EQUAL_STRING("(none)", fileText(fs, kDel).c_str());
  got = listOf(fs, dir, &c);
  TEST_ASSERT_EQUAL_UINT32(1, c->count);
  TEST_ASSERT_EQUAL_UINT32(0x2a, c->entries[0].id);
  TEST_ASSERT_EQUAL_UINT32(m.seq, c->entries[0].seq);
  TEST_ASSERT_EQUAL_UINT32(3, c->entries[0].tracks);
  TEST_ASSERT_EQUAL_UINT32(0, got.trash);
  Heap::release(c);
  if (freeNow) TEST_ASSERT_EQUAL_UINT32(freeBefore, freeNow());
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

}  // namespace

void test_trash_then_untrash_is_byte_identical() {
  {
    cutfs::CutFs fs;
    CutDir dir(fs);
    trashUntrash(fs, dir, nullptr);
    TEST_ASSERT_TRUE(fs.violations.empty());
    TEST_ASSERT_EQUAL_UINT32(1, folderNames(fs).size());
  }
  {
    FatCard card;
    fatmodel::ModelFs fs;
    ModelDir dir;
    trashUntrash(fs, dir, freeClusters);
  }
}

// A whole <id>.tmp beside the file (a listing kept it, or none ran since a cut): settled before the
// rename, so no listing promotes it (the deleted playlist back). On another chain: removed; on the
// file's: moved to a twin.
void test_trash_settles_a_leftover_tmp_first() {
  Library lib;
  for (int shared = 0; shared < 2; ++shared) {
    cutfs::CutFs fs;
    CutDir dir(fs, true);
    Draws draws{{0x2a}};
    createIn(fs, dir, nullptr, "Road trip", {lib.id(0), lib.id(3)}, lib.catalog, draws);
    if (shared) {
      fs.link(pathOf(0x2a), kTmp);
    } else {
      fs.put(kTmp, bytesOf(header(1, 0, 1, 7, "Road trip") + kFiles[5] + "\n"));  // whole
    }
    const playlist::Edited e = pf::trash(fs, 0x2a);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Edited::What::Ok), static_cast<int>(e.what));
    TEST_ASSERT_FALSE(hasTmp(fs));
    TEST_ASSERT_EQUAL_UINT32(shared ? 1u : 0u, twinsIn(fs));
    playlist::Catalogue* c = nullptr;
    const pf::Listed got = listOf(fs, dir, &c);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(pf::Listed::Got::Ok), static_cast<int>(got.got));
    TEST_ASSERT_EQUAL_UINT32(0, c->count);
    TEST_ASSERT_EQUAL_UINT32(0, got.promoted);
    TEST_ASSERT_EQUAL_UINT32(1, got.purged);
    TEST_ASSERT_FALSE(hasTmp(fs));
    TEST_ASSERT_EQUAL_UINT32(0, namesEnding(fs, ".txt") + namesEnding(fs, ".del"));
    // Shared: the .del on the twin's chain moved to the next twin, nothing freed.
    TEST_ASSERT_EQUAL_UINT32(shared ? 2u : 0u, folderNames(fs).size());
    TEST_ASSERT_TRUE(fs.violations.empty());
    Heap::release(c);
  }
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// A .del of the id already there (one a computer copied back, say): retired, then the rename.
void test_trash_retires_a_stale_del() {
  Library lib;
  cutfs::CutFs fs;
  CutDir dir(fs, true);
  Draws draws{{0x2a}};
  createIn(fs, dir, nullptr, "Road trip", {lib.id(0)}, lib.catalog, draws);
  const std::string before = fileText(fs, pathOf(0x2a));
  fs.put(kDel, bytesOf(header(0, 0, 0, 9, "Stale")));
  const playlist::Edited e = pf::trash(fs, 0x2a);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Edited::What::Ok), static_cast<int>(e.what));
  TEST_ASSERT_TRUE(fileText(fs, kDel) == before);
  TEST_ASSERT_EQUAL_UINT32(1, folderNames(fs).size());
  TEST_ASSERT_TRUE(fs.violations.empty());
}

void test_trash_and_untrash_refusals() {
  Library lib;
  cutfs::CutFs fs;
  CutDir dir(fs, true);
  // No file: Missing, no step, not touched.
  playlist::Edited e = pf::trash(fs, 0x2a);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Edited::What::Missing), static_cast<int>(e.what));
  TEST_ASSERT_FALSE(e.touched);
  TEST_ASSERT_EQUAL_INT(0, fs.steps);
  e = pf::trash(fs, 0);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Edited::What::Missing), static_cast<int>(e.what));
  // Untrash with no .del: Missing; id 0: Nothing.
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Undid::Missing), static_cast<int>(pf::untrash(fs, 0x2a)));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Undid::Nothing), static_cast<int>(pf::untrash(fs, 0)));
  // A .txt there (the delete taken back already, or a new file): Changed, nothing done.
  Draws draws{{0x2a}};
  createIn(fs, dir, nullptr, "Road trip", {lib.id(0)}, lib.catalog, draws);
  fs.put(kDel, bytesOf(header(0, 0, 0, 9, "Stale")));
  const std::vector<std::string> names = folderNames(fs);
  const std::string txt = fileText(fs, pathOf(0x2a)), del = fileText(fs, kDel);
  fs.steps = 0;
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Undid::Changed), static_cast<int>(pf::untrash(fs, 0x2a)));
  TEST_ASSERT_EQUAL_INT(0, fs.steps);
  TEST_ASSERT_TRUE(folderNames(fs) == names);
  TEST_ASSERT_TRUE(fileText(fs, pathOf(0x2a)) == txt);
  TEST_ASSERT_TRUE(fileText(fs, kDel) == del);
  TEST_ASSERT_TRUE(fs.violations.empty());
}

// Every .del but the one the Undo record keeps, purged by the listing (up to 4 a listing); one on
// its playlist's chain (a cut trash) moved to a twin, the playlist standing; one whose retire the
// card refuses left for the next listing, which goes on.
void test_listing_purges_all_but_kept() {
  {
    cutfs::CutFs fs;
    CutDir dir(fs, true);
    for (uint32_t id : {0x0au, 0x0bu, 0x0cu}) {
      fs.put(std::string("/.player/playlists/0000000") + static_cast<char>('a' + (id - 0x0a)) + ".del",
             bytesOf(header(0, 0, 0, id, "Gone")));
    }
    fs.put(pathOf(0x10), bytesOf(header(0, 0, 0, 1, "Kept")));
    playlist::Catalogue* c = nullptr;
    const pf::Listed got = listOf(fs, dir, &c, 0x0b);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(pf::Listed::Got::Ok), static_cast<int>(got.got));
    TEST_ASSERT_EQUAL_UINT32(1, c->count);
    TEST_ASSERT_EQUAL_UINT32(3, got.trash);
    TEST_ASSERT_EQUAL_UINT32(2, got.purged);
    const std::vector<std::string> left = folderNames(fs);
    TEST_ASSERT_EQUAL_UINT32(2, left.size());
    TEST_ASSERT_TRUE(std::find(left.begin(), left.end(), "0000000b.del") != left.end());
    TEST_ASSERT_TRUE(std::find(left.begin(), left.end(), "00000010.txt") != left.end());
    Heap::release(c);
    // The record gone (keep 0): the last one too.
    const pf::Listed next = listOf(fs, dir, &c);
    TEST_ASSERT_EQUAL_UINT32(1, next.trash);
    TEST_ASSERT_EQUAL_UINT32(1, next.purged);
    TEST_ASSERT_EQUAL_UINT32(1, folderNames(fs).size());
    TEST_ASSERT_TRUE(fs.violations.empty());
    Heap::release(c);
  }
  {
    // Six: four purged by this listing, two by the next.
    cutfs::CutFs fs;
    CutDir dir(fs, true);
    for (uint32_t id = 1; id <= 6; ++id) {
      char p[40];
      TEST_ASSERT_TRUE(pf::trashPath(id, p, sizeof(p)));
      fs.put(p, bytesOf(header(0, 0, 0, id, "Gone")));
    }
    playlist::Catalogue* c = nullptr;
    pf::Listed got = listOf(fs, dir, &c);
    TEST_ASSERT_EQUAL_UINT32(6, got.trash);
    TEST_ASSERT_EQUAL_UINT32(4, got.purged);
    Heap::release(c);
    got = listOf(fs, dir, &c);
    TEST_ASSERT_EQUAL_UINT32(2, got.trash);
    TEST_ASSERT_EQUAL_UINT32(2, got.purged);
    TEST_ASSERT_TRUE(folderNames(fs).empty());
    Heap::release(c);
  }
  {
    // A cut trash: the .del on its playlist's chain. Moved to a twin (counted), the playlist listed
    // (the delete undone by the cut), nothing freed.
    Library lib;
    cutfs::CutFs fs;
    CutDir dir(fs, true);
    Draws draws{{0x2a}};
    createIn(fs, dir, nullptr, "Road trip", {lib.id(0)}, lib.catalog, draws);
    const std::string before = fileText(fs, pathOf(0x2a));
    fs.link(pathOf(0x2a), kDel);
    playlist::Catalogue* c = nullptr;
    const pf::Listed got = listOf(fs, dir, &c);
    TEST_ASSERT_TRUE(fs.violations.empty());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(pf::Listed::Got::Ok), static_cast<int>(got.got));
    TEST_ASSERT_EQUAL_UINT32(1, c->count);
    TEST_ASSERT_EQUAL_UINT32(1, got.purged);
    TEST_ASSERT_EQUAL_UINT32(1, got.twins);
    TEST_ASSERT_TRUE(fs.shared(pathOf(0x2a), "/.player/playlists/0000002a.xl1"));
    TEST_ASSERT_EQUAL_STRING("(none)", fileText(fs, kDel).c_str());
    TEST_ASSERT_TRUE(fileText(fs, pathOf(0x2a)) == before);
    Heap::release(c);
  }
  {
    // Its retire refused: left, the listing Ok all the same; the next one purges it.
    cutfs::CutFs cut;
    CutDir dir(cut, true);
    cut.put(kDel, bytesOf(header(0, 0, 0, 1, "Gone")));
    faultfs::FaultFs fs(cut);
    fs.noRemove.fail = -1;
    playlist::Catalogue* c = nullptr;
    pf::Listed got = listOf(fs, dir, &c);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(pf::Listed::Got::Ok), static_cast<int>(got.got));
    TEST_ASSERT_EQUAL_UINT32(1, got.trash);
    TEST_ASSERT_EQUAL_UINT32(0, got.purged);
    TEST_ASSERT_EQUAL_UINT32(1, folderNames(cut).size());
    Heap::release(c);
    // ... and its question failing: the same.
    fs.noRemove.fail = 0;
    fs.noEntry.fail = 1;
    got = listOf(fs, dir, &c);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(pf::Listed::Got::Ok), static_cast<int>(got.got));
    TEST_ASSERT_EQUAL_UINT32(0, got.purged);
    TEST_ASSERT_EQUAL_UINT32(1, folderNames(cut).size());
    Heap::release(c);
    got = listOf(fs, dir, &c);
    TEST_ASSERT_EQUAL_UINT32(1, got.purged);
    TEST_ASSERT_TRUE(folderNames(cut).empty());
    TEST_ASSERT_TRUE(cut.violations.empty());
    Heap::release(c);
  }
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

namespace {

// The old files a delete starts from: three lines; three with a whole leftover tmp of its own on
// another chain; one sharing a twin's chain; three with a stale .del on a chain of its own (a
// computer's copy: the retire removes it); three with a .del on the file's own chain (a rename cut
// half way: the retire moves it to a twin).
std::vector<Start> trashStarts(const Library& lib) {
  std::vector<Start> v;
  const std::vector<Start> all = starts(lib);
  v.push_back(all[0]);
  v.push_back({"3 lines and a leftover tmp",
               [](cutfs::CutFs& cut, const Library&) {
                 cut.put(pathOf(0x2a), bytesOf(header(3, 0, 3, 1, "Road trip") + kFiles[0] + "\n" + kFiles[3] + "\n" +
                                               kFiles[1] + "\n"));
                 cut.put(kTmp, bytesOf(header(1, 0, 1, 7, "Road trip") + kFiles[5] + "\n"));
               },
               {}});
  v.push_back(all[3]);
  v.push_back({"3 lines and a stale .del",
               [all](cutfs::CutFs& cut, const Library& l) {
                 all[0].put(cut, l);
                 cut.put(kDel, bytesOf(header(0, 0, 0, 9, "Stale")));
               },
               {}});
  v.push_back({"3 lines and a half rename's .del",
               [all](cutfs::CutFs& cut, const Library& l) {
                 all[0].put(cut, l);
                 cut.link(pathOf(0x2a), kDel);
               },
               {}});
  return v;
}

// After a cut, the next boot's listing (`keep`): the playlist whole with its old bytes, or none and
// no .txt, .tmp or .del of it (but the .del `keep` names); the twins counted as left; nothing freed.
// Returns whether the playlist was listed.
bool listedAfter(const cutfs::CutFs& cut, cutfs::Variant v, uint32_t keep, const std::string& old,
                 const Library& lib, const char* msg) {
  cutfs::CutFs next = cut.reboot(v);
  CutDir nextDir(next, true);
  playlist::Catalogue* c = nullptr;
  const pf::Listed got = listOf(next, nextDir, &c, keep);
  TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(pf::Listed::Got::Ok), static_cast<int>(got.got), msg);
  const bool listed = c->count == 1;
  if (listed) {
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0x2a, c->entries[0].id, msg);
    TEST_ASSERT_TRUE_MESSAGE(fileText(next, pathOf(0x2a)) == old, msg);
    playlist::Doc* doc = nullptr;
    const playlist::Read r =
        pf::load(next, 0x2a, lib.catalog, secondsOf, nullptr, 0, gWork, Heap::alloc, Heap::release, &doc);
    TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(playlist::Opened::Ok), static_cast<int>(r.got), msg);
    Heap::release(doc);
  } else {
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c->count, msg);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, namesEnding(next, ".txt"), msg);
    if (keep) {
      TEST_ASSERT_TRUE_MESSAGE(fileText(next, kDel) == old, msg);
    } else {
      TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, namesEnding(next, ".del"), msg);
    }
  }
  TEST_ASSERT_FALSE_MESSAGE(hasTmp(next), msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(twinsIn(next), got.twins, msg);
  TEST_ASSERT_TRUE_MESSAGE(next.violations.empty(), msg);
  Heap::release(c);
  return listed;
}

}  // namespace

// A power cut at every step of a delete (prepareTmp()'s, a stale .del's, the rename's two directory
// writes) and once it is done (the toast up: the record lost with the RAM), the card as the next
// boot finds it three ways: the next listing (no record: keep 0) shows the playlist whole, or none
// and no .txt, .tmp or .del of it left (the twins a shared chain leaves counted); never a chain
// another name uses freed; both seen.
void test_trash_cut_at_every_step() {
  Library lib;
  const cutfs::Variant variants[] = {cutfs::Variant::InOrder, cutfs::Variant::LoseUnsynced, cutfs::Variant::Torn};
  for (const Start& start : trashStarts(lib)) {
    std::string old;
    long steps = 0;
    bool stale = false;
    {
      cutfs::CutFs fs;
      start.put(fs, lib);
      old = fileText(fs, pathOf(0x2a));
      stale = fileText(fs, kDel) != "(none)";
      fs.steps = 0;
      TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(playlist::Edited::What::Ok),
                                    static_cast<int>(pf::trash(fs, 0x2a).what), start.what);
      steps = fs.steps;
    }
    // (A stale .del's retire is cut too: its remove, or its rename to a twin, then the rename's two.)
    TEST_ASSERT_TRUE_MESSAGE(steps >= (stale ? 3 : 2), start.what);
    int oldSeen = 0, goneSeen = 0;
    for (long k = 1; k <= steps + 1; ++k) {
      cutfs::CutFs fs;
      start.put(fs, lib);
      fs.steps = 0;
      fs.cutAt = k;  // (steps + 1: after it)
      const playlist::Edited e = pf::trash(fs, 0x2a);
      char msg[96];
      std::snprintf(msg, sizeof(msg), "%s: cut at step %ld of %ld", start.what, k, steps);
      TEST_ASSERT_TRUE_MESSAGE((e.what == playlist::Edited::What::Ok) == (k > steps), msg);
      TEST_ASSERT_TRUE_MESSAGE(fs.violations.empty(), msg);
      for (cutfs::Variant v : variants) {
        std::snprintf(msg, sizeof(msg), "%s: cut at step %ld of %ld, variant %d", start.what, k, steps,
                      static_cast<int>(v));
        if (listedAfter(fs, v, 0, old, lib, msg)) {
          ++oldSeen;
        } else {
          ++goneSeen;
        }
      }
    }
    TEST_ASSERT_TRUE_MESSAGE(oldSeen > 0, start.what);
    TEST_ASSERT_TRUE_MESSAGE(goneSeen > 0, start.what);
  }
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// A power cut at every step of a delete's Undo: with the record kept (a listing that keeps the
// .del), the playlist whole or its .del kept; without it, the playlist whole or gone; both seen.
void test_untrash_cut_at_every_step() {
  Library lib;
  const cutfs::Variant variants[] = {cutfs::Variant::InOrder, cutfs::Variant::LoseUnsynced, cutfs::Variant::Torn};
  for (const Start& start : trashStarts(lib)) {
    std::string old;
    long steps = 0;
    const auto trashed = [&](cutfs::CutFs& fs) {
      start.put(fs, lib);
      old = fileText(fs, pathOf(0x2a));
      TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(playlist::Edited::What::Ok),
                                    static_cast<int>(pf::trash(fs, 0x2a).what), start.what);
    };
    {
      cutfs::CutFs fs;
      trashed(fs);
      fs.steps = 0;
      TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(Undid::Ok), static_cast<int>(pf::untrash(fs, 0x2a)), start.what);
      steps = fs.steps;
      TEST_ASSERT_TRUE_MESSAGE(fileText(fs, pathOf(0x2a)) == old, start.what);
    }
    TEST_ASSERT_TRUE_MESSAGE(steps >= 2, start.what);
    int backSeen = 0, keptSeen = 0, goneSeen = 0;
    for (long k = 1; k <= steps; ++k) {
      cutfs::CutFs fs;
      trashed(fs);
      fs.steps = 0;
      fs.cutAt = k;
      char msg[96];
      std::snprintf(msg, sizeof(msg), "%s: cut at step %ld of %ld", start.what, k, steps);
      TEST_ASSERT_TRUE_MESSAGE(pf::untrash(fs, 0x2a) != Undid::Ok, msg);
      for (cutfs::Variant v : variants) {
        std::snprintf(msg, sizeof(msg), "%s: cut at step %ld of %ld, variant %d, kept", start.what, k, steps,
                      static_cast<int>(v));
        if (listedAfter(fs, v, 0x2a, old, lib, msg)) {
          ++backSeen;
        } else {
          ++keptSeen;
        }
        std::snprintf(msg, sizeof(msg), "%s: cut at step %ld of %ld, variant %d, not kept", start.what, k, steps,
                      static_cast<int>(v));
        if (listedAfter(fs, v, 0, old, lib, msg)) {
          ++backSeen;
        } else {
          ++goneSeen;
        }
      }
    }
    TEST_ASSERT_TRUE_MESSAGE(backSeen > 0, start.what);
    TEST_ASSERT_TRUE_MESSAGE(keptSeen > 0, start.what);
    TEST_ASSERT_TRUE_MESSAGE(goneSeen > 0, start.what);
  }
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// A card that refuses one call: a question (CardFailed, nothing done), the rename (Failed, the
// playlist stands), a rename cut half way (Failed, its .del retired at once to a twin: the playlist
// stands and the next listing lists it), a leftover tmp's remove (CardFailed).
void test_trash_on_a_failing_card() {
  Library lib;
  enum Knob { Entry, Rename, HalfRename, TmpRemove, kKnobs };
  const char* const names[] = {"noEntry", "noRename", "halfRename", "noRemove (the leftover tmp)"};
  for (int k = 0; k < kKnobs; ++k) {
    const char* msg = names[k];
    cutfs::CutFs cut;
    CutDir dir(cut, true);
    Draws draws{{0x2a}};
    createIn(cut, dir, nullptr, "Road trip", {lib.id(0), lib.id(3)}, lib.catalog, draws);
    const std::string old = fileText(cut, pathOf(0x2a));
    if (k == TmpRemove) cut.put(kTmp, bytesOf("a leftover\n"));
    const std::vector<std::string> before = folderNames(cut);
    faultfs::FaultFs fs(cut);
    if (k == Entry) fs.noEntry.fail = 1;
    if (k == Rename) fs.noRename.fail = 1;
    if (k == HalfRename) fs.halfRename.fail = 1;
    if (k == TmpRemove) fs.noRemove.fail = 1;
    const playlist::Edited e = pf::trash(fs, 0x2a);
    const playlist::Edited::What want = k == Entry || k == TmpRemove ? playlist::Edited::What::CardFailed
                                                                     : playlist::Edited::What::Failed;
    TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(want), static_cast<int>(e.what), msg);
    TEST_ASSERT_EQUAL_MESSAGE(k != Entry, e.touched, msg);
    TEST_ASSERT_TRUE_MESSAGE(fileText(cut, pathOf(0x2a)) == old, msg);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, namesEnding(cut, ".del"), msg);
    if (k == HalfRename) {
      TEST_ASSERT_TRUE_MESSAGE(cut.shared(pathOf(0x2a), "/.player/playlists/0000002a.xl1"), msg);
    } else {
      TEST_ASSERT_TRUE_MESSAGE(folderNames(cut) == before, msg);
    }
    // The next listing: the playlist, whole.
    playlist::Catalogue* c = nullptr;
    listOf(cut, dir, &c);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, c->count, msg);
    Heap::release(c);
    TEST_ASSERT_TRUE_MESSAGE(fileText(cut, pathOf(0x2a)) == old, msg);
    TEST_ASSERT_TRUE_MESSAGE(cut.violations.empty(), msg);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, cut.openNow, msg);
  }
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// A delete's Undo on a card that refuses one call: a question or the rename (the .del untouched: a
// second try puts it back), a rename cut half way (Ok: the playlist back, its .del moved to a twin;
// a second try finds the .txt: Changed, nothing done).
void test_untrash_on_a_failing_card() {
  Library lib;
  enum Knob { Entry, Rename, HalfRename, kKnobs };
  const char* const names[] = {"noEntry", "noRename", "halfRename"};
  for (int k = 0; k < kKnobs; ++k) {
    const char* msg = names[k];
    cutfs::CutFs cut;
    CutDir dir(cut, true);
    Draws draws{{0x2a}};
    createIn(cut, dir, nullptr, "Road trip", {lib.id(0), lib.id(3)}, lib.catalog, draws);
    const std::string old = fileText(cut, pathOf(0x2a));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Edited::What::Ok), static_cast<int>(pf::trash(cut, 0x2a).what));
    faultfs::FaultFs fs(cut);
    if (k == Entry) fs.noEntry.fail = 1;
    if (k == Rename) fs.noRename.fail = 1;
    if (k == HalfRename) fs.halfRename.fail = 1;
    const Undid u = pf::untrash(fs, 0x2a);
    if (k == HalfRename) {
      TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(Undid::Ok), static_cast<int>(u), msg);
      TEST_ASSERT_TRUE_MESSAGE(fileText(cut, pathOf(0x2a)) == old, msg);
      TEST_ASSERT_EQUAL_STRING_MESSAGE("(none)", fileText(cut, kDel).c_str(), msg);
      TEST_ASSERT_TRUE_MESSAGE(cut.shared(pathOf(0x2a), "/.player/playlists/0000002a.xl1"), msg);
      const std::vector<std::string> now = folderNames(cut);
      cut.steps = 0;
      TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(Undid::Changed), static_cast<int>(pf::untrash(cut, 0x2a)), msg);
      TEST_ASSERT_EQUAL_INT_MESSAGE(0, cut.steps, msg);
      TEST_ASSERT_TRUE_MESSAGE(folderNames(cut) == now, msg);
    } else {
      TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(k == Entry ? Undid::CardFailed : Undid::Failed),
                                    static_cast<int>(u), msg);
      TEST_ASSERT_EQUAL_STRING_MESSAGE("(none)", fileText(cut, pathOf(0x2a)).c_str(), msg);
      TEST_ASSERT_TRUE_MESSAGE(fileText(cut, kDel) == old, msg);
      TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, folderNames(cut).size(), msg);
      TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(Undid::Ok), static_cast<int>(pf::untrash(cut, 0x2a)), msg);
      TEST_ASSERT_TRUE_MESSAGE(fileText(cut, pathOf(0x2a)) == old, msg);
    }
    TEST_ASSERT_TRUE_MESSAGE(cut.violations.empty(), msg);
  }
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

namespace {

// A rename cut half way leaves <id>.txt and <id>.del on one chain; replace()'s remove of the old
// file asks only the tmp and the twins, so the next write to the playlist retires the .del first
// (io::settleTrash()), before any listing would. `faulty` (FaultFs or ModelFaults) over `plain`;
// `chainsOk`: no chain a name uses freed. `which`: (a) a half trash() whose retire is refused too,
// then add(); (b) the same, then undoAdd(); (c) a half untrash() whose retire is refused, then add();
// (d) a .del on a chain of its own beside the live file (a computer's copy), then add(); (e)
// settleTrash()'s question failing: the add CardFailed, nothing written.
template <class Faulty>
void halfRenameThenWrite(tagstore::Fs& plain, Faulty& faulty, pf::Dir& dir, int which,
                         const std::function<bool()>& chainsOk, const char* msg) {
  Library lib;
  Draws draws{{0x2a}};
  TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(Made::What::Ok),
                                static_cast<int>(createIn(plain, dir, nullptr, "Road trip", {lib.id(0), lib.id(3)},
                                                          lib.catalog, draws).what),
                                msg);
  const std::string made = fileText(plain, pathOf(0x2a));
  pf::AddUndo u;
  if (which == 1) {
    TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(Added::What::Ok),
                                  static_cast<int>(addTo(plain, nullptr, 0x2a, {lib.id(1)}, lib.catalog, &u).what), msg);
  }
  const std::string before = fileText(plain, pathOf(0x2a));
  if (which <= 2) {
    if (which == 2) {
      TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(playlist::Edited::What::Ok),
                                    static_cast<int>(pf::trash(plain, 0x2a).what), msg);
    }
    // The rename cut half way, and the retire's own rename refused: both names on one chain.
    faulty.noRename.skip = 1;
    faulty.noRename.fail = 1;
    faulty.halfRename.fail = 1;
    if (which == 2) {
      TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(Undid::Failed), static_cast<int>(pf::untrash(faulty, 0x2a)), msg);
    } else {
      TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(playlist::Edited::What::Failed),
                                    static_cast<int>(pf::trash(faulty, 0x2a).what), msg);
    }
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(plain.firstCluster(pathOf(0x2a).c_str()), plain.firstCluster(kDel), msg);
    TEST_ASSERT_TRUE_MESSAGE(plain.firstCluster(kDel) != 0, msg);
  } else if (which == 3) {
    writeFile(plain, kDel, header(1, 0, 1, 9, "A copy") + kFiles[2] + "\n");
  }
  TEST_ASSERT_TRUE_MESSAGE(fileText(plain, pathOf(0x2a)) == before, msg);
  TEST_ASSERT_TRUE_MESSAGE(chainsOk(), msg);
  if (which == 4) {
    faulty.noEntry.fail = 1;
    const Added a = addTo(faulty, nullptr, 0x2a, {lib.id(2)}, lib.catalog);
    TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(Added::What::CardFailed), static_cast<int>(a.what), msg);
    TEST_ASSERT_FALSE_MESSAGE(a.touched, msg);
    TEST_ASSERT_TRUE_MESSAGE(fileText(plain, pathOf(0x2a)) == before, msg);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("(none)", fileText(plain, kTmp).c_str(), msg);
  } else if (which == 1) {
    // (Before any listing.)
    uint32_t bytes = 0;
    TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(Undid::Ok), static_cast<int>(undoIn(plain, u, &bytes)), msg);
    TEST_ASSERT_TRUE_MESSAGE(fileText(plain, pathOf(0x2a)) == made, msg);
  } else {
    const Added a = addTo(plain, nullptr, 0x2a, {lib.id(2)}, lib.catalog);
    TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(Added::What::Ok), static_cast<int>(a.what), msg);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(3, a.tracks, msg);
  }
  TEST_ASSERT_TRUE_MESSAGE(chainsOk(), msg);
  if (which != 4) TEST_ASSERT_EQUAL_STRING_MESSAGE("(none)", fileText(plain, kDel).c_str(), msg);
  playlist::Catalogue* c = nullptr;
  listOf(plain, dir, &c);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, c->count, msg);
  Heap::release(c);
  TEST_ASSERT_TRUE_MESSAGE(chainsOk(), msg);
  TEST_ASSERT_EQUAL_INT_MESSAGE(0, Heap::live, msg);
}

}  // namespace

void test_a_half_rename_never_frees_a_chain() {
  const char* const names[] = {"(a) a half trash, then an add", "(b) a half trash, then an add's Undo",
                               "(c) a half untrash, then an add", "(d) a computer's .del beside it, then an add",
                               "(e) the .del's question failing"};
  for (int which = 0; which < 5; ++which) {
    {
      cutfs::CutFs cut;
      CutDir dir(cut, true);
      faultfs::FaultFs faulty(cut);
      halfRenameThenWrite(cut, faulty, dir, which, [&cut] { return cut.violations.empty(); }, names[which]);
    }
    {
      FatCard card;
      fatmodel::ModelFs model;
      ModelDir dir;
      TEST_ASSERT_TRUE(dir.make(playlist::kFolder));
      const uint32_t empty = freeClusters();
      plfix::ModelFaults faulty(model);
      halfRenameThenWrite(model, faulty, dir, which, [empty] { return freeClusters() + folderClusters() == empty; },
                          names[which]);
    }
  }
  // A playlist on a twin's chain, deleted: its .del shares the twin's chain. The listing the record
  // keeps it for leaves both; the next one moves the .del to another twin: the twin never removed
  // while the .del names its chain.
  Library lib;
  cutfs::CutFs fs;
  CutDir dir(fs, true);
  putSharingATwin(fs, lib);
  const std::string xl1 = "/.player/playlists/0000002a.xl1";
  TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Edited::What::Ok), static_cast<int>(pf::trash(fs, 0x2a).what));
  TEST_ASSERT_TRUE(fs.shared(kDel, xl1));
  playlist::Catalogue* c = nullptr;
  pf::Listed got = listOf(fs, dir, &c, 0x2a);
  TEST_ASSERT_EQUAL_UINT32(0, got.purged);
  TEST_ASSERT_EQUAL_UINT32(1, got.twins);
  TEST_ASSERT_TRUE(fs.shared(kDel, xl1));
  Heap::release(c);
  got = listOf(fs, dir, &c);
  TEST_ASSERT_EQUAL_UINT32(1, got.purged);
  TEST_ASSERT_EQUAL_UINT32(2, got.twins);
  TEST_ASSERT_TRUE(fs.shared(xl1, "/.player/playlists/0000002a.xl2"));
  TEST_ASSERT_EQUAL_STRING("(none)", fileText(fs, kDel).c_str());
  TEST_ASSERT_TRUE(fs.violations.empty());
  Heap::release(c);
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// ---- the picker's New taken back; a rename's Undo ----

// Only while the file is as it was made: then trash()ed (no record: the next listing purges it).
void test_unmake_trashes_only_as_made() {
  Library lib;
  for (int k = 0; k < 6; ++k) {
    cutfs::CutFs fs;
    CutDir dir(fs, true);
    Draws draws{{0x2a}};
    const Made m = createIn(fs, dir, nullptr, "Road trip", {lib.id(0), lib.id(3)}, lib.catalog, draws);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::Ok), static_cast<int>(m.what));
    pf::AddUndo made;
    made.id = m.id;
    made.newHeader = m.header;
    made.newBytes = m.bytes;
    made.newSeq = m.seq;
    made.newTracks = m.tracks;
    Undid want = Undid::Changed;
    if (k == 0) {
      want = Undid::Ok;
    } else if (k == 1) {  // an add to it
      TEST_ASSERT_EQUAL_INT(static_cast<int>(Added::What::Ok),
                            static_cast<int>(addTo(fs, nullptr, 0x2a, {lib.id(1)}, lib.catalog).what));
    } else if (k == 2) {  // a byte appended by a computer
      std::vector<uint8_t> b = fs.bytes(pathOf(0x2a));
      b.push_back('\n');
      fs.put(pathOf(0x2a), b);
    } else if (k == 3) {  // its seq alone (the size and the header's length kept)
      std::vector<uint8_t> b = fs.bytes(pathOf(0x2a));
      TEST_ASSERT_EQUAL_UINT8('1', b[25]);  // "mstream-playlist 1 2 0 2 1 Road trip"
      b[25] = '3';
      fs.put(pathOf(0x2a), b);
    } else if (k == 4) {
      TEST_ASSERT_TRUE(fs.remove(pathOf(0x2a).c_str()));
      want = Undid::Missing;
    } else {
      made.id = 0;
      want = Undid::Nothing;
    }
    const std::string before = fileText(fs, pathOf(0x2a));
    const std::vector<std::string> names = folderNames(fs);
    TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(want), static_cast<int>(pf::unmake(fs, made, gWork)),
                                  std::to_string(k).c_str());
    if (want == Undid::Ok) {
      TEST_ASSERT_EQUAL_STRING("(none)", fileText(fs, pathOf(0x2a)).c_str());
      TEST_ASSERT_TRUE(fileText(fs, kDel) == before);
      playlist::Catalogue* c = nullptr;
      const pf::Listed got = listOf(fs, dir, &c);
      TEST_ASSERT_EQUAL_UINT32(0, c->count);
      TEST_ASSERT_EQUAL_UINT32(1, got.purged);
      TEST_ASSERT_TRUE(folderNames(fs).empty());
      Heap::release(c);
    } else {
      TEST_ASSERT_TRUE(fileText(fs, pathOf(0x2a)) == before);
      TEST_ASSERT_TRUE(folderNames(fs) == names);
    }
    TEST_ASSERT_EQUAL_UINT32(0, fs.openNow);
    TEST_ASSERT_TRUE(fs.violations.empty());
  }
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// An Undo record's name written in place of the file's (a rename's Undo: lib/core PlaylistRewrite):
// the body and the counts as the record says; a name that isn't one: nothing written.
void test_undo_add_writes_a_name() {
  Library lib;
  cutfs::CutFs fs;
  CutDir dir(fs, true);
  Draws draws{{0x2a}};
  createIn(fs, dir, nullptr, "Road trip", {lib.id(0), lib.id(3)}, lib.catalog, draws);
  pf::AddUndo u;
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Added::What::Ok),
                        static_cast<int>(addTo(fs, nullptr, 0x2a, {lib.id(1)}, lib.catalog, &u).what));
  const std::string added = fileText(fs, pathOf(0x2a));
  for (const char* bad : {"", " Kitchen", "Kitchen "}) {
    fs.steps = 0;
    uint32_t bytes = 7;
    TEST_ASSERT_EQUAL_INT(static_cast<int>(Undid::Failed), static_cast<int>(pf::undoAdd(fs, u, gWork, &bytes, bad)));
    TEST_ASSERT_EQUAL_INT(0, fs.steps);
    TEST_ASSERT_EQUAL_UINT32(0, bytes);
    TEST_ASSERT_TRUE(fileText(fs, pathOf(0x2a)) == added);
  }
  uint32_t bytes = 0;
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Undid::Ok), static_cast<int>(pf::undoAdd(fs, u, gWork, &bytes, "Kitchen")));
  const std::string want = header(2, 0, 2, 1, "Kitchen") + kFiles[0] + "\n" + kFiles[3] + "\n";
  TEST_ASSERT_EQUAL_STRING(want.c_str(), fileText(fs, pathOf(0x2a)).c_str());
  TEST_ASSERT_EQUAL_UINT32(want.size(), bytes);
  playlist::Catalogue* c = nullptr;
  listOf(fs, dir, &c);
  TEST_ASSERT_EQUAL_STRING("Kitchen", c->entries[0].name);
  TEST_ASSERT_EQUAL_UINT32(1, c->entries[0].seq);
  TEST_ASSERT_EQUAL_UINT32(2, c->entries[0].tracks);
  Heap::release(c);
  TEST_ASSERT_FALSE(hasTmp(fs));
  TEST_ASSERT_TRUE(fs.violations.empty());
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
  RUN_TEST(test_listing_orders_recent);
  RUN_TEST(test_add_appends);
  RUN_TEST(test_add_dedupes_by_path);
  RUN_TEST(test_add_caps_at_5000);
  RUN_TEST(test_add_nothing_new_writes_nothing);
  RUN_TEST(test_add_refuses_what_it_cant_read);
  RUN_TEST(test_add_name_from_a_computer);
  RUN_TEST(test_add_seq);
  RUN_TEST(test_add_on_a_failing_card);
  RUN_TEST(test_add_cut_at_every_step);
  RUN_TEST(test_add_over_a_twin);
  RUN_TEST(test_add_settles_a_leftover_tmp);
  RUN_TEST(test_undo_add_restores);
  RUN_TEST(test_undo_add_refuses_a_changed_file);
  RUN_TEST(test_undo_add_cut_at_every_step);
  RUN_TEST(test_undo_add_on_a_failing_card);
  RUN_TEST(test_create_skips_a_trashed_id);
  RUN_TEST(test_create_reports_its_header);
  RUN_TEST(test_taken_by_trims_and_folds);
  RUN_TEST(test_trash_then_untrash_is_byte_identical);
  RUN_TEST(test_trash_settles_a_leftover_tmp_first);
  RUN_TEST(test_trash_retires_a_stale_del);
  RUN_TEST(test_trash_and_untrash_refusals);
  RUN_TEST(test_listing_purges_all_but_kept);
  RUN_TEST(test_trash_cut_at_every_step);
  RUN_TEST(test_untrash_cut_at_every_step);
  RUN_TEST(test_trash_on_a_failing_card);
  RUN_TEST(test_untrash_on_a_failing_card);
  RUN_TEST(test_a_half_rename_never_frees_a_chain);
  RUN_TEST(test_unmake_trashes_only_as_made);
  RUN_TEST(test_undo_add_writes_a_name);
  return UNITY_END();
}
