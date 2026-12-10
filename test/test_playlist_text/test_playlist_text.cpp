// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// Host tests for a playlist's text (lib/core PlaylistText; the playlists
// step 2a): the line reader the queue's file and a playlist's share
// (textlines::LineReader, its buffers the caller's; the bytes it has used
// up, through each line's "\n", where an add copies the old lines from);
// the header written and
// read back, its refusals, its name cleaned; a playlist read whole into one
// block (readDoc(): bounded by its header's count, so a file with more
// lines than it says never writes past the block; every read through a
// canary heap that catches a write past a block's end), lines the library
// doesn't list (a path it lacks, a test tone's, one too long, an empty one)
// hidden and counted; a header line longer than the line buffer read, its
// name cut; each line's place and each row's line kept in the block (an
// edit copies the file's own bytes by them: step 2c; a "\r\n", a line past
// the line buffer and a last line without its "\n" counted whole) and the
// block's layout (docBytes(), placeDoc()); a cut create's tmp checked
// whole; the line under a playlist's name ("24 tracks · 92 min", the count
// alone where the whole doesn't fit); the listing's find(); the names an
// add's, an edit's and an Undo's outcomes log, and the Undo record's kinds.
// Run: pio test -e native -f test_playlist_text
#include <unity.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "ByteStream.h"
#include "LibraryIndex.h"
#include "PlaylistText.h"
#include "TextFit.h"
#include "TextLines.h"
#include "TrackCatalog.h"
#include "UiStrings.h"

namespace {

// ---- a heap whose blocks carry a canary ----
//
// alloc(bytes) takes 16 + bytes + 16 from malloc: its size in front, a fixed 16-byte pattern
// after the block; release() checks the pattern before it frees (on the host a 4-byte overrun
// lands in malloc's rounding slack and passes unseen without it). Live blocks are counted.
struct Canary {
  static constexpr size_t kHead = 16, kTail = 16;
  static int live;
  static int overruns;
  static bool refuse;
  static size_t lastBytes;
  static uint8_t pattern(size_t i) { return static_cast<uint8_t>(0xA5 ^ (i * 29)); }
  static void* alloc(size_t bytes) {
    if (refuse) return nullptr;
    auto* p = static_cast<uint8_t*>(std::malloc(kHead + bytes + kTail));
    if (!p) return nullptr;
    std::memcpy(p, &bytes, sizeof(bytes));
    for (size_t i = 0; i < kTail; ++i) p[kHead + bytes + i] = pattern(i);
    ++live;
    lastBytes = bytes;
    return p + kHead;
  }
  static void release(void* q) {
    if (!q) return;
    auto* p = static_cast<uint8_t*>(q) - kHead;
    size_t bytes = 0;
    std::memcpy(&bytes, p, sizeof(bytes));
    for (size_t i = 0; i < kTail; ++i) {
      if (p[kHead + bytes + i] != pattern(i)) {
        ++overruns;
        break;
      }
    }
    --live;
    std::free(p);
    if (overruns) TEST_FAIL_MESSAGE("a write past the end of a block the read was given");
  }
  static void reset() {
    live = 0;
    overruns = 0;
    refuse = false;
    lastBytes = 0;
  }
};
int Canary::live = 0;
int Canary::overruns = 0;
bool Canary::refuse = false;
size_t Canary::lastBytes = 0;

// A source that fails (failed()) once `failAt` bytes have been read.
class FailingSource : public ByteSource {
public:
  FailingSource(const std::string& text, size_t failAt) : text_(text), failAt_(failAt) {}
  size_t read(void* out, size_t n) override {
    if (at_ >= failAt_) {
      failed_ = true;
      return 0;
    }
    size_t k = text_.size() - at_;
    if (k > n) k = n;
    if (k > failAt_ - at_) k = failAt_ - at_;
    std::memcpy(out, text_.data() + at_, k);
    at_ += k;
    return k;
  }
  bool failed() const override { return failed_; }

private:
  std::string text_;
  size_t failAt_;
  size_t at_ = 0;
  bool failed_ = false;
};

class RefusingSink : public ByteSink {
public:
  bool write(const void*, size_t) override { return false; }
};

const char* const kFiles[] = {
    "/music/Daft Punk/Discovery/01 - One More Time.mp3",
    "/music/Daft Punk/Discovery/02 - Aerodynamic.mp3",
    "/music/Daft Punk/Discovery/03 - Digital Love.mp3",
    "/music/Kavinsky/OutRun/08 - Nightcall.mp3",
    "/music/Émilie Simon/Végétal/10 - Le voyage de Pénélope.mp3",
    "/music/Root Track.flac",
};
constexpr const char* kGone = "/music/Gone/Away/01 - Not Here.mp3";

void build(LibraryIndex& idx) {
  TEST_ASSERT_TRUE(idx.begin("/music"));
  for (const char* f : kFiles) TEST_ASSERT_EQUAL_INT(0, static_cast<int>(idx.addFile(f)));
  TEST_ASSERT_TRUE(idx.finish());
}

// Lengths by id (0: not known).
std::map<uint32_t, uint32_t> gSeconds;
uint32_t secondsOf(void* ctx, uint32_t id) {
  (void)ctx;
  auto it = gSeconds.find(id);
  return it == gSeconds.end() ? 0 : it->second;
}

std::string header(uint32_t tracks, uint32_t seconds, uint32_t untimed, uint32_t seq, const char* name) {
  char line[256];
  std::snprintf(line, sizeof(line), "mstream-playlist 1 %u %u %u %u %s\n", static_cast<unsigned>(tracks),
                static_cast<unsigned>(seconds), static_cast<unsigned>(untimed), static_cast<unsigned>(seq), name);
  return line;
}

std::string written(const playlist::Header& h) {
  MemorySink sink;
  TEST_ASSERT_TRUE(playlist::writeHeader(h, sink));
  return std::string(reinterpret_cast<const char*>(sink.data()), sink.size());
}

playlist::Read readText(const std::string& text, const TrackCatalog& catalog, playlist::Doc** doc,
                        size_t chunk = SIZE_MAX) {
  MemorySource in(text.data(), text.size(), chunk);
  static playlist::Work w;
  return playlist::readDoc(in, catalog, secondsOf, nullptr, w, Canary::alloc, Canary::release, doc);
}

// The fixed-advance font: 8 px a byte (a font's widths add up, as drawnWidth() asks).
int eightAByte(void*, const char* s) { return 8 * static_cast<int>(std::strlen(s)); }

}  // namespace

