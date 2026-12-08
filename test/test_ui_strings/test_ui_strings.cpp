// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// Host tests for the UI's strings (lib/core/UiStrings, docs/I18N.md phase
// 3): the tables read back as the catalogue has them (catalogue.h, made by
// tools/gen_ui_strings.py from i18n/en.json), CLDR 46's plural rules for
// the ten languages against CLDR's own samples, the {0} formatter, the
// numbers as each language writes them, and every text of every language
// with a catalogue checked three ways, with the firmware's own fonts and
// CJK store: every character drawn as itself (every form, line and
// fragment), every text within the buffers it goes through on the device,
// and every message in its room through TextFit. English and each
// translation must pass (a room's "overflow" marks excepted); the
// pseudo-locale en-XA (a third longer) is a report, never a failure. Every
// two-line toast's rows (TextInk, uitext::toastLines()) apart and inside
// its card, the pseudo-locale's too; a mood filter tag's two lines
// (FilterGrid) apart in its chip. The languages' names in themselves in
// their rows. With UI_STRINGS_REPORT set to a path, the overflows of every
// language but English, the characters missing and the texts cut go there
// as JSON.
// Run: pio test -e native -f test_ui_strings
#include <unity.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "CjkGlyphs16.h"
#include "DialogLayout.h"
#include "FilterGrid.h"
#include "GlyphStore.h"
#include "SearchLayout.h"
#include "SheetLayout.h"
#include "TextFit.h"
#include "TextFold.h"
#include "TextInk.h"
#include "UiStrings.h"
#include "UiText.h"
#include "ViewTiles.h"
#include "catalogue.h"

// The fonts' data, as the firmware has it (src/ui/VlwFonts.cpp: arrays only).
#include "../../src/ui/VlwFonts.cpp"

using uistr::Arg;
using uistr::Lang;
using uistr::Plural;
using uistr::S;

void setUp() { uistr::setLang(Lang::En); }
void tearDown() { uistr::setLang(Lang::En); }

