// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// Host tests for a playlist's name (lib/core PlaylistName; the playlists
// step 2a): the name pad's typing rules (the canvas's, Library.dc.html:
// 732-739: a capital first, lowercase after, a space only after a
// character, 24 bytes, delete by code points, the hold's clear), the name
// trimmed, what the store writes, the "name in use" rule (ASCII case-blind,
// other bytes exact), the default name's number, the field's tail by code
// points; the name pad's header geometry (searchlayout::name) and the
// Playlists view's rooms (uitext's section heading and rows).
// Run: pio test -e native -f test_playlist_name
#include <unity.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "PlaylistName.h"
#include "PlaylistText.h"
#include "SearchLayout.h"
#include "TextFit.h"
#include "UiText.h"

namespace {

namespace pn = playlistname;
namespace sl = searchlayout;

constexpr int kA = 0;  // the letter keys: 'a' + k
int key(char c) { return c - 'a'; }

// Types `keys` ('a'-'z', ' ' the space, '<' delete) on buf; how many changed it.
int typeAll(char* buf, const char* keys) {
  int changed = 0;
  for (const char* k = keys; *k; ++k) {
    const int id = *k == ' ' ? sl::kSpaceKey : *k == '<' ? sl::kDeleteKey : key(*k);
    changed += pn::type(buf, id) ? 1 : 0;
  }
  return changed;
}

// "Playlist N", as the UI's catalogue would say it.
size_t playlistN(uint16_t n, char* out, size_t size, void* ctx) {
  (void)ctx;
  const int k = std::snprintf(out, size, "Playlist %u", static_cast<unsigned>(n));
  return k > 0 ? static_cast<size_t>(k) : 0;
}

// A listing of these names (ids 1, 2, ...).
struct Listing {
  std::vector<playlist::Entry> entries;
  playlist::Catalogue c;
  explicit Listing(const std::vector<std::string>& names) {
    for (size_t i = 0; i < names.size(); ++i) {
      playlist::Entry e;
      e.id = static_cast<uint32_t>(i + 1);
      std::snprintf(e.name, sizeof(e.name), "%s", names[i].c_str());
      entries.push_back(e);
    }
    c.count = static_cast<uint32_t>(entries.size());
    c.files = c.count;
    c.entries = entries.data();
  }
};

// The fixed-advance font: 8 px a code point, "…" 16.
int perCodePoint(void*, const char* s) {
  int w = 0;
  for (const char* p = s; *p;) {
    if (std::strncmp(p, "\xE2\x80\xA6", 3) == 0) {
      w += 16;
      p += 3;
      continue;
    }
    w += 8;
    ++p;
    while ((static_cast<unsigned char>(*p) & 0xC0) == 0x80) ++p;
  }
  return w;
}

}  // namespace

void setUp() {}
void tearDown() {}

// ---- typing ----

void test_first_letter_is_a_capital() {
  char buf[playlist::kNameBytes] = "";
  TEST_ASSERT_TRUE(pn::type(buf, key('k')));
  TEST_ASSERT_EQUAL_STRING("K", buf);
  TEST_ASSERT_TRUE(pn::type(buf, key('i')));
  TEST_ASSERT_EQUAL_STRING("Ki", buf);
  TEST_ASSERT_EQUAL_INT(5, typeAll(buf, "tchen"));
  TEST_ASSERT_EQUAL_STRING("Kitchen", buf);
  TEST_ASSERT_TRUE(pn::type(buf, kA));
  TEST_ASSERT_TRUE(pn::type(buf, key('z')));
  TEST_ASSERT_EQUAL_STRING("Kitchenaz", buf);
}

void test_letters_after_a_space_are_lowercase() {
  char buf[playlist::kNameBytes] = "";
  TEST_ASSERT_EQUAL_INT(9, typeAll(buf, "road trip"));
  TEST_ASSERT_EQUAL_STRING("Road trip", buf);  // "Road Trip" can't be typed
}