void setUp() {
  Canary::reset();
  gSeconds.clear();
  uistr::setLang(uistr::Lang::En);
}
void tearDown() {}

// ---- the line reader ----

void test_line_reader_takes_the_callers_buffers() {
  const std::string text = "ab\r\ncd\n0123456789\nef";
  MemorySource in(text.data(), text.size(), 2);
  char chunk[3];
  char line[8];  // 7 bytes and the NUL
  textlines::LineReader lines(in, chunk, sizeof(chunk), line, sizeof(line));
  char* got = nullptr;
  bool overflow = true;
  TEST_ASSERT_TRUE(lines.next(&got, &overflow));
  TEST_ASSERT_FALSE(overflow);
  TEST_ASSERT_EQUAL_STRING("ab", got);
  TEST_ASSERT_TRUE(got == line);  // the caller's buffer
  TEST_ASSERT_TRUE(lines.next(&got, &overflow));
  TEST_ASSERT_FALSE(overflow);
  TEST_ASSERT_EQUAL_STRING("cd", got);
  TEST_ASSERT_TRUE(lines.next(&got, &overflow));
  TEST_ASSERT_TRUE(overflow);  // 10 bytes in a 7-byte room
  TEST_ASSERT_EQUAL_STRING("0123456", got);
  TEST_ASSERT_TRUE(lines.next(&got, &overflow));
  TEST_ASSERT_FALSE(overflow);  // the next read clean
  TEST_ASSERT_EQUAL_STRING("ef", got);  // a last line without its "\n"
  TEST_ASSERT_FALSE(lines.next(&got, &overflow));
}

// consumed(): the bytes through each line's "\n" (a "\r" before it, a line past the line buffer,
// a line that ends exactly at the chunk's end), the last line without one up to the source's end;
// whatever size the source's reads come in.
void test_line_reader_consumed() {
  const std::string text = "ab\r\nc\n0123456789\nd";
  for (size_t piece : {SIZE_MAX, static_cast<size_t>(3)}) {
    MemorySource in(text.data(), text.size(), piece);
    char chunk[4];
    char line[8];
    textlines::LineReader lines(in, chunk, sizeof(chunk), line, sizeof(line));
    char* got = nullptr;
    bool overflow = false;
    TEST_ASSERT_EQUAL_UINT32(0, lines.consumed());
    TEST_ASSERT_TRUE(lines.next(&got, &overflow));
    TEST_ASSERT_EQUAL_STRING("ab", got);
    TEST_ASSERT_EQUAL_UINT32(4, lines.consumed());  // "ab\r\n": with 4-byte reads, the first chunk's end
    TEST_ASSERT_TRUE(lines.next(&got, &overflow));
    TEST_ASSERT_EQUAL_STRING("c", got);
    TEST_ASSERT_EQUAL_UINT32(6, lines.consumed());
    TEST_ASSERT_TRUE(lines.next(&got, &overflow));
    TEST_ASSERT_TRUE(overflow);
    TEST_ASSERT_EQUAL_UINT32(17, lines.consumed());  // the whole line, cut or not
    TEST_ASSERT_TRUE(lines.next(&got, &overflow));
    TEST_ASSERT_EQUAL_STRING("d", got);
    TEST_ASSERT_EQUAL_UINT32(text.size(), lines.consumed());
    TEST_ASSERT_FALSE(lines.next(&got, &overflow));
    TEST_ASSERT_EQUAL_UINT32(text.size(), lines.consumed());
  }
  // A header that ends exactly where a 256-byte chunk does (the Undo's check of its length).
  const std::string head = std::string("mstream-playlist 1 1 0 0 1 ") + std::string(228, 'x') + "\n";
  TEST_ASSERT_EQUAL_UINT32(256, head.size());
  const std::string file = head + kFiles[0] + "\n";
  MemorySource in(file.data(), file.size());
  static playlist::Work w;
  textlines::LineReader lines(in, w.chunk, sizeof(w.chunk), w.line, sizeof(w.line));
  char* got = nullptr;
  bool overflow = false;
  TEST_ASSERT_TRUE(lines.next(&got, &overflow));
  TEST_ASSERT_EQUAL_UINT32(256, lines.consumed());
  TEST_ASSERT_TRUE(lines.next(&got, &overflow));
  TEST_ASSERT_EQUAL_STRING(kFiles[0], got);
  TEST_ASSERT_EQUAL_UINT32(file.size(), lines.consumed());
}

// ---- the header ----

void test_header_round_trip() {
  playlist::Header h;
  h.tracks = 24;
  h.seconds = 5520;
  h.untimed = 2;
  h.seq = 7;
  std::strcpy(h.name, "Road trip");
  TEST_ASSERT_EQUAL_STRING("mstream-playlist 1 24 5520 2 7 Road trip\n", written(h).c_str());
  std::string line = written(h);
  line.pop_back();
  playlist::Header back;
  TEST_ASSERT_TRUE(playlist::parseHeader(line.c_str(), &back));
  TEST_ASSERT_EQUAL_UINT32(24, back.tracks);
  TEST_ASSERT_EQUAL_UINT32(5520, back.seconds);
  TEST_ASSERT_EQUAL_UINT32(2, back.untimed);
  TEST_ASSERT_EQUAL_UINT32(7, back.seq);
  TEST_ASSERT_EQUAL_STRING("Road trip", back.name);
  // 24 letters, as typed at most.
  std::strcpy(h.name, "Abcdefghijklmnopqrstuvwx");
  line = written(h);
  line.pop_back();
  TEST_ASSERT_TRUE(playlist::parseHeader(line.c_str(), &back));
  TEST_ASSERT_EQUAL_STRING("Abcdefghijklmnopqrstuvwx", back.name);
  // 63 bytes of UTF-8 (31 two-byte letters and one more): the most a name holds.
  std::string utf8;
  for (int i = 0; i < 31; ++i) utf8 += "\xD0\x96";  // Ж
  utf8 += "a";
  TEST_ASSERT_EQUAL_UINT32(63, utf8.size());
  std::strcpy(h.name, utf8.c_str());
  h.tracks = 5000;
  h.untimed = 5000;
  h.seconds = 4294967295u;
  h.seq = 4294967295u;
  line = written(h);
  line.pop_back();
  TEST_ASSERT_TRUE(playlist::parseHeader(line.c_str(), &back));
  TEST_ASSERT_EQUAL_STRING(utf8.c_str(), back.name);
  TEST_ASSERT_EQUAL_UINT32(5000, back.tracks);
  TEST_ASSERT_EQUAL_UINT32(4294967295u, back.seconds);
  TEST_ASSERT_EQUAL_UINT32(4294967295u, back.seq);
}