namespace {

// ---- the fonts, as ui/Fonts measures (test_ui_library has the same) ----

const glyphstore::Store& cjk() {
  static const glyphstore::Store store = [] {
    glyphstore::Store s;
    s.open(kCjkGlyphs16, kCjkGlyphs16Size);
    return s;
  }();
  return store;
}

struct Vlw {
  std::vector<std::pair<uint32_t, int>> advance;  // code point, xAdvance
  int space = 0;                                   // what a missing glyph measures
  bool boldCjk = false;
  explicit Vlw(const uint8_t* d) : boldCjk(d == kVlwSansBold16 || d == kVlwSansBold22) {
    auto be32 = [&](size_t at) {
      return static_cast<uint32_t>(d[at]) << 24 | static_cast<uint32_t>(d[at + 1]) << 16 |
             static_cast<uint32_t>(d[at + 2]) << 8 | d[at + 3];
    };
    const uint32_t n = be32(0);
    const int lineH = static_cast<int>(be32(16)) + static_cast<int>(be32(20));
    space = std::max(static_cast<int>(be32(8)), lineH) * 2 / 7;
    for (uint32_t i = 0; i < n; ++i) {
      const size_t g = 24 + static_cast<size_t>(i) * 28;
      advance.push_back({be32(g), static_cast<int>(be32(g + 12))});
    }
  }
  int find(uint32_t cp) const {
    for (const auto& a : advance) {
      if (a.first == cp) return a.second;
    }
    return -1;
  }
  bool has(uint32_t cp) const { return find(cp) >= 0 || cjk().contains(cp); }
  bool hasAll(const char* s) const {
    for (const char* p = s; *p;) {
      if (!has(textfold::decode(p))) return false;
    }
    return true;
  }
  int width(const char* s) const {
    int w = 0;
    for (const char* p = s; *p;) {
      const uint32_t cp = textfold::decode(p);
      int a = find(cp);
      if (a < 0) {
        a = cjk().advance(cp);
        if (boldCjk) a = glyphstore::boldAdvance(a);
      }
      w += a >= 0 ? a : space;
    }
    return w;
  }
};

const Vlw& font(catalogue::Font f) {
  static const Vlw body(kVlwSans16), small(kVlwSans13), bold(kVlwSansBold16), title(kVlwSansBold22);
  switch (f) {
    case catalogue::Font::Small: return small;
    case catalogue::Font::Bold: return bold;
    case catalogue::Font::Title: return title;
    default: return body;
  }
}

int vlwWidth(void* ctx, const char* s) { return static_cast<const Vlw*>(ctx)->width(s); }
bool vlwHas(void* ctx, uint32_t cp) { return static_cast<const Vlw*>(ctx)->has(cp); }

textfit::Font viewOf(const Vlw& v) {
  textfit::Font f;
  f.ctx = const_cast<Vlw*>(&v);
  f.width = vlwWidth;
  f.has = vlwHas;
  return f;
}

// ---- the catalogue's entries ----

const catalogue::Entry* entryOf(S id) {
  for (const auto& e : catalogue::kEntries) {
    if (e.id == id) return &e;
  }
  return nullptr;
}

// How a placeholder's other fills ("or") are chosen: the widest in the
// room's font (the width test), or the longest in bytes (the buffers').
struct Pick {
  const Vlw* font = nullptr;  // nullptr: by bytes
  int measure(const std::string& s) const {
    return font ? textfit::drawnWidth(viewOf(*font), s.c_str()) : static_cast<int>(s.size());
  }
};

// A placeholder's worst fill in the UI's language: a count as the code
// writes it (grouped or its digits), a decimal, a name, or another
// message (a plural one at its own worst count); of it and the messages
// its "or" names, the one `pick` says.
std::string fill(const catalogue::Placeholder& p, const Pick& pick, int depth = 0);

// `e`'s text for the count `n` (its forms by the UI's language's rules),
// filled at worst; the count placeholder with `n`. `name`: what fills its
// text placeholders instead (a title, a pair of headphones' name).
std::string render(const catalogue::Entry& e, uint32_t n, const Pick& pick, int depth = 0,
                   const char* name = nullptr) {
  const char* pattern = e.plural ? uistr::trn(e.id, n) : uistr::tr(e.id);
  std::vector<std::string> fills(4);
  for (int k = 0; k < 4; ++k) {
    if (e.ph[k].type == catalogue::Fill::None) continue;
    if (k == e.count) {
      fills[k] = e.ph[k].type == catalogue::Fill::Grouped ? uistr::grouped(n).str() : Arg(n).str();
    } else if (name && e.ph[k].type == catalogue::Fill::Text) {
      fills[k] = name;
    } else {
      fills[k] = fill(e.ph[k], pick, depth);
    }
  }
  char out[512];
  uistr::format(out, sizeof(out), pattern, fills[0].c_str(), fills[1].c_str(), fills[2].c_str(), fills[3].c_str());
  return out;
}

uint32_t worstCount(const catalogue::Entry& e) {
  if (e.count < 0) return 2;
  return static_cast<uint32_t>(e.ph[e.count].value);
}

std::string message(uistr::S id, const Pick& pick, int depth) {
  const catalogue::Entry* m = entryOf(id);
  if (!m || depth > 2) return "";
  return render(*m, worstCount(*m), pick, depth + 1);
}

std::string fill(const catalogue::Placeholder& p, const Pick& pick, int depth) {
  using catalogue::Fill;
  std::string best;
  switch (p.type) {
    case Fill::Grouped: return uistr::grouped(static_cast<uint64_t>(p.value)).str();
    case Fill::Digits: return Arg(static_cast<long long>(p.value)).str();
    case Fill::Decimal: return uistr::decimal(p.value, p.places).str();
    case Fill::Text: best = p.text; break;
    case Fill::Message: best = message(p.message, pick, depth); break;
    case Fill::None: return "";
  }
  for (int k = 0; k < p.alts; ++k) {
    const std::string other = message(p.alt[k], pick, depth);
    if (pick.measure(other) > pick.measure(best)) best = other;
  }
  return best;
}

// The counts a plural message is tried with, in the UI's language: its
// forms' typical ones up to its worst, and each of the language's
// categories at its largest count up to the worst (99,994 is Russian's
// "few" and 99,991 its "one", wider than "1 002" and "1 001"). CLDR's
// integer rules here repeat every 100 counts past 1 (a million's "many"
// is past any worst), so the 200 below the worst find every category but
// the ones of 0 and 1 alone, which the typical counts have.
std::vector<uint32_t> countsFor(const catalogue::Entry& e) {
  if (!e.plural) return {0};
  const uint32_t worst = worstCount(e);
  std::vector<uint32_t> out;
  for (uint32_t n : {0u, 1u, 2u, 3u, 5u, 11u, 21u, 22u, 25u, 101u, 1000u, 1001u, 1002u, 1005u}) {
    if (n <= worst) out.push_back(n);
  }
  const char* tag = uistr::tag(uistr::lang());
  unsigned found = 0;
  for (uint32_t n = worst;; --n) {
    const unsigned bit = 1u << static_cast<unsigned>(uistr::pluralOf(tag, n));
    if (!(found & bit) && std::find(out.begin(), out.end(), n) == out.end()) out.push_back(n);
    found |= bit;
    if (n == 0 || worst - n >= 200) break;
  }
  return out;
}

// ---- does it fit (as TextFit draws it) ----

// Every character of `s` has a glyph as drawn: composed (NFD as NFC), none
// folded to a look-alike or '?' (TextFit::prepare()'s "folded").
bool drawable(const textfit::Font& f, const char* s) {
  char out[1024];
  return !textfit::prepare(f, s, std::strlen(s), out, sizeof(out)).folded;
}

// A line's width as drawn (TextFit: composed, a character the fonts lack
// as what stands in for it, in pieces). Whether every glyph is there is
// test_every_text_has_its_glyphs's.
int drawnWidth(const Vlw& v, const char* s) { return textfit::drawnWidth(viewOf(v), s); }

// The lines textfit::wrap() makes of `text` in the wrap room `e` (its
// font, px and lines, as the device wraps it), into lines of `lineSize`
// bytes, a NUL in each: the device's are `e.lineBytes`, and wrap() keeps
// only a longer line's first bytes there (the rest of it is lost, the next
// line starts after it). By default lines no text fills.
std::vector<std::string> wrapLines(const catalogue::Entry& e, const std::string& text, size_t lineSize = 512) {
  std::vector<char> out(static_cast<size_t>(e.lines) * lineSize);
  const int n = textfit::wrap(viewOf(font(e.font)), text.c_str(), text.size(), e.px, e.lines, out.data(), lineSize);
  std::vector<std::string> lines;
  for (int i = 0; i < n; ++i) lines.emplace_back(out.data() + static_cast<size_t>(i) * lineSize);
  return lines;
}

// The first of those lines its buffer on the device (`e.lineBytes`) can't
// hold whole; empty: none.
std::string wrapCut(const catalogue::Entry& e, const std::string& text) {
  for (const std::string& line : wrapLines(e, text)) {
    if (static_cast<int>(line.size()) + 1 > e.lineBytes) return line;
  }
  return {};
}

struct Fit {
  bool ok = true;
  int width = 0;     // the widest line, in the font it would be drawn in
  std::string why;   // what doesn't fit
};

// One line in the room's font, else its other font.
bool lineFits(const catalogue::Entry& e, const char* line, int px, int* width) {
  *width = drawnWidth(font(e.font), line);
  if (*width <= px) return true;
  if (e.elseFont != catalogue::Font::None) {
    const int g = drawnWidth(font(e.elseFont), line);
    if (g <= px) {
      *width = g;
      return true;
    }
  }
  return false;
}

// `e` with another font and room (a toast's parts).
catalogue::Entry roomOf(const catalogue::Entry& e, catalogue::Font f, catalogue::Font elseFont, int px) {
  catalogue::Entry r = e;
  r.font = f;
  r.elseFont = elseFont;
  r.px = px;
  r.lines = 1;
  r.layout = catalogue::Layout::Line;
  return r;
}

Fit fits(const catalogue::Entry& e, const std::string& text) {
  Fit r;
  using catalogue::Layout;
  if (e.layout == Layout::Wrap) {
    // textfit::wrap over the room's lines, none cut.
    const Vlw& f = font(e.font);
    std::vector<char> lines(static_cast<size_t>(e.lines + 1) * 160);
    const int n = textfit::wrap(viewOf(f), text.c_str(), text.size(), e.px, e.lines + 1, lines.data(), 160);
    for (int i = 0; i < n; ++i) r.width = std::max(r.width, textfit::drawnWidth(viewOf(f), lines.data() + i * 160));
    if (n > e.lines) {
      r.ok = false;
      r.why = std::to_string(n) + " lines of " + std::to_string(e.lines);
    }
    return r;
  }
  if (e.layout == Layout::Toast) {
    // One Body line; else the what (Small, before ": ") over the rest
    // (Body, else Small), each its two-line room.
    int w = 0;
    if (lineFits(roomOf(e, catalogue::Font::Body, catalogue::Font::None, e.px), text.c_str(), e.px, &w)) {
      r.width = w;
      return r;
    }
    r.width = w;
    const size_t colon = text.find(": ");
    if (colon == std::string::npos) {
      r.ok = false;
      r.why = "one line, and no \": \" to split at";
      return r;
    }
    const std::string what = text.substr(0, colon), rest = text.substr(colon + 2);
    const int ww = drawnWidth(font(catalogue::Font::Small), what.c_str());
    int rw = 0;
    const bool restOk = lineFits(roomOf(e, catalogue::Font::Body, catalogue::Font::Small, e.twoLinePx), rest.c_str(),
                                 e.twoLinePx, &rw);
    r.width = std::max(ww, rw);
    if (ww > e.twoLinePx || !restOk) {
      r.ok = false;
      r.why = "two lines: " + std::to_string(ww) + " and " + std::to_string(rw) + " px";
    }
    return r;
  }
  // Lines placed one by one ('\n' between them).
  const int count = uistr::lineCount(text.c_str());
  if (count > e.lines) {
    r.ok = false;
    r.why = std::to_string(count) + " lines of " + std::to_string(e.lines);
  }
  for (int k = 0; k < count; ++k) {
    char line[256];
    uistr::line(text.c_str(), k, line, sizeof(line));
    int w = 0;
    if (!lineFits(e, line, e.px, &w)) {
      r.ok = false;
      r.why = "line " + std::to_string(k + 1) + ": " + std::to_string(w) + " px";
    }
    r.width = std::max(r.width, w);
  }
  return r;
}

const char* fontName(catalogue::Font f) {
  switch (f) {
    case catalogue::Font::Body: return "Body";
    case catalogue::Font::Small: return "Small";
    case catalogue::Font::Bold: return "Bold";
    case catalogue::Font::Title: return "Title";
    case catalogue::Font::None: break;
  }
  return "";
}

std::string jsonString(const std::string& s) {
  std::string o = "\"";
  for (unsigned char c : s) {
    if (c == '"' || c == '\\') {
      o += '\\';
      o += static_cast<char>(c);
    } else if (c == '\n') {
      o += "\\n";
    } else if (c < 0x20) {
      char b[8];
      snprintf(b, sizeof(b), "\\u%04x", c);
      o += b;
    } else {
      o += static_cast<char>(c);
    }
  }
  return o + "\"";
}

struct Overflow {
  std::string id, lang, text, why;
  const catalogue::Entry* e;
  int width;
  uint32_t n;
};

// A message the UI's language's catalogue says overflows (until a layout
// fix): English's "overflow" marks count for every language (the room is
// too small already), a translation's own only for it.
bool markedIn(const char* tag, const catalogue::Entry& e) {
  if (e.knownOverflow) return true;
  for (const auto& m : catalogue::kLangOverflows) {
    if (m.tag[0] && std::strcmp(m.tag, tag) == 0 && m.id == e.id) return true;
  }
  return false;
}

bool hasCatalogueFile(const char* tag) {
  for (const char* t : catalogue::kCatalogues) {
    if (std::strcmp(t, tag) == 0) return true;
  }
  return false;
}

// A character of a language's text that the fonts and the CJK store lack
// (0: a fold with no one character to name, a voicing mark's).
struct Missing {
  std::string lang, id, text;
  uint32_t cp;
};
// A text, filled at worst, longer than a buffer it goes through.
struct Cut {
  std::string lang, id, text;
  int bytes;  // its bytes, the NUL with them
  int room;   // the buffer's ("bytes"; "line_bytes" for a line)
  bool line;
};
// What test_every_text_has_its_glyphs and test_every_text_fits_its_buffers
// found, for the report the width test writes (it runs last).
std::vector<Missing> gMissing;
std::vector<Cut> gCuts;

// UI_STRINGS_REPORT (a path): the overflows as JSON, for the layout fixes;
// with the characters the fonts lack and the texts a buffer cuts.
void writeReport(const std::vector<Overflow>& over, int rooms) {
  const char* path = std::getenv("UI_STRINGS_REPORT");
  if (!path || !path[0]) return;
  FILE* f = std::fopen(path, "wb");
  TEST_ASSERT_NOT_NULL_MESSAGE(f, path);
  std::fprintf(f,
               "{\n  \"what\": \"Messages that overflow their room, characters the fonts and the CJK store lack, "
               "texts a buffer cuts (test_ui_strings), by language\",\n");
  std::fprintf(f, "  \"rooms\": %d,\n  \"overflows\": [\n", rooms);
  for (size_t i = 0; i < over.size(); ++i) {
    const Overflow& o = over[i];
    std::fprintf(f,
                 "    {\"id\": %s, \"lang\": %s, \"font\": \"%s\", \"px\": %d, \"lines\": %d, \"width\": %d, "
                 "\"count\": %lu, \"why\": %s, \"text\": %s}%s\n",
                 jsonString(o.id).c_str(), jsonString(o.lang).c_str(), fontName(o.e->font), o.e->px, o.e->lines,
                 o.width, static_cast<unsigned long>(o.n), jsonString(o.why).c_str(), jsonString(o.text).c_str(),
                 i + 1 < over.size() ? "," : "");
  }
  std::fprintf(f, "  ],\n  \"glyphs\": [\n");
  for (size_t i = 0; i < gMissing.size(); ++i) {
    const Missing& m = gMissing[i];
    std::fprintf(f, "    {\"lang\": %s, \"code_point\": \"U+%04lX\", \"id\": %s, \"text\": %s}%s\n",
                 jsonString(m.lang).c_str(), static_cast<unsigned long>(m.cp), jsonString(m.id).c_str(),
                 jsonString(m.text).c_str(), i + 1 < gMissing.size() ? "," : "");
  }
  std::fprintf(f, "  ],\n  \"cuts\": [\n");
  for (size_t i = 0; i < gCuts.size(); ++i) {
    const Cut& c = gCuts[i];
    std::fprintf(f, "    {\"lang\": %s, \"id\": %s, \"bytes\": %d, \"%s\": %d, \"text\": %s}%s\n",
                 jsonString(c.lang).c_str(), jsonString(c.id).c_str(), c.bytes, c.line ? "line_bytes" : "buffer",
                 c.room, jsonString(c.text).c_str(), i + 1 < gCuts.size() ? "," : "");
  }
  std::fprintf(f, "  ]\n}\n");
  std::fclose(f);
}

// Every entry with a room, in the UI's language: what doesn't fit (its
// placeholders' other fills at their widest in its font).
std::vector<Overflow> overflows() {
  std::vector<Overflow> out;
  const char* tag = uistr::tag(uistr::lang());
  for (const auto& e : catalogue::kEntries) {
    if (e.font == catalogue::Font::None || e.optional) continue;  // (optional: another message when it doesn't)
    const Pick widest{&font(e.font)};
    for (uint32_t n : countsFor(e)) {
      const std::string text = render(e, n, widest);
      const Fit f = fits(e, text);
      if (!f.ok) {
        out.push_back({e.name, tag, text, f.why, &e, f.width, n});
        break;  // one count is enough to say so
      }
    }
  }
  return out;
}

// The texts a language's table holds for `id`: its forms, one a category
// the language has, in their order (none where its catalogue hasn't the
// message: English's is drawn, and checked as English's).
std::vector<std::string> formsOf(Lang l, S id) {
  const uistr::detail::Table& t = uistr::detail::kTables[static_cast<unsigned>(l)];
  if (!t.blob) return {};
  const uint16_t off = t.off[static_cast<unsigned>(id)];
  if (off == uistr::detail::kMissing) return {};
  int n = 1;
  if (uistr::plural(id)) {
    n = 0;
    for (unsigned set = uistr::pluralSet(t.tag); set; set &= set - 1) ++n;
  }
  std::vector<std::string> out;
  const char* p = t.blob + off;
  for (int k = 0; k < n; ++k, p += std::strlen(p) + 1) out.push_back(p);
  return out;
}

// ---- a toast's two lines (uitext::toastLines(), Toast in ui/Overlays) ----

// The VLW fonts' rows as M5GFX draws them (TextInk), the firmware's data.
const textink::Vlw& inkFont(catalogue::Font f) {
  struct Both {
    textink::Vlw body, small;
    Both() {
      TEST_ASSERT_TRUE(body.open(kVlwSans16, kVlwSans16Size));
      TEST_ASSERT_TRUE(small.open(kVlwSans13, kVlwSans13Size));
    }
  };
  static const Both both;
  return f == catalogue::Font::Small ? both.small : both.body;
}

// A line as Toast draws it: `text` fitted to `px` in `f` (TextFit, as
// ui/Fonts::draw()), and the rows it inks (ui/Fonts::ink()).
struct InkLine {
  std::string drawn;
  uitext::ToastLine rows;
};
InkLine inkLine(catalogue::Font f, const std::string& text, int px) {
  char buf[200];
  textfit::fit(viewOf(font(f)), text.c_str(), text.size(), buf, sizeof(buf), px);
  const textink::Rows r = textink::inkOf(inkFont(f), cjk(), buf);
  InkLine l;
  l.drawn = buf;
  l.rows.top = r.top;
  l.rows.bottom = r.bottom;
  l.rows.lineH = inkFont(f).lineHeight();
  return l;
}

// Toast::placeLines(): "what" (before ": ", Small) over the rest (Body
// when it fits `px`, and in Small), fitted to `px`.
struct TwoLines {
  InkLine what, rest;
  uitext::ToastLines at;
};
TwoLines twoLines(const std::string& text, size_t colon, int px) {
  TwoLines t;
  const std::string rest = text.substr(colon + 2);
  t.what = inkLine(catalogue::Font::Small, text.substr(0, colon), px);
  const bool bodyFits = drawnWidth(font(catalogue::Font::Body), rest.c_str()) <= px;
  const InkLine body = inkLine(catalogue::Font::Body, rest, px);
  const InkLine small = inkLine(catalogue::Font::Small, rest, px);
  t.at = uitext::toastLines(t.what.rows, body.rows, small.rows, bodyFits);
  t.rest = t.at.restSmall ? small : body;
  return t;
}

// What is wrong with two placed lines ("": nothing): each line's ink inside
// the card (inside its border, when it has one), the card inside the
// toast's 36 rows, an empty row at least between the lines; in the 32-row
// card a clear row above and below the ink as well.
std::string touches(const TwoLines& t) {
  const uitext::ToastLines& at = t.at;
  if (!at.fits) return "they don't fit";
  if (at.boxTop < 0 || at.boxTop + at.boxH > uitext::kToastH) return "the card leaves the toast";
  if (!at.border && at.boxH != uitext::kToastTallBoxH) return "only the 36-row card goes without its border";
  const int pad = at.boxTop == uitext::kToastBoxTop && at.boxH == uitext::kToastBoxH ? 1 : 0;
  const int edge = at.border ? 1 : 0;
  const int in0 = at.boxTop + edge + pad, in1 = at.boxTop + at.boxH - 1 - edge - pad;
  const int top1 = at.y1 - t.what.rows.lineH / 2, top2 = at.y2 - t.rest.rows.lineH / 2;
  const int a0 = top1 + t.what.rows.top, a1 = top1 + t.what.rows.bottom;
  const int b0 = top2 + t.rest.rows.top, b1 = top2 + t.rest.rows.bottom;
  char why[160] = "";
  const bool inkA = t.what.rows.bottom >= t.what.rows.top, inkB = t.rest.rows.bottom >= t.rest.rows.top;
  if (inkA && (a0 < in0 || a1 > in1)) {
    snprintf(why, sizeof(why), "the first line's rows %d-%d leave %d-%d", a0, a1, in0, in1);
  } else if (inkB && (b0 < in0 || b1 > in1)) {
    snprintf(why, sizeof(why), "the second line's rows %d-%d leave %d-%d", b0, b1, in0, in1);
  } else if (inkA && inkB && b0 < a1 + 2) {
    snprintf(why, sizeof(why), "the lines' rows %d-%d and %d-%d touch", a0, a1, b0, b1);
  }
  return why;
}

// `cp` as UTF-8 (the BMP).
std::string utf8(uint32_t cp) {
  std::string u;
  if (cp < 0x80) {
    u += static_cast<char>(cp);
  } else if (cp < 0x800) {
    u += static_cast<char>(0xC0 | (cp >> 6));
    u += static_cast<char>(0x80 | (cp & 0x3F));
  } else {
    u += static_cast<char>(0xE0 | (cp >> 12));
    u += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    u += static_cast<char>(0x80 | (cp & 0x3F));
  }
  return u;
}

}  // namespace