void test_space_rules() {
  char buf[playlist::kNameBytes] = "";
  TEST_ASSERT_FALSE(pn::type(buf, sl::kSpaceKey));  // none first
  TEST_ASSERT_EQUAL_STRING("", buf);
  TEST_ASSERT_EQUAL_INT(2, typeAll(buf, "a "));
  TEST_ASSERT_FALSE(pn::type(buf, sl::kSpaceKey));  // none twice
  TEST_ASSERT_EQUAL_STRING("A ", buf);
  // None at 24.
  buf[0] = 0;
  TEST_ASSERT_EQUAL_INT(24, typeAll(buf, "abcdefghijklmnopqrstuvwx"));
  TEST_ASSERT_FALSE(pn::type(buf, sl::kSpaceKey));
  TEST_ASSERT_EQUAL_UINT32(24, std::strlen(buf));
  // 23 and a space: the 24th byte.
  buf[23] = 0;
  TEST_ASSERT_TRUE(pn::type(buf, sl::kSpaceKey));
  TEST_ASSERT_EQUAL_UINT32(24, std::strlen(buf));
}

void test_24_bytes() {
  char buf[playlist::kNameBytes] = "";
  TEST_ASSERT_EQUAL_INT(24, typeAll(buf, "abcdefghijklmnopqrstuvwxyz"));  // y and z refused
  TEST_ASSERT_EQUAL_STRING("Abcdefghijklmnopqrstuvwx", buf);
  TEST_ASSERT_EQUAL_UINT32(pn::kMaxNameBytes, std::strlen(buf));
  // A prefilled rename past 24 bytes (2c): no letter goes on; delete still works.
  std::strcpy(buf, "A name of thirty-one bytes here");
  TEST_ASSERT_FALSE(pn::type(buf, key('a')));
  TEST_ASSERT_TRUE(pn::type(buf, sl::kDeleteKey));
  TEST_ASSERT_EQUAL_STRING("A name of thirty-one bytes her", buf);
}

void test_delete_steps_code_points() {
  char buf[playlist::kNameBytes] = "Caf\xC3\xA9 \xE2\x82\xAC";  // "Café €"
  TEST_ASSERT_TRUE(pn::type(buf, sl::kDeleteKey));
  TEST_ASSERT_EQUAL_STRING("Caf\xC3\xA9 ", buf);  // the 3-byte € whole
  TEST_ASSERT_TRUE(pn::type(buf, sl::kDeleteKey));
  TEST_ASSERT_TRUE(pn::type(buf, sl::kDeleteKey));
  TEST_ASSERT_EQUAL_STRING("Caf", buf);  // the 2-byte é whole
  // A code point of four bytes, and one at the start.
  std::strcpy(buf, "\xF0\x9F\x8E\xB5");
  TEST_ASSERT_TRUE(pn::type(buf, sl::kDeleteKey));
  TEST_ASSERT_EQUAL_STRING("", buf);
}

void test_delete_to_empty_brings_the_capital_back() {
  char buf[playlist::kNameBytes] = "";
  TEST_ASSERT_EQUAL_INT(2, typeAll(buf, "ab"));
  TEST_ASSERT_EQUAL_INT(2, typeAll(buf, "<<"));
  TEST_ASSERT_EQUAL_STRING("", buf);
  TEST_ASSERT_FALSE(pn::type(buf, sl::kDeleteKey));  // nothing left to delete
  TEST_ASSERT_TRUE(pn::type(buf, key('c')));
  TEST_ASSERT_EQUAL_STRING("C", buf);
}

void test_clear() {
  char buf[playlist::kNameBytes] = "Road trip";
  TEST_ASSERT_TRUE(pn::clear(buf));
  TEST_ASSERT_EQUAL_STRING("", buf);
  TEST_ASSERT_FALSE(pn::clear(buf));
  TEST_ASSERT_TRUE(pn::type(buf, key('x')));
  TEST_ASSERT_EQUAL_STRING("X", buf);
}