void test_header_refuses() {
  playlist::Header h;
  const char* const bad[] = {
      "mstream-queue 1 3 0 0",                                   // another magic
      "mstream-playlist 2 3 0 0 1 Name",                         // version 2
      "mstream-playlist 10 3 0 0 1 Name",                        // version 10
      "mstream-playlist 1 -3 0 0 1 Name",                        // a sign
      "mstream-playlist 1 +3 0 0 1 Name",                        // a sign
      "mstream-playlist 1 3 4294967296 0 1 Name",                // past 4,294,967,295
      "mstream-playlist 1 3 0 0 99999999999999999999 Name",      // far past it
      "mstream-playlist 1 3 0 0 Name",                           // a field missing
      "mstream-playlist 1 3 0 0 1",                              // no name, no space
      "mstream-playlist 1 3  0 0 1 Name",                        // two spaces
      "mstream-playlist 1 5001 0 0 1 Name",                      // past 5,000 tracks
      "mstream-playlist 1 3 0 4 1 Name",                         // untimed past tracks
      "mstream-playlist 1 3 0 0 1 ",                             // an empty name
      "mstream-playlist 1 3 0 0 1    ",                          // spaces only
      "mstream-playlist 1 3 0 0 1 \t\t",                         // control characters only
      "",                                                        // nothing
  };
  for (const char* line : bad) TEST_ASSERT_FALSE_MESSAGE(playlist::parseHeader(line, &h), line);
  TEST_ASSERT_FALSE(playlist::parseHeader(nullptr, &h));
  TEST_ASSERT_TRUE(playlist::parseHeader("mstream-playlist 1 5000 0 5000 1 Name", &h));
  TEST_ASSERT_TRUE(playlist::parseHeader("mstream-playlist 1 007 0 0 1 Name", &h));
  TEST_ASSERT_EQUAL_UINT32(7, h.tracks);

  // writeHeader() refuses a name the store wouldn't write, and a sink that fails.
  playlist::Header w;
  w.tracks = 1;
  MemorySink sink;
  const char* const names[] = {"", "Road\ntrip", " Road trip", "Road trip ", "Tab\there"};
  for (const char* n : names) {
    std::strcpy(w.name, n);
    TEST_ASSERT_FALSE_MESSAGE(playlist::writeHeader(w, sink), n);
  }
  std::memset(w.name, 'a', sizeof(w.name));  // 64 bytes, no NUL among them
  TEST_ASSERT_FALSE(playlist::writeHeader(w, sink));
  w.name[63] = 0;  // 63: the most
  TEST_ASSERT_TRUE(playlist::writeHeader(w, sink));
  std::strcpy(w.name, "Fine");
  RefusingSink refusing;
  TEST_ASSERT_FALSE(playlist::writeHeader(w, refusing));
  // Nor what parseHeader() would refuse.
  w.tracks = 5001;
  TEST_ASSERT_FALSE(playlist::writeHeader(w, sink));
  w.tracks = 3;
  w.untimed = 4;
  TEST_ASSERT_FALSE(playlist::writeHeader(w, sink));
}

void test_header_name_cleaned() {
  playlist::Header h;
  TEST_ASSERT_TRUE(playlist::parseHeader("mstream-playlist 1 0 0 0 1 Road\ttrip", &h));
  TEST_ASSERT_EQUAL_STRING("Road trip", h.name);
  TEST_ASSERT_TRUE(playlist::parseHeader("mstream-playlist 1 0 0 0 1 a\x7F" "b\x01", &h));
  TEST_ASSERT_EQUAL_STRING("a b ", h.name);
  // 100 bytes of two-byte letters: cut at a character boundary, 62 bytes.
  std::string line = "mstream-playlist 1 0 0 0 1 ";
  for (int i = 0; i < 50; ++i) line += "\xC3\xA9";  // é
  TEST_ASSERT_TRUE(playlist::parseHeader(line.c_str(), &h));
  TEST_ASSERT_EQUAL_UINT32(62, std::strlen(h.name));
  TEST_ASSERT_EQUAL_HEX8(0xA9, static_cast<uint8_t>(h.name[61]));
  // 102 bytes of three-byte ones: 63.
  line = "mstream-playlist 1 0 0 0 1 ";
  for (int i = 0; i < 34; ++i) line += "\xE2\x82\xAC";  // €
  TEST_ASSERT_TRUE(playlist::parseHeader(line.c_str(), &h));
  TEST_ASSERT_EQUAL_UINT32(63, std::strlen(h.name));
  TEST_ASSERT_EQUAL_HEX8(0xAC, static_cast<uint8_t>(h.name[62]));
  // Four-byte ones: 60 (a 64th byte would cut one).
  line = "mstream-playlist 1 0 0 0 1 ";
  for (int i = 0; i < 25; ++i) line += "\xF0\x9F\x8E\xB5";  // 🎵
  TEST_ASSERT_TRUE(playlist::parseHeader(line.c_str(), &h));
  TEST_ASSERT_EQUAL_UINT32(60, std::strlen(h.name));
}

