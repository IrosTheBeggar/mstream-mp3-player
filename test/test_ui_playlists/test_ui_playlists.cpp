// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// Host tests for the playlists' places and texts on screen (the playlists
// design's steps 2a, 2b and 2c), measured with the real fonts (the VLW
// DejaVu data the firmware draws with) in every language with a catalogue:
// the name pad's header (ui/NamePad: searchlayout::name), Save as wide as
// its word, the field what it leaves, the default name's hint and the
// typed name's end in their rooms; the header's and the keys' hits on a
// calibrated panel and on one with no correction saved; the Queue's More…
// sheet (ui/QueuePage); a playlist's edit mode: its page's header with
// the Edit pill and in edit mode, the edit bars' Remove N
// (uitext::removeLabel(): the Queue's and a playlist's), its More sheet's
// Rename… and Delete playlist…, the Delete dialog (its title's name cut by
// librarytext::nameIn(), its body, its button); the hold sheets' split row
// ("+ Queue | + Playlist…", ui/Overlays' Sheet), the playlist picker's
// header, and the playlists' toasts (Ui::playlistToast(), Ui::warn()), a
// delete's and a rename's with Undo. The Playlists view's rows and a
// playlist's page's rows are test_ui_library's.
// Run: pio test -e native
#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "CjkGlyphs16.h"
#include "DialogLayout.h"
#include "GlyphStore.h"
#include "LibraryText.h"
#include "PlaylistName.h"
#include "PlaylistText.h"
#include "SearchLayout.h"
#include "SheetLayout.h"
#include "TextFit.h"
#include "TextFold.h"
#include "TouchCalibration.h"
#include "UiStrings.h"
#include "UiText.h"

// The fonts' data, as the firmware has it (src/ui/VlwFonts.cpp: arrays only).
#include "../../src/ui/VlwFonts.cpp"

using uistr::S;

void setUp() { uistr::setLang(uistr::Lang::En); }  // (a test that changes it may fail half-way)
void tearDown() { uistr::setLang(uistr::Lang::En); }