void test_type_refusals_return_false() {
  char buf[playlist::kNameBytes] = "Ab";
  TEST_ASSERT_FALSE(pn::type(buf, -1));
  TEST_ASSERT_FALSE(pn::type(buf, 28));
  TEST_ASSERT_FALSE(pn::type(buf, 1000));
  TEST_ASSERT_FALSE(pn::type(nullptr, key('a')));
  TEST_ASSERT_EQUAL_STRING("Ab", buf);
}

// ---- names ----

void test_trimmed() {
  char out[playlist::kNameBytes];
  TEST_ASSERT_EQUAL_UINT32(9, pn::trimmed("Road trip ", out, sizeof(out)));
  TEST_ASSERT_EQUAL_STRING("Road trip", out);
  TEST_ASSERT_EQUAL_UINT32(3, pn::trimmed("   Kit  ", out, sizeof(out)));
  TEST_ASSERT_EQUAL_STRING("Kit", out);
  TEST_ASSERT_EQUAL_UINT32(0, pn::trimmed("    ", out, sizeof(out)));
  TEST_ASSERT_EQUAL_STRING("", out);
  TEST_ASSERT_EQUAL_UINT32(0, pn::trimmed("", out, sizeof(out)));
  // A short buffer cuts at a character boundary.
  char shortOut[5];
  TEST_ASSERT_EQUAL_UINT32(2, pn::trimmed(" Ca\xC3\xA9s ", shortOut, 4));  // not through the é
  TEST_ASSERT_EQUAL_STRING("Ca", shortOut);
  TEST_ASSERT_EQUAL_UINT32(4, pn::trimmed(" Ca\xC3\xA9s ", shortOut, sizeof(shortOut)));
  TEST_ASSERT_EQUAL_STRING("Ca\xC3\xA9", shortOut);
}

void test_valid() {
  TEST_ASSERT_TRUE(pn::valid("Road trip"));
  TEST_ASSERT_TRUE(pn::valid("K"));
  TEST_ASSERT_TRUE(pn::valid("\xD0\x9F\xD0\xBB\xD0\xB5\xD0\xB9\xD0\xBB\xD0\xB8\xD1\x81\xD1\x82 5"));  // "Плейлист 5"
  TEST_ASSERT_FALSE(pn::valid(""));
  TEST_ASSERT_FALSE(pn::valid(nullptr));
  TEST_ASSERT_FALSE(pn::valid(" Road"));
  TEST_ASSERT_FALSE(pn::valid("Road "));
  TEST_ASSERT_FALSE(pn::valid("Ro\tad"));
  TEST_ASSERT_FALSE(pn::valid("Ro\x7F" "ad"));
  const std::string s63(63, 'a'), s64(64, 'a');
  TEST_ASSERT_TRUE(pn::valid(s63.c_str()));
  TEST_ASSERT_FALSE(pn::valid(s64.c_str()));
}

void test_same_name() {
  TEST_ASSERT_TRUE(pn::sameName("Road trip", "road TRIP"));
  TEST_ASSERT_TRUE(pn::sameName("Kitchen", "Kitchen"));
  TEST_ASSERT_FALSE(pn::sameName("Kitchen", "Kitchen "));
  TEST_ASSERT_FALSE(pn::sameName("Kitchen", "Kitche"));
  TEST_ASSERT_FALSE(pn::sameName("R\xC3\xB3" "ad trip", "Road trip"));  // non-ASCII differs
  TEST_ASSERT_TRUE(pn::sameName("\xC3\x89mile", "\xC3\x89MILE"));        // its ASCII letters case-blind
  TEST_ASSERT_FALSE(pn::sameName("\xC3\x89mile", "\xC3\xA9mile"));       // É and é: other bytes exact
  TEST_ASSERT_FALSE(pn::sameName("a", nullptr));
  TEST_ASSERT_TRUE(pn::sameName("", ""));
}