// ---- a playlist read whole ----

void test_read_doc_whole() {
  LibraryIndex idx;
  build(idx);
  TrackCatalog catalog(&idx);
  // Five of the library's tracks and one it doesn't list, in this order.
  const char* const order[] = {kFiles[3], kFiles[0], kGone, kFiles[5], kFiles[1], kFiles[4]};
  std::string text = header(6, 0, 0, 9, "Road trip");
  for (const char* p : order) text += std::string(p) + "\n";
  gSeconds[catalog.find(kFiles[3])] = 200;
  gSeconds[catalog.find(kFiles[0])] = 320;
  gSeconds[catalog.find(kFiles[1])] = 0;  // not known
  gSeconds[catalog.find(kFiles[4])] = 61;
  for (size_t chunk : {static_cast<size_t>(SIZE_MAX), static_cast<size_t>(1), static_cast<size_t>(7)}) {
    playlist::Doc* doc = nullptr;
    const playlist::Read r = readText(text, catalog, &doc, chunk);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Opened::Ok), static_cast<int>(r.got));
    TEST_ASSERT_NOT_NULL(doc);
    TEST_ASSERT_EQUAL_UINT32(6, r.lines);
    TEST_ASSERT_EQUAL_UINT32(5, r.shown);
    TEST_ASSERT_EQUAL_UINT32(1, r.hidden);
    TEST_ASSERT_EQUAL_UINT32(6, r.said);
    TEST_ASSERT_EQUAL_UINT32(6, doc->lines);
    TEST_ASSERT_EQUAL_UINT32(5, doc->shown);
    TEST_ASSERT_EQUAL_UINT32(1, doc->hidden);
    TEST_ASSERT_EQUAL_UINT32(9, doc->seq);
    TEST_ASSERT_EQUAL_STRING("Road trip", doc->name);
    // In the file's order.
    const char* const shown[] = {kFiles[3], kFiles[0], kFiles[5], kFiles[1], kFiles[4]};
    for (int i = 0; i < 5; ++i) TEST_ASSERT_EQUAL_UINT32(catalog.find(shown[i]), doc->ids[i]);
    TEST_ASSERT_EQUAL_UINT32(200 + 320 + 61, doc->knownS);
    TEST_ASSERT_EQUAL_UINT32(2, doc->untimed);  // kFiles[5] and kFiles[1]
    // One block: the Doc, then room for exactly the header's 6 lines (ids, places, rows' lines).
    TEST_ASSERT_EQUAL_UINT32(playlist::docBytes(6), Canary::lastBytes);
    TEST_ASSERT_EQUAL_UINT32(playlist::docBytes(6), doc->bytes);
    TEST_ASSERT_TRUE(reinterpret_cast<uint8_t*>(doc->ids) == reinterpret_cast<uint8_t*>(doc) + sizeof(playlist::Doc));
    TEST_ASSERT_EQUAL_INT(1, Canary::live);
    Canary::release(doc);
    TEST_ASSERT_EQUAL_INT(0, Canary::live);
  }
  // An empty playlist: its header alone, a block of the Doc and its header's place alone.
  playlist::Doc* doc = nullptr;
  const playlist::Read r = readText(header(0, 0, 0, 3, "Kitchen"), catalog, &doc);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Opened::Ok), static_cast<int>(r.got));
  TEST_ASSERT_EQUAL_UINT32(0, doc->lines);
  TEST_ASSERT_EQUAL_UINT32(playlist::docBytes(0), doc->bytes);
  TEST_ASSERT_EQUAL_UINT32(header(0, 0, 0, 3, "Kitchen").size(), doc->at[0]);
  TEST_ASSERT_EQUAL_UINT32(doc->at[0], doc->fileBytes);
  Canary::release(doc);
  TEST_ASSERT_EQUAL_INT(0, Canary::live);
  TEST_ASSERT_EQUAL_INT(0, Canary::overruns);
}

void test_read_doc_not_whole() {
  LibraryIndex idx;
  build(idx);
  TrackCatalog catalog(&idx);
  const std::string two = std::string(kFiles[0]) + "\n" + kFiles[1] + "\n";
  playlist::Doc* doc = nullptr;
  // A header alone that says 1.
  playlist::Read r = readText(header(1, 0, 0, 1, "One"), catalog, &doc);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Opened::NotWhole), static_cast<int>(r.got));
  TEST_ASSERT_NULL(doc);
  TEST_ASSERT_EQUAL_UINT32(0, r.lines);
  TEST_ASSERT_EQUAL_INT(0, Canary::live);
  // One line more than it says.
  r = readText(header(1, 0, 0, 1, "One") + two, catalog, &doc);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Opened::NotWhole), static_cast<int>(r.got));
  TEST_ASSERT_NULL(doc);
  TEST_ASSERT_EQUAL_UINT32(2, r.lines);  // the header's 1, and one past it
  TEST_ASSERT_EQUAL_UINT32(1, r.said);
  TEST_ASSERT_EQUAL_INT(0, Canary::live);
  // One fewer.
  r = readText(header(3, 0, 0, 1, "Three") + two, catalog, &doc);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Opened::NotWhole), static_cast<int>(r.got));
  TEST_ASSERT_NULL(doc);
  TEST_ASSERT_EQUAL_UINT32(2, r.lines);
  TEST_ASSERT_EQUAL_UINT32(3, r.said);
  TEST_ASSERT_EQUAL_INT(0, Canary::live);
  // A source the card fails at the last line: what came before may read as whole.
  const std::string whole = header(2, 0, 0, 1, "Two") + two;
  static playlist::Work w;
  {
    FailingSource in(whole, whole.size() - 5);
    r = playlist::readDoc(in, catalog, secondsOf, nullptr, w, Canary::alloc, Canary::release, &doc);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Opened::CardFailed), static_cast<int>(r.got));
    TEST_ASSERT_NULL(doc);
    TEST_ASSERT_EQUAL_INT(0, Canary::live);
  }
  {
    FailingSource in(whole, whole.size());  // every byte read, then the read after them fails
    r = playlist::readDoc(in, catalog, secondsOf, nullptr, w, Canary::alloc, Canary::release, &doc);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Opened::CardFailed), static_cast<int>(r.got));
    TEST_ASSERT_NULL(doc);
    TEST_ASSERT_EQUAL_INT(0, Canary::live);
  }
  {
    FailingSource in(whole, 10);  // in the header
    r = playlist::readDoc(in, catalog, secondsOf, nullptr, w, Canary::alloc, Canary::release, &doc);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Opened::CardFailed), static_cast<int>(r.got));
    TEST_ASSERT_EQUAL_INT(0, Canary::live);
  }
  // Not a playlist's header.
  r = readText("mstream-queue 1 2 0 0\n" + two, catalog, &doc);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Opened::Bad), static_cast<int>(r.got));
  TEST_ASSERT_EQUAL_INT(0, Canary::live);
  r = readText("", catalog, &doc);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Opened::Bad), static_cast<int>(r.got));
  TEST_ASSERT_EQUAL_INT(0, Canary::live);
  TEST_ASSERT_EQUAL_INT(0, Canary::overruns);
}