namespace {

namespace sl = searchlayout;
namespace nm = searchlayout::name;

// The ten languages, English first: a test that measures each sets it
// (tearDown() puts English back); one with no catalogue draws English.
constexpr uistr::Lang kAllLangs[] = {uistr::Lang::En, uistr::Lang::De, uistr::Lang::Es, uistr::Lang::Fr,
                                     uistr::Lang::It, uistr::Lang::Ja, uistr::Lang::Pl, uistr::Lang::Pt,
                                     uistr::Lang::Ru, uistr::Lang::Zh};

// ---- the VLW fonts' widths (test_ui_library's harness: what ui/Fonts measures with) ----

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
  int space = 0;  // what a missing glyph measures (M5GFX's spaceWidth)
  // The Bold and Title roles' fonts (DejaVu Sans Bold) draw the store's
  // glyphs bold: a pixel further (glyphstore::boldAdvance()).
  bool boldCjk = false;
  explicit Vlw(const uint8_t* d) : boldCjk(d == kVlwSansBold16 || d == kVlwSansBold22) {
    auto be32 = [&](size_t at) {
      return static_cast<uint32_t>(d[at]) << 24 | static_cast<uint32_t>(d[at + 1]) << 16 |
             static_cast<uint32_t>(d[at + 2]) << 8 | d[at + 3];
    };
    const uint32_t n = be32(0);
    const int lineH = static_cast<int>(be32(16)) + static_cast<int>(be32(20));
    // VLWfont::loadFont: the larger of the size and the ascent + descent,
    // times 2 / 7.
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
  // The font's glyph, else the glyph store's (as ui/Fonts: VLW first).
  bool has(uint32_t cp) const { return find(cp) >= 0 || cjk().contains(cp); }
  bool hasAll(const char* s) const {
    for (const char* p = s; *p;) {
      if (!has(textfold::decode(p))) return false;
    }
    return true;
  }
  // As ui/Fonts measures: the font's advance, else the store's (bold in
  // the Bold and Title roles), else (a missing glyph) the space width.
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

int vlwWidth(void* ctx, const char* s) { return static_cast<const Vlw*>(ctx)->width(s); }
bool vlwHas(void* ctx, uint32_t cp) { return static_cast<const Vlw*>(ctx)->has(cp); }

// The TextFit view of a font, as ui/Fonts::fit() makes it.
textfit::Font viewOf(const Vlw& v) {
  textfit::Font f;
  f.ctx = const_cast<Vlw*>(&v);
  f.width = vlwWidth;
  f.has = vlwHas;
  return f;
}

// It fits, and the font has every glyph of it (one it lacks would be drawn
// folded: '?' for a letter of another script).
void fits(const Vlw& font, const char* text, int room) {
  char msg[200];
  snprintf(msg, sizeof(msg), "%s: \"%s\": %d px in %d", uistr::tag(uistr::lang()), text, font.width(text), room);
  TEST_ASSERT_TRUE_MESSAGE(font.width(text) <= room, msg);
  snprintf(msg, sizeof(msg), "%s: \"%s\": a glyph the font doesn't have", uistr::tag(uistr::lang()), text);
  TEST_ASSERT_TRUE_MESSAGE(font.hasAll(text), msg);
}

// It fits in `font`, or else in `smaller` (a label's fallback: a button's,
// a pill's, as ui/Fonts::fitting() picks). Returns the font it is drawn in.
const Vlw& fitsIn(const Vlw& font, const Vlw& smaller, const char* text, int room) {
  const Vlw& drawnIn = font.width(text) <= room ? font : smaller;
  fits(drawnIn, text, room);
  return drawnIn;
}

// ---- the name pad's Save (NamePad.cpp's saveBox(), with the fonts) ----

// Save's word in Bold within uitext::kNameSaveTextW, else Small; the pill
// its width (at most the room) and kPillTextPad each side, at the search's
// count pill's place; the field what it leaves.
struct SaveBox {
  const char* label;
  const Vlw* font;
  int textW, w, x, fw;
};

SaveBox saveBox(const Vlw& bold, const Vlw& small) {
  SaveBox b;
  b.label = uistr::tr(S::playlist_name_save);
  b.font = bold.width(b.label) <= uitext::kNameSaveTextW ? &bold : &small;
  b.textW = std::min(b.font->width(b.label), uitext::kNameSaveTextW);
  b.w = nm::saveW(b.textW);
  b.x = nm::saveX(b.w);
  b.fw = sl::fieldW(b.w);
  return b;
}

// ---- touch readings (test_ui_library's) ----

// What a panel reads for a finger at true x: the lab's uncorrected (it
// reads right: TouchCalibration::labFitX(), saturating at 0 and at 319,
// the edge's flag there) or a true one.
struct Reading {
  int x;
  bool edge;
};
Reading labReading(int x) {
  const long r = std::lround(TouchCalibration::labFitX().unmap(static_cast<float>(x)));
  return r >= 319 ? Reading{319, true} : r <= 0 ? Reading{0, false} : Reading{static_cast<int>(r), false};
}
Reading trueReading(int x) { return Reading{x, x >= 319}; }

}  // namespace

// ---- the name pad's header ----

// The pad's header in every language (the canvas's Name frame): Save's
// word in Bold within 76 px, else Small (de, fr, ru), whole in its pill;
// the field what Save leaves, ending 4 px before it, the typed text's room
// 150 px at the least (the widest Save's, a static_assert) and the caret
// inside the field after the widest text; the default name ("Playlist
// 999", the highest number the pad can give is 401) dim in its room after
// the caret, 24 bytes at most (card data, written as typed names are) and
// a name the store writes.
void test_name_pad_header_fits_every_language() {
  const Vlw body(kVlwSans16), small(kVlwSans13), bold(kVlwSansBold16);
  TEST_ASSERT_EQUAL_INT(76, uitext::kNameSaveTextW);
  TEST_ASSERT_EQUAL_INT(44, nm::kTextX);
  TEST_ASSERT_EQUAL_INT(48, nm::kHintX);
  int leastText = 1000, leastHint = 1000;
  std::string textAt, hintAt, smallSave;
  for (uistr::Lang l : kAllLangs) {
    if (!uistr::hasCatalogue(l)) continue;
    uistr::setLang(l);
    const SaveBox b = saveBox(bold, small);
    fits(*b.font, b.label, uitext::kNameSaveTextW);
    if (b.font == &small) smallSave += std::string(uistr::tag(l)) + " ";
    // The word centred in its pill, kPillTextPad each side, the pill ending at the search's count pill's right.
    TEST_ASSERT_TRUE(b.font->width(b.label) <= b.w - 2 * sl::kPillTextPad);
    TEST_ASSERT_EQUAL_INT(sl::kPillRight, b.x + b.w);
    // The field: from x 32 to 4 px before Save (or its 216 at most).
    TEST_ASSERT_TRUE(sl::kFieldX + b.fw + sl::kPillGap <= b.x);
    TEST_ASSERT_TRUE(b.fw <= sl::kFieldW);
    // The text's room, and the caret after the widest text that fits it, inside the field.
    const int room = nm::textRoom(b.fw);
    TEST_ASSERT_TRUE(room >= 150);
    TEST_ASSERT_EQUAL_INT(sl::kFieldX + b.fw - sl::kFieldPad, nm::caretX(room) + sl::kCaretW);
    TEST_ASSERT_EQUAL_INT(nm::kTextX, nm::caretX(0));
    if (room < leastText) {
      leastText = room;
      textAt = uistr::tag(l);
    }
    // The default name's hint, at the biggest number and the first.
    for (int n : {999, 401, 1}) {
      char def[64];
      uistr::trf(def, sizeof(def), S::playlist_name_default, n);
      fits(body, def, nm::hintRoom(b.fw));
      char msg[96];
      snprintf(msg, sizeof(msg), "%s: \"%s\" is %u bytes", uistr::tag(l), def, static_cast<unsigned>(strlen(def)));
      TEST_ASSERT_TRUE_MESSAGE(strlen(def) <= playlistname::kMaxNameBytes, msg);
      TEST_ASSERT_TRUE_MESSAGE(playlistname::valid(def), msg);
      if (nm::hintRoom(b.fw) - body.width(def) < leastHint) {
        leastHint = nm::hintRoom(b.fw) - body.width(def);
        hintAt = std::string(uistr::tag(l)) + " \"" + def + "\"";
      }
    }
  }
  uistr::setLang(uistr::Lang::En);
  // English's Save is the canvas's: Bold 44 px, the pill from x 246, the field 210 px.
  const SaveBox en = saveBox(bold, small);
  TEST_ASSERT_TRUE(en.font == &bold);
  TEST_ASSERT_EQUAL_INT(44, en.textW);
  TEST_ASSERT_EQUAL_INT(246, en.x);
  TEST_ASSERT_EQUAL_INT(210, en.fw);
  printf("the name pad: Save drawn Small in %s; the least text room %d px (%s), the least hint spare %d px (%s)\n",
         smallSave.empty() ? "none " : smallSave.c_str(), leastText, textAt.c_str(), leastHint, hintAt.c_str());
  TEST_ASSERT_TRUE(leastText >= 150);
}

// The typed name in its field (NamePad::renderHeader()): whole while it
// fits, else "…" and its end, by whole characters
// (playlistname::tailFrom()), in Bold within the room every language's
// Save leaves, so the last letter typed always shows. Typed names are the
// grid's ASCII, 24 bytes at most; the widest is a capital W and 23 w's.
void test_name_pad_field_keeps_the_typed_end() {
  const Vlw small(kVlwSans13), bold(kVlwSansBold16);
  const textfit::Font f = viewOf(bold);
  const std::string widest = "W" + std::string(playlistname::kMaxNameBytes - 1, 'w');
  TEST_ASSERT_EQUAL_size_t(24, widest.size());
  const char* const names[] = {"Road trip", "Kitchen", "Saturday morning coffees", widest.c_str(),
                               "Mmmm mmmm mmmm mmmm mmmm"};
  int cut = 0;
  for (uistr::Lang l : kAllLangs) {
    if (!uistr::hasCatalogue(l)) continue;
    uistr::setLang(l);
    const int room = nm::textRoom(saveBox(bold, small).fw);
    for (const char* name : names) {
      // (Typed: each of its keys, as the pad's taps type them.)
      char typed[playlist::kNameBytes] = "";
      for (const char* p = name; *p; ++p) {
        const int k = sl::keyOf(static_cast<char>(*p >= 'A' && *p <= 'Z' ? *p - 'A' + 'a' : *p));
        TEST_ASSERT_TRUE(k >= 0);
        TEST_ASSERT_TRUE(playlistname::type(typed, k));
      }
      TEST_ASSERT_EQUAL_STRING(name, typed);
      const size_t from = playlistname::tailFrom(f, typed, room);
      char msg[160];
      if (from == 0) {
        snprintf(msg, sizeof(msg), "%s: \"%s\" whole: %d px in %d", uistr::tag(l), typed, bold.width(typed), room);
        TEST_ASSERT_TRUE_MESSAGE(bold.width(typed) <= room, msg);
        continue;
      }
      ++cut;
      const std::string shown = std::string("\xE2\x80\xA6") + (typed + from);
      snprintf(msg, sizeof(msg), "%s: \"%s\" from %u: %d px in %d", uistr::tag(l), shown.c_str(),
               static_cast<unsigned>(from), bold.width(shown.c_str()), room);
      TEST_ASSERT_TRUE_MESSAGE(bold.width(shown.c_str()) <= room, msg);
      // The most of its end that fits: one character more would not.
      TEST_ASSERT_TRUE_MESSAGE(bold.width((std::string("\xE2\x80\xA6") + (typed + from - 1)).c_str()) > room, msg);
    }
  }
  uistr::setLang(uistr::Lang::En);
  TEST_ASSERT_TRUE(cut > 0);  // the widest is cut in every language
  printf("the name pad's field: %d typed names drawn as their end after \"\xE2\x80\xA6\"\n", cut);
}

// The header's hits (searchlayout::name::hit(), NamePad::onEvent()): "‹"
// from the left edge to x 55, as every header's; Save from its round end
// (uitext::headerPillZoneX(), as a header pill: from x 240 when it starts
// right of 227) to the screen's edge, a clamped reading too; the field
// between them no control. Each language's from its own Save: Russian's
// Small 74 px, its pill 98 from x 216, hit from 229; English's Bold 44 px,
// from x 246, hit from 240. A tap on Save's middle is Save on the lab's
// panel uncorrected (it reads right) and on a true one. The keys are the
// search's letter grid's (searchlayout::keyAt(): calibrated, and with no
// correction saved), from the header's rule (y 72) to the screen's bottom.
void test_name_pad_hits_on_both_panels() {
  const Vlw small(kVlwSans13), bold(kVlwSansBold16);
  int leftmost = 1000;
  std::string at;
  for (uistr::Lang l : kAllLangs) {
    if (!uistr::hasCatalogue(l)) continue;
    uistr::setLang(l);
    const SaveBox b = saveBox(bold, small);
    const int zone = uitext::headerPillZoneX(b.x, false);
    char msg[96];
    snprintf(msg, sizeof(msg), "%s: Save from x %d, hit from %d", uistr::tag(l), b.x, zone);
    TEST_ASSERT_TRUE_MESSAGE(zone <= uitext::kHeaderPillZoneX && zone <= b.x + uitext::kHeaderPillEndW, msg);
    TEST_ASSERT_TRUE_MESSAGE(zone > sl::kBackZoneX + 100, msg);  // the field keeps its width of nothing
    TEST_ASSERT_EQUAL_INT_MESSAGE(sl::kHitBack, nm::hit(0, false, b.x), msg);
    TEST_ASSERT_EQUAL_INT_MESSAGE(sl::kHitBack, nm::hit(sl::kBackZoneX - 1, false, b.x), msg);
    TEST_ASSERT_EQUAL_INT_MESSAGE(sl::kHitNone, nm::hit(sl::kBackZoneX, false, b.x), msg);
    TEST_ASSERT_EQUAL_INT_MESSAGE(sl::kHitNone, nm::hit(zone - 1, false, b.x), msg);
    TEST_ASSERT_EQUAL_INT_MESSAGE(sl::kHitPill, nm::hit(zone, false, b.x), msg);
    TEST_ASSERT_EQUAL_INT_MESSAGE(sl::kHitPill, nm::hit(319, true, b.x), msg);
    TEST_ASSERT_EQUAL_INT_MESSAGE(sl::kHitPill, nm::hit(150, true, b.x), msg);  // a clamped reading
    // Save's middle and ‹'s on both panels; the field's middle is nothing.
    for (int panel = 0; panel < 2; ++panel) {
      const Reading s = panel ? trueReading(b.x + b.w / 2) : labReading(b.x + b.w / 2);
      TEST_ASSERT_EQUAL_INT_MESSAGE(sl::kHitPill, nm::hit(s.x, s.edge, b.x), msg);
      const Reading back = panel ? trueReading(sl::kBackX) : labReading(sl::kBackX);
      TEST_ASSERT_EQUAL_INT_MESSAGE(sl::kHitBack, nm::hit(back.x, back.edge, b.x), msg);
    }
    TEST_ASSERT_EQUAL_INT_MESSAGE(sl::kHitNone, nm::hit(sl::kFieldX + b.fw / 2, false, b.x), msg);
    if (zone < leftmost) {
      leftmost = zone;
      at = uistr::tag(l);
    }
  }
  uistr::setLang(uistr::Lang::En);
  const SaveBox en = saveBox(bold, small);
  TEST_ASSERT_EQUAL_INT(240, uitext::headerPillZoneX(en.x, false));
  uistr::setLang(uistr::Lang::Ru);
  if (uistr::hasCatalogue(uistr::Lang::Ru)) {
    const SaveBox ru = saveBox(bold, small);
    TEST_ASSERT_TRUE(ru.font == &small);
    TEST_ASSERT_EQUAL_INT(74, ru.textW);
    TEST_ASSERT_EQUAL_INT(98, ru.w);
    TEST_ASSERT_EQUAL_INT(216, ru.x);
    TEST_ASSERT_EQUAL_INT(229, uitext::headerPillZoneX(ru.x, false));
  }
  uistr::setLang(uistr::Lang::En);
  // The widest Save the room allows: its pill from x 214, hit from 227.
  TEST_ASSERT_EQUAL_INT(214, nm::saveX(nm::saveW(uitext::kNameSaveTextW)));
  TEST_ASSERT_EQUAL_INT(227, uitext::headerPillZoneX(nm::saveX(nm::saveW(uitext::kNameSaveTextW)), false));
  printf("the name pad's Save: hit from x %d at the leftmost (%s)\n", leftmost, at.c_str());
  // The keys: the pad's panel holds them (y 36-239: the header 36 rows, then the grid), each key's centre
  // that key calibrated (a true reading) and with no correction saved (the lab's panel and a true one).
  TEST_ASSERT_EQUAL_INT(36 + 36, sl::kGridTop);
  TEST_ASSERT_EQUAL_INT(sl::kGridTop + 4, sl::keyY(0));
  TEST_ASSERT_EQUAL_INT(240 - 4, sl::keyY(sl::kKeys - 1) + sl::kKeyH);
  for (int c = 0; c < sl::kKeys; ++c) {
    const int cx = sl::keyX(c) + sl::kKeyW / 2, cy = sl::keyY(c) + sl::kKeyH / 2;
    char msg[64];
    snprintf(msg, sizeof(msg), "key %d at (%d, %d)", c, cx, cy);
    const Reading t = trueReading(cx), lab = labReading(cx);
    TEST_ASSERT_EQUAL_INT_MESSAGE(c, sl::keyAt(t.x, cy, t.edge, false), msg);
    TEST_ASSERT_EQUAL_INT_MESSAGE(c, sl::keyAt(t.x, cy, t.edge, true), msg);
    TEST_ASSERT_EQUAL_INT_MESSAGE(c, sl::keyAt(lab.x, cy, lab.edge, true), msg);
  }
  // The header's rows are no key (the pad asks hit() there); from the rule's row down, every point is one.
  for (int sk = 0; sk < 2; ++sk) {
    TEST_ASSERT_EQUAL_INT(-1, sl::keyAt(100, sl::kGridTop - 1, false, sk != 0));
    for (int y = sl::kGridTop; y < 240; y += 7) {
      for (int x = 0; x < 320; x += 3) {
        const int k = sl::keyAt(x, y, false, sk != 0);
        TEST_ASSERT_TRUE(k >= 0 && k < sl::kKeys);
      }
    }
    TEST_ASSERT_EQUAL_INT(sl::kDeleteKey, sl::keyAt(150, 239, true, sk != 0));  // a clamped reading on the last row
    // The sleep and idle toasts' slop below the toast (y 72-77: uitext::kToastButtonSlop, no modal
    // up) is the first key row here, under +10 min and Turn off: under the pad a toast takes its own
    // 36 px only (Ui::route()).
    for (int y = 36 + 36; y < 36 + 36 + uitext::kToastButtonSlop; ++y) {
      for (int x = uitext::kSleepToastPlusX; x < 320; x += 4) {
        const int k = sl::keyAt(x, y, false, sk != 0);
        TEST_ASSERT_TRUE(k >= 0 && k < sl::kCols);
      }
    }
  }
  // The grid's keys are the pad's: 'a'-'z' type letters, then the space and delete.
  for (int c = 0; c < 26; ++c) TEST_ASSERT_EQUAL_INT(c, sl::keyOf(static_cast<char>('a' + c)));
  TEST_ASSERT_EQUAL_INT(26, sl::kSpaceKey);
  TEST_ASSERT_EQUAL_INT(27, sl::kDeleteKey);
}

// ---- the Queue's More… sheet ----

// Selection mode's third button and its sheet (QueuePage: drawBar(),
// openMoreSheet()), in every language: "More…" in Body, else Small, in its
// button (kQueueClearW less its pad: 68); the title "12 of 16 selected"
// (Small, the sheet's title room) at the queue's cap, or with nothing
// ticked "Queue, 16 tracks" (librarytext::holdTitle(), whole); "Save as a
// playlist…" with its count ("5000 tracks" at the most) beside it when it
// fits whole there, else under it (sheet::detailOnTwoLines()), never cut;
// the two clears as they were.
void test_more_sheet_texts_fit() {
  using namespace uitext;
  const Vlw body(kVlwSans16), small(kVlwSans13);
  const textfit::Font f = viewOf(small);
  TEST_ASSERT_EQUAL_INT(68, kQueueClearW - kQueueClearPad);
  TEST_ASSERT_TRUE(3 <= sheet::kMaxRows);
  std::string under, smallMore;
  int leastTitle = 1000;
  std::string titleAt;
  for (uistr::Lang l : kAllLangs) {
    if (!uistr::hasCatalogue(l)) continue;
    uistr::setLang(l);
    if (&fitsIn(body, small, uistr::tr(S::queue_more_bar), kQueueClearW - kQueueClearPad) == &small) {
      smallMore += std::string(uistr::tag(l)) + " ";
    }
    // The title with tracks ticked (raw digits, as QueuePage formats them).
    const std::pair<uint32_t, uint32_t> ticked[] = {{1, 1}, {1, 2}, {2, 3}, {12, 16}, {21, 5000}, {4999, 5000},
                                                    {5000, 5000}};
    for (const auto& t : ticked) {
      char title[96];
      const size_t len = uistr::trnf(title, sizeof(title), S::queue_more_sheet_title, t.first, t.first, t.second);
      TEST_ASSERT_TRUE(len < sizeof(title) - 1);
      fits(small, title, sheet::kTitleW);
      char digits[16];
      snprintf(digits, sizeof(digits), "%lu", static_cast<unsigned long>(t.second));
      TEST_ASSERT_NOT_NULL_MESSAGE(strstr(title, digits), title);
      if (sheet::kTitleW - small.width(title) < leastTitle) {
        leastTitle = sheet::kTitleW - small.width(title);
        titleAt = std::string(uistr::tag(l)) + " \"" + title + "\"";
      }
    }
    // Nothing ticked: "Queue, 16 tracks", the word whole.
    for (uint32_t n : {1u, 16u, 5000u}) {
      char t[96], plain[96];
      librarytext::holdTitle(f, sheet::kTitleW, uistr::tr(S::queue_title), n, t, sizeof(t));
      fits(small, t, sheet::kTitleW);
      uistr::trnf(plain, sizeof(plain), S::library_hold_title, n, uistr::tr(S::queue_title), n);
      TEST_ASSERT_EQUAL_STRING(plain, t);
    }
    // The rows (none primary: Body), each detail beside its label or under it, whole.
    struct Row {
      S label;
      std::vector<std::string> details;
    };
    std::vector<std::string> counts;
    for (uint32_t n : {1u, 3u, 12u, 5000u}) {
      char d[64];
      const size_t len = uistr::trnf(d, sizeof(d), S::library_tracks_n, n, uistr::grouped(n));
      TEST_ASSERT_TRUE(len < sizeof(d) - 1);
      counts.push_back(d);
    }
    const Row rows[] = {{S::queue_save_as_playlist, counts},
                        {S::queue_clear_up_next, {uistr::tr(S::queue_clear_up_next_detail)}},
                        {S::queue_clear_all, {uistr::tr(S::queue_clear_all_detail)}}};
    for (const Row& r : rows) {
      const char* label = uistr::tr(r.label);
      fits(body, label, sheet::kTwoLineW);
      const int labelW = body.width(label);
      for (const std::string& d : r.details) {
        if (!sheet::detailOnTwoLines(labelW, small.width(d.c_str()))) {
          fits(small, d.c_str(), sheet::detailRoom(labelW));
          continue;
        }
        fits(small, d.c_str(), sheet::kTwoLineW);
        TEST_ASSERT_TRUE_MESSAGE(l != uistr::Lang::En, d.c_str());  // English: one line
        if (r.label == S::queue_save_as_playlist) {
          under += std::string(uistr::tag(l)) + " \"" + d + "\" ";
        }
      }
    }
  }
  uistr::setLang(uistr::Lang::En);
  printf("the More sheet: More... in Small in %s; the title's least spare %d px (%s); Save as a playlist's count "
         "under it in %s\n",
         smallMore.empty() ? "none" : smallMore.c_str(), leastTitle, titleAt.c_str(),
         under.empty() ? "none" : under.c_str());
}

// ---- a playlist's edit mode ----

// A playlist's page header (LibraryPage::header()) in every language. Off
// edit mode, the Edit pill (queue.edit, Bold within kQueuePillTextW, else
// Small: Header::pillW()) leaves the name and its line headerRight(pill) -
// 28 px (282 with no pill), and playlist::subText() made for that room
// keeps its count at 5,000 tracks of 83 h 20+ min and at the caps (the
// whole line or the count alone, never cut); "24 tracks · 92 min" whole,
// and an empty playlist's "No tracks yet" whole. In edit mode (the ✕, the
// name, All / None: None once every row is ticked), the line beside the
// name when it fits whole there, else under it, measured here under it
// (Small, from x 36 to the pill: the catalogue's 187 px for
// queue.selected and playlist.edit_hint is the least any language's pill
// leaves) says "3 selected" up to 5000, or with none ticked "Tap tracks to
// pick them" (the pill All then). Each language's rooms are printed.
void test_edit_header_fits() {
  using namespace uitext;
  const Vlw small(kVlwSans13), bold(kVlwSansBold16);
  const textfit::Font f = viewOf(small);
  auto pillW = [&](S id) {
    const char* label = uistr::tr(id);
    return (bold.width(label) <= kQueuePillTextW ? bold : small).width(label) + kHeaderPillPad;
  };
  TEST_ASSERT_EQUAL_INT(282, headerRight(0) - 28);
  constexpr int kSubRoom = 187;  // en.json's room for the edit header's line (queue.selected, playlist.edit_hint)
  std::string lineRooms, hintRooms;
  int leastLine = 1000, leastSub = 1000, leastHint = 1000, timeDropped = 0;
  std::string lineAt, subAt, hintAt;
  for (uistr::Lang l : kAllLangs) {
    if (!uistr::hasCatalogue(l)) continue;
    uistr::setLang(l);
    // Off edit mode: the line beside the Edit pill.
    const int lineW = headerRight(pillW(S::queue_edit)) - 28;
    lineRooms += std::string(uistr::tag(l)) + " " + std::to_string(lineW) + " ";
    if (lineW < leastLine) {
      leastLine = lineW;
      lineAt = uistr::tag(l);
    }
    struct Sum {
      uint32_t tracks, knownS, untimed;
    };
    for (const Sum s : {Sum{5000, 300000, 1}, Sum{5000, 5000u * 65535u, 1}, Sum{24, 92 * 60, 0}}) {
      char line[96], whole[96], alone[96];
      const size_t len = playlist::subText(&f, lineW, s.tracks, s.knownS, s.untimed, line, sizeof(line));
      TEST_ASSERT_TRUE(len < sizeof(line) - 1);
      playlist::subText(nullptr, 0, s.tracks, s.knownS, s.untimed, whole, sizeof(whole));
      playlist::subText(&f, 0, s.tracks, 0, 0, alone, sizeof(alone));
      fits(small, line, lineW);
      // The whole line or the count alone (it keeps the count), never a cut one.
      TEST_ASSERT_TRUE_MESSAGE(strcmp(line, whole) == 0 || strcmp(line, alone) == 0, line);
      if (s.tracks == 24) TEST_ASSERT_EQUAL_STRING_MESSAGE(whole, line, uistr::tag(l));
      if (s.knownS == 300000 && strcmp(line, whole) != 0) ++timeDropped;
    }
    // An empty playlist's header beside Edit: its "No tracks yet" whole (the catalogue's rooms for it,
    // the rows' 204 and the dialog's, are wider than the least this leaves).
    fits(small, uistr::tr(S::playlist_no_tracks), lineW);
    // Edit mode: the line under the name, from x 36 to the All or None pill.
    const int allRoom = headerRight(pillW(S::queue_all)) - 36, noneRoom = headerRight(pillW(S::queue_none)) - 36;
    hintRooms += std::string(uistr::tag(l)) + " " + std::to_string(allRoom) + " ";
    for (const int room : {allRoom, noneRoom}) {
      if (room < leastSub) {
        leastSub = room;
        subAt = std::string(uistr::tag(l)) + (room == allRoom ? " (All)" : " (None)");
      }
    }
    const char* hint = uistr::tr(S::playlist_edit_hint);
    fits(small, hint, allRoom);  // nothing ticked: the pill is All
    fits(small, hint, kSubRoom);
    if (kSubRoom - small.width(hint) < leastHint) {
      leastHint = kSubRoom - small.width(hint);
      hintAt = std::string(uistr::tag(l)) + " \"" + hint + "\"";
    }
    for (uint32_t n : {1u, 3u, 99u, 999u, 5000u}) {
      char t[48];
      const size_t len = uistr::trnf(t, sizeof(t), S::queue_selected, n, n);
      TEST_ASSERT_TRUE(len < sizeof(t) - 1);
      fits(small, t, std::min(allRoom, noneRoom));
      fits(small, t, kSubRoom);
    }
  }
  uistr::setLang(uistr::Lang::En);
  // The catalogue's room is what the narrowest pill leaves: every language's line fits under every pill.
  TEST_ASSERT_TRUE(leastSub >= kSubRoom);
  TEST_ASSERT_EQUAL_INT(219, headerRight(pillW(S::queue_edit)) - 28);
  TEST_ASSERT_EQUAL_STRING("Edit", uistr::tr(S::queue_edit));
  TEST_ASSERT_EQUAL_STRING("Tap tracks to pick them", uistr::tr(S::playlist_edit_hint));
  char t[48];
  uistr::trnf(t, sizeof(t), S::queue_selected, 3, 3);
  TEST_ASSERT_EQUAL_STRING("3 selected", t);
  printf("a playlist's header: the line's room beside Edit: %s(the least %d: %s); at 5000 tracks and 83 h the time "
         "given way in %d language%s; edit mode's line under the name: %s(the least %d: %s); the hint's least spare "
         "in %d: %d px (%s)\n",
         lineRooms.c_str(), leastLine, lineAt.c_str(), timeDropped, timeDropped == 1 ? "" : "s", hintRooms.c_str(),
         leastSub, subAt.c_str(), kSubRoom, leastHint, hintAt.c_str());
}

// Remove N on the edit bars (the Queue's and a playlist's: uitext::
// removeLabel()), in every language, at every count of 1 to 4 digits (raw
// digits, as the bars format them; 5,000 the most either can tick): Bold
// beside the trash within 104 px, else Bold alone within 132, else Small
// alone within 132 (German's "5000 entfernen"), so the count always shows
// whole; "Remove" with nothing ticked beside the trash. The Small step's
// languages and the least spare are printed.
void test_edit_bar_labels_fit() {
  using uitext::RemoveLabel;
  const Vlw small(kVlwSans13), bold(kVlwSansBold16);
  std::string inSmall;
  int least = 1000;
  std::string leastAt;
  for (uistr::Lang l : kAllLangs) {
    if (!uistr::hasCatalogue(l)) continue;
    uistr::setLang(l);
    for (uint32_t n : {1u, 3u, 9u, 12u, 99u, 120u, 999u, 1000u, 4999u, 5000u}) {
      char t[48];
      const size_t len = uistr::trf(t, sizeof(t), S::queue_remove_n, n);
      TEST_ASSERT_TRUE(len < sizeof(t) - 1);
      char digits[16];
      snprintf(digits, sizeof(digits), "%lu", static_cast<unsigned long>(n));
      TEST_ASSERT_NOT_NULL_MESSAGE(strstr(t, digits), t);
      const int boldW = bold.width(t);
      int spare = 0;
      switch (uitext::removeLabel(boldW)) {
        case RemoveLabel::BesideIcon:
          fits(bold, t, uitext::kRemoveIconTextW);
          spare = uitext::kRemoveIconTextW - boldW;
          break;
        case RemoveLabel::Bold:
          fits(bold, t, uitext::kRemoveAloneW);
          spare = uitext::kRemoveAloneW - boldW;
          break;
        case RemoveLabel::Small:
          fits(small, t, uitext::kRemoveAloneW);
          spare = uitext::kRemoveAloneW - small.width(t);
          inSmall += std::string(uistr::tag(l)) + " \"" + t + "\" ";
          break;
      }
      if (spare < least) {
        least = spare;
        leastAt = std::string(uistr::tag(l)) + " \"" + t + "\"";
      }
    }
    const char* none = uistr::tr(S::queue_remove);
    TEST_ASSERT_TRUE_MESSAGE(uitext::removeLabel(bold.width(none)) == RemoveLabel::BesideIcon, none);
    fits(bold, none, uitext::kRemoveIconTextW);
  }
  uistr::setLang(uistr::Lang::En);
  char t[48];
  uistr::trf(t, sizeof(t), S::queue_remove_n, 3u);
  TEST_ASSERT_EQUAL_STRING("Remove 3", t);
  TEST_ASSERT_TRUE(uitext::removeLabel(bold.width(t)) == RemoveLabel::BesideIcon);
  uistr::trf(t, sizeof(t), S::queue_remove_n, 5000u);
  TEST_ASSERT_EQUAL_STRING("Remove 5000", t);
  TEST_ASSERT_TRUE(uitext::removeLabel(bold.width(t)) != RemoveLabel::Small);  // English stays Bold
  TEST_ASSERT_EQUAL_STRING("Remove", uistr::tr(S::queue_remove));
  printf("the edit bars' Remove N: Small in %s; the least spare %d px (%s)\n", inSmall.empty() ? "none" : inSmall.c_str(),
         least, leastAt.c_str());
}

// Edit mode's More sheet (the bar's …: Ui's openSheet(), the playlist's
// name its title): "Rename…" and "Delete playlist…" (red) in Body within a
// row's sheet::kTwoLineW, whole, in the sheet's 64-byte labels.
void test_edit_more_sheet_fits() {
  const Vlw body(kVlwSans16);
  TEST_ASSERT_EQUAL_INT(288, sheet::kTwoLineW);
  int least = 1000;
  std::string leastAt;
  for (uistr::Lang l : kAllLangs) {
    if (!uistr::hasCatalogue(l)) continue;
    uistr::setLang(l);
    for (S id : {S::playlist_rename, S::playlist_delete}) {
      const char* label = uistr::tr(id);
      fits(body, label, sheet::kTwoLineW);
      TEST_ASSERT_TRUE_MESSAGE(strlen(label) < 64, label);
      if (sheet::kTwoLineW - body.width(label) < least) {
        least = sheet::kTwoLineW - body.width(label);
        leastAt = std::string(uistr::tag(l)) + " \"" + label + "\"";
      }
    }
  }
  uistr::setLang(uistr::Lang::En);
  TEST_ASSERT_EQUAL_STRING("Rename\xE2\x80\xA6", uistr::tr(S::playlist_rename));
  TEST_ASSERT_EQUAL_STRING("Delete playlist\xE2\x80\xA6", uistr::tr(S::playlist_delete));
  printf("edit mode's More sheet: the least spare %d px (%s)\n", least, leastAt.c_str());
}

// The Delete dialog (ui/Overlays' Dialog, no icon) in every language: its
// title "Delete <name>?" (Bold, uitext::kDialogTitleW) made by
// librarytext::nameIn(), the name cut to what the words leave and the
// words always whole: the template's text before {0} starts it and the
// text after ends it ("?", " ?" in French), in the dialog's 96-byte title;
// "Road trip" whole everywhere; "Sunday morning coffee", 24 capitals (the
// widest a pad could type) and stored names at their most bytes (Latin,
// Cyrillic, CJK) cut when they must, at a character. Its body, "Its 12 tracks stay on
// the card; only the list goes." (grouped counts to 5000), wrapped in
// Small to the card's 260 px in at most 3 lines of the Dialog's 96-byte
// lines and its 256-byte body; "No tracks yet" with none. Its red button,
// Bold within kDialogButtonTextW. The name's least room is printed.
void test_delete_dialog_fits() {
  using namespace uitext;
  const Vlw bold(kVlwSansBold16), small(kVlwSans13);
  const textfit::Font fb = viewOf(bold), fs = viewOf(small);
  TEST_ASSERT_EQUAL_INT(kDialogTitleW, dialog::kW - 32);
  const std::string wide24(playlistname::kMaxNameBytes, 'W');
  const std::string wide63(playlist::kNameBytes - 1, 'W');
  std::string cyr63, cjk63;
  while (cyr63.size() + 2 <= playlist::kNameBytes - 1) cyr63 += "\xD0\x96";  // Ж
  while (cjk63.size() + 3 <= playlist::kNameBytes - 1) cjk63 += "\xE6\x9B\xB2";  // 曲
  TEST_ASSERT_EQUAL_size_t(63, cjk63.size());
  const std::string names[] = {"Road trip", "Sunday morning coffee", "Saturday morning coffee", wide24, wide63, cyr63,
                               cjk63};
  int leastName = 1000;
  std::string nameAt;
  for (uistr::Lang l : kAllLangs) {
    if (!uistr::hasCatalogue(l)) continue;
    uistr::setLang(l);
    // The template's words: what comes before {0} and after it.
    char marked[96];
    uistr::trf(marked, sizeof(marked), S::playlist_delete_confirm_title, "\x01");
    const char* mark = strchr(marked, '\x01');
    TEST_ASSERT_NOT_NULL(mark);
    const std::string head(marked, static_cast<size_t>(mark - marked)), tail(mark + 1);
    char words[96];
    uistr::trf(words, sizeof(words), S::playlist_delete_confirm_title, "");
    const int nameRoom = kDialogTitleW - textfit::drawnWidth(fb, words);
    if (nameRoom < leastName) {
      leastName = nameRoom;
      nameAt = uistr::tag(l);
    }
    for (const std::string& name : names) {
      char t[96];
      const size_t len =
          librarytext::nameIn(fb, kDialogTitleW, S::playlist_delete_confirm_title, name.c_str(), t, sizeof(t));
      char msg[300];
      snprintf(msg, sizeof(msg), "%s: \"%s\" (head \"%s\", tail \"%s\")", uistr::tag(l), t, head.c_str(), tail.c_str());
      TEST_ASSERT_TRUE_MESSAGE(len < sizeof(t) - 1, msg);
      TEST_ASSERT_EQUAL_size_t_MESSAGE(strlen(t), len, msg);
      fits(bold, t, kDialogTitleW);
      // The words whole around the name.
      TEST_ASSERT_TRUE_MESSAGE(len >= head.size() + tail.size(), msg);
      TEST_ASSERT_TRUE_MESSAGE(strncmp(t, head.c_str(), head.size()) == 0, msg);
      TEST_ASSERT_TRUE_MESSAGE(strcmp(t + len - tail.size(), tail.c_str()) == 0, msg);
      const std::string shown(t + head.size(), len - head.size() - tail.size());
      if (bold.width(name.c_str()) <= nameRoom) {
        TEST_ASSERT_EQUAL_STRING_MESSAGE(name.c_str(), shown.c_str(), msg);  // whole when it fits
      } else {
        // Cut, at a character, with "…": what is left of the name begins it.
        const std::string ell = "\xE2\x80\xA6";
        TEST_ASSERT_TRUE_MESSAGE(shown.size() > ell.size() && shown.compare(shown.size() - ell.size(), ell.size(), ell) == 0,
                                 msg);
        TEST_ASSERT_TRUE_MESSAGE(name.compare(0, shown.size() - ell.size(), shown, 0, shown.size() - ell.size()) == 0,
                                 msg);
      }
    }
    // "Road trip" is whole in every language.
    char t[96], plain[96];
    librarytext::nameIn(fb, kDialogTitleW, S::playlist_delete_confirm_title, "Road trip", t, sizeof(t));
    uistr::trf(plain, sizeof(plain), S::playlist_delete_confirm_title, "Road trip");
    TEST_ASSERT_EQUAL_STRING(plain, t);
    // The body: at most 3 lines of 260 px, each in the Dialog's 96 bytes, the whole in its 256.
    for (uint32_t n : {1u, 2u, 3u, 12u, 21u, 99u, 999u, 1000u, 1234u, 4999u, 5000u}) {
      char body[256];
      const size_t len =
          uistr::trnf(body, sizeof(body), S::playlist_delete_confirm_body, n, uistr::grouped(n));
      TEST_ASSERT_TRUE(len < sizeof(body) - 1);
      char lines[4][160];
      const int nl = textfit::wrap(fs, body, len, dialog::kW - 32, 4, &lines[0][0], sizeof(lines[0]));
      char msg[300];
      snprintf(msg, sizeof(msg), "%s: \"%s\" in %d lines", uistr::tag(l), body, nl);
      TEST_ASSERT_TRUE_MESSAGE(nl >= 1 && nl <= 3, msg);
      for (int i = 0; i < nl; ++i) {
        fits(small, lines[i], dialog::kW - 32);
        TEST_ASSERT_TRUE_MESSAGE(strlen(lines[i]) < 96, msg);
      }
      TEST_ASSERT_NOT_NULL_MESSAGE(strstr(body, uistr::grouped(n).str()), msg);
    }
    // With none: "No tracks yet", one line.
    char lines[4][160];
    const char* none = uistr::tr(S::playlist_no_tracks);
    TEST_ASSERT_EQUAL_INT(1, textfit::wrap(fs, none, strlen(none), dialog::kW - 32, 4, &lines[0][0], sizeof(lines[0])));
    fits(small, none, dialog::kW - 32);
    // Its red button: Bold.
    const char* button = uistr::tr(S::playlist_delete_confirm_button);
    fits(bold, button, kDialogButtonTextW);
    TEST_ASSERT_TRUE(strlen(button) < 48);
  }
  uistr::setLang(uistr::Lang::En);
  char t[256];
  librarytext::nameIn(fb, kDialogTitleW, S::playlist_delete_confirm_title, "Road trip", t, 96);
  TEST_ASSERT_EQUAL_STRING("Delete Road trip?", t);
  uistr::trnf(t, sizeof(t), S::playlist_delete_confirm_body, 12, uistr::grouped(12));
  TEST_ASSERT_EQUAL_STRING("Its 12 tracks stay on the card; only the list goes.", t);
  uistr::trnf(t, sizeof(t), S::playlist_delete_confirm_body, 1, uistr::grouped(1));
  TEST_ASSERT_EQUAL_STRING("Its 1 track stays on the card; only the list goes.", t);
  TEST_ASSERT_EQUAL_STRING("Delete", uistr::tr(S::playlist_delete_confirm_button));
  printf("the Delete dialog: the name's least room in its title %d px (%s)\n", leastName, nameAt.c_str());
}

// ---- the hold sheets' split row ----

// The Library's long-press sheets' last row, "+ Queue | + Playlist…"
// (Sheet::renderRow()): each half's label centred in sheet::kSplitLabelW
// (the canvas's 144: 8 px clear of the half's edges), Body, else Small, in
// every language; and "+ Playlist…" is the button playlist.empty_lines
// tells to tap: its word (less the "…") is in that text.
void test_split_row_labels_fit() {
  const Vlw body(kVlwSans16), small(kVlwSans13);
  TEST_ASSERT_EQUAL_INT(144, sheet::kSplitLabelW);
  TEST_ASSERT_EQUAL_INT(160, sheet::kSplitX);
  int least = 1000;
  std::string leastAt, smallIn;
  for (uistr::Lang l : kAllLangs) {
    if (!uistr::hasCatalogue(l)) continue;
    uistr::setLang(l);
    for (S id : {S::library_action_queue, S::library_action_playlist}) {
      const char* label = uistr::tr(id);
      const Vlw& f = fitsIn(body, small, label, sheet::kSplitLabelW);
      if (&f == &small) smallIn += std::string(uistr::tag(l)) + " \"" + label + "\" ";
      if (sheet::kSplitLabelW - f.width(label) < least) {
        least = sheet::kSplitLabelW - f.width(label);
        leastAt = std::string(uistr::tag(l)) + " \"" + label + "\"";
      }
    }
    // Keep its word: the empty playlist's lines name the button.
    std::string word = uistr::tr(S::library_action_playlist);
    const std::string ellipsis = "\xE2\x80\xA6";
    TEST_ASSERT_TRUE(word.size() > ellipsis.size());
    TEST_ASSERT_EQUAL_STRING(ellipsis.c_str(), word.substr(word.size() - ellipsis.size()).c_str());
    word.resize(word.size() - ellipsis.size());
    char msg[300];
    snprintf(msg, sizeof(msg), "%s: \"%s\" isn't in \"%s\"", uistr::tag(l), word.c_str(),
             uistr::tr(S::playlist_empty_lines));
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(uistr::tr(S::playlist_empty_lines), word.c_str()), msg);
  }
  uistr::setLang(uistr::Lang::En);
  TEST_ASSERT_EQUAL_STRING("+ Playlist\xE2\x80\xA6", uistr::tr(S::library_action_playlist));
  printf("the split row: the least spare %d px (%s); Small in %s\n", least, leastAt.c_str(),
         smallIn.empty() ? "none" : smallIn.c_str());
}