void test_default_number() {
  // 4 listed, none "Playlist 5": 5.
  Listing four({"Road trip", "Kitchen", "Gym", "Sleep"});
  TEST_ASSERT_EQUAL_UINT16(5, pn::defaultNumber(&four.c, playlistN, nullptr));
  // "playlist 5" listed: 6.
  Listing taken({"Road trip", "Kitchen", "Gym", "playlist 5"});
  TEST_ASSERT_EQUAL_UINT16(6, pn::defaultNumber(&taken.c, playlistN, nullptr));
  // "Playlist 5" and "Playlist 6" listed: 7.
  Listing two({"Road trip", "Kitchen", "Playlist 6", "Playlist 5"});
  TEST_ASSERT_EQUAL_UINT16(7, pn::defaultNumber(&two.c, playlistN, nullptr));
  // No listing: 1; an empty one: 1.
  TEST_ASSERT_EQUAL_UINT16(1, pn::defaultNumber(nullptr, playlistN, nullptr));
  Listing none({});
  TEST_ASSERT_EQUAL_UINT16(1, pn::defaultNumber(&none.c, playlistN, nullptr));
  // Every listed name a default from count + 1 on: still a free one.
  Listing all({"Playlist 4", "Playlist 5", "Playlist 6"});
  TEST_ASSERT_EQUAL_UINT16(7, pn::defaultNumber(&all.c, playlistN, nullptr));
}

void test_tail_from_steps_code_points() {
  textfit::Font font;
  font.width = perCodePoint;
  const int room = 186;  // the field's text room beside English's Save
  // Fits whole: 0.
  TEST_ASSERT_EQUAL_UINT32(0, pn::tailFrom(font, "Road trip", room));
  // 30 ASCII letters (240 px): "…" and 21 of them (16 + 168 = 184), one more would be 192.
  const std::string ascii = "Abcdefghijklmnopqrstuvwxyzabcd";
  size_t from = pn::tailFrom(font, ascii.c_str(), room);
  TEST_ASSERT_EQUAL_UINT32(9, from);
  TEST_ASSERT_TRUE(16 + perCodePoint(nullptr, ascii.c_str() + from) <= room);
  TEST_ASSERT_TRUE(16 + perCodePoint(nullptr, ascii.c_str() + from - 1) > room);
  // 30 Cyrillic letters, 2 bytes each: the same 21, from byte 18, never inside one.
  std::string cyr;
  for (int i = 0; i < 30; ++i) cyr += "\xD0\x96";
  from = pn::tailFrom(font, cyr.c_str(), room);
  TEST_ASSERT_EQUAL_UINT32(18, from);
  TEST_ASSERT_TRUE((static_cast<unsigned char>(cyr[from]) & 0xC0) != 0x80);
  TEST_ASSERT_TRUE(16 + perCodePoint(nullptr, cyr.c_str() + from) <= room);
  // Mixed widths of bytes: every start a character's.
  const std::string mixed = "a\xC3\xA9\xE2\x82\xAC\xF0\x9F\x8E\xB5" "bcdefghij";
  for (int r = 16; r < 120; r += 3) {
    from = pn::tailFrom(font, mixed.c_str(), r);
    TEST_ASSERT_TRUE((static_cast<unsigned char>(mixed[from]) & 0xC0) != 0x80);
  }
  // No tail fits: the last character's start (the draw cuts it).
  TEST_ASSERT_EQUAL_UINT32(ascii.size() - 1, pn::tailFrom(font, ascii.c_str(), 10));
}

// ---- the name pad's header ----