// A header that undercounts its lines (or lines a computer appended with the header
// untouched): the read stops at the first line past the count, before it stores anything.
// (Checked by hand once while this was written: with the store before the count's check,
// this test fails on the canary.)
void test_read_doc_more_lines_than_header() {
  LibraryIndex idx;
  build(idx);
  TrackCatalog catalog(&idx);
  std::string text = header(2, 0, 0, 1, "Short");
  for (int i = 0; i < 50; ++i) text += std::string(kFiles[i % 6]) + "\n";
  playlist::Doc* doc = nullptr;
  const playlist::Read r = readText(text, catalog, &doc);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Opened::NotWhole), static_cast<int>(r.got));
  TEST_ASSERT_NULL(doc);
  TEST_ASSERT_EQUAL_UINT32(3, r.lines);
  TEST_ASSERT_EQUAL_UINT32(2, r.said);
  TEST_ASSERT_EQUAL_UINT32(playlist::docBytes(2), Canary::lastBytes);  // the header's count's block
  TEST_ASSERT_EQUAL_INT(0, Canary::live);
  TEST_ASSERT_EQUAL_INT(0, Canary::overruns);
}

void test_read_doc_no_memory() {
  LibraryIndex idx;
  build(idx);
  TrackCatalog catalog(&idx);
  Canary::refuse = true;
  playlist::Doc* doc = nullptr;
  const playlist::Read r = readText(header(1, 0, 0, 1, "One") + kFiles[0] + "\n", catalog, &doc);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Opened::NoMemory), static_cast<int>(r.got));
  TEST_ASSERT_NULL(doc);
  TEST_ASSERT_EQUAL_INT(0, Canary::live);
}

void test_read_doc_tones_and_long_lines() {
  LibraryIndex idx;
  build(idx);
  TrackCatalog catalog(&idx);
  TEST_ASSERT_TRUE(TrackCatalog::isBuiltin(catalog.find("tone:click120")));  // a built-in's id
  const std::string longPath = "/music/" + std::string(400, 'x') + ".mp3";
  std::string text = header(6, 0, 0, 1, "Mixed");
  text += std::string(kFiles[2]) + "\r\n";
  text += "tone:click120\n";
  text += longPath + "\n";
  text += "\n";
  text += std::string(kGone) + "\n";
  text += std::string(kFiles[4]);  // a last line without its "\n"
  playlist::Doc* doc = nullptr;
  const playlist::Read r = readText(text, catalog, &doc, 3);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Opened::Ok), static_cast<int>(r.got));
  TEST_ASSERT_EQUAL_UINT32(6, doc->lines);
  TEST_ASSERT_EQUAL_UINT32(2, doc->shown);
  TEST_ASSERT_EQUAL_UINT32(4, doc->hidden);  // the tone, the long one, the empty one, the gone one
  TEST_ASSERT_EQUAL_UINT32(catalog.find(kFiles[2]), doc->ids[0]);
  TEST_ASSERT_EQUAL_UINT32(catalog.find(kFiles[4]), doc->ids[1]);
  for (uint32_t i = 0; i < doc->shown; ++i) TEST_ASSERT_TRUE(doc->ids[i] < idx.trackCount());
  Canary::release(doc);
  TEST_ASSERT_EQUAL_INT(0, Canary::live);
  TEST_ASSERT_EQUAL_INT(0, Canary::overruns);
}

// A header line longer than the line buffer (a computer's 80-letter name, 240 bytes: the line
// 267): read as its first 257 bytes, the name cut to 63 as any long one, the file whole.
void test_read_doc_long_header_line() {
  LibraryIndex idx;
  build(idx);
  TrackCatalog catalog(&idx);
  std::string name;
  for (int i = 0; i < 80; ++i) name += "\xE4\xB8\xAD";  // 中
  const std::string head = "mstream-playlist 1 3 0 0 1 " + name + "\n";  // (header()'s buffer is 256)
  TEST_ASSERT_TRUE(head.size() > sizeof(playlist::Work::line));
  const std::string text = head + kFiles[0] + "\n" + kFiles[1] + "\n" + kFiles[2] + "\n";
  playlist::Doc* doc = nullptr;
  const playlist::Read r = readText(text, catalog, &doc, 7);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Opened::Ok), static_cast<int>(r.got));
  TEST_ASSERT_EQUAL_UINT32(3, doc->lines);
  TEST_ASSERT_EQUAL_UINT32(3, doc->shown);
  TEST_ASSERT_EQUAL_UINT32(63, std::strlen(doc->name));
  TEST_ASSERT_EQUAL_STRING(name.substr(0, 63).c_str(), doc->name);
  Canary::release(doc);
  static playlist::Work w;
  MemorySource in(text.data(), text.size(), 5);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Check::Whole), static_cast<int>(playlist::check(in, w)));
  TEST_ASSERT_EQUAL_INT(0, Canary::live);
}

// ---- each line's place (an edit's byte copy) ----