// ---- the playlist picker's header ----

// The picker's header (Ui::drawHeader() with the ✕ at the left, no pill):
// its title (playlist.pick_title, Bold) from x 36 to 310,
// uitext::kPickTitleW; the item's line under it or beside it (Small, the
// same room), made for that room: a container's name and its count
// (librarytext::holdTitle(), the hold sheet's own form, the name cut and
// the count kept), a track's title at its most (63 bytes) with its count
// of 1 (library.hold_title's "one" form), the Queue's "5000 of 5000
// selected". In every language; each in the store's 128-byte label.
void test_picker_header_fits() {
  const Vlw bold(kVlwSansBold16), small(kVlwSans13);
  const textfit::Font f = viewOf(small);
  TEST_ASSERT_EQUAL_INT(274, uitext::kPickTitleW);
  const std::string track = "Lanterns Over the Water (Live at the Royal Albert Hall, Encore)";
  TEST_ASSERT_EQUAL_size_t(63, track.size());
  int leastTitle = 1000;
  std::string titleAt;
  for (uistr::Lang l : kAllLangs) {
    if (!uistr::hasCatalogue(l)) continue;
    uistr::setLang(l);
    const char* title = uistr::tr(S::playlist_pick_title);
    fits(bold, title, uitext::kPickTitleW);
    if (uitext::kPickTitleW - bold.width(title) < leastTitle) {
      leastTitle = uitext::kPickTitleW - bold.width(title);
      titleAt = std::string(uistr::tag(l)) + " \"" + title + "\"";
    }
    // A container's line, and a track's: the name cut, the count's whole rest (the message
    // with no name) ending it.
    const std::pair<const char*, uint32_t> items[] = {
        {"Sunday morning coffee", 99999}, {"Discovery", 14}, {track.c_str(), 1}, {track.c_str(), 5000}};
    for (const auto& it : items) {
      char t[128], rest[96];
      const size_t len = librarytext::holdTitle(f, uitext::kPickTitleW, it.first, it.second, t, sizeof(t));
      TEST_ASSERT_TRUE(len < sizeof(t) - 1);
      fits(small, t, uitext::kPickTitleW);
      uistr::trnf(rest, sizeof(rest), S::library_hold_title, it.second, "", it.second);
      char msg[300];
      snprintf(msg, sizeof(msg), "%s: \"%s\" doesn't end with \"%s\"", uistr::tag(l), t, rest);
      TEST_ASSERT_TRUE_MESSAGE(strlen(t) >= strlen(rest) && strcmp(t + strlen(t) - strlen(rest), rest) == 0, msg);
      if (it.first == track.c_str()) {
        TEST_ASSERT_NOT_NULL_MESSAGE(strstr(t, "\xE2\x80\xA6"), t);  // the title cut
      }
    }
    // From the Queue: the ticked tracks at the cap.
    char q[128];
    const size_t qlen = uistr::trnf(q, sizeof(q), S::queue_more_sheet_title, 5000, 5000, 5000);
    TEST_ASSERT_TRUE(qlen < sizeof(q) - 1);
    fits(small, q, uitext::kPickTitleW);
  }
  uistr::setLang(uistr::Lang::En);
  char t[128];
  librarytext::holdTitle(f, uitext::kPickTitleW, track.c_str(), 1, t, sizeof(t));
  const size_t len = strlen(t);
  TEST_ASSERT_TRUE_MESSAGE(len > 9 && strcmp(t + len - 9, ", 1 track") == 0, t);
  TEST_ASSERT_TRUE(strncmp(t, "Lanterns Over the Water", 23) == 0);
  librarytext::holdTitle(f, uitext::kPickTitleW, "Discovery", 14, t, sizeof(t));
  TEST_ASSERT_EQUAL_STRING("Discovery, 14 tracks", t);
  TEST_ASSERT_EQUAL_STRING("Add to playlist", uistr::tr(S::playlist_pick_title));
  printf("the picker's header: the title's least spare %d px (%s)\n", leastTitle, titleAt.c_str());
}