// The keys page's ‹ zone and rule, no magnifier: the text from x 44, the hint 2 px after the
// caret; Save at the count pill's place, as wide as its label and 12 px each side, its hit
// from its round end (or x 240), and the right edge.
void test_name_header_geometry() {
  namespace nm = sl::name;
  TEST_ASSERT_EQUAL_INT(44, nm::kTextX);
  TEST_ASSERT_EQUAL_INT(48, nm::kHintX);
  TEST_ASSERT_EQUAL_INT(68, nm::saveW(44));
  TEST_ASSERT_EQUAL_INT(246, nm::saveX(68));
  TEST_ASSERT_EQUAL_INT(210, sl::fieldW(68));
  TEST_ASSERT_EQUAL_INT(186, nm::textRoom(210));
  TEST_ASSERT_EQUAL_INT(185, nm::hintRoom(210));
  TEST_ASSERT_EQUAL_INT(44, nm::caretX(0));
  TEST_ASSERT_EQUAL_INT(75, nm::caretX(30));
  // The widest text that fits leaves its caret kFieldPad clear of the field's end.
  TEST_ASSERT_EQUAL_INT(sl::kFieldX + 210 - sl::kFieldPad, nm::caretX(nm::textRoom(210)) + sl::kCaretW);
  // The hint ends kFieldPad before the field's end too.
  TEST_ASSERT_EQUAL_INT(sl::kFieldX + 210 - sl::kFieldPad, nm::kHintX + nm::hintRoom(210));
  // Hits beside English's Save (x 246): ‹ to 55, nothing from 56, Save from 240.
  TEST_ASSERT_EQUAL_INT(sl::kHitBack, nm::hit(0, false, 246));
  TEST_ASSERT_EQUAL_INT(sl::kHitBack, nm::hit(55, false, 246));
  TEST_ASSERT_EQUAL_INT(sl::kHitNone, nm::hit(56, false, 246));
  TEST_ASSERT_EQUAL_INT(240, uitext::headerPillZoneX(246, false));
  TEST_ASSERT_EQUAL_INT(sl::kHitNone, nm::hit(239, false, 246));
  TEST_ASSERT_EQUAL_INT(sl::kHitPill, nm::hit(240, false, 246));
  TEST_ASSERT_EQUAL_INT(sl::kHitPill, nm::hit(319, false, 246));
  TEST_ASSERT_EQUAL_INT(sl::kHitPill, nm::hit(150, true, 246));  // the right edge
  // The bound: the widest Save (uitext::kNameSaveTextW) from x 214, hit from its round end, 227.
  const int widest = nm::saveX(nm::saveW(uitext::kNameSaveTextW));
  TEST_ASSERT_EQUAL_INT(214, widest);
  TEST_ASSERT_EQUAL_INT(227, uitext::headerPillZoneX(widest, false));
  TEST_ASSERT_EQUAL_INT(sl::kHitNone, nm::hit(226, false, widest));
  TEST_ASSERT_EQUAL_INT(sl::kHitPill, nm::hit(227, false, widest));
  TEST_ASSERT_TRUE(nm::textRoom(sl::fieldW(nm::saveW(uitext::kNameSaveTextW))) >= 150);
}

void test_section_heading_rooms() {
  TEST_ASSERT_EQUAL_INT(216, uitext::kSectionTitleW);
  TEST_ASSERT_EQUAL_INT(244, uitext::sectionTitleW(312));
  TEST_ASSERT_EQUAL_INT(252, uitext::sectionTitleW(320));
  TEST_ASSERT_EQUAL_INT(204, uitext::kPlaylistRowW);
  TEST_ASSERT_EQUAL_INT(uitext::kDiscTextX, uitext::kSectionTextX);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_first_letter_is_a_capital);
  RUN_TEST(test_letters_after_a_space_are_lowercase);
  RUN_TEST(test_space_rules);
  RUN_TEST(test_24_bytes);
  RUN_TEST(test_delete_steps_code_points);
  RUN_TEST(test_delete_to_empty_brings_the_capital_back);
  RUN_TEST(test_clear);
  RUN_TEST(test_type_refusals_return_false);
  RUN_TEST(test_trimmed);
  RUN_TEST(test_valid);
  RUN_TEST(test_same_name);
  RUN_TEST(test_default_number);
  RUN_TEST(test_tail_from_steps_code_points);
  RUN_TEST(test_name_header_geometry);
  RUN_TEST(test_section_heading_rooms);
  return UNITY_END();
}