// Every line's place, the lines the library doesn't list among them: at[k] the bytes before body
// line k (at[0] the header's, its "\r\n" in), at[lines] the file's size; each row's line.
void test_read_doc_maps_lines() {
  LibraryIndex idx;
  build(idx);
  TrackCatalog catalog(&idx);
  std::string head = header(8, 0, 0, 4, "Mapped");
  head.insert(head.size() - 1, "\r");  // "...Mapped\r\n"
  const std::string body[] = {
      std::string(kFiles[0]) + "\n",                     // 0: a row
      "tone:click120\n",                                  // 1: a test tone's
      std::string(kGone) + "\n",                          // 2: a path the index lacks
      "\n",                                               // 3: empty
      std::string(kFiles[1]) + "\r\n",                    // 4: a row, its "\r\n"
      "/music/" + std::string(289, 'y') + ".mp3\n",       // 5: 300 bytes, past the line buffer
      std::string(kFiles[2]) + "\n",                      // 6: a row
      std::string(kFiles[3]),                             // 7: a row, no "\n" after it
  };
  TEST_ASSERT_EQUAL_UINT32(301, body[5].size());  // 300 bytes and its "\n"
  std::string text = head;
  std::vector<uint32_t> before;
  for (const std::string& l : body) {
    before.push_back(static_cast<uint32_t>(text.size()));
    text += l;
  }
  for (size_t chunk : {static_cast<size_t>(SIZE_MAX), static_cast<size_t>(1), static_cast<size_t>(7)}) {
    playlist::Doc* doc = nullptr;
    const playlist::Read r = readText(text, catalog, &doc, chunk);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Opened::Ok), static_cast<int>(r.got));
    TEST_ASSERT_EQUAL_UINT32(8, doc->lines);
    TEST_ASSERT_EQUAL_UINT32(4, doc->shown);
    TEST_ASSERT_EQUAL_UINT32(4, doc->hidden);
    TEST_ASSERT_EQUAL_UINT32(head.size(), doc->at[0]);
    for (uint32_t k = 0; k < 8; ++k) TEST_ASSERT_EQUAL_UINT32_MESSAGE(before[k], doc->at[k], std::to_string(k).c_str());
    TEST_ASSERT_EQUAL_UINT32(text.size(), doc->at[8]);
    TEST_ASSERT_EQUAL_UINT32(text.size(), doc->fileBytes);
    const uint16_t rows[] = {0, 4, 6, 7};
    const char* const paths[] = {kFiles[0], kFiles[1], kFiles[2], kFiles[3]};
    for (int i = 0; i < 4; ++i) {
      TEST_ASSERT_EQUAL_UINT16(rows[i], doc->line[i]);
      TEST_ASSERT_EQUAL_UINT32(catalog.find(paths[i]), doc->ids[i]);
    }
    TEST_ASSERT_EQUAL_UINT32(playlist::docBytes(8), doc->bytes);
    TEST_ASSERT_EQUAL_UINT32(playlist::docBytes(8), Canary::lastBytes);
    Canary::release(doc);
    TEST_ASSERT_EQUAL_INT(0, Canary::live);
  }
  // The same file ended by its "\n": the last place moves by it.
  playlist::Doc* doc = nullptr;
  const playlist::Read r = readText(text + "\n", catalog, &doc);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Opened::Ok), static_cast<int>(r.got));
  TEST_ASSERT_EQUAL_UINT32(before[7], doc->at[7]);
  TEST_ASSERT_EQUAL_UINT32(text.size() + 1, doc->at[8]);
  TEST_ASSERT_EQUAL_UINT32(text.size() + 1, doc->fileBytes);
  Canary::release(doc);
  TEST_ASSERT_EQUAL_INT(0, Canary::live);
  TEST_ASSERT_EQUAL_INT(0, Canary::overruns);
}

// A header line past the line buffer: its place counts it whole, its "\n" in.
void test_read_doc_long_header_offsets() {
  LibraryIndex idx;
  build(idx);
  TrackCatalog catalog(&idx);
  const std::string prefix = "mstream-playlist 1 1 0 0 1 ";
  const std::string name(300 - prefix.size(), 'n');
  const std::string head = prefix + name + "\n";
  TEST_ASSERT_EQUAL_UINT32(301, head.size());
  const std::string text = head + kFiles[0] + "\n";
  for (size_t chunk : {static_cast<size_t>(SIZE_MAX), static_cast<size_t>(5)}) {
    playlist::Doc* doc = nullptr;
    const playlist::Read r = readText(text, catalog, &doc, chunk);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Opened::Ok), static_cast<int>(r.got));
    TEST_ASSERT_EQUAL_UINT32(301, doc->at[0]);
    TEST_ASSERT_EQUAL_UINT32(text.size(), doc->at[1]);
    TEST_ASSERT_EQUAL_UINT32(text.size(), doc->fileBytes);
    TEST_ASSERT_EQUAL_UINT16(0, doc->line[0]);
    TEST_ASSERT_EQUAL_UINT32(63, std::strlen(doc->name));  // cut as before
    TEST_ASSERT_EQUAL_STRING(name.substr(0, 63).c_str(), doc->name);
    Canary::release(doc);
  }
  TEST_ASSERT_EQUAL_INT(0, Canary::live);
  TEST_ASSERT_EQUAL_INT(0, Canary::overruns);
}

