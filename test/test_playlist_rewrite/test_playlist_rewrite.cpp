// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// Host tests for a playlist's edits on the card and the store's one Undo
// record (lib/core PlaylistRewrite, PlaylistUndo; the playlists step 2c), on
// a card in memory that can lose its power at any step (CutFs, FaultFs) and
// on the host FatFs model, over test/support/PlaylistFixtures.h:
// - a Remove, a move (up and down) and a rename: the new file's exact bytes
//   (the lines the library doesn't list kept byte for byte, each moving with
//   the row it preceded and staying in place when that row goes; every line
//   ended by "\n"; the header's count, its time less the removed rows' known
//   lengths and its untimed less the others', saturating, its seq kept, its
//   name new or the file's trimmed; a computer's long header replaced
//   whole); the new doc equal to a read of the new file, field by field and
//   line by line, over 60 random edits on either card; the record of the
//   file it left;
// - refusals: a file not as the page read it (its size, its header's count,
//   seq, length or name; a same-size swap of two lines caught by a run's
//   newline count, or by its last byte), nothing to do, the same name, a
//   name that isn't one, the caller's inputs (a repeated order, the counts):
//   the file untouched, no block held;
// - a power cut at every step of each edit from four old files, the card as
//   the next boot finds it three ways: the old file or the new one, whole,
//   no tmp, no chain another name uses freed; a failing card (each call in
//   turn): the old file, or the new one through the swap's settle, the new
//   doc a block of its own (one more after Ok, none after anything else); a
//   rename cut half way (a delete's or its Undo's) retired before the
//   write, never a chain freed (on FAT: the free clusters as the chains say);
// - a Remove's Undo: its record (fillRemoveUndo(): each removed row's line,
//   track and place in the new file, against the texts scanned) puts the
//   file back byte for byte (a computer's "\r\n" row as the player writes
//   it), no cluster lost; refused when the file isn't as the Remove left
//   it; cut at every step and on a failing card: the file as removed or as
//   restored, whole;
// - an add's Undo passes its identity check after a move that keeps the
//   seq (two lines of one length swapped): why every write drops the record;
// - the slot: set, drop, a Remove's block reserved, committed or cancelled,
//   its ask (another id; another mount, but for a delete; another index for
//   a remove) and its answer (dropped, but a delete's that failed during its
//   call); each kind's Undo by its dispatch; a delete's failed Undo kept, its
//   .del kept from the purge until a second try puts it back.
// Run: pio test -e native -f test_playlist_rewrite
#include "../support/PlaylistFixtures.h"

#include <unity.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "BitSet.h"
#include "LibraryIndex.h"
#include "PlaylistEdit.h"
#include "PlaylistFiles.h"
#include "PlaylistName.h"
#include "PlaylistRewrite.h"
#include "PlaylistText.h"
#include "PlaylistUndo.h"
#include "TrackCatalog.h"

using namespace plfix;