// ---- the playlists' toasts ----

namespace {

// "What: name" on the toast's two lines (Toast::show() with kLookTwoLines:
// split at the first ": " whatever its width), each line in `room`: the
// what in Small, the name in Body when it fits, else in Small. Returns the
// name's spare (Small's when Body doesn't fit). False: no split there.
int twoLines(const Vlw& body, const Vlw& small, const char* t, const char* name, int room) {
  const char* colon = strstr(t, ": ");
  char msg[200];
  snprintf(msg, sizeof(msg), "%s: \"%s\" has no \": \" (one line, cut)", uistr::tag(uistr::lang()), t);
  TEST_ASSERT_NOT_NULL_MESSAGE(colon, msg);
  const std::string what(t, static_cast<size_t>(colon - t));
  fits(small, what.c_str(), room);
  // The name is the whole second line.
  snprintf(msg, sizeof(msg), "%s: \"%s\": the second line isn't the name", uistr::tag(uistr::lang()), t);
  TEST_ASSERT_EQUAL_STRING_MESSAGE(name, colon + 2, msg);
  return room - fitsIn(body, small, name, room).width(name);
}

// A note with no buttons (Ui::warn(), toast()): one Body line from
// kToastTextX to kToastTextRight when it fits, else "what: the rest" on two
// (Toast::show()), each in the room.
void noteFits(const Vlw& body, const Vlw& small, const char* t) {
  const int room = uitext::kToastTextRight - uitext::kToastTextX;
  if (body.width(t) <= room) {
    fits(body, t, room);
    return;
  }
  const char* colon = strstr(t, ": ");
  char msg[200];
  snprintf(msg, sizeof(msg), "%s: \"%s\" is %d px in %d and has no \": \"", uistr::tag(uistr::lang()), t,
           body.width(t), room);
  TEST_ASSERT_NOT_NULL_MESSAGE(colon, msg);
  fits(small, std::string(t, static_cast<size_t>(colon - t)).c_str(), room);
  fitsIn(body, small, colon + 2, room);
}

}  // namespace