// ---- the tables read back as the catalogue says ----

void test_english_is_the_catalogue() {
  for (const auto& e : catalogue::kEntries) {
    TEST_ASSERT_EQUAL_MESSAGE(e.plural, uistr::plural(e.id), e.name);
    if (e.plural) {
      TEST_ASSERT_EQUAL_STRING_MESSAGE(e.one, uistr::trn(e.id, 1), e.name);
      TEST_ASSERT_EQUAL_STRING_MESSAGE(e.other, uistr::trn(e.id, 2), e.name);
      TEST_ASSERT_EQUAL_STRING_MESSAGE(e.other, uistr::trn(e.id, 0), e.name);
      TEST_ASSERT_EQUAL_STRING_MESSAGE(e.other, uistr::tr(e.id), e.name);
    } else {
      TEST_ASSERT_EQUAL_STRING_MESSAGE(e.one, uistr::tr(e.id), e.name);
      TEST_ASSERT_EQUAL_STRING_MESSAGE(e.one, uistr::trn(e.id, 1), e.name);
    }
  }
  // Every id has an entry (and its text).
  for (unsigned i = 0; i < uistr::kStrings; ++i) TEST_ASSERT_NOT_NULL(entryOf(static_cast<S>(i)));
  // Out of range: nothing, not a crash.
  TEST_ASSERT_EQUAL_STRING("", uistr::tr(static_cast<S>(uistr::kStrings)));
}

void test_the_languages() {
  // The ten (the mobile app's and the terminal player's), English first,
  // in their order, each by its name in itself; then the pseudo-locale.
  static const char* const kTags[] = {"en", "de", "es", "fr", "it", "ja", "pl", "pt", "ru", "zh", "en-XA"};
  static const char* const kNames[] = {"English",
                                       "Deutsch",
                                       "Espa\xC3\xB1ol",
                                       "Fran\xC3\xA7"
                                       "ais",
                                       "Italiano",
                                       "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E",
                                       "Polski",
                                       "Portugu\xC3\xAAs",
                                       "\xD0\xA0\xD1\x83\xD1\x81\xD1\x81\xD0\xBA\xD0\xB8\xD0\xB9",
                                       "\xE4\xB8\xAD\xE6\x96\x87"};
  TEST_ASSERT_EQUAL_UINT(11, uistr::kLangs);
  for (unsigned i = 0; i < uistr::kLangs; ++i) {
    const Lang l = static_cast<Lang>(i);
    TEST_ASSERT_EQUAL_STRING(kTags[i], uistr::tag(l));
    if (i < 10) TEST_ASSERT_EQUAL_STRING(kNames[i], uistr::autonym(l));
    Lang back = Lang::En;
    TEST_ASSERT_TRUE(uistr::langOf(kTags[i], &back));
    TEST_ASSERT_TRUE(back == l);
    // A catalogue where i18n/ has its file (English's and the pseudo's
    // always).
    TEST_ASSERT_EQUAL_MESSAGE(i == 10 || hasCatalogueFile(kTags[i]), uistr::hasCatalogue(l), kTags[i]);
  }
  // One with no catalogue yet draws English: every message, its plural
  // forms by English's rule; translated() says none is its own.
  for (unsigned i = 1; i < 10; ++i) {
    const Lang l = static_cast<Lang>(i);
    if (uistr::hasCatalogue(l)) continue;
    uistr::setLang(l);
    for (const auto& e : catalogue::kEntries) {
      TEST_ASSERT_EQUAL_STRING_MESSAGE(e.one, e.plural ? uistr::trn(e.id, 1) : uistr::tr(e.id), e.name);
      TEST_ASSERT_FALSE_MESSAGE(uistr::translated(e.id), e.name);
    }
  }
  uistr::setLang(Lang::En);
  TEST_ASSERT_TRUE(uistr::translated(S::language_machine_note));
  TEST_ASSERT_FALSE(uistr::translated(static_cast<S>(uistr::kStrings)));
  TEST_ASSERT_EQUAL_STRING("en", uistr::tag(Lang::En));
  TEST_ASSERT_EQUAL_STRING("English", uistr::autonym(Lang::En));
  Lang l = Lang::EnXA;
  TEST_ASSERT_TRUE(uistr::langOf("en", &l));
  TEST_ASSERT_TRUE(l == Lang::En);
  TEST_ASSERT_TRUE(uistr::langOf("en-XA", &l));
  TEST_ASSERT_TRUE(l == Lang::EnXA);
  TEST_ASSERT_FALSE(uistr::langOf("xx", &l));
  TEST_ASSERT_FALSE(uistr::langOf(nullptr, &l));
  uistr::setLang(Lang::EnXA);
  TEST_ASSERT_TRUE(uistr::lang() == Lang::EnXA);
  uistr::setLang(static_cast<Lang>(200));  // not a language: English
  TEST_ASSERT_TRUE(uistr::lang() == Lang::En);
}