namespace {

namespace pe = playlistedit;
using playlist::Edited;
using What = playlist::Edited::What;
using playlist::UndoKind;

constexpr uint32_t kId = 0x2a;
constexpr uint64_t kStamp = 0x5eedull;  // the index the docs are read over (the tests compare it)
const char* const kDel = "/.player/playlists/0000002a.del";
const char* const kTmp = "/.player/playlists/0000002a.tmp";
const std::string kLong = "/music/" + std::string(293, 'x');  // oddBody()'s 300-byte line

// Outcomes compared by name: a failure says which.
void isWhat(What want, const Edited& e, const char* msg) {
  TEST_ASSERT_EQUAL_STRING_MESSAGE(playlist::editedName(want), playlist::editedName(e.what), msg);
}
void isUndid(Undid want, Undid got, const char* msg) {
  TEST_ASSERT_EQUAL_STRING_MESSAGE(playlist::undidName(want), playlist::undidName(got), msg);
}

// The doc of playlist 0x2a as the page reads it.
playlist::Doc* loadDoc(tagstore::Fs& fs, const TrackCatalog& catalog, uint32_t id = kId) {
  playlist::Doc* doc = nullptr;
  const playlist::Read r =
      pf::load(fs, id, catalog, secondsOf, nullptr, kStamp, gWork, Heap::alloc, Heap::release, &doc);
  TEST_ASSERT_EQUAL_STRING(playlist::openedName(playlist::Opened::Ok), playlist::openedName(r.got));
  TEST_ASSERT_NOT_NULL(doc);
  return doc;
}

// Two docs alike: the fields and the arrays (a fresh one against a read of its file).
void sameDoc(const playlist::Doc& want, const playlist::Doc& got, const char* msg) {
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(want.id, got.id, msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(want.seq, got.seq, msg);
  TEST_ASSERT_TRUE_MESSAGE(want.stamp == got.stamp, msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(want.lines, got.lines, msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(want.shown, got.shown, msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(want.hidden, got.hidden, msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(want.knownS, got.knownS, msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(want.untimed, got.untimed, msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(want.bytes, got.bytes, msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(want.fileBytes, got.fileBytes, msg);
  TEST_ASSERT_EQUAL_STRING_MESSAGE(want.name, got.name, msg);
  for (uint32_t i = 0; i < want.shown; ++i) {
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(want.ids[i], got.ids[i], msg);
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(want.line[i], got.line[i], msg);
  }
  for (uint32_t k = 0; k <= want.lines; ++k) TEST_ASSERT_EQUAL_UINT32_MESSAGE(want.at[k], got.at[k], msg);
}

// Two records alike, field by field (no padding compared).
bool sameUndo(const pf::Undo& a, const pf::Undo& b) {
  return a.kind == b.kind && a.id == b.id && a.remounts == b.remounts && a.removed == b.removed &&
         a.stamp == b.stamp && std::memcmp(&a.file, &b.file, sizeof(a.file)) == 0 &&
         std::strcmp(a.name, b.name) == 0 && a.at == b.at && a.ids == b.ids && a.lines == b.lines;
}

// ---- the edits, planned by lib/core PlaylistEdit as the store plans them ----

enum class Op { Remove, Up, Down, Rename };

struct Plan {
  BitSet ticks;  // (malloc: not the counted heap's)
  std::vector<uint16_t> order;
  pf::Rewrite r;
};

void plan(Plan& p, const playlist::Doc& doc, Op op, const std::vector<uint32_t>& rows, const char* name) {
  TEST_ASSERT_TRUE(p.ticks.resize(doc.shown));
  for (uint32_t row : rows) p.ticks.set(row, true);
  p.order.assign(doc.shown ? doc.shown : 1, 0);
  p.r = pf::Rewrite();
  if (op == Op::Remove) {
    p.r.m = pe::planRemove(p.ticks, doc.shown, p.order.data());
    p.r.order = p.order.data();
    p.r.removed = &p.ticks;
  } else if (op == Op::Up || op == Op::Down) {
    uint32_t lo = 0, hi = 0;
    pe::planMove(p.ticks, doc.shown, op == Op::Up, p.order.data(), &lo, &hi);
    p.r.order = p.order.data();
    p.r.m = doc.shown;
  } else {
    p.r.name = name;
  }
}

Edited rewriteBy(tagstore::Fs& fs, const playlist::Doc& doc, const Plan& p, playlist::Doc** fresh,
                 pf::AddUndo* file = nullptr) {
  return pf::rewrite(fs, doc, p.r, secondsOf, nullptr, gWork, Heap::alloc, Heap::release, fresh, file);
}

// ---- the rule written out plainly, over the file's text ----

// A file's text: its header line ("\n" in), then each body line with its ending ("\n", "\r\n", or none
// for a last line without one).
struct Text {
  std::string head;
  std::vector<std::string> lines;
};
Text split(const std::string& s) {
  Text t;
  const size_t end = s.find('\n');
  t.head = end == std::string::npos ? s : s.substr(0, end + 1);
  for (size_t from = t.head.size(); from < s.size();) {
    const size_t nl = s.find('\n', from);
    const size_t to = nl == std::string::npos ? s.size() : nl + 1;
    t.lines.push_back(s.substr(from, to - from));
    from = to;
  }
  return t;
}
std::string bare(std::string line) {
  while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();
  return line;
}
playlist::Header headerOf(const std::string& text) {
  playlist::Header h;
  TEST_ASSERT_TRUE(playlist::parseHeader(bare(split(text).head).c_str(), &h));
  return h;
}

// The rows of a text, as the page's read finds them: a line that fits the line buffer and names a
// library track (no built-in); its line number and its track.
struct Rows {
  std::vector<uint32_t> line, id;
};
Rows rowsOf(const std::string& text, const TrackCatalog& catalog) {
  Rows rows;
  const Text t = split(text);
  for (uint32_t k = 0; k < t.lines.size(); ++k) {
    std::string l = t.lines[k];
    if (!l.empty() && l.back() == '\n') l.pop_back();
    if (l.size() > TrackCatalog::kMaxPath + 1) continue;  // (past the line buffer: overflow)
    const uint32_t id = catalog.find(bare(l).c_str());
    if (id == TrackCatalog::kNone || TrackCatalog::isBuiltin(id) || bare(l).empty()) continue;
    rows.line.push_back(k);
    rows.id.push_back(id);
  }
  return rows;
}

// The canvas's move() (test_playlist_edit's reference): the old row at each place.
std::vector<uint32_t> canvasMove(uint32_t n, const std::vector<bool>& sel, bool up) {
  std::vector<uint32_t> t(n);
  for (uint32_t i = 0; i < n; ++i) t[i] = i;
  if (up) {
    for (size_t i = 1; i < t.size(); ++i) {
      if (sel[t[i]] && !sel[t[i - 1]]) std::swap(t[i - 1], t[i]);
    }
  } else {
    for (int i = static_cast<int>(t.size()) - 2; i >= 0; --i) {
      if (sel[t[i]] && !sel[t[i + 1]]) std::swap(t[i], t[i + 1]);
    }
  }
  return t;
}

// The new file by the rule: a Remove drops the removed rows' lines (every other line where it was); a
// move puts each row's segment (the lines after the row before it, through its own) at its new place,
// then the lines after the last row; every line then ends in "\n". Its header: the count; the removed
// rows' known lengths off the time and the others off the untimed, saturating, the untimed at most
// the count; the seq kept; the name new, or the file's trimmed.
std::string expected(const std::string& oldText, const TrackCatalog& catalog, Op op, const std::vector<uint32_t>& rows,
                     const char* name) {
  const Text t = split(oldText);
  const Rows found = rowsOf(oldText, catalog);
  const uint32_t n = static_cast<uint32_t>(found.line.size());
  std::vector<bool> sel(n, false);
  for (uint32_t row : rows) sel[row] = true;
  std::vector<uint32_t> body;
  if (op == Op::Remove) {
    std::vector<bool> gone(t.lines.size(), false);
    for (uint32_t row : rows) gone[found.line[row]] = true;
    for (uint32_t k = 0; k < t.lines.size(); ++k) {
      if (!gone[k]) body.push_back(k);
    }
  } else {
    std::vector<uint32_t> order(n);
    for (uint32_t i = 0; i < n; ++i) order[i] = i;
    if (op != Op::Rename) order = canvasMove(n, sel, op == Op::Up);
    for (uint32_t i = 0; i < n; ++i) {
      const uint32_t row = order[i];
      for (uint32_t k = row ? found.line[row - 1] + 1 : 0; k <= found.line[row]; ++k) body.push_back(k);
    }
    for (uint32_t k = n ? found.line[n - 1] + 1 : 0; k < t.lines.size(); ++k) body.push_back(k);
  }
  const playlist::Header h = headerOf(oldText);
  const uint32_t tracks = static_cast<uint32_t>(body.size());
  uint32_t seconds = h.seconds, untimed = h.untimed;
  if (op == Op::Remove) {
    for (uint32_t row : rows) {
      const uint32_t s = secondsOf(nullptr, found.id[row]);
      if (s) {
        seconds -= std::min(seconds, s);
      } else if (untimed) {
        --untimed;
      }
    }
  }
  untimed = std::min(untimed, tracks);
  char trimmed[playlist::kNameBytes];
  playlistname::trimmed(h.name, trimmed, sizeof(trimmed));
  std::string text = header(tracks, seconds, untimed, h.seq, name ? name : trimmed);
  for (uint32_t k : body) {
    std::string l = t.lines[k];
    if (l.empty() || l.back() != '\n') l += "\n";
    text += l;
  }
  return text;
}

// A whole playlist file (check()): its header, exactly its lines, the last ended by "\n".
bool whole(tagstore::Fs& fs) {
  bool cardFailed = false;
  tagstore::File* f = fs.openRead(pathOf(kId).c_str(), &cardFailed);
  if (!f) return false;
  tagstore::FileIn in(*f);
  const bool ok = playlist::check(in, gWork) == playlist::Check::Whole;
  fs.close(f);
  return ok;
}

// One edit through rewrite() on playlist 0x2a (its doc `doc`, read before): Ok, the file exactly the
// rule's, whole, its last byte "\n"; the new doc a read of it, field by field; one block more (the new
// doc); the outcome's numbers and the record of the file it left. Returns the new doc (the caller's).
playlist::Doc* checkEdit(tagstore::Fs& fs, const TrackCatalog& catalog, const playlist::Doc& doc, Op op,
                         const std::vector<uint32_t>& rows, const char* name, const char* msg) {
  const std::string before = fileText(fs, pathOf(kId));
  const std::string want = expected(before, catalog, op, rows, name);
  const playlist::Header was = headerOf(before);
  Plan p;
  plan(p, doc, op, rows, name);
  playlist::Doc* fresh = nullptr;
  pf::AddUndo file;
  const int live = Heap::live;
  const Edited e = rewriteBy(fs, doc, p, &fresh, &file);
  isWhat(What::Ok, e, msg);
  TEST_ASSERT_TRUE_MESSAGE(e.touched, msg);
  TEST_ASSERT_NOT_NULL_MESSAGE(fresh, msg);
  TEST_ASSERT_EQUAL_INT_MESSAGE(live + 1, Heap::live, msg);
  const std::string now = fileText(fs, pathOf(kId));
  TEST_ASSERT_EQUAL_STRING_MESSAGE(want.c_str(), now.c_str(), msg);
  TEST_ASSERT_TRUE_MESSAGE(whole(fs), msg);
  TEST_ASSERT_EQUAL_UINT8_MESSAGE('\n', static_cast<uint8_t>(now.back()), msg);
  TEST_ASSERT_EQUAL_STRING_MESSAGE("(none)", fileText(fs, kTmp).c_str(), msg);
  playlist::Doc* read = loadDoc(fs, catalog);
  sameDoc(*read, *fresh, msg);
  Heap::release(read);
  // The outcome: the file after; the record: the header before and the file after.
  const playlist::Header h = headerOf(now);
  const uint32_t head = static_cast<uint32_t>(split(now).head.size());
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(op == Op::Remove ? rows.size() : 0u, e.rows, msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(h.tracks, e.tracks, msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(h.seconds, e.seconds, msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(h.untimed, e.untimed, msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(was.seq, e.seq, msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(was.seq, h.seq, msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(now.size(), e.bytes, msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(fresh->hidden, e.hidden, msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(doc.hidden, e.hidden, msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(kId, file.id, msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(was.tracks, file.oldTracks, msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(was.seconds, file.oldSeconds, msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(was.untimed, file.oldUntimed, msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(was.seq, file.oldSeq, msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(head, file.newHeader, msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(now.size(), file.newBytes, msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(now.size() - head, file.oldBody, msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(h.seq, file.newSeq, msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(h.tracks, file.newTracks, msg);
  return fresh;
}

// checkEdit() from a fresh read, both docs freed.
void editOnce(tagstore::Fs& fs, const TrackCatalog& catalog, Op op, const std::vector<uint32_t>& rows,
              const char* name, const char* msg) {
  playlist::Doc* doc = loadDoc(fs, catalog);
  playlist::Doc* fresh = checkEdit(fs, catalog, *doc, op, rows, name, msg);
  Heap::release(doc);
  Heap::release(fresh);
}

// ---- the old files ----

// Four rows and two lines the library doesn't list: F0, a tone, F1, F3, a gone path, F2; F0 100 s, F1
// 200 s, the others not known.
std::string mixedText() {
  return header(6, 300, 2, 4, "Road trip") + kFiles[0] + "\n" + "tone:click120\n" + kFiles[1] + "\n" + kFiles[3] +
         "\n" + kGone + "\n" + kFiles[2] + "\n";
}
void timeMixed(const Library& lib) {
  gSeconds[lib.id(0)] = 100;
  gSeconds[lib.id(1)] = 200;
}
std::string oddText() { return header(6, 500, 3, 2, "Road trip") + oddBody(); }

// A fresh CutFs with `text` as playlist 0x2a.
void putText(cutfs::CutFs& fs, const std::string& text) { fs.put(pathOf(kId), bytesOf(text)); }

// The forty lines test_rewrite_doc_equals_load edits: 32 library lines (every fifth ended "\r\n"),
// 8 that aren't (at the start, between rows, at the end, the last one without its "\n").
std::string fortyLines() {
  const std::string unlisted[] = {"tone:click120", kGone, "", kLong, "/music/Nope.mp3", "tone:440", "", "tail"};
  const int after[] = {-1, 3, 7, 12, 18, 25, 31, 31};  // each unlisted line after this row (-1: first)
  std::string text = header(40, 250, 7, 9, "Mixtape");
  int u = 0;
  while (u < 8 && after[u] < 0) text += unlisted[u++] + "\n";
  for (int row = 0; row < 32; ++row) {
    text += std::string(kFiles[row % 6]) + (row % 5 == 4 ? "\r\n" : "\n");
    while (u < 8 && after[u] == row) {
      text += unlisted[u];
      ++u;
      if (u < 8) text += "\n";
    }
  }
  return text;
}

}  // namespace

void setUp() {
  Heap::live = 0;
  Heap::lastBytes = 0;
  gSeconds.clear();
}
void tearDown() {}

// ---- the exact bytes ----

void test_rewrite_remove_exact_bytes() {
  Library lib;
  timeMixed(lib);
  const std::string F0 = std::string(kFiles[0]) + "\n", F1 = std::string(kFiles[1]) + "\n",
                    F2 = std::string(kFiles[2]) + "\n", F3 = std::string(kFiles[3]) + "\n",
                    tone = "tone:click120\n", gone = std::string(kGone) + "\n";
  struct Case {
    const char* what;
    std::vector<uint32_t> rows;
    std::string want;
  };
  const Case cases[] = {
      {"the first row", {0}, header(5, 200, 2, 4, "Road trip") + tone + F1 + F3 + gone + F2},
      {"the last row", {3}, header(5, 300, 1, 4, "Road trip") + F0 + tone + F1 + F3 + gone},
      {"every row", {0, 1, 2, 3}, header(2, 0, 0, 4, "Road trip") + tone + gone},
      {"a row a tone precedes (the tone stays)", {1}, header(5, 100, 2, 4, "Road trip") + F0 + tone + F3 + gone + F2},
      {"a row a gone path follows", {2}, header(5, 300, 1, 4, "Road trip") + F0 + tone + F1 + gone + F2},
      {"two rows", {0, 2}, header(4, 200, 1, 4, "Road trip") + tone + F1 + gone + F2},
  };
  for (const Case& c : cases) {
    cutfs::CutFs fs;
    putText(fs, mixedText());
    editOnce(fs, lib.catalog, Op::Remove, c.rows, nullptr, c.what);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(c.want.c_str(), fileText(fs, pathOf(kId)).c_str(), c.what);
    TEST_ASSERT_TRUE_MESSAGE(fs.violations.empty(), c.what);
  }
  // A computer's odd lines: the "\r\n" row goes, the others stay byte for byte (the last line gains its
  // "\n"); the last row (no "\n") goes, the long line before it stays.
  {
    cutfs::CutFs fs;
    putText(fs, oddText());
    editOnce(fs, lib.catalog, Op::Remove, {0}, nullptr, "odd: the \\r\\n row");
    TEST_ASSERT_EQUAL_STRING((header(5, 300, 3, 2, "Road trip") + tone + gone + "\n" + kLong + "\n" + kFiles[2] + "\n")
                                 .c_str(),
                             fileText(fs, pathOf(kId)).c_str());
  }
  {
    cutfs::CutFs fs;
    putText(fs, oddText());
    editOnce(fs, lib.catalog, Op::Remove, {1}, nullptr, "odd: the last row");
    TEST_ASSERT_EQUAL_STRING(
        (header(5, 500, 2, 2, "Road trip") + tone + gone + "\n" + kFiles[1] + "\r\n" + kLong + "\n").c_str(),
        fileText(fs, pathOf(kId)).c_str());
  }
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

void test_rewrite_move_exact_bytes() {
  Library lib;
  timeMixed(lib);
  // Each row up and down (the ends: nothing to move, below).
  for (uint32_t row = 0; row < 4; ++row) {
    for (const bool up : {true, false}) {
      if ((up && row == 0) || (!up && row == 3)) continue;
      cutfs::CutFs fs;
      putText(fs, mixedText());
      char msg[48];
      std::snprintf(msg, sizeof(msg), "row %u %s", static_cast<unsigned>(row), up ? "up" : "down");
      editOnce(fs, lib.catalog, up ? Op::Up : Op::Down, {row}, nullptr, msg);
      TEST_ASSERT_TRUE_MESSAGE(fs.violations.empty(), msg);
    }
  }
  // F1 up: the tone it follows goes with it, before it.
  {
    cutfs::CutFs fs;
    putText(fs, mixedText());
    editOnce(fs, lib.catalog, Op::Up, {1}, nullptr, "F1 up");
    TEST_ASSERT_EQUAL_STRING((header(6, 300, 2, 4, "Road trip") + "tone:click120\n" + kFiles[1] + "\n" + kFiles[0] +
                              "\n" + kFiles[3] + "\n" + kGone + "\n" + kFiles[2] + "\n")
                                 .c_str(),
                             fileText(fs, pathOf(kId)).c_str());
  }
  // The odd lines: the last row (no "\n") up past the "\r\n" row, the 300-byte line it follows with it;
  // it gains its "\n", and the file ends with the "\r\n" row's.
  {
    cutfs::CutFs fs;
    putText(fs, oddText());
    editOnce(fs, lib.catalog, Op::Up, {1}, nullptr, "odd: the last row up");
    TEST_ASSERT_EQUAL_STRING((header(6, 500, 3, 2, "Road trip") + kLong + "\n" + kFiles[2] + "\n" + "tone:click120\n" +
                              kGone + "\n\n" + kFiles[1] + "\r\n")
                                 .c_str(),
                             fileText(fs, pathOf(kId)).c_str());
  }
  {
    cutfs::CutFs fs;
    putText(fs, oddText());
    editOnce(fs, lib.catalog, Op::Down, {0}, nullptr, "odd: the \\r\\n row down");
  }
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

void test_rewrite_rename() {
  Library lib;
  timeMixed(lib);
  {
    cutfs::CutFs fs;
    putText(fs, mixedText());
    editOnce(fs, lib.catalog, Op::Rename, {}, "Kitchen", "Kitchen");
    const std::string text = mixedText();
    TEST_ASSERT_EQUAL_STRING((header(6, 300, 2, 4, "Kitchen") + text.substr(split(text).head.size())).c_str(),
                             fileText(fs, pathOf(kId)).c_str());
  }
  const std::string body = std::string(kFiles[0]) + "\n" + kFiles[3] + "\n" + kFiles[1] + "\n";
  // A computer's 300-byte header (its name cut at 63 when read): replaced whole.
  {
    cutfs::CutFs fs;
    std::string head = "mstream-playlist 1 3 0 3 1 ";
    head += std::string(300 - head.size(), 'n');
    putText(fs, head + "\n" + body);
    playlist::Doc* doc = loadDoc(fs, lib.catalog);
    TEST_ASSERT_EQUAL_UINT32(301, doc->at[0]);
    TEST_ASSERT_EQUAL_UINT32(63, std::strlen(doc->name));
    playlist::Doc* fresh = checkEdit(fs, lib.catalog, *doc, Op::Rename, {}, "Kitchen", "a 300-byte header");
    TEST_ASSERT_EQUAL_STRING((header(3, 0, 3, 1, "Kitchen") + body).c_str(), fileText(fs, pathOf(kId)).c_str());
    Heap::release(doc);
    Heap::release(fresh);
  }
  // A computer's name with spaces round it: trimmed by a move.
  {
    cutfs::CutFs fs;
    putText(fs, header(3, 0, 3, 1, "  Road trip  ") + body);
    editOnce(fs, lib.catalog, Op::Up, {1}, nullptr, "a name with spaces, a move");
    TEST_ASSERT_EQUAL_STRING(
        (header(3, 0, 3, 1, "Road trip") + kFiles[3] + "\n" + kFiles[0] + "\n" + kFiles[1] + "\n").c_str(),
        fileText(fs, pathOf(kId)).c_str());
  }
  // A case change is a change.
  {
    cutfs::CutFs fs;
    putText(fs, mixedText());
    editOnce(fs, lib.catalog, Op::Rename, {}, "Road Trip", "a case change");
  }
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// ---- the new doc is a read of the new file ----

namespace {

void randomEdits(tagstore::Fs& fs, const Library& lib) {
  gSeconds[lib.id(0)] = 100;
  gSeconds[lib.id(1)] = 200;
  gSeconds[lib.id(3)] = 50;
  std::mt19937 rng(20261209u);
  const char* const names[] = {"Kitchen", "Road trip", "Mixtape", "Late night", "Émilie's"};
  playlist::Doc* doc = loadDoc(fs, lib.catalog);
  TEST_ASSERT_EQUAL_UINT32(40, doc->lines);
  TEST_ASSERT_EQUAL_UINT32(32, doc->shown);
  TEST_ASSERT_EQUAL_UINT32(8, doc->hidden);
  const uint32_t seq = doc->seq;
  int seen[4] = {0, 0, 0, 0};
  for (int k = 0; k < 60; ++k) {
    char msg[64];
    Op op = Op::Rename;
    std::vector<uint32_t> rows;
    const uint32_t pick = rng() % 6;
    if (pick == 0 && doc->shown > 4) {
      op = Op::Remove;
      rows.push_back(rng() % doc->shown);
      if (rng() % 2) {
        const uint32_t other = rng() % doc->shown;
        if (other != rows[0]) rows.push_back(other);
      }
      std::sort(rows.begin(), rows.end());
    } else if (pick <= 4 && doc->shown > 1) {
      // A move that changes something: random ticks (a quarter of the rows) until one does.
      for (int tries = 0; tries < 20 && rows.empty(); ++tries) {
        BitSet ticks;
        TEST_ASSERT_TRUE(ticks.resize(doc->shown));
        std::vector<uint32_t> picked;
        for (uint32_t row = 0; row < doc->shown; ++row) {
          if (rng() % 4 == 0) {
            ticks.set(row, true);
            picked.push_back(row);
          }
        }
        const bool up = pick <= 2;
        if (pe::canMove(ticks, doc->shown, up)) {
          op = up ? Op::Up : Op::Down;
          rows = picked;
        }
      }
    }
    const char* name = nullptr;
    if (op == Op::Rename) {
      do {
        name = names[rng() % 5];
      } while (std::strcmp(name, doc->name) == 0);
    }
    std::snprintf(msg, sizeof(msg), "edit %d (%s)", k,
                  op == Op::Remove ? "remove" : op == Op::Up ? "up" : op == Op::Down ? "down" : "rename");
    ++seen[static_cast<int>(op)];
    playlist::Doc* fresh = checkEdit(fs, lib.catalog, *doc, op, rows, name, msg);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(seq, fresh->seq, msg);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(8, fresh->hidden, msg);
    Heap::release(doc);
    doc = fresh;
  }
  Heap::release(doc);
  for (int s : seen) TEST_ASSERT_TRUE(s > 0);
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

}  // namespace

void test_rewrite_doc_equals_load() {
  {
    Library lib;
    cutfs::CutFs fs;
    putText(fs, fortyLines());
    randomEdits(fs, lib);
    TEST_ASSERT_TRUE(fs.violations.empty());
    TEST_ASSERT_EQUAL_UINT32(1, folderNames(fs).size());
  }
  {
    Library lib;
    FatCard card;
    fatmodel::ModelFs fs;
    ModelDir dir;
    TEST_ASSERT_TRUE(dir.make(playlist::kFolder));
    writeFile(fs, pathOf(kId), fortyLines());
    const uint32_t free0 = freeClusters() + folderClusters();
    randomEdits(fs, lib);
    TEST_ASSERT_EQUAL_UINT32(free0, freeClusters() + folderClusters());
  }
}

// ---- refusals ----

void test_rewrite_refuses_a_changed_file() {
  Library lib;
  timeMixed(lib);
  // Four rows, all library tracks, of lengths 23, 50, 48, 42 (or 50, 23, ...): a same-size swap of the
  // first two moves the places the runs copy by.
  const std::string root = std::string(kFiles[5]) + "\n", f0 = std::string(kFiles[0]) + "\n",
                    f1 = std::string(kFiles[1]) + "\n", f3 = std::string(kFiles[3]) + "\n";
  TEST_ASSERT_EQUAL_UINT32(23, root.size());
  TEST_ASSERT_EQUAL_UINT32(50, f0.size());
  const std::string head4 = header(4, 0, 4, 1, "Road trip");
  struct Case {
    const char* what;
    std::string text;
    std::function<std::string(const std::string&)> change;
    std::vector<uint32_t> rows;  // the Remove's
    bool touched;                // caught by a run, after the tmp was made
    size_t grows;                // the bytes the change adds
  };
  const auto bytesAt = [](std::string s, size_t at, const char* with) { return s.replace(at, std::strlen(with), with); };
  const Case cases[] = {
      {"a byte appended", mixedText(), [](const std::string& s) { return s + "\n"; }, {0}, false, 1},
      // "mstream-playlist 1 6 300 2 4 Road trip": the count at 19, the seq at 27, the name at 29.
      {"its seq", mixedText(), [&](const std::string& s) { return bytesAt(s, 27, "5"); }, {0}, false, 0},
      {"its count", mixedText(), [&](const std::string& s) { return bytesAt(s, 19, "7"); }, {0}, false, 0},
      {"its name", mixedText(), [&](const std::string& s) { return bytesAt(s, 29, "Road trap"); }, {0}, false, 0},
      {"its header's length (the size kept)", mixedText(),
       [](const std::string& s) {
         std::string t = s;
         t.insert(27, "0");                         // seq 04: the seq kept, the header a byte longer
         t.erase(t.find("tone:click120") + 12, 1);  // "tone:click12"
         return t;
       },
       {0},
       false,
       0},
      // Rows 0 and 3 removed: one run, rows 1-2's bytes; the swapped file has three "\n" there (its last
      // byte one all the same).
      {"two lines swapped (the run's count)", head4 + root + f0 + f1 + f3,
       [&](const std::string&) { return head4 + f0 + root + f1 + f3; }, {0, 3}, true, 0},
      // Row 1 removed: the first run, row 0's 50 bytes, holds one "\n" in the swapped file too, but ends
      // inside a line.
      {"two lines swapped (the run's last byte)", head4 + f0 + root + f1 + f3,
       [&](const std::string&) { return head4 + root + f0 + f1 + f3; }, {1}, true, 0},
  };
  for (const Case& c : cases) {
    cutfs::CutFs fs;
    putText(fs, c.text);
    playlist::Doc* doc = loadDoc(fs, lib.catalog);
    const std::vector<uint8_t> docBefore(reinterpret_cast<uint8_t*>(doc), reinterpret_cast<uint8_t*>(doc) + doc->bytes);
    const std::string changed = c.change(c.text);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(c.text.size() + c.grows, changed.size(), c.what);
    putText(fs, changed);
    Plan p;
    plan(p, *doc, Op::Remove, c.rows, nullptr);
    playlist::Doc* fresh = nullptr;
    const int live = Heap::live;
    fs.steps = 0;
    const Edited e = rewriteBy(fs, *doc, p, &fresh);
    isWhat(What::Changed, e, c.what);
    TEST_ASSERT_EQUAL_MESSAGE(c.touched, e.touched, c.what);
    if (!c.touched) TEST_ASSERT_EQUAL_INT_MESSAGE(0, fs.steps, c.what);
    TEST_ASSERT_NULL_MESSAGE(fresh, c.what);
    TEST_ASSERT_EQUAL_INT_MESSAGE(live, Heap::live, c.what);
    TEST_ASSERT_TRUE_MESSAGE(fileText(fs, pathOf(kId)) == changed, c.what);
    TEST_ASSERT_FALSE_MESSAGE(hasTmp(fs), c.what);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, fs.openNow, c.what);
    TEST_ASSERT_TRUE_MESSAGE(std::equal(docBefore.begin(), docBefore.end(), reinterpret_cast<uint8_t*>(doc)), c.what);
    TEST_ASSERT_TRUE_MESSAGE(fs.violations.empty(), c.what);
    Heap::release(doc);
  }
  // The file gone: Missing.
  cutfs::CutFs fs;
  putText(fs, mixedText());
  playlist::Doc* doc = loadDoc(fs, lib.catalog);
  TEST_ASSERT_TRUE(fs.remove(pathOf(kId).c_str()));
  Plan p;
  plan(p, *doc, Op::Remove, {0}, nullptr);
  playlist::Doc* fresh = nullptr;
  isWhat(What::Missing, rewriteBy(fs, *doc, p, &fresh), "gone");
  TEST_ASSERT_NULL(fresh);
  Heap::release(doc);
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

void test_rewrite_nothing_and_same() {
  Library lib;
  timeMixed(lib);
  struct Case {
    const char* what;
    std::string text;
    Op op;
    std::vector<uint32_t> rows;
    const char* name;
    What want;
  };
  const std::string spaced = header(6, 300, 2, 4, "  Road trip ") + mixedText().substr(split(mixedText()).head.size());
  const Case cases[] = {
      {"no rows to remove", mixedText(), Op::Remove, {}, nullptr, What::Nothing},
      {"the top row up", mixedText(), Op::Up, {0}, nullptr, What::Nothing},
      {"the bottom row down", mixedText(), Op::Down, {3}, nullptr, What::Nothing},
      {"no rows to move", mixedText(), Op::Down, {}, nullptr, What::Nothing},
      {"the name it has", mixedText(), Op::Rename, {}, "Road trip", What::Same},
      {"the name it has, trimmed", spaced, Op::Rename, {}, "Road trip", What::Same},
      {"a name starting with a space", mixedText(), Op::Rename, {}, " Kitchen", What::Bad},
      {"an empty name", mixedText(), Op::Rename, {}, "", What::Bad},
      {"a name of 64 bytes", mixedText(), Op::Rename, {}, "0123456789012345678901234567890123456789012345678901234567890123",
       What::Bad},
  };
  for (const Case& c : cases) {
    cutfs::CutFs fs;
    putText(fs, c.text);
    playlist::Doc* doc = loadDoc(fs, lib.catalog);
    Plan p;
    plan(p, *doc, c.op, c.rows, c.name);
    playlist::Doc* fresh = nullptr;
    fs.steps = 0;
    const uint32_t opens = fs.opens;
    const Edited e = rewriteBy(fs, *doc, p, &fresh);
    isWhat(c.want, e, c.what);
    TEST_ASSERT_FALSE_MESSAGE(e.touched, c.what);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, fs.steps, c.what);
    // (Nothing asks the card nothing; Same and Bad read the header.)
    if (c.want == What::Nothing) TEST_ASSERT_EQUAL_UINT32_MESSAGE(opens, fs.opens, c.what);
    TEST_ASSERT_NULL_MESSAGE(fresh, c.what);
    TEST_ASSERT_TRUE_MESSAGE(fileText(fs, pathOf(kId)) == c.text, c.what);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, folderNames(fs).size(), c.what);
    Heap::release(doc);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, Heap::live, c.what);
  }
  // The caller's mistakes: a move's order with a row twice (its lines as many as the file's: the dry run
  // passes it), a Remove whose count disagrees, an order past the rows. Failed, nothing written, nothing
  // held.
  for (int k = 0; k < 3; ++k) {
    cutfs::CutFs fs;
    putText(fs, mixedText());
    playlist::Doc* doc = loadDoc(fs, lib.catalog);
    BitSet ticks;
    TEST_ASSERT_TRUE(ticks.resize(doc->shown));
    uint16_t twice[] = {2, 1, 2, 3};  // (row 2 twice, row 0 gone: as many lines as the file's)
    uint16_t past[] = {0, 1, 2, 4};
    uint16_t kept[] = {1, 2, 3};
    pf::Rewrite r;
    if (k == 0) {
      r.order = twice;
      r.m = 4;
    } else if (k == 1) {
      ticks.set(0, true);
      ticks.set(1, true);
      r.order = kept;
      r.m = 3;
      r.removed = &ticks;
    } else {
      r.order = past;
      r.m = 4;
    }
    playlist::Doc* fresh = nullptr;
    fs.steps = 0;
    const Edited e = pf::rewrite(fs, *doc, r, secondsOf, nullptr, gWork, Heap::alloc, Heap::release, &fresh, nullptr);
    isWhat(What::Failed, e, "the caller's mistake");
    TEST_ASSERT_FALSE(e.touched);
    TEST_ASSERT_EQUAL_INT(0, fs.steps);
    TEST_ASSERT_NULL(fresh);
    TEST_ASSERT_TRUE(fileText(fs, pathOf(kId)) == mixedText());
    Heap::release(doc);
    TEST_ASSERT_EQUAL_INT(0, Heap::live);
  }
}

// ---- a power cut, a failing card, a rename cut half way ----

namespace {

struct EditCase {
  const char* what;
  Op op;
  std::vector<uint32_t> rows;
  const char* name;
};
const EditCase kEdits[] = {
    {"remove row 0", Op::Remove, {0}, nullptr},
    {"row 1 up", Op::Up, {1}, nullptr},
    {"rename", Op::Rename, {}, "Kitchen"},
};

}  // namespace

// A power cut at every step of a rewrite (prepareTmp()'s, the tmp's create, writes and sync,
// replace()'s remove or move to a twin and its rename's two directory writes), from four old files, the
// card as the next boot finds it three ways: the next listing shows the playlist whole, the old bytes or
// the new ones exactly; no tmp after it; no chain another name uses freed; both seen. (A cut between
// replace()'s remove and its rename leaves the whole tmp alone: the listing promotes it, the new bytes.)
void test_rewrite_cut_at_every_step() {
  Library lib;
  const cutfs::Variant variants[] = {cutfs::Variant::InOrder, cutfs::Variant::LoseUnsynced, cutfs::Variant::Torn};
  for (const Start& start : starts(lib)) {
    for (const EditCase& ec : kEdits) {
      std::string old, edited;
      long steps = 0;
      {
        cutfs::CutFs fs;
        start.put(fs, lib);
        old = fileText(fs, pathOf(kId));
        playlist::Doc* doc = loadDoc(fs, lib.catalog);
        Plan p;
        plan(p, *doc, ec.op, ec.rows, ec.name);
        playlist::Doc* fresh = nullptr;
        fs.steps = 0;
        isWhat(What::Ok, rewriteBy(fs, *doc, p, &fresh), start.what);
        steps = fs.steps;
        edited = fileText(fs, pathOf(kId));
        Heap::release(doc);
        Heap::release(fresh);
      }
      TEST_ASSERT_TRUE(old != edited);
      TEST_ASSERT_TRUE_MESSAGE(steps >= 5, start.what);
      int oldSeen = 0, newSeen = 0;
      for (long k = 1; k <= steps; ++k) {
        cutfs::CutFs fs;
        start.put(fs, lib);
        playlist::Doc* doc = loadDoc(fs, lib.catalog);
        Plan p;
        plan(p, *doc, ec.op, ec.rows, ec.name);
        playlist::Doc* fresh = nullptr;
        fs.steps = 0;
        fs.cutAt = k;
        char msg[128];
        std::snprintf(msg, sizeof(msg), "%s, %s: cut at step %ld of %ld", start.what, ec.what, k, steps);
        const Edited e = rewriteBy(fs, *doc, p, &fresh);
        TEST_ASSERT_TRUE_MESSAGE(e.what != What::Ok, msg);
        TEST_ASSERT_NULL_MESSAGE(fresh, msg);
        Heap::release(doc);
        TEST_ASSERT_EQUAL_INT_MESSAGE(0, Heap::live, msg);
        for (cutfs::Variant v : variants) {
          std::snprintf(msg, sizeof(msg), "%s, %s: cut at step %ld of %ld, variant %d", start.what, ec.what, k, steps,
                        static_cast<int>(v));
          cutfs::CutFs next = fs.reboot(v);
          CutDir nextDir(next, true);
          playlist::Catalogue* c = nullptr;
          const pf::Listed got = listOf(next, nextDir, &c);
          TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(pf::Listed::Got::Ok), static_cast<int>(got.got), msg);
          TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, c->count, msg);
          const std::string now = fileText(next, pathOf(kId));
          TEST_ASSERT_TRUE_MESSAGE(now == old || now == edited, msg);
          if (now == old) {
            ++oldSeen;
          } else {
            ++newSeen;
          }
          playlist::Doc* read = loadDoc(next, lib.catalog);
          Heap::release(read);
          TEST_ASSERT_FALSE_MESSAGE(hasTmp(next), msg);
          TEST_ASSERT_TRUE_MESSAGE(fs.violations.empty(), msg);
          TEST_ASSERT_TRUE_MESSAGE(next.violations.empty(), msg);
          Heap::release(c);
        }
      }
      TEST_ASSERT_TRUE_MESSAGE(oldSeen > 0, start.what);
      TEST_ASSERT_TRUE_MESSAGE(newSeen > 0, start.what);
    }
  }
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// A card that refuses one call at a time: the old file kept whole, or the whole new one (a swap settled
// at once, or a tmp alone the next listing promotes); `touched` once the tmp was prepared; the new doc
// a block of its own: one block more after Ok (readable after the swap), none after anything else.
void test_rewrite_on_a_failing_card() {
  Library lib;
  timeMixed(lib);
  enum Knob { Trash, Entry, Create, Write, Sync, Close, Remove, RenameOnce, RenameAlways, HalfRename, Full, Read,
              kKnobs };
  const char* const names[] = {"noEntry (the .del's question)", "noEntry (prepareTmp's)", "noCreate", "noWrite",
                               "noSync", "noClose", "noRemove", "noRename {0,1}", "noRename {0,-1}", "halfRename",
                               "a full card", "a read failing mid-run"};
  for (int k = 0; k < kKnobs; ++k) {
    const char* msg = names[k];
    cutfs::CutFs cut;
    CutDir dir(cut, true);
    std::string text = mixedText();
    if (k == Read) {  // 300 lines: the copy reads it in 4 KB pieces
      text = header(300, 0, 300, 1, "Road trip");
      for (int i = 0; i < 300; ++i) text += std::string(kFiles[i % 4]) + "\n";
    }
    putText(cut, text);
    playlist::Doc* doc = loadDoc(cut, lib.catalog);
    const std::string want = expected(text, lib.catalog, Op::Remove, {0}, nullptr);
    faultfs::FaultFs fs(cut);
    if (k == Trash) fs.noEntry.fail = 1;
    if (k == Entry) {
      fs.noEntry.skip = 1;
      fs.noEntry.fail = 1;
    }
    if (k == Create) fs.noCreate.fail = 1;
    if (k == Write) fs.noWrite.fail = 1;
    if (k == Sync) fs.noSync.fail = 1;
    if (k == Close) fs.noClose.fail = 1;
    if (k == Remove) fs.noRemove.fail = 1;      // replace()'s remove of the old file
    if (k == RenameOnce) fs.noRename.fail = 1;  // the rename after the old file went
    if (k == RenameAlways) fs.noRename.fail = -1;
    if (k == HalfRename) fs.halfRename.fail = 1;
    if (k == Full) cut.refuse = true;
    if (k == Read) {
      fs.badPath = pathOf(kId);
      fs.badFrom = 5000;
      fs.badTo = 6000;
      fs.bad.fail = -1;
    }
    Plan p;
    plan(p, *doc, Op::Remove, {0}, nullptr);
    playlist::Doc* fresh = nullptr;
    const int live = Heap::live;
    const Edited e = rewriteBy(fs, *doc, p, &fresh);
    cut.refuse = false;
    TEST_ASSERT_EQUAL_MESSAGE(k != Trash, e.touched, msg);
    if (k == RenameOnce || k == HalfRename) {
      isWhat(What::Ok, e, msg);
      TEST_ASSERT_TRUE_MESSAGE(fileText(cut, pathOf(kId)) == want, msg);
      TEST_ASSERT_EQUAL_INT_MESSAGE(live + 1, Heap::live, msg);
      TEST_ASSERT_NOT_NULL_MESSAGE(fresh, msg);
      // (The fresh doc read after the swap: a read of the file, field by field.)
      playlist::Doc* read = loadDoc(cut, lib.catalog);
      sameDoc(*read, *fresh, msg);
      Heap::release(read);
      Heap::release(fresh);
      TEST_ASSERT_EQUAL_UINT32_MESSAGE(k == HalfRename ? 1u : 0u, e.twins, msg);
      if (k == HalfRename) TEST_ASSERT_TRUE_MESSAGE(cut.shared(pathOf(kId), "/.player/playlists/0000002a.xl1"), msg);
    } else {
      const What w = k == Trash || k == Entry || k == Read ? What::CardFailed : What::Failed;
      isWhat(w, e, msg);
      TEST_ASSERT_NULL_MESSAGE(fresh, msg);
      TEST_ASSERT_EQUAL_INT_MESSAGE(live, Heap::live, msg);
      if (k == RenameAlways) {
        // The old file gone, the whole tmp alone: the next listing promotes it (the new file).
        TEST_ASSERT_TRUE_MESSAGE(fileText(cut, kTmp) == want, msg);
        playlist::Catalogue* c = nullptr;
        const pf::Listed got = listOf(cut, dir, &c);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, got.promoted, msg);
        TEST_ASSERT_TRUE_MESSAGE(fileText(cut, pathOf(kId)) == want, msg);
        Heap::release(c);
      } else {
        TEST_ASSERT_TRUE_MESSAGE(fileText(cut, pathOf(kId)) == text, msg);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, folderNames(cut).size(), msg);  // no tmp left
      }
    }
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, cut.openNow, msg);
    TEST_ASSERT_TRUE_MESSAGE(cut.violations.empty(), msg);
    Heap::release(doc);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, Heap::live, msg);
  }
}

namespace {

// A rename cut half way (a delete's, or its Undo's) whose retire's own rename the card refuses too: the
// playlist's <id>.txt and <id>.del on one chain. Then, before any listing, a write to the playlist: it
// retires the .del first, so replace()'s remove of the old file never frees the chain the .del names.
// `which`: 0 a Remove, 1 a move, 2 a rename after a half delete; 3 a Remove after a half Undo of a
// delete; 4 a Remove's Undo after a half delete.
template <class Faulty>
void halfTrashThenEdit(tagstore::Fs& plain, Faulty& faulty, pf::Dir& dir, int which,
                       const std::function<bool()>& chainsOk, const char* msg) {
  Library lib;
  Draws draws{{kId}};
  TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(Made::What::Ok),
                                static_cast<int>(createIn(plain, dir, nullptr, "Road trip",
                                                          {lib.id(0), lib.id(3), lib.id(1)}, lib.catalog, draws)
                                                     .what),
                                msg);
  const std::string made = fileText(plain, pathOf(kId));
  pf::UndoSlot slot(Heap::alloc, Heap::release);
  if (which == 4) {
    playlist::Doc* doc = loadDoc(plain, lib.catalog);
    Plan p;
    plan(p, *doc, Op::Remove, {1}, nullptr);
    playlist::Doc* fresh = nullptr;
    pf::AddUndo file;
    isWhat(What::Ok, rewriteBy(plain, *doc, p, &fresh, &file), msg);
    TEST_ASSERT_TRUE_MESSAGE(slot.reserve(1), msg);
    TEST_ASSERT_TRUE_MESSAGE(pf::fillRemoveUndo(*doc, *fresh, p.ticks, slot.pending()), msg);
    slot.pending().file = file;
    slot.commit();
    Heap::release(doc);
    Heap::release(fresh);
  }
  if (which == 3) {
    isWhat(What::Ok, pf::trash(plain, kId), msg);
  }
  const std::string before = which == 3 ? made : fileText(plain, pathOf(kId));
  // The rename cut half way, and the retire's own rename refused: both names on one chain.
  faulty.noRename.skip = 1;
  faulty.noRename.fail = 1;
  faulty.halfRename.fail = 1;
  if (which == 3) {
    isUndid(Undid::Failed, pf::untrash(faulty, kId), msg);
  } else {
    isWhat(What::Failed, pf::trash(faulty, kId), msg);
  }
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(plain.firstCluster(pathOf(kId).c_str()), plain.firstCluster(kDel), msg);
  TEST_ASSERT_TRUE_MESSAGE(plain.firstCluster(kDel) != 0, msg);
  TEST_ASSERT_TRUE_MESSAGE(fileText(plain, pathOf(kId)) == before, msg);
  TEST_ASSERT_TRUE_MESSAGE(chainsOk(), msg);
  if (which == 4) {
    uint32_t bytes = 0;
    isUndid(Undid::Ok, pf::undoRemove(plain, slot.record(), lib.catalog, gWork, &bytes), msg);
    TEST_ASSERT_TRUE_MESSAGE(fileText(plain, pathOf(kId)) == made, msg);
  } else {
    playlist::Doc* doc = loadDoc(plain, lib.catalog);
    Plan p;
    const Op op = which == 1 ? Op::Up : which == 2 ? Op::Rename : Op::Remove;
    plan(p, *doc, op, {1}, which == 2 ? "Kitchen" : nullptr);
    playlist::Doc* fresh = nullptr;
    isWhat(What::Ok, rewriteBy(plain, *doc, p, &fresh), msg);
    TEST_ASSERT_TRUE_MESSAGE(fileText(plain, pathOf(kId)) != before, msg);
    Heap::release(doc);
    Heap::release(fresh);
  }
  TEST_ASSERT_TRUE_MESSAGE(chainsOk(), msg);
  TEST_ASSERT_EQUAL_STRING_MESSAGE("(none)", fileText(plain, kDel).c_str(), msg);
  playlist::Catalogue* c = nullptr;
  listOf(plain, dir, &c);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, c->count, msg);
  Heap::release(c);
  TEST_ASSERT_TRUE_MESSAGE(chainsOk(), msg);
  slot.drop();
  TEST_ASSERT_EQUAL_INT_MESSAGE(0, Heap::live, msg);
}

}  // namespace

void test_rewrite_after_a_half_trash() {
  const char* const names[] = {"a half delete, then a Remove", "a half delete, then a move",
                               "a half delete, then a rename", "a half delete's Undo, then a Remove",
                               "a half delete, then a Remove's Undo"};
  for (int which = 0; which < 5; ++which) {
    {
      cutfs::CutFs cut;
      CutDir dir(cut, true);
      faultfs::FaultFs faulty(cut);
      halfTrashThenEdit(cut, faulty, dir, which, [&cut] { return cut.violations.empty(); }, names[which]);
    }
    {
      FatCard card;
      fatmodel::ModelFs model;
      ModelDir dir;
      TEST_ASSERT_TRUE(dir.make(playlist::kFolder));
      const uint32_t empty = freeClusters();
      plfix::ModelFaults faulty(model);
      halfTrashThenEdit(model, faulty, dir, which, [empty] { return freeClusters() + folderClusters() == empty; },
                        names[which]);
    }
  }
}

// ---- a Remove's Undo ----

namespace {

// A Remove of `rows` from playlist 0x2a and its record, as the store keeps it (fillRemoveUndo() from the
// doc read, the new doc and the ticks). A Remove that isn't Ok, or a record that can't be reserved or
// filled, fails the test.
void removeWithRecord(tagstore::Fs& fs, const TrackCatalog& catalog, const std::vector<uint32_t>& rows,
                      pf::UndoSlot& slot, const char* msg) {
  playlist::Doc* doc = loadDoc(fs, catalog);
  Plan p;
  plan(p, *doc, Op::Remove, rows, nullptr);
  playlist::Doc* fresh = nullptr;
  pf::AddUndo file;
  isWhat(What::Ok, rewriteBy(fs, *doc, p, &fresh, &file), msg);
  TEST_ASSERT_TRUE_MESSAGE(slot.reserve(static_cast<uint32_t>(rows.size())), msg);
  TEST_ASSERT_TRUE_MESSAGE(pf::fillRemoveUndo(*doc, *fresh, p.ticks, slot.pending()), msg);
  slot.pending().file = file;
  slot.commit();
  Heap::release(doc);
  Heap::release(fresh);
}

// The Remove taken back on either card: byte for byte for a file the player wrote, no cluster lost.
void undoRemoveRestores(tagstore::Fs& fs, pf::Dir& dir, const std::function<uint32_t()>& freeNow) {
  Library lib;
  gSeconds[lib.id(0)] = 100;
  gSeconds[lib.id(2)] = 300;
  const std::vector<std::vector<uint32_t>> cases = {{0}, {1, 2, 4}, {0, 1, 2, 3, 4}, {3}};
  for (const std::vector<uint32_t>& rows : cases) {
    Draws draws{{kId}};
    TEST_ASSERT_EQUAL_INT(static_cast<int>(Made::What::Ok),
                          static_cast<int>(createIn(fs, dir, nullptr, "Road trip",
                                                    {lib.id(0), lib.id(3), lib.id(1), lib.id(2), lib.id(5)},
                                                    lib.catalog, draws)
                                               .what));
    const std::string before = fileText(fs, pathOf(kId));
    const uint32_t freeBefore = freeNow ? freeNow() : 0;
    pf::UndoSlot slot(Heap::alloc, Heap::release);
    removeWithRecord(fs, lib.catalog, rows, slot, "remove");
    TEST_ASSERT_EQUAL_UINT32(10 * rows.size(), slot.heldBytes());
    TEST_ASSERT_TRUE(fileText(fs, pathOf(kId)) != before);
    uint32_t bytes = 0;
    isUndid(Undid::Ok, pf::undoRemove(fs, slot.record(), lib.catalog, gWork, &bytes), "undo");
    TEST_ASSERT_EQUAL_STRING(before.c_str(), fileText(fs, pathOf(kId)).c_str());
    TEST_ASSERT_EQUAL_UINT32(before.size(), bytes);
    TEST_ASSERT_EQUAL_STRING("(none)", fileText(fs, kTmp).c_str());
    if (freeNow) TEST_ASSERT_EQUAL_UINT32(freeBefore, freeNow());
    // Once taken back, the file is no longer as the Remove left it.
    isUndid(Undid::Changed, pf::undoRemove(fs, slot.record(), lib.catalog, gWork, &bytes), "again");
    TEST_ASSERT_EQUAL_STRING(before.c_str(), fileText(fs, pathOf(kId)).c_str());
    slot.drop();
    TEST_ASSERT_TRUE(fs.remove(pathOf(kId).c_str()));
  }
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

}  // namespace

void test_undo_remove_restores() {
  {
    cutfs::CutFs fs;
    CutDir dir(fs);
    undoRemoveRestores(fs, dir, nullptr);
    TEST_ASSERT_TRUE(fs.violations.empty());
  }
  {
    FatCard card;
    fatmodel::ModelFs fs;
    ModelDir dir;
    undoRemoveRestores(fs, dir, freeClusters);
  }
  // A computer's odd lines: the "\r\n" row comes back as the player writes it ("path\n"); every other
  // byte as it was (the last line's "\n" the Remove's rewrite gave it kept).
  Library lib;
  gSeconds[lib.id(1)] = 200;
  const std::string tone = "tone:click120\n", gone = std::string(kGone) + "\n";
  const std::string canon = header(6, 500, 3, 2, "Road trip") + tone + gone + "\n" + kFiles[1] + "\n" + kLong + "\n" +
                            kFiles[2] + "\n";
  const std::string asWritten = oddText() + "\n";
  const std::vector<std::pair<std::vector<uint32_t>, std::string>> odd = {
      {{0}, canon}, {{1}, asWritten}, {{0, 1}, canon}};
  for (const auto& c : odd) {
    cutfs::CutFs fs;
    putText(fs, oddText());
    pf::UndoSlot slot(Heap::alloc, Heap::release);
    removeWithRecord(fs, lib.catalog, c.first, slot, "odd");
    uint32_t bytes = 0;
    isUndid(Undid::Ok, pf::undoRemove(fs, slot.record(), lib.catalog, gWork, &bytes), "odd");
    TEST_ASSERT_EQUAL_STRING(c.second.c_str(), fileText(fs, pathOf(kId)).c_str());
    TEST_ASSERT_TRUE(fs.violations.empty());
  }
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

namespace {

// fillRemoveUndo() over a Remove of `rows`, against the texts scanned: each removed row's old line and
// track (the rows the old text holds), and its place: where the old line after it that stays (the next
// one not removed) starts in the new text, or the new text's end.
void checkFill(const std::string& text, const Library& lib, const std::vector<uint32_t>& rows, const char* msg) {
  cutfs::CutFs fs;
  putText(fs, text);
  playlist::Doc* doc = loadDoc(fs, lib.catalog);
  Plan p;
  plan(p, *doc, Op::Remove, rows, nullptr);
  playlist::Doc* fresh = nullptr;
  isWhat(What::Ok, rewriteBy(fs, *doc, p, &fresh), msg);
  const std::string now = fileText(fs, pathOf(kId));
  pf::UndoSlot slot(Heap::alloc, Heap::release);
  TEST_ASSERT_TRUE_MESSAGE(slot.reserve(static_cast<uint32_t>(rows.size())), msg);
  pf::Undo& u = slot.pending();
  u.remounts = 5;
  TEST_ASSERT_TRUE_MESSAGE(pf::fillRemoveUndo(*doc, *fresh, p.ticks, u), msg);
  TEST_ASSERT_EQUAL_STRING_MESSAGE(playlist::undoKindName(UndoKind::Remove), playlist::undoKindName(u.kind), msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(kId, u.id, msg);
  TEST_ASSERT_TRUE_MESSAGE(u.stamp == kStamp, msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(rows.size(), u.removed, msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(5, u.remounts, msg);  // (the caller's)
  // The texts scanned.
  const Rows found = rowsOf(text, lib.catalog);
  const Text was = split(text), after = split(now);
  std::vector<bool> gone(was.lines.size(), false);
  for (uint32_t row : rows) gone[found.line[row]] = true;
  std::vector<uint32_t> newStart;  // each new line's first byte, then the file's end
  uint32_t at = static_cast<uint32_t>(after.head.size());
  for (const std::string& l : after.lines) {
    newStart.push_back(at);
    at += static_cast<uint32_t>(l.size());
  }
  newStart.push_back(at);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(now.size(), at, msg);
  for (uint32_t j = 0; j < rows.size(); ++j) {
    const uint32_t line = found.line[rows[j]];
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(line, u.lines[j], msg);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(found.id[rows[j]], u.ids[j], msg);
    uint32_t keptBefore = 0;  // the old lines that stay, before the first that stays after this one
    uint32_t k = 0;
    for (; k < was.lines.size(); ++k) {
      if (k > line && !gone[k]) break;
      if (!gone[k]) ++keptBefore;
    }
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(newStart[keptBefore], u.at[j], msg);
  }
  // Refusals, `u` untouched: a BitSet of another size; a new doc of another line count.
  const pf::Undo copy = u;
  const std::vector<uint8_t> arrays(reinterpret_cast<uint8_t*>(u.at), reinterpret_cast<uint8_t*>(u.at) + 10 * rows.size());
  BitSet wider;
  TEST_ASSERT_TRUE(wider.resize(doc->shown + 1));
  for (uint32_t row : rows) wider.set(row, true);
  TEST_ASSERT_FALSE_MESSAGE(pf::fillRemoveUndo(*doc, *fresh, wider, u), msg);
  TEST_ASSERT_FALSE_MESSAGE(pf::fillRemoveUndo(*doc, *doc, p.ticks, u), msg);
  BitSet none;
  TEST_ASSERT_TRUE(none.resize(doc->shown));
  TEST_ASSERT_FALSE_MESSAGE(pf::fillRemoveUndo(*doc, *fresh, none, u), msg);
  TEST_ASSERT_TRUE_MESSAGE(sameUndo(copy, u), msg);
  TEST_ASSERT_TRUE_MESSAGE(std::equal(arrays.begin(), arrays.end(), reinterpret_cast<uint8_t*>(u.at)), msg);
  slot.cancel();
  Heap::release(doc);
  Heap::release(fresh);
  TEST_ASSERT_EQUAL_INT_MESSAGE(0, Heap::live, msg);
}

}  // namespace

void test_fill_remove_undo() {
  Library lib;
  // The odd lines: the "\r\n" row (three lines it doesn't list before it), the last row (no "\n", the
  // long line before it), both.
  checkFill(oddText(), lib, {0}, "odd: the first row");
  checkFill(oddText(), lib, {1}, "odd: the last row");
  checkFill(oddText(), lib, {0, 1}, "odd: both");
  // The mixed file: a middle row a tone precedes (the tone stays: its place after it), a row a gone path
  // follows, the first and the last, every row.
  checkFill(mixedText(), lib, {1}, "mixed: a row a tone precedes");
  checkFill(mixedText(), lib, {2}, "mixed: a row a gone path follows");
  checkFill(mixedText(), lib, {0, 3}, "mixed: the first and the last");
  checkFill(mixedText(), lib, {0, 1, 2, 3}, "mixed: every row");
  // 300 lines behind a 70-byte header: the first, the last, one in the middle, two side by side (one
  // place, lines one apart), every row.
  std::string big = header(300, 0, 300, 1, std::string(38, 'h').c_str());
  for (int i = 0; i < 300; ++i) big += std::string(kFiles[i % 4]) + "\n";
  checkFill(big, lib, {0}, "300: the first");
  checkFill(big, lib, {299}, "300: the last");
  checkFill(big, lib, {150}, "300: the middle");
  checkFill(big, lib, {10, 11}, "300: two side by side");
  std::vector<uint32_t> all(300);
  for (uint32_t i = 0; i < 300; ++i) all[i] = i;
  checkFill(big, lib, all, "300: every row");
}

// Only while the file is as the Remove left it: a move after it (its size and header kept; its places
// now inside a line: the run's count), a byte appended, its seq, its header's length (the size kept), the
// file gone. Nothing written.
void test_undo_remove_refuses_a_changed_file() {
  Library lib;
  const std::string root = std::string(kFiles[5]) + "\n", f0 = std::string(kFiles[0]) + "\n",
                    f1 = std::string(kFiles[1]) + "\n", f3 = std::string(kFiles[3]) + "\n";
  for (int k = 0; k < 5; ++k) {
    cutfs::CutFs fs;
    putText(fs, header(4, 0, 4, 1, "Road trip") + root + f0 + f1 + f3);
    pf::UndoSlot slot(Heap::alloc, Heap::release);
    removeWithRecord(fs, lib.catalog, {1}, slot, "remove");  // Root F1 F3; F0 goes back before F1's byte
    Undid want = Undid::Changed;
    if (k == 0) {
      // F1 up past Root (the seq kept, the size and the header too): the record's place, 23 bytes in, is
      // now inside F1.
      editOnce(fs, lib.catalog, Op::Up, {1}, nullptr, "a move");
    } else if (k == 1) {
      std::vector<uint8_t> b = fs.bytes(pathOf(kId));
      b.push_back('\n');
      fs.put(pathOf(kId), b);
    } else if (k == 2) {
      std::vector<uint8_t> b = fs.bytes(pathOf(kId));
      TEST_ASSERT_EQUAL_UINT8('1', b[25]);  // "mstream-playlist 1 3 0 3 1 Road trip": its seq
      b[25] = '2';
      fs.put(pathOf(kId), b);
    } else if (k == 3) {
      // Its header a byte longer, its seq and count kept ("01"), and a byte gone from a row's line (the
      // size kept): only the header's length tells, before the tmp.
      std::string t = fileText(fs, pathOf(kId));
      TEST_ASSERT_EQUAL_UINT8('1', t[25]);
      t.insert(25, "0");
      const size_t at = t.find("Aerodynamic");
      TEST_ASSERT_TRUE(at != std::string::npos);
      t.erase(at, 1);  // "erodynamic"
      putText(fs, t);
    } else {
      TEST_ASSERT_TRUE(fs.remove(pathOf(kId).c_str()));
      want = Undid::Missing;
    }
    const std::string before = fileText(fs, pathOf(kId));
    fs.steps = 0;
    isUndid(want, pf::undoRemove(fs, slot.record(), lib.catalog, gWork, nullptr), std::to_string(k).c_str());
    if (k != 0) TEST_ASSERT_EQUAL_INT(0, fs.steps);
    TEST_ASSERT_TRUE(fileText(fs, pathOf(kId)) == before);
    TEST_ASSERT_FALSE(hasTmp(fs));
    TEST_ASSERT_EQUAL_UINT32(0, fs.openNow);
    TEST_ASSERT_TRUE(fs.violations.empty());
  }
  // A record that doesn't hold together: nothing asked of the card.
  cutfs::CutFs fs;
  pf::Undo u;
  u.kind = UndoKind::Remove;
  u.id = kId;
  isUndid(Undid::Changed, pf::undoRemove(fs, u, lib.catalog, gWork, nullptr), "no rows");
  u.id = 0;
  isUndid(Undid::Nothing, pf::undoRemove(fs, u, lib.catalog, gWork, nullptr), "no id");
  TEST_ASSERT_EQUAL_UINT32(0, fs.opens);
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// A power cut at every step of a Remove's Undo, from four old files: the file as the Remove left it or as
// the Undo puts it, whole; no tmp; no chain freed; both seen.
void test_undo_remove_cut_at_every_step() {
  Library lib;
  const cutfs::Variant variants[] = {cutfs::Variant::InOrder, cutfs::Variant::LoseUnsynced, cutfs::Variant::Torn};
  for (const Start& start : starts(lib)) {
    std::string removed, restored;
    long steps = 0;
    {
      cutfs::CutFs fs;
      start.put(fs, lib);
      pf::UndoSlot slot(Heap::alloc, Heap::release);
      removeWithRecord(fs, lib.catalog, {0}, slot, start.what);
      removed = fileText(fs, pathOf(kId));
      fs.steps = 0;
      isUndid(Undid::Ok, pf::undoRemove(fs, slot.record(), lib.catalog, gWork, nullptr), start.what);
      steps = fs.steps;
      restored = fileText(fs, pathOf(kId));
    }
    TEST_ASSERT_TRUE(removed != restored);
    TEST_ASSERT_TRUE_MESSAGE(steps >= 5, start.what);
    int removedSeen = 0, restoredSeen = 0;
    for (long k = 1; k <= steps; ++k) {
      cutfs::CutFs fs;
      start.put(fs, lib);
      pf::UndoSlot slot(Heap::alloc, Heap::release);
      removeWithRecord(fs, lib.catalog, {0}, slot, start.what);
      fs.steps = 0;
      fs.cutAt = k;
      char msg[96];
      std::snprintf(msg, sizeof(msg), "%s: cut at step %ld of %ld", start.what, k, steps);
      TEST_ASSERT_TRUE_MESSAGE(pf::undoRemove(fs, slot.record(), lib.catalog, gWork, nullptr) != Undid::Ok, msg);
      for (cutfs::Variant v : variants) {
        std::snprintf(msg, sizeof(msg), "%s: cut at step %ld of %ld, variant %d", start.what, k, steps,
                      static_cast<int>(v));
        cutfs::CutFs next = fs.reboot(v);
        CutDir nextDir(next, true);
        playlist::Catalogue* c = nullptr;
        const pf::Listed got = listOf(next, nextDir, &c);
        TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(pf::Listed::Got::Ok), static_cast<int>(got.got), msg);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, c->count, msg);
        const std::string now = fileText(next, pathOf(kId));
        TEST_ASSERT_TRUE_MESSAGE(now == removed || now == restored, msg);
        if (now == removed) {
          ++removedSeen;
        } else {
          ++restoredSeen;
        }
        Heap::release(loadDoc(next, lib.catalog));
        TEST_ASSERT_FALSE_MESSAGE(hasTmp(next), msg);
        TEST_ASSERT_TRUE_MESSAGE(fs.violations.empty(), msg);
        TEST_ASSERT_TRUE_MESSAGE(next.violations.empty(), msg);
        Heap::release(c);
      }
    }
    TEST_ASSERT_TRUE_MESSAGE(removedSeen > 0, start.what);
    TEST_ASSERT_TRUE_MESSAGE(restoredSeen > 0, start.what);
  }
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// A card that refuses one call: the file as the Remove left it, or restored whole (a swap settled at once).
void test_undo_remove_on_a_failing_card() {
  Library lib;
  enum Knob { Trash, Entry, Create, Write, Remove, RenameOnce, HalfRename, Full, kKnobs };
  const char* const names[] = {"noEntry (the .del's question)", "noEntry (prepareTmp's)", "noCreate", "noWrite",
                               "noRemove", "noRename {0,1}", "halfRename", "a full card"};
  for (int k = 0; k < kKnobs; ++k) {
    const char* msg = names[k];
    cutfs::CutFs cut;
    putText(cut, mixedText());
    const std::string before = mixedText();
    pf::UndoSlot slot(Heap::alloc, Heap::release);
    removeWithRecord(cut, lib.catalog, {1, 3}, slot, msg);
    const std::string removed = fileText(cut, pathOf(kId));
    faultfs::FaultFs fs(cut);
    if (k == Trash) fs.noEntry.fail = 1;
    if (k == Entry) {
      fs.noEntry.skip = 1;
      fs.noEntry.fail = 1;
    }
    if (k == Create) fs.noCreate.fail = 1;
    if (k == Write) fs.noWrite.fail = 1;
    if (k == Remove) fs.noRemove.fail = 1;
    if (k == RenameOnce) fs.noRename.fail = 1;
    if (k == HalfRename) fs.halfRename.fail = 1;
    if (k == Full) cut.refuse = true;
    uint32_t bytes = 7;
    const Undid u = pf::undoRemove(fs, slot.record(), lib.catalog, gWork, &bytes);
    cut.refuse = false;
    if (k == RenameOnce || k == HalfRename) {
      isUndid(Undid::Ok, u, msg);
      TEST_ASSERT_TRUE_MESSAGE(fileText(cut, pathOf(kId)) == before, msg);
      TEST_ASSERT_EQUAL_UINT32_MESSAGE(before.size(), bytes, msg);
      if (k == HalfRename) TEST_ASSERT_TRUE_MESSAGE(cut.shared(pathOf(kId), "/.player/playlists/0000002a.xl1"), msg);
    } else {
      isUndid(k == Trash || k == Entry ? Undid::CardFailed : Undid::Failed, u, msg);
      TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, bytes, msg);
      TEST_ASSERT_TRUE_MESSAGE(fileText(cut, pathOf(kId)) == removed, msg);
      TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, folderNames(cut).size(), msg);
    }
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, cut.openNow, msg);
    TEST_ASSERT_TRUE_MESSAGE(cut.violations.empty(), msg);
  }
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// ---- why every write drops the record ----

// An add, then a move that swaps two lines of one length across the add's boundary (the seq, the size
// and the header kept): the add's Undo passes its identity check and copies the moved bytes, the added
// track kept and an old one lost. The slot drops the record at every write so this never runs.
void test_add_undo_passes_after_a_seq_keeping_move() {
  LibraryIndex idx;
  TEST_ASSERT_TRUE(idx.begin("/music"));
  const char* const same[] = {"/music/x/1.mp3", "/music/x/2.mp3", "/music/x/3.mp3"};
  for (const char* f : same) TEST_ASSERT_EQUAL_INT(0, static_cast<int>(idx.addFile(f)));
  TEST_ASSERT_TRUE(idx.finish());
  TrackCatalog catalog(&idx);
  const uint32_t a = catalog.find(same[0]), b = catalog.find(same[1]), c = catalog.find(same[2]);
  cutfs::CutFs fs;
  CutDir dir(fs, true);
  Draws draws{{kId}};
  createIn(fs, dir, nullptr, "Road trip", {a, b}, catalog, draws);
  const std::string made = fileText(fs, pathOf(kId));
  pf::AddUndo u;
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Added::What::Ok), static_cast<int>(addTo(fs, nullptr, kId, {c}, catalog, &u).what));
  playlist::Doc* doc = loadDoc(fs, catalog);
  playlist::Doc* fresh = checkEdit(fs, catalog, *doc, Op::Up, {2}, nullptr, "3 up past 2");
  Heap::release(doc);
  Heap::release(fresh);
  TEST_ASSERT_EQUAL_STRING((header(3, 0, 3, 2, "Road trip") + same[0] + "\n" + same[2] + "\n" + same[1] + "\n").c_str(),
                           fileText(fs, pathOf(kId)).c_str());
  isUndid(Undid::Ok, undoIn(fs, u), "the add's Undo");
  const std::string now = fileText(fs, pathOf(kId));
  TEST_ASSERT_TRUE(now != made);
  TEST_ASSERT_EQUAL_STRING((header(2, 0, 2, 1, "Road trip") + same[0] + "\n" + same[2] + "\n").c_str(), now.c_str());
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// ---- the slot, the dispatch, a delete's failed Undo ----

void test_undo_slot_lifecycle() {
  std::printf("sizeof(playlistfiles::Undo) %u, sizeof(playlistfiles::UndoSlot) %u (this host)\n",
              static_cast<unsigned>(sizeof(pf::Undo)), static_cast<unsigned>(sizeof(pf::UndoSlot)));
  using Asked = pf::UndoSlot::Asked;
  {
    pf::UndoSlot slot(Heap::alloc, Heap::release);
    TEST_ASSERT_TRUE(slot.kind() == UndoKind::None);
    TEST_ASSERT_EQUAL_UINT32(0, slot.id());
    TEST_ASSERT_EQUAL_UINT32(0, slot.heldBytes());
    TEST_ASSERT_FALSE(slot.drop());
    TEST_ASSERT_TRUE(slot.ask(0, 0, 0) == Asked::Nothing);
    // set(): no block, its arrays cleared whatever it was given.
    pf::Undo add;
    add.kind = UndoKind::Add;
    add.id = 0x2a;
    add.remounts = 3;
    add.removed = 9;
    uint32_t junk[2];
    add.at = junk;
    slot.set(add);
    TEST_ASSERT_TRUE(slot.kind() == UndoKind::Add);
    TEST_ASSERT_EQUAL_UINT32(0x2a, slot.id());
    TEST_ASSERT_NULL(slot.record().at);
    TEST_ASSERT_EQUAL_UINT32(0, slot.record().removed);
    TEST_ASSERT_EQUAL_INT(0, Heap::live);
    // reserve(): a pending Remove in a block of its own, the record kept until commit().
    TEST_ASSERT_TRUE(slot.reserve(3));
    TEST_ASSERT_EQUAL_INT(1, Heap::live);
    TEST_ASSERT_EQUAL_UINT32(30, Heap::lastBytes);
    pf::Undo& p = slot.pending();
    TEST_ASSERT_TRUE(p.kind == UndoKind::Remove);
    TEST_ASSERT_EQUAL_UINT32(3, p.removed);
    TEST_ASSERT_EQUAL_PTR(p.at + 3, p.ids);
    TEST_ASSERT_EQUAL_PTR(reinterpret_cast<uint16_t*>(p.ids + 3), p.lines);
    TEST_ASSERT_TRUE(slot.kind() == UndoKind::Add);
    TEST_ASSERT_EQUAL_UINT32(0, slot.heldBytes());
    p.id = 0x2b;
    p.remounts = 3;
    p.stamp = 7;
    slot.commit();
    TEST_ASSERT_TRUE(slot.kind() == UndoKind::Remove);
    TEST_ASSERT_EQUAL_UINT32(0x2b, slot.id());
    TEST_ASSERT_EQUAL_UINT32(30, slot.heldBytes());
    TEST_ASSERT_EQUAL_INT(1, Heap::live);
    // reserve() + cancel(): the record kept, the pending block given back.
    TEST_ASSERT_TRUE(slot.reserve(2));
    TEST_ASSERT_EQUAL_INT(2, Heap::live);
    slot.cancel();
    TEST_ASSERT_EQUAL_INT(1, Heap::live);
    TEST_ASSERT_EQUAL_UINT32(0x2b, slot.id());
    TEST_ASSERT_EQUAL_UINT32(30, slot.heldBytes());
    // A commit with nothing pending: nothing; reserve(0): nothing pending.
    slot.commit();
    TEST_ASSERT_EQUAL_UINT32(0x2b, slot.id());
    TEST_ASSERT_FALSE(slot.reserve(0));
    TEST_ASSERT_EQUAL_INT(1, Heap::live);
    // reserve() + commit() again: the record before it dropped, its block freed.
    TEST_ASSERT_TRUE(slot.reserve(5));
    slot.pending().id = 0x2c;
    slot.commit();
    TEST_ASSERT_EQUAL_INT(1, Heap::live);
    TEST_ASSERT_EQUAL_UINT32(50, slot.heldBytes());
    TEST_ASSERT_EQUAL_UINT32(0x2c, slot.id());
    // set() over a Remove's: its block freed.
    pf::Undo rename;
    rename.kind = UndoKind::Rename;
    rename.id = 0x2d;
    slot.set(rename);
    TEST_ASSERT_EQUAL_INT(0, Heap::live);
    TEST_ASSERT_EQUAL_UINT32(0, slot.heldBytes());
    TEST_ASSERT_TRUE(slot.drop());
    TEST_ASSERT_FALSE(slot.drop());
    // The destructor gives both blocks back.
    TEST_ASSERT_TRUE(slot.reserve(4));
    slot.commit();
    TEST_ASSERT_TRUE(slot.reserve(4));
    TEST_ASSERT_EQUAL_INT(2, Heap::live);
  }
  TEST_ASSERT_EQUAL_INT(0, Heap::live);

  // ask(): another id, any id (0), another mount (but a delete's), another index (a remove's).
  {
    pf::UndoSlot slot(Heap::alloc, Heap::release);
    pf::Undo u;
    u.kind = UndoKind::Add;
    u.id = 0x2a;
    u.remounts = 3;
    slot.set(u);
    TEST_ASSERT_TRUE(slot.ask(0x2b, 3, 0) == Asked::Nothing);
    TEST_ASSERT_TRUE(slot.ask(0, 3, 0) == Asked::Go);
    TEST_ASSERT_TRUE(slot.ask(0x2a, 3, 99) == Asked::Go);  // (an add's: no index of its own)
    TEST_ASSERT_TRUE(slot.ask(0x2a, 4, 0) == Asked::Changed);
    TEST_ASSERT_TRUE(slot.ask(0, 4, 0) == Asked::Changed);
    for (UndoKind k : {UndoKind::Made, UndoKind::Rename}) {
      u.kind = k;
      slot.set(u);
      TEST_ASSERT_TRUE(slot.ask(0x2a, 3, 0) == Asked::Go);
      TEST_ASSERT_TRUE(slot.ask(0x2a, 4, 0) == Asked::Changed);
    }
    u.kind = UndoKind::Delete;
    slot.set(u);
    TEST_ASSERT_TRUE(slot.ask(0x2a, 4, 0) == Asked::Go);
    TEST_ASSERT_TRUE(slot.ask(0x2b, 4, 0) == Asked::Nothing);
    TEST_ASSERT_TRUE(slot.reserve(1));
    slot.pending().id = 0x2a;
    slot.pending().remounts = 3;
    slot.pending().stamp = 7;
    slot.commit();
    TEST_ASSERT_TRUE(slot.ask(0x2a, 3, 7) == Asked::Go);
    TEST_ASSERT_TRUE(slot.ask(0x2a, 3, 8) == Asked::Changed);
    TEST_ASSERT_TRUE(slot.ask(0x2a, 4, 7) == Asked::Changed);
  }
  TEST_ASSERT_EQUAL_INT(0, Heap::live);

  // answered(): every answer of every kind drops the record, but a delete's on CardFailed and Failed.
  const UndoKind kinds[] = {UndoKind::Add, UndoKind::Made, UndoKind::Rename, UndoKind::Remove, UndoKind::Delete};
  const Undid answers[] = {Undid::Ok,      Undid::Nothing,    Undid::Changed,  Undid::Missing, Undid::NoStore,
                           Undid::Refused, Undid::CardFailed, Undid::NoMemory, Undid::Failed};
  for (UndoKind k : kinds) {
    for (Undid a : answers) {
      pf::UndoSlot slot(Heap::alloc, Heap::release);
      if (k == UndoKind::Remove) {
        TEST_ASSERT_TRUE(slot.reserve(2));
        slot.pending().id = 0x2a;
        slot.commit();
      } else {
        pf::Undo u;
        u.kind = k;
        u.id = 0x2a;
        slot.set(u);
      }
      char msg[64];
      std::snprintf(msg, sizeof(msg), "%s, %s", playlist::undoKindName(k), playlist::undidName(a));
      const bool keep = k == UndoKind::Delete && (a == Undid::CardFailed || a == Undid::Failed);
      TEST_ASSERT_EQUAL_MESSAGE(keep, slot.answered(a), msg);
      TEST_ASSERT_TRUE_MESSAGE(slot.kind() == (keep ? k : UndoKind::None), msg);
      TEST_ASSERT_EQUAL_UINT32_MESSAGE(keep ? 0x2a : 0, slot.id(), msg);
      TEST_ASSERT_EQUAL_INT_MESSAGE(0, Heap::live, msg);
    }
  }
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// The record's Undo by its kind, each on a real file: the file as it was before the change.
void test_undo_change_dispatches() {
  Library lib;
  timeMixed(lib);
  const UndoKind kinds[] = {UndoKind::Add, UndoKind::Rename, UndoKind::Made, UndoKind::Delete, UndoKind::Remove};
  for (UndoKind kind : kinds) {
    const char* msg = playlist::undoKindName(kind);
    cutfs::CutFs fs;
    CutDir dir(fs, true);
    Draws draws{{kId}};
    const Made m = createIn(fs, dir, nullptr, "Road trip", {lib.id(0), lib.id(3), lib.id(1)}, lib.catalog, draws);
    TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(Made::What::Ok), static_cast<int>(m.what), msg);
    const std::string before = fileText(fs, pathOf(kId));
    pf::UndoSlot slot(Heap::alloc, Heap::release);
    pf::Undo u;
    u.kind = kind;
    u.id = kId;
    if (kind == UndoKind::Add) {
      TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(Added::What::Ok),
                                    static_cast<int>(addTo(fs, nullptr, kId, {lib.id(4)}, lib.catalog, &u.file).what), msg);
      slot.set(u);
    } else if (kind == UndoKind::Rename) {
      playlist::Doc* doc = loadDoc(fs, lib.catalog);
      Plan p;
      plan(p, *doc, Op::Rename, {}, "Kitchen");
      playlist::Doc* fresh = nullptr;
      isWhat(What::Ok, rewriteBy(fs, *doc, p, &fresh, &u.file), msg);
      std::snprintf(u.name, sizeof(u.name), "%s", doc->name);
      slot.set(u);
      Heap::release(doc);
      Heap::release(fresh);
    } else if (kind == UndoKind::Made) {
      u.file.id = m.id;
      u.file.newHeader = m.header;
      u.file.newBytes = m.bytes;
      u.file.newSeq = m.seq;
      u.file.newTracks = m.tracks;
      slot.set(u);
    } else if (kind == UndoKind::Delete) {
      isWhat(What::Ok, pf::trash(fs, kId), msg);
      slot.set(u);
    } else {
      removeWithRecord(fs, lib.catalog, {0, 2}, slot, msg);
    }
    // (The New's change is the create itself: the file as made.)
    TEST_ASSERT_TRUE_MESSAGE((fileText(fs, pathOf(kId)) != before) == (kind != UndoKind::Made), msg);
    uint32_t bytes = 7;
    isUndid(Undid::Ok, pf::undoChange(fs, slot.record(), lib.catalog, gWork, &bytes), msg);
    if (kind == UndoKind::Made) {
      // Put aside, purged by the next listing: nothing left.
      TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, bytes, msg);
      TEST_ASSERT_EQUAL_STRING_MESSAGE("(none)", fileText(fs, pathOf(kId)).c_str(), msg);
      TEST_ASSERT_TRUE_MESSAGE(fileText(fs, kDel) == before, msg);
      playlist::Catalogue* c = nullptr;
      const pf::Listed got = listOf(fs, dir, &c);
      TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c->count, msg);
      TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, got.purged, msg);
      TEST_ASSERT_TRUE_MESSAGE(folderNames(fs).empty(), msg);
      Heap::release(c);
    } else {
      TEST_ASSERT_EQUAL_STRING_MESSAGE(before.c_str(), fileText(fs, pathOf(kId)).c_str(), msg);
      TEST_ASSERT_EQUAL_UINT32_MESSAGE(kind == UndoKind::Delete ? 0u : before.size(), bytes, msg);
      TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, folderNames(fs).size(), msg);
    }
    TEST_ASSERT_FALSE_MESSAGE(slot.answered(Undid::Ok), msg);
    TEST_ASSERT_TRUE_MESSAGE(fs.violations.empty(), msg);
  }
  // None: nothing to undo, nothing asked.
  cutfs::CutFs fs;
  uint32_t bytes = 7;
  isUndid(Undid::Nothing, pf::undoChange(fs, pf::Undo(), lib.catalog, gWork, &bytes), "none");
  TEST_ASSERT_EQUAL_UINT32(0, bytes);
  TEST_ASSERT_EQUAL_UINT32(0, fs.opens);
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

// A delete's Undo that failed during its call (a question the card failed, a rename refused): the
// record kept, so a listing keeps its .del (the only copy) and a second try puts it back. Changed (a
// .txt there) or Missing (no .del): dropped, and the next listing purges what is left.
void test_a_failed_delete_undo_is_kept() {
  Library lib;
  enum Case { Question, Rename, TxtThere, NoDel, kCases };
  const char* const names[] = {"noEntry {0,1}", "noRename {0,1}", "a .txt there", "no .del"};
  for (int k = 0; k < kCases; ++k) {
    const char* msg = names[k];
    cutfs::CutFs cut;
    CutDir dir(cut, true);
    Draws draws{{kId}};
    createIn(cut, dir, nullptr, "Road trip", {lib.id(0), lib.id(3)}, lib.catalog, draws);
    const std::string old = fileText(cut, pathOf(kId));
    pf::UndoSlot slot(Heap::alloc, Heap::release);
    isWhat(What::Ok, pf::trash(cut, kId), msg);
    pf::Undo d;
    d.kind = UndoKind::Delete;
    d.id = kId;
    slot.set(d);
    faultfs::FaultFs fs(cut);
    if (k == Question) fs.noEntry.fail = 1;
    if (k == Rename) fs.noRename.fail = 1;
    const std::string other = header(0, 0, 0, 7, "Other");
    if (k == TxtThere) cut.put(pathOf(kId), bytesOf(other));
    if (k == NoDel) TEST_ASSERT_TRUE(cut.remove(kDel));
    const Undid u = pf::undoChange(fs, slot.record(), lib.catalog, gWork, nullptr);
    const Undid want = k == Question ? Undid::CardFailed : k == Rename ? Undid::Failed
                       : k == TxtThere ? Undid::Changed : Undid::Missing;
    isUndid(want, u, msg);
    const bool kept = k == Question || k == Rename;
    TEST_ASSERT_EQUAL_MESSAGE(kept, slot.answered(u), msg);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(kept ? kId : 0u, slot.id(), msg);
    playlist::Catalogue* c = nullptr;
    const pf::Listed got = listOf(cut, dir, &c, slot.kind() == UndoKind::Delete ? slot.id() : 0);
    Heap::release(c);
    if (kept) {
      // The listing keeps it; the second try puts it back, byte for byte.
      TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, got.trash, msg);
      TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, got.purged, msg);
      TEST_ASSERT_TRUE_MESSAGE(fileText(cut, kDel) == old, msg);
      const Undid again = pf::undoChange(cut, slot.record(), lib.catalog, gWork, nullptr);
      isUndid(Undid::Ok, again, msg);
      TEST_ASSERT_FALSE_MESSAGE(slot.answered(again), msg);
      TEST_ASSERT_EQUAL_STRING_MESSAGE(old.c_str(), fileText(cut, pathOf(kId)).c_str(), msg);
      TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, folderNames(cut).size(), msg);
    } else if (k == TxtThere) {
      TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, got.purged, msg);
      TEST_ASSERT_EQUAL_STRING_MESSAGE("(none)", fileText(cut, kDel).c_str(), msg);
      TEST_ASSERT_TRUE_MESSAGE(fileText(cut, pathOf(kId)) == other, msg);
    } else {
      TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, got.trash, msg);
      TEST_ASSERT_TRUE_MESSAGE(folderNames(cut).empty(), msg);
    }
    TEST_ASSERT_TRUE_MESSAGE(cut.violations.empty(), msg);
  }
  TEST_ASSERT_EQUAL_INT(0, Heap::live);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_rewrite_remove_exact_bytes);
  RUN_TEST(test_rewrite_move_exact_bytes);
  RUN_TEST(test_rewrite_rename);
  RUN_TEST(test_rewrite_doc_equals_load);
  RUN_TEST(test_rewrite_refuses_a_changed_file);
  RUN_TEST(test_rewrite_nothing_and_same);
  RUN_TEST(test_rewrite_cut_at_every_step);
  RUN_TEST(test_rewrite_on_a_failing_card);
  RUN_TEST(test_rewrite_after_a_half_trash);
  RUN_TEST(test_undo_remove_restores);
  RUN_TEST(test_fill_remove_undo);
  RUN_TEST(test_undo_remove_refuses_a_changed_file);
  RUN_TEST(test_undo_remove_cut_at_every_step);
  RUN_TEST(test_undo_remove_on_a_failing_card);
  RUN_TEST(test_add_undo_passes_after_a_seq_keeping_move);
  RUN_TEST(test_undo_slot_lifecycle);
  RUN_TEST(test_undo_change_dispatches);
  RUN_TEST(test_a_failed_delete_undo_is_kept);
  return UNITY_END();
}
