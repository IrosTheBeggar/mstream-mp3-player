// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
// The playlists' folder's test fixtures (lib/core PlaylistFiles,
// PlaylistRewrite): a counting heap for the hooks, the folder over CutFs and
// over the host FatFs model, a 4 GB FAT32 card, a six-track library and its
// lengths, the random ids a create draws, a header's and a file's text, the
// folder's names, a listing, a create, an add and its Undo, a file written,
// the odd lines a computer may leave, the old files an edit starts from
// (three lines; 300 behind a 70-byte header; the odd lines; one sharing a
// twin's chain), and on the FatFs model its free clusters against the
// folder's chains and a rename cut half way (ModelFaults, as FaultFs's
// knobs). Used by test_playlist_files and test_playlist_rewrite
// (each compiles FatFs once, its fatfs_unit.c); include this first. Header
// only, host only.
#include "FatModel.h"
#include "FatModelFs.h"
#include "CutFs.h"
#include "FaultFs.h"

#include <unity.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "LibraryIndex.h"
#include "PlaylistFiles.h"
#include "PlaylistText.h"
#include "TrackCatalog.h"

namespace plfix {

namespace pf = playlistfiles;
using playlist::Added;
using playlist::Made;
using playlist::Undid;

// ---- the hooks: a counting heap ----
struct Heap {
  static inline int live = 0;
  static inline size_t lastBytes = 0;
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

inline playlist::Work gWork;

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
inline FATFS gFatFs;  // (static: a failed assertion jumps past ~FatCard, and FatFs keeps this pointer)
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
inline const char* const kFiles[] = {
    "/music/Daft Punk/Discovery/01 - One More Time.mp3",
    "/music/Daft Punk/Discovery/02 - Aerodynamic.mp3",
    "/music/Daft Punk/Discovery/03 - Digital Love.mp3",
    "/music/Kavinsky/OutRun/08 - Nightcall.mp3",
    "/music/Émilie Simon/Végétal/10 - Le voyage de Pénélope.mp3",
    "/music/Root Track.flac",
};
inline constexpr const char* kGone = "/music/Gone/Away/01 - Not Here.mp3";  // a path the index lacks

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

inline std::map<uint32_t, uint32_t> gSeconds;
inline uint32_t secondsOf(void*, uint32_t id) {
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

inline std::string pathOf(uint32_t id) {
  pf::Paths p;
  TEST_ASSERT_TRUE(pf::paths(id, &p));
  return p.path;
}

inline std::vector<uint8_t> bytesOf(const std::string& s) { return std::vector<uint8_t>(s.begin(), s.end()); }

inline std::string header(uint32_t tracks, uint32_t seconds, uint32_t untimed, uint32_t seq, const char* name) {
  char line[256];
  std::snprintf(line, sizeof(line), "mstream-playlist 1 %u %u %u %u %s\n", static_cast<unsigned>(tracks),
                static_cast<unsigned>(seconds), static_cast<unsigned>(untimed), static_cast<unsigned>(seq), name);
  return line;
}

// A file's bytes through the file interface (either card).
inline std::string fileText(tagstore::Fs& fs, const std::string& path) {
  bool cardFailed = false;
  tagstore::File* f = fs.openRead(path.c_str(), &cardFailed);
  if (!f) return "(none)";
  std::string s(f->size(), '\0');
  if (!s.empty()) TEST_ASSERT_TRUE(f->read(0, &s[0], f->size()));
  fs.close(f);
  return s;
}

// The names under the folder (CutFs).
inline std::vector<std::string> folderNames(const cutfs::CutFs& fs) {
  std::vector<std::string> v;
  for (const std::string& n : fs.names()) {
    if (n.compare(0, 19, "/.player/playlists/") == 0) v.push_back(n.substr(19));
  }
  return v;
}

// (`keep`: the .del a listing keeps, the store's Undo record's delete.)
inline pf::Listed listOf(tagstore::Fs& fs, pf::Dir& dir, playlist::Catalogue** c, uint32_t keep = 0) {
  return pf::list(fs, dir, gWork, Heap::alloc, Heap::release, c, keep);
}

inline Made createIn(tagstore::Fs& fs, pf::Dir& dir, const playlist::Catalogue* listed, const char* name,
              const std::vector<uint32_t>& ids, const TrackCatalog& catalog, Draws& draws) {
  return pf::create(fs, dir, listed, name, ids.data(), static_cast<uint32_t>(ids.size()), catalog, secondsOf,
                    nullptr, Draws::next, &draws, gWork);
}

// 200 (or n) playlists put on the card directly, tiny headers, ids 1..n.
inline void putPlaylists(cutfs::CutFs& fs, uint32_t n) {
  for (uint32_t i = 1; i <= n; ++i) {
    char name[16];
    std::snprintf(name, sizeof(name), "P%03u", static_cast<unsigned>(i));
    fs.put(pathOf(i), bytesOf(header(0, 0, 0, i, name)));
  }
}

inline Added addTo(tagstore::Fs& fs, const playlist::Catalogue* listed, uint32_t id, const std::vector<uint32_t>& ids,
            const TrackCatalog& catalog, pf::AddUndo* undo = nullptr, uint32_t offered = 0) {
  return pf::add(fs, listed, id, ids.data(), static_cast<uint32_t>(ids.size()), offered, catalog, secondsOf, nullptr,
                 gWork, Heap::alloc, Heap::release, undo);
}

inline Undid undoIn(tagstore::Fs& fs, const pf::AddUndo& u, uint32_t* bytes = nullptr) {
  uint32_t b = 0;
  return pf::undoAdd(fs, u, gWork, bytes ? bytes : &b);
}

// A file written through the file interface (the FatFs model; CutFs's steps too).
inline void writeFile(tagstore::Fs& fs, const std::string& path, const std::string& text) {
  tagstore::File* f = fs.open(path.c_str(), tagstore::Fs::Mode::Create);
  TEST_ASSERT_NOT_NULL(f);
  if (!text.empty()) TEST_ASSERT_TRUE(f->write(0, text.data(), static_cast<uint32_t>(text.size())));
  TEST_ASSERT_TRUE(fs.close(f));
}

inline bool hasTmp(const cutfs::CutFs& fs) {
  for (const std::string& n : folderNames(fs)) {
    if (n.size() >= 4 && n.compare(n.size() - 4, 4, ".tmp") == 0) return true;
  }
  return false;
}

// The old file's body for test_add_appends and the cut table's "odd lines" case: a test tone's
// line, a path the index lacks, an empty line, a "\r\n" line, a 300-byte line and a last line
// without its "\n" (6 lines; two of them library tracks).
inline std::string oddBody() {
  const std::string longLine = "/music/" + std::string(293, 'x');
  TEST_ASSERT_EQUAL_UINT32(300, longLine.size());
  return std::string("tone:click120\n") + kGone + "\n\n" + kFiles[1] + "\r\n" + longLine + "\n" + kFiles[2];
}

// The old file an add or an Undo starts from, put on a fresh card (a few ways); and the ids added.
struct Start {
  const char* what;
  std::function<void(cutfs::CutFs&, const Library&)> put;
  std::vector<uint32_t> ids;
};

// The old file sharing a twin's chain: a create whose rename went half way, then a listing (it
// moves the tmp to .xl1, and counts that twin).
inline void putSharingATwin(cutfs::CutFs& cut, const Library& lib) {
  CutDir dir(cut, true);
  faultfs::FaultFs fs(cut);
  fs.halfRename.fail = 1;
  Draws draws{{0x2a}};
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::Failed),
                        static_cast<int>(createIn(fs, dir, nullptr, "Road trip", {lib.id(0), lib.id(3)}, lib.catalog,
                                                  draws).what));
  playlist::Catalogue* c = nullptr;
  const pf::Listed got = listOf(cut, dir, &c);
  TEST_ASSERT_EQUAL_UINT32(1, got.tmps);
  TEST_ASSERT_EQUAL_UINT32(0, got.promoted);
  TEST_ASSERT_EQUAL_UINT32(1, got.twins);  // the one this listing made
  Heap::release(c);
  TEST_ASSERT_TRUE(cut.shared(pathOf(0x2a), "/.player/playlists/0000002a.xl1"));
}

inline std::vector<Start> starts(const Library& lib) {
  std::vector<Start> v;
  v.push_back({"3 lines",
               [](cutfs::CutFs& cut, const Library&) {
                 cut.put(pathOf(0x2a), bytesOf(header(3, 0, 3, 1, "Road trip") + kFiles[0] + "\n" + kFiles[3] + "\n" +
                                               kFiles[1] + "\n"));
               },
               {lib.id(4), lib.id(5)}});
  v.push_back({"300 lines, a 70-byte header",
               [](cutfs::CutFs& cut, const Library&) {
                 const std::string head = header(300, 0, 300, 1, std::string(38, 'h').c_str());
                 TEST_ASSERT_EQUAL_UINT32(70, head.size());
                 std::string text = head;
                 for (int i = 0; i < 300; ++i) text += std::string(kFiles[i % 4]) + "\n";
                 cut.put(pathOf(0x2a), bytesOf(text));
               },
               {lib.id(4), lib.id(5)}});
  v.push_back({"odd lines",
               [](cutfs::CutFs& cut, const Library&) {
                 cut.put(pathOf(0x2a), bytesOf(header(6, 500, 3, 2, "Road trip") + oddBody()));
               },
               {lib.id(4), lib.id(5)}});
  v.push_back({"on a twin's chain", putSharingATwin, {lib.id(4), lib.id(5)}});
  return v;
}

// ---- the FatFs model: its free clusters against its files' chains, and a rename cut half way ----

// A card path as the model has it ("0:/.player/...").
inline std::string modelPath(const char* p) { return fatmodel::path(0, p[0] == '/' ? p + 1 : p); }

// The model's free clusters (f_getfree).
inline uint32_t freeClusters() {
  DWORD n = 0;
  FATFS* vol = nullptr;
  TEST_ASSERT_EQUAL_INT(FR_OK, f_getfree("0:", &n, &vol));
  return static_cast<uint32_t>(n);
}

// The clusters the playlists folder's files hold, a chain two names share counted once: taken
// from freeClusters() with the folder made and empty, what freeClusters() says now when no chain a
// name still uses was freed (and none lost).
inline uint32_t folderClusters() {
  DIR d;
  FILINFO fi;
  std::map<DWORD, uint32_t> chains;
  const uint32_t clusterBytes = static_cast<uint32_t>(gFatFs.csize) * fatmodel::kSS;
  TEST_ASSERT_EQUAL_INT(FR_OK, f_opendir(&d, modelPath(playlist::kFolder).c_str()));
  for (;;) {
    TEST_ASSERT_EQUAL_INT(FR_OK, f_readdir(&d, &fi));
    if (!fi.fname[0]) break;
    if (fi.fattrib & AM_DIR) continue;
    FIL f;
    const std::string at = modelPath((std::string(playlist::kFolder) + "/" + fi.fname).c_str());
    TEST_ASSERT_EQUAL_INT(FR_OK, f_open(&f, at.c_str(), FA_READ));
    if (f.obj.sclust) chains[f.obj.sclust] = static_cast<uint32_t>((f_size(&f) + clusterBytes - 1) / clusterBytes);
    f_close(&f);
  }
  f_closedir(&d);
  uint32_t n = 0;
  for (const auto& kv : chains) n += kv.second;
  return n;
}

// Two names on one chain on the model, as a rename cut between its two directory writes leaves
// them: `to` made empty, then its entry given `from`'s first cluster and size (FatFs's own entry
// update at the close: ff.c's FA_MODIFIED, 0x40).
inline void modelLink(const char* from, const char* to) {
  FIL src;
  TEST_ASSERT_EQUAL_INT(FR_OK, f_open(&src, modelPath(from).c_str(), FA_READ));
  const DWORD sclust = src.obj.sclust;
  const FSIZE_t size = src.obj.objsize;
  f_close(&src);
  FIL dst;
  TEST_ASSERT_EQUAL_INT(FR_OK, f_open(&dst, modelPath(to).c_str(), FA_WRITE | FA_CREATE_NEW));
  dst.obj.sclust = sclust;
  dst.obj.objsize = size;
  dst.flag |= 0x40;
  TEST_ASSERT_EQUAL_INT(FR_OK, f_close(&dst));
}

// The model failing chosen calls, faultfs::FaultFs's knobs of the same names: a question, a rename
// refused, a rename cut half way (the new entry written on the old one's chain, the old one kept).
struct ModelFaults final : tagstore::Fs {
  fatmodel::ModelFs& model;
  faultfs::Knob noEntry, noRename, halfRename;
  explicit ModelFaults(fatmodel::ModelFs& m) : model(m) {}
  tagstore::File* open(const char* p, Mode m) override { return model.open(p, m); }
  tagstore::File* openRead(const char* p, bool* cardFailed) override { return model.openRead(p, cardFailed); }
  Entry entry(const char* p) override {
    if (noEntry.hit()) {
      Entry e;
      e.cardFailed = true;
      return e;
    }
    return model.entry(p);
  }
  bool close(tagstore::File* f) override { return model.close(f); }
  bool exists(const char* p) override { return model.exists(p); }
  bool remove(const char* p) override { return model.remove(p); }
  bool rename(const char* from, const char* to) override {
    if (noRename.hit()) return false;
    if (halfRename.hit()) {
      modelLink(from, to);
      return false;
    }
    return model.rename(from, to);
  }
  uint32_t firstCluster(const char* p) override { return model.firstCluster(p); }
};

}  // namespace plfix