// One block's layout: the Doc, ids[n], at[n + 1], line[n]; each array inside it and aligned.
void test_doc_layout() {
  TEST_ASSERT_EQUAL_UINT32(0, sizeof(playlist::Doc) % 8);
  TEST_ASSERT_EQUAL_UINT32(sizeof(playlist::Doc) + 4, playlist::docBytes(0));
  TEST_ASSERT_EQUAL_UINT32(sizeof(playlist::Doc) + 504, playlist::docBytes(50));
  TEST_ASSERT_EQUAL_UINT32(sizeof(playlist::Doc) + 50004, playlist::docBytes(5000));
  std::printf("sizeof(playlist::Doc) on this host: %u B\n", static_cast<unsigned>(sizeof(playlist::Doc)));
  for (uint32_t n : {0u, 1u, 3u, 50u, 5000u}) {
    const size_t bytes = playlist::docBytes(n);
    void* block = Canary::alloc(bytes);
    std::memset(block, 0xEE, bytes);
    playlist::Doc* doc = playlist::placeDoc(block, n);
    TEST_ASSERT_TRUE(static_cast<void*>(doc) == block);
    TEST_ASSERT_EQUAL_UINT32(bytes, doc->bytes);
    TEST_ASSERT_EQUAL_UINT32(0, doc->id);
    TEST_ASSERT_EQUAL_UINT32(0, doc->lines);
    TEST_ASSERT_EQUAL_UINT32(0, doc->shown);
    TEST_ASSERT_EQUAL_UINT32(0, doc->fileBytes);
    TEST_ASSERT_EQUAL_STRING("", doc->name);
    const auto* b = static_cast<const uint8_t*>(block);
    const auto* ids = reinterpret_cast<const uint8_t*>(doc->ids);
    const auto* at = reinterpret_cast<const uint8_t*>(doc->at);
    const auto* line = reinterpret_cast<const uint8_t*>(doc->line);
    TEST_ASSERT_TRUE(ids == b + sizeof(playlist::Doc));  // right after the Doc, as before
    TEST_ASSERT_TRUE(at == ids + 4 * n);
    TEST_ASSERT_TRUE(line == at + 4 * (n + 1));
    TEST_ASSERT_TRUE(line + 2 * n == b + bytes);  // the block's end, exactly
    TEST_ASSERT_EQUAL_UINT32(0, reinterpret_cast<uintptr_t>(ids) % 4);
    TEST_ASSERT_EQUAL_UINT32(0, reinterpret_cast<uintptr_t>(at) % 4);
    TEST_ASSERT_EQUAL_UINT32(0, reinterpret_cast<uintptr_t>(line) % 2);
    // Each array's last slot written: nothing past the block (the canary).
    if (n) {
      doc->ids[n - 1] = 0xFFFFFFFFu;
      doc->line[n - 1] = 0xFFFF;
    }
    doc->at[n] = 0xFFFFFFFFu;
    Canary::release(block);
  }
  TEST_ASSERT_EQUAL_INT(0, Canary::live);
  TEST_ASSERT_EQUAL_INT(0, Canary::overruns);
}

// ---- a cut create's tmp ----

void test_check_whole_and_torn() {
  static playlist::Work w;
  const std::string body = std::string(kFiles[0]) + "\n" + kFiles[1] + "\n" + kFiles[2] + "\n";
  const std::string whole = header(3, 0, 0, 1, "Three") + body;
  {
    MemorySource in(whole.data(), whole.size(), 5);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Check::Whole), static_cast<int>(playlist::check(in, w)));
  }
  {
    const std::string empty = header(0, 0, 0, 1, "Kitchen");
    MemorySource in(empty.data(), empty.size());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Check::Whole), static_cast<int>(playlist::check(in, w)));
  }
  // Cut: a line short; in a line's middle with the count holding (no "\n" at its end); a
  // line more; no header; half a header.
  const std::string torn[] = {
      whole.substr(0, whole.size() - std::strlen(kFiles[2]) - 1),
      whole.substr(0, whole.size() - 4),
      whole + kFiles[3] + "\n",
      body,
      whole.substr(0, 20),
      "",
  };
  for (const std::string& t : torn) {
    MemorySource in(t.data(), t.size());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Check::Torn), static_cast<int>(playlist::check(in, w)));
  }
  // A read the card failed: no verdict.
  for (size_t at : {static_cast<size_t>(5), whole.size() - 3, whole.size()}) {
    FailingSource in(whole, at);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(playlist::Check::Failed), static_cast<int>(playlist::check(in, w)));
  }
}

// ---- the line under its name ----