// ---- the plural rules (CLDR 46: common/supplemental/plurals.xml) ----

void test_plural_sets_are_the_generators() {
  for (const auto& l : catalogue::kLangSets) {
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(l.set, uistr::pluralSet(l.tag), l.tag);
  }
}

namespace {
struct Samples {
  const char* tag;
  Plural cat;
  std::vector<uint64_t> n;
};
// CLDR 46's @integer samples, each range written out (1c6 = 1,000,000).
const std::vector<uint64_t> kOtherEn = {0, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 100, 1000, 10000, 100000,
                                        1000000};
const std::vector<uint64_t> kMillions = {1000000, 2000000, 3000000, 4000000, 5000000, 6000000};
const std::vector<uint64_t> kOtherEs = {0, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 100, 1000, 10000,
                                        100000, 2000, 3000, 4000, 5000, 6000};
const std::vector<uint64_t> kOtherFr = {2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 100, 1000, 10000,
                                        100000, 2000, 3000, 4000, 5000, 6000};
const std::vector<uint64_t> kFew = {2, 3, 4, 22, 23, 24, 32, 33, 34, 42, 43, 44, 52, 53, 54, 62, 102, 1002};
const std::vector<uint64_t> kManySlavic = {0, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 100, 1000, 10000,
                                           100000, 1000000};
const std::vector<uint64_t> kOtherCjk = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 100, 1000, 10000, 100000,
                                         1000000};
}  // namespace

void test_plural_rules_match_cldr() {
  const std::vector<Samples> all = {
      {"en", Plural::One, {1}},
      {"en", Plural::Other, kOtherEn},
      {"de", Plural::One, {1}},
      {"de", Plural::Other, kOtherEn},
      {"es", Plural::One, {1}},
      {"es", Plural::Many, kMillions},
      {"es", Plural::Other, kOtherEs},
      {"fr", Plural::One, {0, 1}},
      {"fr", Plural::Many, kMillions},
      {"fr", Plural::Other, kOtherFr},
      {"it", Plural::One, {1}},
      {"it", Plural::Many, kMillions},
      {"it", Plural::Other, kOtherEs},
      {"ja", Plural::Other, kOtherCjk},
      {"pl", Plural::One, {1}},
      {"pl", Plural::Few, kFew},
      {"pl", Plural::Many, kManySlavic},
      {"pt", Plural::One, {0, 1}},
      {"pt", Plural::Many, kMillions},
      {"pt", Plural::Other, kOtherFr},
      {"ru", Plural::One, {1, 21, 31, 41, 51, 61, 71, 81, 101, 1001}},
      {"ru", Plural::Few, kFew},
      {"ru", Plural::Many, kManySlavic},
      {"zh", Plural::Other, kOtherCjk},
  };
  for (const auto& s : all) {
    for (uint64_t n : s.n) {
      char msg[48];
      snprintf(msg, sizeof(msg), "%s %llu", s.tag, static_cast<unsigned long long>(n));
      TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(s.cat), static_cast<int>(uistr::pluralOf(s.tag, n)), msg);
    }
  }
  // Beyond the samples: the teens and the hundreds.
  TEST_ASSERT_TRUE(uistr::pluralOf("ru", 11) == Plural::Many);
  TEST_ASSERT_TRUE(uistr::pluralOf("ru", 111) == Plural::Many);
  TEST_ASSERT_TRUE(uistr::pluralOf("ru", 112) == Plural::Many);
  TEST_ASSERT_TRUE(uistr::pluralOf("ru", 121) == Plural::One);
  TEST_ASSERT_TRUE(uistr::pluralOf("ru", 122) == Plural::Few);
  TEST_ASSERT_TRUE(uistr::pluralOf("pl", 21) == Plural::Many);  // Polish's one is 1 alone
  TEST_ASSERT_TRUE(uistr::pluralOf("pl", 112) == Plural::Many);
  TEST_ASSERT_TRUE(uistr::pluralOf("pl", 122) == Plural::Few);
  TEST_ASSERT_TRUE(uistr::pluralOf("fr", 1000001) == Plural::Other);
  TEST_ASSERT_TRUE(uistr::pluralOf("xx", 1) == Plural::One);  // an unknown tag: English's
  TEST_ASSERT_TRUE(uistr::pluralOf("en-XA", 2) == Plural::Other);
  // Every count of the device (up to 99,999 tracks) picks a category the
  // language has.
  for (const auto& l : catalogue::kLangSets) {
    for (uint64_t n = 0; n < 100000; n += (n < 2000 ? 1 : 97)) {
      const unsigned c = static_cast<unsigned>(uistr::pluralOf(l.tag, n));
      TEST_ASSERT_TRUE_MESSAGE(l.set & (1u << c), l.tag);
    }
  }
}

// A plural message picks its form by the rule; a form the catalogue left
// out (empty) is the "other" one. English's tables: one and other.
void test_plural_forms() {
  TEST_ASSERT_EQUAL_STRING("Shuffling {0} track", uistr::trn(S::toast_shuffling, 1));
  TEST_ASSERT_EQUAL_STRING("Shuffling {0} tracks", uistr::trn(S::toast_shuffling, 0));
  TEST_ASSERT_EQUAL_STRING("Shuffling {0} tracks", uistr::trn(S::toast_shuffling, 21));
  char b[64];
  uistr::trnf(b, sizeof(b), S::queue_cap_push_added, 1, uistr::grouped(1));
  TEST_ASSERT_EQUAL_STRING("Added", b);
  uistr::trnf(b, sizeof(b), S::queue_cap_push_added, 1234, uistr::grouped(1234));
  TEST_ASSERT_EQUAL_STRING("Added 1,234 tracks", b);
  // A message that isn't plural: trn() is tr().
  TEST_ASSERT_EQUAL_STRING(uistr::tr(S::toast_undone), uistr::trn(S::toast_undone, 5));
}

// ---- filling a message ----

void test_format() {
  char b[64];
  TEST_ASSERT_EQUAL_size_t(13, uistr::format(b, sizeof(b), "{0} of {1}!", 4999, 5000u));
  TEST_ASSERT_EQUAL_STRING("4999 of 5000!", b);
  // Reordered, repeated, past the arguments (kept), other braces (kept).
  uistr::format(b, sizeof(b), "{1}, {0}, {1}", "a", "b");
  TEST_ASSERT_EQUAL_STRING("b, a, b", b);
  uistr::format(b, sizeof(b), "{0} {2} {x} {10} {", "a");
  TEST_ASSERT_EQUAL_STRING("a {2} {x} {10} {", b);
  uistr::format(b, sizeof(b), "100% {0}%", 5);
  TEST_ASSERT_EQUAL_STRING("100% 5%", b);  // '%' is a percent sign
  uistr::format(b, sizeof(b), "");
  TEST_ASSERT_EQUAL_STRING("", b);
  uistr::format(b, sizeof(b), nullptr);
  TEST_ASSERT_EQUAL_STRING("", b);
  uistr::format(b, sizeof(b), "{0}|{1}", static_cast<const char*>(nullptr), -42);
  TEST_ASSERT_EQUAL_STRING("|-42", b);
  // The numbers' types the firmware passes (uint32_t is unsigned long there).
  uistr::format(b, sizeof(b), "{0} {1} {2} {3}", static_cast<uint8_t>(7), static_cast<uint16_t>(65535),
                4294967295ul, 18446744073709551615ull);
  TEST_ASSERT_EQUAL_STRING("7 65535 4294967295 18446744073709551615", b);
  uistr::format(b, sizeof(b), "{0}:{1}", Arg::digits(5, 2), Arg::digits(-3, 3));
  TEST_ASSERT_EQUAL_STRING("05:-003", b);
  // Bounded: cut at a character boundary, never through a UTF-8 sequence.
  char six[6];
  TEST_ASSERT_EQUAL_size_t(5, uistr::format(six, sizeof(six), "abcdefgh"));
  TEST_ASSERT_EQUAL_STRING("abcde", six);
  TEST_ASSERT_EQUAL_size_t(5, uistr::format(six, sizeof(six), "abc{0}", "\xC3\xA9\xC3\xA9"));
  TEST_ASSERT_EQUAL_STRING("abc\xC3\xA9", six);
  TEST_ASSERT_EQUAL_size_t(5, uistr::format(six, sizeof(six), "ab\xE2\x80\xA6x"));  // "ab…" is 5 bytes ...
  TEST_ASSERT_EQUAL_STRING("ab\xE2\x80\xA6", six);
  char five[5];
  TEST_ASSERT_EQUAL_size_t(2, uistr::format(five, sizeof(five), "ab\xE2\x80\xA6x"));  // ... no room for "…"
  TEST_ASSERT_EQUAL_STRING("ab", five);
  char one[1];
  TEST_ASSERT_EQUAL_size_t(0, uistr::format(one, sizeof(one), "abc"));
  TEST_ASSERT_EQUAL_STRING("", one);
  // copy(): a text as it is (a name's braces too), cut as format() cuts
  // (the overlays' and the card's toast's copies: snprintf cut through).
  TEST_ASSERT_EQUAL_size_t(8, uistr::copy(b, sizeof(b), "{0} 100%"));
  TEST_ASSERT_EQUAL_STRING("{0} 100%", b);
  TEST_ASSERT_EQUAL_size_t(5, uistr::copy(six, sizeof(six), "ab\xE2\x80\xA6x"));
  TEST_ASSERT_EQUAL_STRING("ab\xE2\x80\xA6", six);
  TEST_ASSERT_EQUAL_size_t(2, uistr::copy(five, sizeof(five), "ab\xE2\x80\xA6x"));
  TEST_ASSERT_EQUAL_STRING("ab", five);
  TEST_ASSERT_EQUAL_size_t(4, uistr::copy(five, sizeof(five), "\xD0\x92\xD1\x8B\xD0\xBA"));  // "Вык": 2 of 3 letters
  TEST_ASSERT_EQUAL_STRING("\xD0\x92\xD1\x8B", five);
  TEST_ASSERT_EQUAL_size_t(0, uistr::copy(b, sizeof(b), nullptr));
  TEST_ASSERT_EQUAL_STRING("", b);
  TEST_ASSERT_EQUAL_size_t(0, uistr::copy(one, sizeof(one), "abc"));
  TEST_ASSERT_EQUAL_STRING("", one);
  TEST_ASSERT_EQUAL_size_t(0, uistr::copy(nullptr, 4, "abc"));
  // An Arg copied keeps its own text (a number's digits live in it).
  const Arg a = 1234;
  const Arg copy = a;
  TEST_ASSERT_EQUAL_STRING("1234", copy.str());
  TEST_ASSERT_TRUE(copy.str() != a.str());
  // trf() and trnf().
  uistr::trf(b, sizeof(b), S::coach_header_tip, 1, 2);
  TEST_ASSERT_EQUAL_STRING("Tip 1 of 2", b);
  uistr::trnf(b, sizeof(b), S::library_tracks_n, 1, 1);
  TEST_ASSERT_EQUAL_STRING("1 track", b);
}