// The playlists' toasts in every language (Ui::playlistSaved(),
// playlistToast()): "Added 5000 tracks to" over the playlist's name, with
// View as the playlist glyph (two lines: the buttons as icons, the text to
// kToastCompactTextRight: 204 px); "Made" over the name, with View (from
// the Queue, no track kept) and without (a new empty one: no buttons,
// 284 px); each split at its ": ", the name the whole second line, in Body
// else Small. A typed name of 23 letters fits whole; the widest typed one
// (24 bytes of W's) is cut beside View and whole without. The notes on one
// line or split: "Name in use: Sunday morning coffee", "Playlists full: 200
// at most", "Couldn't save it to the card". An add that left some out:
// "Added 3 of 12 to" over the name, with View and Undo (as icons: the same
// 204 px), up to "5000 of 99999"; the add's amber notes, "Already in:
// Kitchen" and "Playlist full: 5000 tracks at most", on one line or split.
// A delete's and a rename's, "Deleted" and "Renamed to" over the name,
// with Undo alone (its icon: the text to 6 px before it, 254 px), the
// widest typed name cut there; a failed delete's note, "Couldn't delete it
// from the card". Each text in the toast's 128 bytes with a stored name of
// 63 (a computer's, or a rename's from it).
void test_playlist_toasts_place_two_lines() {
  using namespace uitext;
  const Vlw body(kVlwSans16), small(kVlwSans13);
  const int withView = kToastCompactTextRight - kToastTextX, alone = kToastTextRight - kToastTextX;
  const int withUndo = kToastUndoCX - 6 - kToastTextX;
  TEST_ASSERT_EQUAL_INT(204, withView);
  TEST_ASSERT_EQUAL_INT(284, alone);
  TEST_ASSERT_EQUAL_INT(254, withUndo);
  const std::string widest = "W" + std::string(playlistname::kMaxNameBytes - 1, 'w');
  const std::string stored(playlist::kNameBytes - 1, 'x');  // a stored name at its most (2c's rename)
  const char* const names[] = {"Saturday morning coffee", "Sunday morning coffee", "Road trip", "Kitchen"};
  TEST_ASSERT_EQUAL_size_t(23, strlen(names[0]));
  int least = 1000;
  std::string leastAt;
  auto note = [&](int spare, const char* t) {
    if (spare < least) {
      least = spare;
      leastAt = std::string(uistr::tag(uistr::lang())) + " \"" + t + "\"";
    }
  };
  int leastUndo = 1000;
  std::string leastUndoAt;
  auto noteUndo = [&](int spare, const char* t) {
    if (spare < leastUndo) {
      leastUndo = spare;
      leastUndoAt = std::string(uistr::tag(uistr::lang())) + " \"" + t + "\"";
    }
  };
  int widestCut = 0, leastNote = 1000;
  std::string leastNoteAt;
  for (uistr::Lang l : kAllLangs) {
    if (!uistr::hasCatalogue(l)) continue;
    uistr::setLang(l);
    char def[32];
    uistr::trf(def, sizeof(def), S::playlist_name_default, 401);  // a default name is a name too
    std::vector<const char*> all(std::begin(names), std::end(names));
    all.push_back(def);
    for (const char* name : all) {
      char t[128];
      for (uint32_t n : {1u, 2u, 5u, 22u, 5000u}) {
        uistr::trnf(t, sizeof(t), S::playlist_added_to, n, n, name);
        note(twoLines(body, small, t, name, withView), t);
      }
      uistr::trf(t, sizeof(t), S::playlist_made, name);
      note(twoLines(body, small, t, name, withView), t);
      twoLines(body, small, t, name, alone);
      uistr::trf(t, sizeof(t), S::playlist_name_taken, name);
      noteFits(body, small, t);
      // An add that left some out (View and Undo as icons: 204 px, as View alone).
      const std::pair<uint32_t, uint32_t> some[] = {{1, 2}, {3, 12}, {11, 12}, {4999, 5000}, {5000, 99999}};
      for (const auto& ask : some) {
        uistr::trnf(t, sizeof(t), S::playlist_added_some, ask.first, ask.first, ask.second, name);
        note(twoLines(body, small, t, name, withView), t);
      }
      uistr::trf(t, sizeof(t), S::playlist_already_in, name);
      noteFits(body, small, t);
      // A delete's and a rename's (Undo alone, its icon: 254 px).
      for (S id : {S::playlist_deleted, S::playlist_renamed}) {
        uistr::trf(t, sizeof(t), id, name);
        noteUndo(twoLines(body, small, t, name, withUndo), t);
      }
    }
    // The widest typed name: whole without View (Made, a new one; the taken note), cut beside it.
    char t[128];
    uistr::trf(t, sizeof(t), S::playlist_made, widest.c_str());
    const char* colon = strstr(t, ": ");
    TEST_ASSERT_NOT_NULL(colon);
    fits(small, std::string(t, static_cast<size_t>(colon - t)).c_str(), alone);
    fitsIn(body, small, widest.c_str(), alone);
    if (small.width(widest.c_str()) > withView) ++widestCut;
    uistr::trf(t, sizeof(t), S::playlist_name_taken, widest.c_str());
    noteFits(body, small, t);
    uistr::trf(t, sizeof(t), S::playlist_already_in, widest.c_str());
    noteFits(body, small, t);
    uistr::trf(t, sizeof(t), S::playlist_full, playlist::kMaxPlaylists);
    noteFits(body, small, t);
    uistr::trnf(t, sizeof(t), S::playlist_tracks_full, 5000, 5000);
    noteFits(body, small, t);
    noteFits(body, small, uistr::tr(S::playlist_not_saved));
    const char* notDeleted = uistr::tr(S::playlist_not_deleted);
    noteFits(body, small, notDeleted);
    if (alone - body.width(notDeleted) < leastNote) {
      leastNote = alone - body.width(notDeleted);
      leastNoteAt = std::string(uistr::tag(l)) + " \"" + notDeleted + "\"";
    }
    // The widest typed name beside Undo: the what whole, the name cut (Small 266 in 254).
    for (S id : {S::playlist_deleted, S::playlist_renamed}) {
      uistr::trf(t, sizeof(t), id, widest.c_str());
      const char* c = strstr(t, ": ");
      TEST_ASSERT_NOT_NULL_MESSAGE(c, t);
      fits(small, std::string(t, static_cast<size_t>(c - t)).c_str(), withUndo);
      TEST_ASSERT_EQUAL_STRING(widest.c_str(), c + 2);
      TEST_ASSERT_TRUE(small.width(widest.c_str()) > withUndo);
    }
    // The buffers: a stored name of 63 bytes whole in each text (Toast's text_[128], playlistSaved()'s t[128]).
    const size_t whole = stored.size();
    TEST_ASSERT_TRUE(uistr::trnf(t, sizeof(t), S::playlist_added_to, 5000, 5000, stored.c_str()) < sizeof(t) - 1);
    TEST_ASSERT_TRUE(strlen(t) >= whole && strcmp(t + strlen(t) - whole, stored.c_str()) == 0);
    TEST_ASSERT_TRUE(uistr::trf(t, sizeof(t), S::playlist_made, stored.c_str()) < sizeof(t) - 1);
    TEST_ASSERT_TRUE(uistr::trf(t, sizeof(t), S::playlist_name_taken, stored.c_str()) < sizeof(t) - 1);
    TEST_ASSERT_TRUE(uistr::trnf(t, sizeof(t), S::playlist_added_some, 5000, 5000, 99999, stored.c_str()) <
                     sizeof(t) - 1);
    TEST_ASSERT_TRUE(strlen(t) >= whole && strcmp(t + strlen(t) - whole, stored.c_str()) == 0);
    TEST_ASSERT_TRUE(uistr::trf(t, sizeof(t), S::playlist_already_in, stored.c_str()) < sizeof(t) - 1);
    for (S id : {S::playlist_deleted, S::playlist_renamed}) {
      TEST_ASSERT_TRUE(uistr::trf(t, sizeof(t), id, stored.c_str()) < sizeof(t) - 1);
      TEST_ASSERT_TRUE(strlen(t) >= whole && strcmp(t + strlen(t) - whole, stored.c_str()) == 0);
    }
  }
  uistr::setLang(uistr::Lang::En);
  char t[128];
  uistr::trnf(t, sizeof(t), S::playlist_added_to, 3, 3, "Road trip");
  TEST_ASSERT_EQUAL_STRING("Added 3 tracks to: Road trip", t);
  uistr::trnf(t, sizeof(t), S::playlist_added_to, 1, 1, "Road trip");
  TEST_ASSERT_EQUAL_STRING("Added 1 track to: Road trip", t);
  uistr::trf(t, sizeof(t), S::playlist_name_taken, "Kitchen");
  TEST_ASSERT_EQUAL_STRING("Name in use: Kitchen", t);
  uistr::trf(t, sizeof(t), S::playlist_full, playlist::kMaxPlaylists);
  TEST_ASSERT_EQUAL_STRING("Playlists full: 200 at most", t);
  uistr::trnf(t, sizeof(t), S::playlist_added_some, 3, 3, 12, "Road trip");
  TEST_ASSERT_EQUAL_STRING("Added 3 of 12 to: Road trip", t);
  uistr::trf(t, sizeof(t), S::playlist_already_in, "Kitchen");
  TEST_ASSERT_EQUAL_STRING("Already in: Kitchen", t);
  uistr::trnf(t, sizeof(t), S::playlist_tracks_full, 5000, 5000);
  TEST_ASSERT_EQUAL_STRING("Playlist full: 5000 tracks at most", t);
  uistr::trf(t, sizeof(t), S::playlist_deleted, "Road trip");
  TEST_ASSERT_EQUAL_STRING("Deleted: Road trip", t);
  uistr::trf(t, sizeof(t), S::playlist_renamed, "Road trip");
  TEST_ASSERT_EQUAL_STRING("Renamed to: Road trip", t);
  TEST_ASSERT_EQUAL_STRING("Couldn't delete it from the card", uistr::tr(S::playlist_not_deleted));
  printf("the playlists' toasts: the least spare beside View %d px (%s); the widest typed name cut beside View in %d "
         "language%s; beside Undo alone the least spare %d px (%s); a failed delete's note on one line, the least "
         "spare %d px (%s)\n",
         least, leastAt.c_str(), widestCut, widestCut == 1 ? "" : "s", leastUndo, leastUndoAt.c_str(), leastNote,
         leastNoteAt.c_str());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_name_pad_header_fits_every_language);
  RUN_TEST(test_name_pad_field_keeps_the_typed_end);
  RUN_TEST(test_name_pad_hits_on_both_panels);
  RUN_TEST(test_more_sheet_texts_fit);
  RUN_TEST(test_edit_header_fits);
  RUN_TEST(test_edit_bar_labels_fit);
  RUN_TEST(test_edit_more_sheet_fits);
  RUN_TEST(test_delete_dialog_fits);
  RUN_TEST(test_split_row_labels_fit);
  RUN_TEST(test_picker_header_fits);
  RUN_TEST(test_playlist_toasts_place_two_lines);
  return UNITY_END();
}