void test_sub_text() {
  char buf[96];
  playlist::subText(nullptr, 0, 24, 5520, 0, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("24 tracks \xC2\xB7 92 min", buf);
  playlist::subText(nullptr, 0, 1, 20, 0, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("1 track \xC2\xB7 1 min", buf);  // 20 s rounds up
  playlist::subText(nullptr, 0, 24, 5520, 1, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("24 tracks \xC2\xB7 92+ min", buf);
  playlist::subText(nullptr, 0, 24, 0, 24, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("24 tracks", buf);  // nothing known
  const size_t n = playlist::subText(nullptr, 0, 5000, 1200000, 0, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("5,000 tracks \xC2\xB7 333 h 20 min", buf);  // past 99 min
  TEST_ASSERT_EQUAL_UINT32(std::strlen(buf), n);
  // A header's seconds at 32 bits' top (a computer's edit): rounded up, never wrapped to 0.
  playlist::subText(nullptr, 0, 3, 4294967295u, 0, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("3 tracks \xC2\xB7 1193046 h 29 min", buf);
  playlist::subText(nullptr, 0, 3, 4294967236u, 0, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("3 tracks \xC2\xB7 1193046 h 28 min", buf);
  // In a room: whole when it fits, else the count alone, never the count cut.
  textfit::Font font;
  font.width = eightAByte;
  const int whole = 8 * static_cast<int>(std::strlen("24 tracks \xC2\xB7 92 min"));
  playlist::subText(&font, whole, 24, 5520, 0, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("24 tracks \xC2\xB7 92 min", buf);
  playlist::subText(&font, whole - 1, 24, 5520, 0, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("24 tracks", buf);
  playlist::subText(&font, 8 * 9 - 1, 24, 5520, 0, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("24 tracks", buf);
  playlist::subText(&font, 0, 24, 5520, 0, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("24 tracks", buf);
  // A buffer too short for the time: the count, cut where the buffer ends, as format() cuts.
  char shortBuf[12];
  playlist::subText(nullptr, 0, 24, 5520, 0, shortBuf, sizeof(shortBuf));
  TEST_ASSERT_EQUAL_STRING("24 tracks", shortBuf);
}

void test_catalogue_find() {
  playlist::Entry e[3];
  e[0].id = 0x2a;
  e[1].id = 7;
  e[2].id = 0x7fffffff;
  playlist::Catalogue c;
  c.count = 3;
  c.entries = e;
  TEST_ASSERT_TRUE(c.find(7) == &e[1]);
  TEST_ASSERT_TRUE(c.find(0x7fffffff) == &e[2]);
  TEST_ASSERT_NULL(c.find(8));
  c.count = 2;
  TEST_ASSERT_NULL(c.find(0x7fffffff));  // past the count
  playlist::Catalogue none;
  TEST_ASSERT_NULL(none.find(7));
  TEST_ASSERT_EQUAL_STRING("not whole", playlist::openedName(playlist::Opened::NotWhole));
  TEST_ASSERT_EQUAL_STRING("in use", playlist::madeName(playlist::Made::What::Taken));
}

// Every outcome of an add and of its Undo has a name of its own (the store's lines).
void test_added_and_undid_names() {
  using W = playlist::Added::What;
  const W added[] = {W::Ok,      W::Already,  W::Full,       W::Nothing,  W::NoStore,
                     W::Refused, W::NoStash,  W::Stale,      W::Missing,  W::Bad,
                     W::NotWhole, W::CardFailed, W::NoMemory, W::Failed};
  std::vector<std::string> seen;
  for (W w : added) {
    const std::string n = playlist::addedName(w);
    TEST_ASSERT_TRUE(!n.empty() && n != "?");
    for (const std::string& o : seen) TEST_ASSERT_TRUE_MESSAGE(o != n, n.c_str());
    seen.push_back(n);
  }
  TEST_ASSERT_EQUAL_UINT32(static_cast<uint32_t>(W::Failed) + 1, seen.size());
  using U = playlist::Undid;
  const U undid[] = {U::Ok,      U::Nothing,    U::Changed,  U::Missing, U::NoStore,
                     U::Refused, U::CardFailed, U::NoMemory, U::Failed};
  seen.clear();
  for (U u : undid) {
    const std::string n = playlist::undidName(u);
    TEST_ASSERT_TRUE(!n.empty() && n != "?");
    for (const std::string& o : seen) TEST_ASSERT_TRUE_MESSAGE(o != n, n.c_str());
    seen.push_back(n);
  }
  TEST_ASSERT_EQUAL_UINT32(static_cast<uint32_t>(U::Failed) + 1, seen.size());
  TEST_ASSERT_EQUAL_STRING("already in it", playlist::addedName(W::Already));
  TEST_ASSERT_EQUAL_STRING("changed since", playlist::undidName(U::Changed));
}

// Every outcome of an edit, and every kind of change the one Undo record holds, has a name of its
// own; an Undo that finds the file changed says "changed since" (of any change, not only an add).
void test_edited_and_kind_names() {
  using E = playlist::Edited::What;
  const E edited[] = {E::Ok,      E::Nothing, E::Same,    E::Taken,      E::NoStore,
                      E::Refused, E::NoDoc,   E::Stale,   E::Changed,    E::Missing,
                      E::Bad,     E::NotWhole, E::CardFailed, E::NoMemory, E::Failed};
  std::vector<std::string> seen;
  for (E e : edited) {
    const std::string n = playlist::editedName(e);
    TEST_ASSERT_TRUE(!n.empty() && n != "?");
    for (const std::string& o : seen) TEST_ASSERT_TRUE_MESSAGE(o != n, n.c_str());
    seen.push_back(n);
  }
  TEST_ASSERT_EQUAL_UINT32(static_cast<uint32_t>(E::Failed) + 1, seen.size());
  TEST_ASSERT_EQUAL_STRING("changed since it was read", playlist::editedName(E::Changed));
  using K = playlist::UndoKind;
  const K kinds[] = {K::None, K::Add, K::Made, K::Rename, K::Remove, K::Delete};
  seen.clear();
  for (K k : kinds) {
    const std::string n = playlist::undoKindName(k);
    TEST_ASSERT_TRUE(!n.empty() && n != "?");
    for (const std::string& o : seen) TEST_ASSERT_TRUE_MESSAGE(o != n, n.c_str());
    seen.push_back(n);
  }
  TEST_ASSERT_EQUAL_UINT32(static_cast<uint32_t>(K::Delete) + 1, seen.size());
  TEST_ASSERT_EQUAL_STRING("a new playlist", playlist::undoKindName(K::Made));
  TEST_ASSERT_EQUAL_STRING("?", playlist::undoKindName(static_cast<K>(99)));
  TEST_ASSERT_EQUAL_STRING("?", playlist::editedName(static_cast<E>(99)));
  TEST_ASSERT_EQUAL_STRING("changed since", playlist::undidName(playlist::Undid::Changed));
  // An edit's outcome starts as a failure, nothing touched (a path that forgets to set it says so).
  const playlist::Edited fresh;
  TEST_ASSERT_EQUAL_INT(static_cast<int>(E::Failed), static_cast<int>(fresh.what));
  TEST_ASSERT_FALSE(fresh.touched);
  TEST_ASSERT_EQUAL_UINT32(0, playlist::Made().header);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_line_reader_takes_the_callers_buffers);
  RUN_TEST(test_line_reader_consumed);
  RUN_TEST(test_header_round_trip);
  RUN_TEST(test_header_refuses);
  RUN_TEST(test_header_name_cleaned);
  RUN_TEST(test_read_doc_whole);
  RUN_TEST(test_read_doc_not_whole);
  RUN_TEST(test_read_doc_more_lines_than_header);
  RUN_TEST(test_read_doc_no_memory);
  RUN_TEST(test_read_doc_tones_and_long_lines);
  RUN_TEST(test_read_doc_long_header_line);
  RUN_TEST(test_read_doc_maps_lines);
  RUN_TEST(test_read_doc_long_header_offsets);
  RUN_TEST(test_doc_layout);
  RUN_TEST(test_check_whole_and_torn);
  RUN_TEST(test_sub_text);
  RUN_TEST(test_catalogue_find);
  RUN_TEST(test_added_and_undid_names);
  RUN_TEST(test_edited_and_kind_names);
  return UNITY_END();
}