void test_lines() {
  TEST_ASSERT_EQUAL_INT(1, uistr::lineCount(""));
  TEST_ASSERT_EQUAL_INT(1, uistr::lineCount(nullptr));
  TEST_ASSERT_EQUAL_INT(2, uistr::lineCount(uistr::tr(S::coach_hold_play)));
  char b[32];
  TEST_ASSERT_EQUAL_size_t(10, uistr::line(uistr::tr(S::coach_hold_play), 0, b, sizeof(b)));
  TEST_ASSERT_EQUAL_STRING("speaker or", b);
  uistr::line(uistr::tr(S::coach_hold_play), 1, b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("headphones", b);
  TEST_ASSERT_EQUAL_size_t(0, uistr::line(uistr::tr(S::coach_hold_play), 2, b, sizeof(b)));
  TEST_ASSERT_EQUAL_STRING("", b);
  uistr::line("volume up", 0, b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("volume up", b);
  char four[4];
  uistr::line("abcdef\nx", 0, four, sizeof(four));
  TEST_ASSERT_EQUAL_STRING("abc", four);
}

// ---- numbers as each language writes them (CLDR 46) ----

void test_numbers() {
  struct Case {
    const char* tag;
    uint64_t n;
    const char* want;
  };
  const Case cases[] = {
      {"en", 0, "0"},
      {"en", 999, "999"},
      {"en", 1000, "1,000"},
      {"en", 19410, "19,410"},
      {"en", 4294967295ull, "4,294,967,295"},
      {"de", 1234, "1.234"},
      {"de", 19410, "19.410"},
      {"es", 1234, "1234"},  // minimumGroupingDigits 2
      {"es", 19410, "19.410"},
      {"fr", 1234, "1\xC2\xA0" "234"},  // U+00A0 (CLDR: U+202F, which the fonts lack)
      {"fr", 1234567, "1\xC2\xA0" "234\xC2\xA0" "567"},
      {"it", 1234, "1234"},
      {"it", 12345, "12.345"},
      {"ja", 19410, "19,410"},
      {"pl", 1234, "1234"},
      {"pl", 19410, "19\xC2\xA0" "410"},
      {"pt", 1234, "1.234"},
      {"ru", 1234, "1\xC2\xA0" "234"},
      {"zh", 1234, "1,234"},
      {"xx", 1234, "1,234"},  // an unknown tag: English's
  };
  for (const Case& c : cases) TEST_ASSERT_EQUAL_STRING_MESSAGE(c.want, uistr::grouped(c.n, c.tag).str(), c.tag);
  // The UI's language by default.
  TEST_ASSERT_EQUAL_STRING("19,410", uistr::grouped(19410).str());
  // Decimals: printf's rounding, the language's mark.
  TEST_ASSERT_EQUAL_STRING("31.9", uistr::decimal(31.914, 1).str());
  TEST_ASSERT_EQUAL_STRING("31,9", uistr::decimal(31.914, 1, "de").str());
  TEST_ASSERT_EQUAL_STRING("0.0", uistr::decimal(0.0, 1).str());
  TEST_ASSERT_EQUAL_STRING("2", uistr::decimal(2.4, 0).str());
  TEST_ASSERT_EQUAL_STRING("4.15", uistr::fixed(415, 2).str());
  TEST_ASSERT_EQUAL_STRING("0.05", uistr::fixed(5, 2).str());
  TEST_ASSERT_EQUAL_STRING("37,8", uistr::fixed(378, 1, "ru").str());
  TEST_ASSERT_EQUAL_STRING("2.5", uistr::fixed(25, 1, "ja").str());
  TEST_ASSERT_EQUAL_STRING("-1.5", uistr::fixed(-15, 1).str());
  TEST_ASSERT_EQUAL_STRING("7", uistr::fixed(7, 0).str());
}

// ---- the pseudo-locale ----

void test_pseudo_locale() {
  uistr::setLang(Lang::EnXA);
  TEST_ASSERT_EQUAL_STRING("en-XA", uistr::tag(uistr::lang()));
  for (const auto& e : catalogue::kEntries) {
    const char* t = e.plural ? uistr::trn(e.id, 2) : uistr::tr(e.id);
    // Bracketed, every line, and longer than the English.
    TEST_ASSERT_EQUAL_CHAR_MESSAGE('[', t[0], e.name);
    TEST_ASSERT_TRUE_MESSAGE(std::strlen(t) > std::strlen(e.plural ? e.other : e.one), e.name);
    TEST_ASSERT_EQUAL_INT_MESSAGE(uistr::lineCount(e.plural ? e.other : e.one), uistr::lineCount(t), e.name);
  }
  // The placeholders as they were.
  char b[96];
  uistr::trf(b, sizeof(b), S::coach_header_tip, 1, 2);
  TEST_ASSERT_TRUE(std::strstr(b, " 1 ") != nullptr);
  TEST_ASSERT_TRUE(std::strstr(b, " 2") != nullptr);
}

// ---- every message in its room ----

// The rooms that are UiText's constants say the same number.
void test_rooms_are_the_codes() {
  for (const auto& c : catalogue::kConsts) {
    if (!c.name[0]) continue;
    TEST_ASSERT_EQUAL_INT_MESSAGE(c.code, c.px, c.name);
  }
}

// The hold button's room is its width less its outline and the padding
// inside it (DialogLayout): every language's label, as the Dialog draws it
// (Bold, else Small), keeps kHoldPad px clear of the outline at each end.
void test_the_hold_buttons_room() {
  TEST_ASSERT_EQUAL_INT(uitext::kDialogHoldTextW, dialog::holdTextW(2));
  TEST_ASSERT_EQUAL_INT(dialog::buttonW(2), uitext::kDialogHoldTextW + 2 * (dialog::kHoldOutline + dialog::kHoldPad));
  TEST_ASSERT_EQUAL_INT(dialog::buttonW(2) - 8, uitext::kDialogButtonTextW);
  const catalogue::Entry* e = entryOf(S::format_sure_button);
  TEST_ASSERT_NOT_NULL(e);
  TEST_ASSERT_EQUAL_INT(uitext::kDialogHoldTextW, e->px);
  for (unsigned i = 0; i < uistr::kLangs; ++i) {
    const Lang l = static_cast<Lang>(i);
    if (!uistr::hasCatalogue(l) || l == Lang::EnXA) continue;
    uistr::setLang(l);
    const char* t = uistr::tr(S::format_sure_button);
    const int bold = drawnWidth(font(catalogue::Font::Bold), t);
    const int w = bold <= e->px ? bold : drawnWidth(font(catalogue::Font::Small), t);
    const int clear = (dialog::buttonW(2) - w) / 2 - dialog::kHoldOutline;
    printf("%s: \"%s\" %s %d px, %d px clear of the outline\n", uistr::tag(l), t, bold <= e->px ? "Bold" : "Small",
           w, clear);
    TEST_ASSERT_TRUE_MESSAGE(clear >= dialog::kHoldPad, uistr::tag(l));
  }
  uistr::setLang(Lang::En);
}

// A plural message is tried at each category's widest count up to its
// worst: Russian's and Polish's "few" at 99,994 and 994, not only 1,002
// and 22; Russian's "one" at 99,991.
void test_counts_reach_every_category_at_its_widest() {
  const catalogue::Entry* tracks = entryOf(S::library_tracks_n);  // worst 99,999
  const catalogue::Entry* folders = entryOf(S::library_folders_n);  // worst 999
  TEST_ASSERT_EQUAL_UINT32(99999, worstCount(*tracks));
  TEST_ASSERT_EQUAL_UINT32(999, worstCount(*folders));
  auto has = [](const std::vector<uint32_t>& v, uint32_t n) { return std::find(v.begin(), v.end(), n) != v.end(); };
  uistr::setLang(Lang::Ru);
  std::vector<uint32_t> c = countsFor(*tracks);
  for (uint32_t n : {1u, 2u, 5u, 1001u, 1002u, 99991u, 99994u, 99999u}) TEST_ASSERT_TRUE_MESSAGE(has(c, n), "ru");
  c = countsFor(*folders);
  for (uint32_t n : {991u, 994u, 999u}) TEST_ASSERT_TRUE_MESSAGE(has(c, n), "ru 999");
  uistr::setLang(Lang::Pl);
  c = countsFor(*tracks);
  TEST_ASSERT_TRUE(has(c, 99994));  // few
  TEST_ASSERT_TRUE(has(c, 99999));  // many
  TEST_ASSERT_FALSE(has(c, 99991));  // Polish's one is 1 alone: many, as 99,999
  uistr::setLang(Lang::En);
  c = countsFor(*tracks);
  TEST_ASSERT_TRUE(has(c, 1));
  TEST_ASSERT_TRUE(has(c, 99999));
  for (size_t i = 0; i < c.size(); ++i) {
    for (size_t j = i + 1; j < c.size(); ++j) TEST_ASSERT_TRUE(c[i] != c[j]);  // each once
  }
  TEST_ASSERT_EQUAL_size_t(1, countsFor(*entryOf(S::toast_undone)).size());  // not plural
}

// A placeholder that another message may fill ("or" in en.json) is tried
// with each: the widest in the room's font, the longest in bytes.
void test_other_fills_are_tried() {
  const catalogue::Entry& lib = *entryOf(S::device_info_library_value);  // {0}: SD, or the flash, or none
  TEST_ASSERT_EQUAL_STRING("flash, 99,999 tracks", render(lib, 0, Pick{}).c_str());  // 5 bytes
  // "none" is the wider in DejaVu Sans 16 (40 px; "flash" 38).
  const Vlw& body = font(catalogue::Font::Body);
  TEST_ASSERT_GREATER_THAN_INT(drawnWidth(body, "flash"), drawnWidth(body, "none"));
  TEST_ASSERT_EQUAL_STRING("none, 99,999 tracks", render(lib, 0, Pick{&body}).c_str());
  // A text fill retyped as the messages that make it: the minutes or the
  // seconds; the rate in kHz or Hz; the codec's line or the delay alone.
  TEST_ASSERT_EQUAL_STRING("Sleep timer: 999+ min left", render(*entryOf(S::sleep_title_left), 0, Pick{}).c_str());
  TEST_ASSERT_EQUAL_STRING("37.8 kHz isn't supported", render(*entryOf(S::toast_why_rate), 0, Pick{}).c_str());
  // (As many bytes, the worst stays; "44056 Hz" is the wider in Body.)
  const std::string rate = fill(entryOf(S::toast_why_rate)->ph[0], Pick{&font(catalogue::Font::Body)});
  TEST_ASSERT_EQUAL_STRING("44056 Hz", rate.c_str());
  TEST_ASSERT_EQUAL_STRING("Connected  SBC 44.1 kHz, 150 ms",
                           render(*entryOf(S::bt_status_connected_detail), 0, Pick{}).c_str());
  // The skipped track's why: the longest of every toast.why_*.
  TEST_ASSERT_EQUAL_STRING("Skipped A Fairly Long Track Title: Opus mapping family 255 isn't supported",
                           render(*entryOf(S::toast_skipped), 0, Pick{}).c_str());
  // In the pseudo-locale, its own texts (longer, accented).
  uistr::setLang(Lang::EnXA);
  const std::string p = render(lib, 0, Pick{});
  TEST_ASSERT_TRUE_MESSAGE(p.find(uistr::tr(S::device_info_storage_flash)) != std::string::npos, p.c_str());
  uistr::setLang(Lang::En);
}

// Every text of every language with a catalogue has a glyph for each of
// its characters, as TextFit draws it (composed; folded to a look-alike or
// '?' is a failure): every form of a plural, every line, the fragments
// that have no room of their own, the optional rooms' and the ones marked
// "overflow" too (the width test passes those by). Each character missing
// is named, U+XXXX, with the ids that use it (UI_STRINGS_REPORT's
// "glyphs"): the CJK store takes it (tools/glyph_store.py reads i18n/), or
// the text says it otherwise. The four fonts have the same characters, so
// one font's view (and the store) says it for every role.
void test_every_text_has_its_glyphs() {
  const Vlw& body = font(catalogue::Font::Body);
  for (const auto f : {catalogue::Font::Small, catalogue::Font::Bold, catalogue::Font::Title}) {
    TEST_ASSERT_EQUAL_size_t(body.advance.size(), font(f).advance.size());
    for (size_t i = 0; i < body.advance.size(); ++i) {
      TEST_ASSERT_EQUAL_UINT32(body.advance[i].first, font(f).advance[i].first);
    }
  }
  const textfit::Font view = viewOf(body);
  gMissing.clear();
  int texts = 0;
  for (unsigned i = 0; i < uistr::kLangs; ++i) {
    const Lang l = static_cast<Lang>(i);
    const char* tag = uistr::tag(l);
    if (!uistr::hasCatalogue(l)) continue;
    const size_t before = gMissing.size();
    for (unsigned id = 0; id < uistr::kStrings; ++id) {
      for (const std::string& form : formsOf(l, static_cast<S>(id))) {
        ++texts;
        for (int k = 0; k < uistr::lineCount(form.c_str()); ++k) {
          char line[512];
          uistr::line(form.c_str(), k, line, sizeof(line));
          if (drawable(view, line)) continue;
          const char* name = entryOf(static_cast<S>(id))->name;
          bool named = false;
          textfold::Composer c(line);
          while (const uint32_t cp = c.next()) {
            if (body.has(cp)) continue;
            gMissing.push_back({tag, name, line, cp});
            named = true;
          }
          if (!named) gMissing.push_back({tag, name, line, 0});
        }
      }
    }
    for (size_t k = before; k < gMissing.size(); ++k) {
      printf("%s: U+%04lX isn't in the fonts or the CJK store: %s: \"%s\"\n", tag,
             static_cast<unsigned long>(gMissing[k].cp), gMissing[k].id.c_str(), gMissing[k].text.c_str());
    }
  }
  printf("%d texts, every language's: %d characters missing\n", texts, static_cast<int>(gMissing.size()));
  TEST_ASSERT_EQUAL_INT_MESSAGE(0, static_cast<int>(gMissing.size()), "characters the fonts and the store lack: above");
}

// Every text of every language with a catalogue, filled at worst (its
// placeholders' other fills at their longest, each count a plural form can
// show), fits the smallest buffer it goes through on the device (en.json's
// "bytes", a NUL in it; "line_bytes" for each line where the code copies
// it a line at a time, or in a wrap room each line textfit::wrap() makes
// of it with the firmware's fonts, which loses a longer line's end). A
// text cut there would be cut at a character boundary at best (uistr's
// copies), through one at worst (an snprintf): so a translation that
// doesn't fit fails, whatever its width, and the buffer grows or the text
// gets shorter. The pseudo-locale's are a report.
void test_every_text_fits_its_buffers() {
  gCuts.clear();
  int bad = 0, checked = 0;
  for (unsigned i = 0; i < uistr::kLangs; ++i) {
    const Lang l = static_cast<Lang>(i);
    const char* tag = uistr::tag(l);
    if (!uistr::hasCatalogue(l)) continue;
    uistr::setLang(l);
    const Pick longest{};
    std::vector<S> seen;
    int cuts = 0;
    for (const auto& e : catalogue::kEntries) {
      if ((!e.bytes && !e.lineBytes) || std::find(seen.begin(), seen.end(), e.id) != seen.end()) continue;
      seen.push_back(e.id);  // (an entry a room: the buffers are the message's)
      ++checked;
      for (uint32_t n : countsFor(e)) {
        const std::string text = render(e, n, longest);
        const int bytes = static_cast<int>(text.size()) + 1;
        bool cut = false;
        if (e.bytes && bytes > e.bytes) {
          gCuts.push_back({tag, e.name, text, bytes, e.bytes, false});
          cut = true;
        }
        if (e.layout == catalogue::Layout::Wrap) {
          // Each line the code wraps it into, its other fills the longest
          // and the widest.
          for (const std::string& t : {text, render(e, n, Pick{&font(e.font)})}) {
            const std::string line = cut || !e.lineBytes ? std::string() : wrapCut(e, t);
            if (line.empty()) continue;
            gCuts.push_back({tag, e.name, line, static_cast<int>(line.size()) + 1, e.lineBytes, true});
            cut = true;
          }
        }
        for (int k = 0; e.lineBytes && e.layout != catalogue::Layout::Wrap && !cut &&
                        k < uistr::lineCount(text.c_str());
             ++k) {
          char line[512];
          const int lb = static_cast<int>(uistr::line(text.c_str(), k, line, sizeof(line))) + 1;
          if (lb > e.lineBytes) {
            gCuts.push_back({tag, e.name, line, lb, e.lineBytes, true});
            cut = true;
          }
        }
        if (!cut) continue;
        ++cuts;
        if (l != Lang::EnXA) {
          const Cut& c = gCuts.back();
          printf("%s: CUT: %s: \"%s\": %d bytes, its buffer %d%s\n", tag, c.id.c_str(), c.text.c_str(), c.bytes, c.room,
                 c.line ? " a line" : "");
          ++bad;
        }
        break;  // one count is enough to say so
      }
    }
    printf("%s: %d texts longer than a buffer they go through%s\n", tag, cuts,
           l == Lang::EnXA ? " (the pseudo-locale: a report)" : "");
  }
  uistr::setLang(Lang::En);
  printf("%d texts with a buffer, every language's\n", checked);
  TEST_ASSERT_EQUAL_INT_MESSAGE(0, bad, "texts longer than their buffers: above");
}

// The wrap rooms' lines against their buffers on the device (line_bytes:
// a dialog's body 96 B a line, Dialog::render(); the touch check's verdict
// 96; Now Playing's title 112, TitleLayout): each language's longest line,
// every wrap room has its line_bytes, and the check's edge on the longest
// line of all: in a buffer one byte short of it textfit::wrap() loses that
// line's end (a line before the last silently, the rest of the text going
// on after it; the last with an ellipsis), and the check above calls it a
// cut; in its own buffer nothing is lost.
void test_wrapped_lines_within_their_buffers() {
  struct Longest {
    const catalogue::Entry* e = nullptr;
    std::string text, line;
  } top;
  for (unsigned i = 0; i < uistr::kLangs; ++i) {
    const Lang l = static_cast<Lang>(i);
    if (!uistr::hasCatalogue(l) || l == Lang::EnXA) continue;
    uistr::setLang(l);
    Longest mine;
    for (const auto& e : catalogue::kEntries) {
      if (e.layout != catalogue::Layout::Wrap) continue;
      TEST_ASSERT_TRUE_MESSAGE(e.lineBytes > 0, e.name);
      for (uint32_t n : countsFor(e)) {
        for (const std::string& t : {render(e, n, Pick{}), render(e, n, Pick{&font(e.font)})}) {
          for (const std::string& line : wrapLines(e, t)) {
            if (mine.e && line.size() <= mine.line.size()) continue;
            mine = {&e, t, line};
          }
        }
      }
    }
    TEST_ASSERT_NOT_NULL(mine.e);
    printf("%s: the longest wrapped line %d bytes of its %d (%s): \"%s\"\n", uistr::tag(l),
           static_cast<int>(mine.line.size()) + 1, mine.e->lineBytes, mine.e->name, mine.line.c_str());
    if (!top.e || mine.line.size() > top.line.size()) top = mine;
  }
  uistr::setLang(Lang::En);
  const catalogue::Entry& e = *top.e;
  const size_t need = top.line.size() + 1;
  const std::vector<std::string> whole = wrapLines(e, top.text);
  const std::vector<std::string> own = wrapLines(e, top.text, static_cast<size_t>(e.lineBytes));
  TEST_ASSERT_TRUE(own == whole);
  const std::vector<std::string> shy = wrapLines(e, top.text, need - 1);
  TEST_ASSERT_EQUAL_size_t(whole.size(), shy.size());
  int lost = 0;
  for (size_t k = 0; k < whole.size(); ++k) {
    if (shy[k] == whole[k]) continue;
    ++lost;
    TEST_ASSERT_TRUE(shy[k].size() + 1 < need);
  }
  TEST_ASSERT_TRUE(lost >= 1);  // (the longest, and any as long)
  catalogue::Entry tight = e;
  tight.lineBytes = static_cast<int>(need);
  TEST_ASSERT_TRUE(wrapCut(tight, top.text).empty());
  tight.lineBytes = static_cast<int>(need) - 1;
  TEST_ASSERT_EQUAL_STRING(top.line.c_str(), wrapCut(tight, top.text).c_str());
}

// Every language with a catalogue, every message in every room it has, as
// TextFit draws it with the firmware's fonts and CJK store (composed),
// its placeholders at their worst (the widest of their other fills too).
// A real language (English, and each translation as it lands in i18n/)
// must fit, but where its catalogue says "overflow" (a layout fix to come;
// English's marks count for all), and each of its own marks must still
// overflow (else the mark goes). The pseudo-locale (accented, a third
// longer) is where a longer language won't fit: a report
// (UI_STRINGS_REPORT: JSON), never a failure. A language with no catalogue
// yet draws English: nothing more. Widths only: a character the fonts lack
// is test_every_text_has_its_glyphs's.
void test_every_language_fits_its_rooms() {
  std::vector<Overflow> report;  // every language's but English's
  int bad = 0;
  int rooms = 0;
  for (const auto& e : catalogue::kEntries) rooms += e.font != catalogue::Font::None;
  for (unsigned i = 0; i < uistr::kLangs; ++i) {
    const Lang l = static_cast<Lang>(i);
    const char* tag = uistr::tag(l);
    if (!uistr::hasCatalogue(l)) {
      printf("%s: no catalogue yet (its texts are English's)\n", tag);
      continue;
    }
    uistr::setLang(l);
    const std::vector<Overflow> over = overflows();
    if (l == Lang::EnXA) {
      printf("%s: %d of %d rooms overflow (the pseudo-locale: a report)\n", tag, static_cast<int>(over.size()), rooms);
      report.insert(report.end(), over.begin(), over.end());
      continue;
    }
    int known = 0;
    for (const Overflow& o : over) {
      const bool marked = markedIn(tag, *o.e);
      printf("%s: %s overflow: %s: \"%s\" (%s %d px, %d lines): %s\n", tag, marked ? "known" : "NEW", o.id.c_str(),
             o.text.c_str(), fontName(o.e->font), o.e->px, o.e->lines, o.why.c_str());
      ++(marked ? known : bad);
      if (l != Lang::En) report.push_back(o);
    }
    // Each of its own marks does overflow (English's: in English).
    for (const auto& e : catalogue::kEntries) {
      const bool own = l == Lang::En ? e.knownOverflow : markedIn(tag, e) && !e.knownOverflow;
      if (!own) continue;
      bool any = false;
      for (const Overflow& o : over) any = any || o.id == e.name;
      if (!any) {
        printf("%s: marked, but fits: %s\n", tag, e.name);
        ++bad;
      }
    }
    printf("%s: %d messages overflow as its catalogue says\n", tag, known);
  }
  uistr::setLang(Lang::En);
  writeReport(report, rooms);
  TEST_ASSERT_EQUAL_INT_MESSAGE(0, bad, "overflows a catalogue doesn't say (or says and it fits): above");
}

// The languages' names in themselves (never translated): each in its row
// on the Language page (Body, Bold for the one in use) and as the line
// under Output's "Language" (Small), every glyph in the fonts or the store.
void test_autonyms_fit() {
  struct Room {
    catalogue::Font font;
    int px;
  };
  const Room rooms[] = {{catalogue::Font::Body, uitext::kLangRowW},
                        {catalogue::Font::Bold, uitext::kLangRowW},
                        {catalogue::Font::Small, uitext::kLangLineW}};
  for (unsigned i = 0; i < uistr::kLangs; ++i) {
    const char* a = uistr::autonym(static_cast<Lang>(i));
    for (const Room& r : rooms) {
      TEST_ASSERT_TRUE_MESSAGE(drawable(viewOf(font(r.font)), a), a);
      const int w = drawnWidth(font(r.font), a);
      TEST_ASSERT_TRUE_MESSAGE(w > 0, a);
      TEST_ASSERT_LESS_OR_EQUAL_INT_MESSAGE(r.px, w, a);
    }
  }
}

// TextInk's rows are M5GFX's: a VLW font's line (its maxAscent and
// yAdvance, from its glyphs as VLWfont::loadFont() works them out: DejaVu
// Sans 16 is 15 + 4 rows, 13 is 13 + 4), a glyph `dY` above the baseline
// from maxAscent - dY, the store's 16 px glyphs on Store::baselineIn() (the
// Small row's a pixel lower) by place(); a space inks nothing.
void test_text_ink_rows_are_where_the_fonts_draw() {
  const textink::Vlw& body = inkFont(catalogue::Font::Body);
  const textink::Vlw& small = inkFont(catalogue::Font::Small);
  TEST_ASSERT_EQUAL_INT(15, body.baseline());
  TEST_ASSERT_EQUAL_INT(19, body.lineHeight());
  TEST_ASSERT_EQUAL_INT(13, small.baseline());
  TEST_ASSERT_EQUAL_INT(17, small.lineHeight());
  textink::Rows r;
  TEST_ASSERT_TRUE(body.rowsOf('A', &r));
  TEST_ASSERT_EQUAL_INT(3, r.top);
  TEST_ASSERT_EQUAL_INT(14, r.bottom);
  TEST_ASSERT_TRUE(small.rowsOf('g', &r));
  TEST_ASSERT_EQUAL_INT(6, r.top);
  TEST_ASSERT_EQUAL_INT(15, r.bottom);
  TEST_ASSERT_TRUE(body.rowsOf(0x439, &r));  // й: its breve
  TEST_ASSERT_EQUAL_INT(2, r.top);
  TEST_ASSERT_FALSE(body.rowsOf(0x66F2, &r));  // 曲: the store's
  const std::string han = utf8(0x66F2);
  r = textink::inkOf(small, cjk(), han.c_str());
  TEST_ASSERT_EQUAL_INT(0, r.top);  // (16 rows on the Small row's baseline, 14)
  TEST_ASSERT_EQUAL_INT(15, r.bottom);
  r = textink::inkOf(body, cjk(), han.c_str());
  TEST_ASSERT_EQUAL_INT(1, r.top);
  TEST_ASSERT_EQUAL_INT(16, r.bottom);
  r = textink::inkOf(body, cjk(), ("Ag " + han).c_str());
  TEST_ASSERT_EQUAL_INT(1, r.top);
  TEST_ASSERT_EQUAL_INT(17, r.bottom);
  TEST_ASSERT_TRUE(textink::inkOf(body, cjk(), "  ").empty());
  TEST_ASSERT_TRUE(textink::inkOf(body, cjk(), "").empty());
}

// uitext::toastPlace() for every pair of ink rows two lines can have: what
// fits never touches (an empty row between, inside the border, a row clear
// of it in the 32-row card), it takes the first card that holds them (the
// 32-row one, the 36-row one, that one without its border), and it refuses
// only what can't fit even all 36 rows.
void test_toast_lines_place_every_pair_of_rows() {
  for (const int lineH1 : {17, 19}) {
    for (const int lineH2 : {17, 19}) {
      for (int t1 = 0; t1 < lineH1; ++t1) {
        for (int b1 = t1 - 1; b1 < lineH1; ++b1) {
          for (int t2 = 0; t2 < lineH2; ++t2) {
            for (int b2 = t2 - 1; b2 < lineH2; ++b2) {
              TwoLines t;
              t.what.rows = {t1, b1, lineH1};
              t.rest.rows = {t2, b2, lineH2};
              t.at = uitext::toastPlace(t.what.rows, t.rest.rows);
              const int h = (b1 - t1 + 1) + (b2 - t2 + 1);
              if (!t.at.fits) {
                TEST_ASSERT_TRUE(h + 1 > uitext::kToastH);
                continue;
              }
              const std::string why = touches(t);
              TEST_ASSERT_TRUE_MESSAGE(why.empty(), why.c_str());
              // The 32-row card whenever the ink leaves it a row all round;
              // the border whenever the ink fits inside it.
              TEST_ASSERT_EQUAL(h + 3 <= uitext::kToastBoxH - 2, t.at.boxTop == uitext::kToastBoxTop);
              TEST_ASSERT_EQUAL(h + 1 <= uitext::kToastTallBoxH - 2, t.at.border);
            }
          }
        }
      }
    }
  }
  // Without the VLW fonts (no PSRAM for their tables) Fonts::ink() gives
  // the fallback font's whole line, 16 rows: still two lines, the rest in
  // Body, in the card's 36 rows with its border.
  const uitext::ToastLine whole{0, 15, 16};
  const uitext::ToastLines at = uitext::toastLines(whole, whole, whole, true);
  TEST_ASSERT_TRUE(at.fits);
  TEST_ASSERT_FALSE(at.restSmall);
  TEST_ASSERT_EQUAL(uitext::kToastTallBoxTop, at.boxTop);
  TEST_ASSERT_TRUE(at.border);
}

// Every toast of every language with a catalogue (English and the nine)
// that Toast puts on two lines (a ": " to split at, too wide for one Body
// line in its room), placed as Toast does with the firmware's fonts and
// CJK store (each line's ink rows, as drawn, fitted to its room): never
// touching, never over the card's edge (the device check of 2026-10-14: ja
// and zh's first line ran into the second and over the top edge; ru's "й"
// breve touched the line above). Its placeholders at their widest, and its
// names also in Japanese, Chinese, Korean and accented Latin and Cyrillic
// with descenders, and as the store's tallest glyphs: every one fits two
// lines (never Toast's one-line fallback). The pseudo-locale too.
void test_two_line_toasts_never_touch() {
  // The store's tallest: its glyphs reaching highest and lowest.
  std::string tallest;
  {
    int up = 0, down = 0;
    for (uint32_t cp = 0x80; cp < 0x10000; ++cp) {
      const glyphstore::Glyph g = cjk().find(cp);
      if (!g) continue;
      const glyphstore::Metrics m = cjk().metrics(g);
      if (!m.w || (m.y <= up && m.h - m.y <= down)) continue;
      tallest += utf8(cp);
      up = std::max(up, static_cast<int>(m.y));
      down = std::max(down, m.h - m.y);
    }
  }
  // (UTF-8 in the source: the host's gcc keeps it so.)
  const std::string names[] = {
      "",  // the catalogue's worst
      "群青日和 (ライブ)",
      "我的歌声里",
      "밤편지 삵흙",  // (17-row Hangul)
      "Édith Ångström Йожик (gjpqy)",
      tallest,
  };
  int bad = 0;
  for (unsigned i = 0; i < uistr::kLangs; ++i) {
    const Lang l = static_cast<Lang>(i);
    const char* tag = uistr::tag(l);
    if (!uistr::hasCatalogue(l)) continue;
    uistr::setLang(l);
    int two = 0, tall = 0, bare = 0, small = 0, one = 0;
    for (const auto& e : catalogue::kEntries) {
      if (e.layout != catalogue::Layout::Toast) continue;
      const Pick widest{&font(catalogue::Font::Body)};
      for (const std::string& name : names) {
        for (uint32_t n : countsFor(e)) {
          const std::string text = render(e, n, widest, 0, name.empty() ? nullptr : name.c_str());
          const size_t colon = text.find(": ");
          if (colon == std::string::npos || drawnWidth(font(catalogue::Font::Body), text.c_str()) <= e.px) continue;
          const TwoLines t = twoLines(text, colon, e.twoLinePx);
          ++two;
          if (!t.at.fits) {
            ++one;
            printf("%s: %s: \"%s\" / \"%s\": two lines don't fit (rows %d-%d of %d and %d-%d of %d)\n", tag, e.name,
                   t.what.drawn.c_str(), t.rest.drawn.c_str(), t.what.rows.top, t.what.rows.bottom,
                   t.what.rows.lineH, t.rest.rows.top, t.rest.rows.bottom, t.rest.rows.lineH);
            ++bad;
            continue;
          }
          tall += t.at.boxTop == uitext::kToastTallBoxTop;
          bare += !t.at.border;
          small += t.at.restSmall;
          const std::string why = touches(t);
          if (why.empty()) continue;
          printf("%s: %s: \"%s\" / \"%s\": %s\n", tag, e.name, t.what.drawn.c_str(), t.rest.drawn.c_str(),
                 why.c_str());
          ++bad;
        }
      }
    }
    printf("%s: %d two-line toasts placed (the names too): %d in the 36-row card (%d of them without its border), %d "
           "with the rest in Small, %d on one line\n",
           tag, two, tall, bare, small, one);
  }
  uistr::setLang(Lang::En);
  TEST_ASSERT_EQUAL_INT_MESSAGE(0, bad, "two-line toasts that touch or don't fit: above");
}

// The mood filters' editor (FilterGrid, docs/MOOD-FILTERS.md 7.3): a tag
// on two lines in its chip (Russian's "Для" over "вечеринки"), each drawn
// glyphs only, centred on y+10 and y+26: the rows they ink inside the
// chip's 36 and an empty row at least between them, in every language
// that wraps one. The pseudo-locale's (accented capitals over a bracket)
// is a report: its rows aren't any language's.
void test_wrapped_filter_tags_never_touch() {
  const textink::Vlw& ink = inkFont(catalogue::Font::Small);
  int wrapped = 0, bad = 0;
  for (unsigned i = 0; i < uistr::kLangs; ++i) {
    const Lang l = static_cast<Lang>(i);
    if (!uistr::hasCatalogue(l)) continue;
    uistr::setLang(l);
    const filtergrid::Layout g = filtergrid::layout(filtergrid::words(), viewOf(font(catalogue::Font::Body)),
                                                    viewOf(font(catalogue::Font::Small)));
    const filtergrid::Words w = filtergrid::words();
    for (filtergrid::Cell c : {filtergrid::Cell::Acoustic, filtergrid::Cell::Party, filtergrid::Cell::Danceable}) {
      const int at = g.wrap[filtergrid::index(c)];
      if (!at) continue;
      ++wrapped;
      const std::string word = w.cell[filtergrid::index(c)];
      const std::string lines[2] = {word.substr(0, at - 1), word.substr(at)};
      textink::Rows rows[2];
      int top[2];
      for (int k = 0; k < 2; ++k) {
        char buf[200];
        textfit::fit(viewOf(font(catalogue::Font::Small)), lines[k].c_str(), lines[k].size(), buf, sizeof(buf),
                     g.w[filtergrid::index(c)]);
        rows[k] = textink::inkOf(ink, cjk(), buf);
        top[k] = filtergrid::kWrapLineY[k] - ink.lineHeight() / 2;
      }
      const int a0 = top[0] + rows[0].top, a1 = top[0] + rows[0].bottom;
      const int b0 = top[1] + rows[1].top, b1 = top[1] + rows[1].bottom;
      const bool fine = !rows[0].empty() && !rows[1].empty() && a0 >= 0 && b1 <= filtergrid::kRowH - 1 && b0 >= a1 + 2;
      printf("%s: \"%s\" / \"%s\": rows %d-%d and %d-%d of the chip's 0-%d%s\n", uistr::tag(l), lines[0].c_str(),
             lines[1].c_str(), a0, a1, b0, b1, filtergrid::kRowH - 1,
             fine ? "" : l == Lang::EnXA ? ": touch (a report)" : ": touch");
      if (!fine && l != Lang::EnXA) ++bad;
    }
  }
  uistr::setLang(Lang::En);
  TEST_ASSERT_TRUE_MESSAGE(wrapped >= 1, "Russian's party chip wraps");
  TEST_ASSERT_EQUAL_INT_MESSAGE(0, bad, "a wrapped tag's lines that touch or leave the chip: above");
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_english_is_the_catalogue);
  RUN_TEST(test_the_languages);
  RUN_TEST(test_plural_sets_are_the_generators);
  RUN_TEST(test_plural_rules_match_cldr);
  RUN_TEST(test_plural_forms);
  RUN_TEST(test_format);
  RUN_TEST(test_lines);
  RUN_TEST(test_numbers);
  RUN_TEST(test_pseudo_locale);
  RUN_TEST(test_rooms_are_the_codes);
  RUN_TEST(test_the_hold_buttons_room);
  RUN_TEST(test_counts_reach_every_category_at_its_widest);
  RUN_TEST(test_other_fills_are_tried);
  RUN_TEST(test_every_text_has_its_glyphs);
  RUN_TEST(test_every_text_fits_its_buffers);
  RUN_TEST(test_wrapped_lines_within_their_buffers);
  RUN_TEST(test_every_language_fits_its_rooms);  // (last: it writes UI_STRINGS_REPORT with the two above's)
  RUN_TEST(test_autonyms_fit);
  RUN_TEST(test_text_ink_rows_are_where_the_fonts_draw);
  RUN_TEST(test_toast_lines_place_every_pair_of_rows);
  RUN_TEST(test_two_line_toasts_never_touch);
  RUN_TEST(test_wrapped_filter_tags_never_touch);
  return UNITY_END();
}
