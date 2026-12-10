// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#include "PlaylistText.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

#include "CardContract.h"
#include "PlaylistName.h"
#include "QueueView.h"
#include "TextLines.h"
#include "UiStrings.h"

namespace playlist {

namespace {

constexpr char kMagic[] = "mstream-playlist ";
constexpr size_t kMagicLen = sizeof(kMagic) - 1;  // 17

void* heapAlloc(size_t n) { return std::malloc(n); }
void heapFree(void* p) { std::free(p); }

bool control(char c) { return static_cast<unsigned char>(c) < 0x20 || c == 0x7F; }

// "123 " at s: the number, and s moved past its space; false if it isn't one
// (no digits, a sign, no space after them, or past 4294967295).
bool parseField(const char*& s, uint32_t* v) {
  if (*s < '0' || *s > '9') return false;
  uint64_t x = 0;
  while (*s >= '0' && *s <= '9') {
    x = x * 10 + static_cast<uint64_t>(*s++ - '0');
    if (x > 0xFFFFFFFFull) return false;
  }
  if (*s++ != ' ') return false;
  *v = static_cast<uint32_t>(x);
  return true;
}

// A source whose last byte read is noted: check()'s "the last line ended by its \n".
class LastByte final : public ByteSource {
public:
  explicit LastByte(ByteSource& in) : in_(in) {}
  size_t read(void* data, size_t n) override {
    const size_t got = in_.read(data, n);
    if (got) last_ = static_cast<const char*>(data)[got - 1];
    return got;
  }
  bool failed() const override { return in_.failed(); }
  char last() const { return last_; }

private:
  ByteSource& in_;
  char last_ = 0;
};

}  // namespace

const Entry* Catalogue::find(uint32_t id) const {
  for (uint32_t i = 0; entries && i < count; ++i) {
    if (entries[i].id == id) return &entries[i];
  }
  return nullptr;
}

size_t docBytes(uint32_t tracks) {
  const size_t n = tracks;
  return sizeof(Doc) + n * sizeof(uint32_t) + (n + 1) * sizeof(uint32_t) + n * sizeof(uint16_t);
}

Doc* placeDoc(void* block, uint32_t tracks) {
  // The ids first (sizeof(Doc) is a multiple of 8), then the places (4-aligned after them), then
  // the rows' lines (2-aligned after those).
  Doc* doc = new (block) Doc();
  uint8_t* p = static_cast<uint8_t*>(block) + sizeof(Doc);
  doc->ids = reinterpret_cast<uint32_t*>(p);
  doc->at = doc->ids + tracks;
  doc->line = reinterpret_cast<uint16_t*>(doc->at + tracks + 1);
  doc->bytes = static_cast<uint32_t>(docBytes(tracks));
  return doc;
}

const char* openedName(Opened o) {
  switch (o) {
    case Opened::Ok: return "ok";
    case Opened::NoStore: return "no store";
    case Opened::Refused: return "refused";
    case Opened::Missing: return "missing";
    case Opened::Bad: return "not a playlist's";
    case Opened::NotWhole: return "not whole";
    case Opened::CardFailed: return "the card failed";
    case Opened::NoMemory: return "no memory";
  }
  return "?";
}

const char* madeName(Made::What w) {
  switch (w) {
    case Made::What::Ok: return "ok";
    case Made::What::NoStore: return "no store";
    case Made::What::Refused: return "refused";
    case Made::What::Taken: return "in use";
    case Made::What::Full: return "full";
    case Made::What::NoStash: return "no stash";
    case Made::What::Stale: return "another index's";
    case Made::What::Bad: return "not a name";
    case Made::What::CardFailed: return "the card failed";
    case Made::What::NoMemory: return "no memory";
    case Made::What::Failed: return "a write failed";
  }
  return "?";
}

const char* addedName(Added::What w) {
  switch (w) {
    case Added::What::Ok: return "ok";
    case Added::What::Already: return "already in it";
    case Added::What::Full: return "full";
    case Added::What::Nothing: return "nothing to add";
    case Added::What::NoStore: return "no store";
    case Added::What::Refused: return "refused";
    case Added::What::NoStash: return "no tracks stashed";
    case Added::What::Stale: return "another index's";
    case Added::What::Missing: return "missing";
    case Added::What::Bad: return "not a playlist's";
    case Added::What::NotWhole: return "not whole";
    case Added::What::CardFailed: return "the card failed";
    case Added::What::NoMemory: return "no memory";
    case Added::What::Failed: return "a write failed";
  }
  return "?";
}

const char* editedName(Edited::What w) {
  switch (w) {
    case Edited::What::Ok: return "ok";
    case Edited::What::Nothing: return "nothing to do";
    case Edited::What::Same: return "the same name";
    case Edited::What::Taken: return "in use";
    case Edited::What::NoStore: return "no store";
    case Edited::What::Refused: return "refused";
    case Edited::What::NoDoc: return "not the page's playlist";
    case Edited::What::Stale: return "another index's";
    case Edited::What::Changed: return "changed since it was read";
    case Edited::What::Missing: return "missing";
    case Edited::What::Bad: return "not a playlist's";
    case Edited::What::NotWhole: return "not whole";
    case Edited::What::CardFailed: return "the card failed";
    case Edited::What::NoMemory: return "no memory";
    case Edited::What::Failed: return "a write failed";
    default: return "?";
  }
}

const char* undoKindName(UndoKind k) {
  switch (k) {
    case UndoKind::None: return "nothing";
    case UndoKind::Add: return "an add";
    case UndoKind::Made: return "a new playlist";
    case UndoKind::Rename: return "a rename";
    case UndoKind::Remove: return "a remove";
    case UndoKind::Delete: return "a delete";
    default: return "?";
  }
}

const char* undidName(Undid u) {
  switch (u) {
    case Undid::Ok: return "ok";
    case Undid::Nothing: return "nothing to undo";
    case Undid::Changed: return "changed since";
    case Undid::Missing: return "missing";
    case Undid::NoStore: return "no store";
    case Undid::Refused: return "refused";
    case Undid::CardFailed: return "the card failed";
    case Undid::NoMemory: return "no memory";
    case Undid::Failed: return "a write failed";
  }
  return "?";
}

bool parseHeader(const char* line, Header* h) {
  if (!line || !h || std::strncmp(line, kMagic, kMagicLen) != 0) return false;
  const char* s = line + kMagicLen;
  // Version 1; nothing else.
  if (s[0] != '1' || s[1] != ' ') return false;
  s += 2;
  Header r;
  if (!parseField(s, &r.tracks) || !parseField(s, &r.seconds) || !parseField(s, &r.untimed) ||
      !parseField(s, &r.seq)) {
    return false;
  }
  if (r.tracks > kMaxTracks || r.untimed > r.tracks) return false;
  // The name to the line's end: its control characters read as spaces (docs/METADATA.md
  // 2.6's rule for text), cut at a character boundary; spaces alone are no name.
  const size_t n = cardcontract::utf8CutLength(s, std::strlen(s), kNameBytes - 1);
  bool any = false;
  for (size_t i = 0; i < n; ++i) {
    const char c = control(s[i]) ? ' ' : s[i];
    r.name[i] = c;
    any = any || c != ' ';
  }
  r.name[n] = 0;
  if (!any) return false;
  *h = r;
  return true;
}

bool writeHeader(const Header& h, ByteSink& out) {
  // (What parseHeader() refuses isn't written either: a file nobody could read.)
  if (!playlistname::valid(h.name) || h.tracks > kMaxTracks || h.untimed > h.tracks) return false;
  char line[kMagicLen + 2 + 4 * 11 + kNameBytes + 8];
  const int n = std::snprintf(line, sizeof(line), "%s1 %lu %lu %lu %lu %s\n", kMagic,
                              static_cast<unsigned long>(h.tracks), static_cast<unsigned long>(h.seconds),
                              static_cast<unsigned long>(h.untimed), static_cast<unsigned long>(h.seq), h.name);
  return n > 0 && static_cast<size_t>(n) < sizeof(line) && out.write(line, static_cast<size_t>(n));
}

Read readDoc(ByteSource& in, const TrackCatalog& catalog, SecondsFn seconds, void* ctx, Work& w,
             MemorySink::AllocFn alloc, MemorySink::FreeFn release, Doc** out) {
  Read r;
  *out = nullptr;
  if (!alloc) alloc = heapAlloc;
  if (!release) release = heapFree;
  textlines::LineReader lines(in, w.chunk, sizeof(w.chunk), w.line, sizeof(w.line));
  char* line = nullptr;
  bool overflow = false;
  Header h;
  // (A header line past the line buffer reads as its first 257 bytes, its `overflow` no
  // refusal: the magic, the version and four numbers without leading zeros take 63 at most,
  // so a computer's long name is cut to 63 as any other; check() and the listing alike.)
  if (!lines.next(&line, &overflow) || !parseHeader(line, &h)) {
    r.got = in.failed() ? Opened::CardFailed : Opened::Bad;
    return r;
  }
  r.said = h.tracks;
  // One block: the Doc, then room for exactly the header's count of lines (its ids, each
  // line's place, each row's line: docBytes()).
  void* block = alloc(docBytes(h.tracks));
  if (!block) {
    r.got = Opened::NoMemory;
    return r;
  }
  Doc* doc = placeDoc(block, h.tracks);
  doc->at[0] = static_cast<uint32_t>(lines.consumed());  // the header line, its "\r\n" in
  uint32_t knownS = 0, untimed = 0;
  while (lines.next(&line, &overflow)) {
    // A line past the count ends the read, before anything of it is stored: the block
    // holds h.tracks lines and no more (a header that undercounts its lines, or lines a
    // computer appended with the header untouched, must never write past it).
    if (r.lines == h.tracks) {
      ++r.lines;
      release(block);
      r.got = Opened::NotWhole;
      return r;
    }
    ++r.lines;
    // Where the next line starts (r.lines <= h.tracks: inside the block's h.tracks + 1).
    doc->at[r.lines] = static_cast<uint32_t>(lines.consumed());
    const uint32_t id = overflow || !line[0] ? TrackCatalog::kNone : catalog.find(line);
    // Not a library track (no such path; a built-in's "tone:", kBuiltin + i): hidden, and
    // kept in the file. So every id shown is < the index's trackCount().
    if (id == TrackCatalog::kNone || TrackCatalog::isBuiltin(id)) {
      ++r.hidden;
      continue;
    }
    doc->line[r.shown] = static_cast<uint16_t>(r.lines - 1);
    doc->ids[r.shown++] = id;  // r.shown < r.lines <= h.tracks: inside the block
    const uint32_t s = seconds ? seconds(ctx, id) : 0;
    if (s) {
      knownS += s;
    } else {
      ++untimed;
    }
  }
  // Cut short, or a read the card failed (what came before it may read as whole): nothing used.
  if (r.lines != h.tracks || in.failed()) {
    release(block);
    r.got = in.failed() ? Opened::CardFailed : Opened::NotWhole;
    return r;
  }
  doc->seq = h.seq;
  doc->lines = r.lines;
  doc->shown = r.shown;
  doc->hidden = r.hidden;
  doc->knownS = knownS;
  doc->untimed = untimed;
  doc->fileBytes = doc->at[r.lines];
  std::memcpy(doc->name, h.name, sizeof(doc->name));
  *out = doc;
  r.got = Opened::Ok;
  return r;
}

Check check(ByteSource& in, Work& w) {
  LastByte src(in);
  textlines::LineReader lines(src, w.chunk, sizeof(w.chunk), w.line, sizeof(w.line));
  char* line = nullptr;
  bool overflow = false;
  Header h;
  if (!lines.next(&line, &overflow) || !parseHeader(line, &h)) {  // (a long one: readDoc()'s cut)
    return src.failed() ? Check::Failed : Check::Torn;
  }
  uint32_t n = 0;
  while (lines.next(&line, &overflow)) {
    if (++n > h.tracks) return Check::Torn;  // more lines than it says
  }
  if (src.failed()) return Check::Failed;
  return n == h.tracks && src.last() == '\n' ? Check::Whole : Check::Torn;
}

size_t subText(const textfit::Font* small, int room, uint32_t tracks, uint32_t knownS, uint32_t untimed, char* buf,
               size_t size) {
  if (!buf || size == 0) return 0;
  const size_t n = uistr::trnf(buf, size, uistr::S::library_tracks_n, tracks, uistr::grouped(tracks));
  queueview::Time t;
  t.knownS = knownS;
  t.unknown = untimed;
  queueview::appendTime(t, buf, size, static_cast<int>(n));
  // The time dropped where the whole line doesn't fit (the count is never cut), and where the
  // buffer may have cut it (snprintf's cut can split a character).
  if (n < size && ((small && textfit::drawnWidth(*small, buf) > room) || std::strlen(buf) + 1 >= size)) buf[n] = 0;
  return std::strlen(buf);
}

}  // namespace playlist
