// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// Host unit tests for nvslayout: the NVS schema number's boot step, the
// resume point's versioned blob, the repeat mode's key, the UI's language
// (schema 3), Auto DJ's settings (schema 4), its mood filter (schema 5),
// "Touch when off" and the play log's ids (schema 6), the search keys and
// the equalizer (schema 7), the Library's view (schema 8).
// Run: pio test -e native
#include <unity.h>

#include <cstdint>
#include <cstring>

#include "MoodFilter.h"
#include "NvsLayout.h"
#include "RtcSync.h"
#include "SearchBoards.h"
#include "UiStrings.h"
#include "ViewTiles.h"

using nvslayout::SchemaStep;
using uistr::Lang;
using uistr::S;

void setUp() {}
void tearDown() {}

// Absent (fresh, or v0.5.0-beta.1's NVS): written, nothing migrated.
// The same: nothing. Older: migrated from it. Newer: left alone.
void test_schema_steps() {
  using A = SchemaStep::Action;
  SchemaStep s = nvslayout::schemaStep(false, 0);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::Write), static_cast<int>(s.action));
  TEST_ASSERT_EQUAL_UINT16(nvslayout::kCurrent, s.from);
  s = nvslayout::schemaStep(true, nvslayout::kCurrent);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::None), static_cast<int>(s.action));
  s = nvslayout::schemaStep(true, 1, 3);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::Migrate), static_cast<int>(s.action));
  TEST_ASSERT_EQUAL_UINT16(1, s.from);
  s = nvslayout::schemaStep(true, 0, 1);  // a corrupt 0 is older too: its migrate does nothing
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::Migrate), static_cast<int>(s.action));
  s = nvslayout::schemaStep(true, 2, 1);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::Newer), static_cast<int>(s.action));
  TEST_ASSERT_EQUAL_UINT16(2, s.from);
  TEST_ASSERT_EQUAL_UINT16(8, nvslayout::kCurrent);
  s = nvslayout::schemaStep(true, 1);  // a schema-1 unit (v0.5.0 to v0.6.0): migrated to 8
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::Migrate), static_cast<int>(s.action));
  TEST_ASSERT_EQUAL_UINT16(1, s.from);
  s = nvslayout::schemaStep(true, 2);  // a schema-2 unit (0.7.0 to 0.9.0): migrated to 8
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::Migrate), static_cast<int>(s.action));
  TEST_ASSERT_EQUAL_UINT16(2, s.from);
  s = nvslayout::schemaStep(true, 3);  // a schema-3 unit (0.10.0): migrated to 8
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::Migrate), static_cast<int>(s.action));
  TEST_ASSERT_EQUAL_UINT16(3, s.from);
  s = nvslayout::schemaStep(true, 4);  // a schema-4 unit (0.11.0 to 0.12.0): migrated to 8
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::Migrate), static_cast<int>(s.action));
  TEST_ASSERT_EQUAL_UINT16(4, s.from);
  s = nvslayout::schemaStep(true, 5);  // a schema-5 unit (PR #27's builds, 0.13.0): migrated to 8
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::Migrate), static_cast<int>(s.action));
  TEST_ASSERT_EQUAL_UINT16(5, s.from);
  s = nvslayout::schemaStep(true, 6);  // a schema-6 unit (0.14.0, 0.15.0): migrated to 8
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::Migrate), static_cast<int>(s.action));
  TEST_ASSERT_EQUAL_UINT16(6, s.from);
  s = nvslayout::schemaStep(true, 7);  // a schema-7 unit (0.16.0): migrated to 8
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::Migrate), static_cast<int>(s.action));
  TEST_ASSERT_EQUAL_UINT16(7, s.from);
  s = nvslayout::schemaStep(true, 8);  // this one's: as it is
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::None), static_cast<int>(s.action));
  s = nvslayout::schemaStep(true, 9);  // a later one's (a downgrade): left as it is
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::Newer), static_cast<int>(s.action));
  TEST_ASSERT_EQUAL_UINT16(9, s.from);
  s = nvslayout::schemaStep(true, 3, 2);  // 0.9.0 on a schema-3 NVS: left as it is
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::Newer), static_cast<int>(s.action));
  s = nvslayout::schemaStep(true, 4, 3);  // 0.10.0 on a schema-4 NVS: left as it is
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::Newer), static_cast<int>(s.action));
  TEST_ASSERT_EQUAL_UINT16(4, s.from);
  s = nvslayout::schemaStep(true, 5, 4);  // 0.12.0 on 0.13.0's NVS: left as it is
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::Newer), static_cast<int>(s.action));
  TEST_ASSERT_EQUAL_UINT16(5, s.from);
  s = nvslayout::schemaStep(true, 6, 5);  // 0.13.0 on 0.14.0's NVS: left as it is
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::Newer), static_cast<int>(s.action));
  TEST_ASSERT_EQUAL_UINT16(6, s.from);
  s = nvslayout::schemaStep(true, 7, 6);  // 0.15.0 on 0.16.0's NVS: left as it is
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::Newer), static_cast<int>(s.action));
  TEST_ASSERT_EQUAL_UINT16(7, s.from);
  s = nvslayout::schemaStep(true, 8, 7);  // 0.16.0 on this firmware's NVS: left as it is
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::Newer), static_cast<int>(s.action));
  TEST_ASSERT_EQUAL_UINT16(8, s.from);
  TEST_ASSERT_EQUAL_STRING("meta", nvslayout::kMetaNamespace);
  TEST_ASSERT_EQUAL_STRING("schema", nvslayout::kSchemaKey);  // (NVS keys: 15 characters at most)
}

QueueResume sample() {
  QueueResume r;
  r.valid = true;
  r.generation = 0x01020304;
  r.entry = -1;
  r.pathHash = 0xDEADBEEF;
  r.positionMs = 123456;
  r.durationMs = 245000;
  return r;
}

// With an MP3 anchor (docs/SEEK.md section 5.2).
QueueResume anchored() {
  QueueResume r = sample();
  ResumeAnchor& a = r.anchor;
  a.kind = ResumeAnchor::Kind::Mp3;
  a.exact = true;
  a.rate = 44100;
  a.sample = 0x0000000123456789ull;  // over 32 bits
  a.fileSize = 8737445;
  a.prerollByte = 2343590;
  a.frameByte = 2345678;
  a.skip = 517;
  a.frameHash = 0xCAFEF00D;
  return r;
}

void assertSame(const QueueResume& a, const QueueResume& b) {
  TEST_ASSERT_EQUAL(a.valid, b.valid);
  TEST_ASSERT_EQUAL_UINT32(a.generation, b.generation);
  TEST_ASSERT_EQUAL_INT32(a.entry, b.entry);
  TEST_ASSERT_EQUAL_UINT32(a.pathHash, b.pathHash);
  TEST_ASSERT_EQUAL_UINT32(a.positionMs, b.positionMs);
  TEST_ASSERT_EQUAL_UINT32(a.durationMs, b.durationMs);
  TEST_ASSERT_TRUE(a.anchor == b.anchor);
}

// Version 2 round trip, its layout byte by byte: every field of the anchor.
void test_resume_blob_v2() {
  uint8_t b[nvslayout::kResumeBytes];
  TEST_ASSERT_EQUAL_UINT32(64, nvslayout::encodeResume(anchored(), b));
  const uint8_t head[] = {2, 1, 1, 0, 0x04, 0x03, 0x02, 0x01, 0xFF, 0xFF, 0xFF, 0xFF, 0xEF, 0xBE, 0xAD, 0xDE};
  TEST_ASSERT_EQUAL_UINT8_ARRAY(head, b, sizeof(head));
  const uint8_t anchor[] = {
      0xA5, 0x52, 0x85, 0x00,  // 24: the file size, 8737445
      0x44, 0xAC, 0x00, 0x00,  // 28: the rate, 44100
      0x89, 0x67, 0x45, 0x23, 0x01, 0x00, 0x00, 0x00,  // 32: the sample (64 bits)
      0xA6, 0xC2, 0x23, 0x00,  // 40: the preroll byte, 2343590
      0xCE, 0xCA, 0x23, 0x00,  // 44: the frame byte, 2345678
      0x05, 0x02, 0x00, 0x00,  // 48: the skip, 517
      0x0D, 0xF0, 0xFE, 0xCA,  // 52: the frame hash
      0, 0, 0, 0, 0, 0, 0, 0,  // 56: reserved
  };
  TEST_ASSERT_EQUAL_UINT8_ARRAY(anchor, b + 24, sizeof(anchor));
  QueueResume r;
  TEST_ASSERT_TRUE(nvslayout::decodeResume(b, sizeof(b), &r));
  assertSame(anchored(), r);
  // No anchor: kind 0, the anchor's bytes zero, read back as none.
  TEST_ASSERT_EQUAL_UINT32(64, nvslayout::encodeResume(sample(), b));
  TEST_ASSERT_EQUAL_UINT8(0, b[1]);
  for (size_t i = 24; i < 64; ++i) TEST_ASSERT_EQUAL_UINT8(0, b[i]);
  TEST_ASSERT_TRUE(nvslayout::decodeResume(b, sizeof(b), &r));
  assertSame(sample(), r);
  TEST_ASSERT_FALSE(r.anchor.valid());
  // A FLAC anchor: its sample and its length's low bits; inexact kept.
  QueueResume f = anchored();
  f.anchor.kind = ResumeAnchor::Kind::Flac;
  f.anchor.exact = false;
  f.anchor.prerollByte = f.anchor.frameByte = f.anchor.skip = 0;
  nvslayout::encodeResume(f, b);
  TEST_ASSERT_EQUAL_UINT8(2, b[1]);
  TEST_ASSERT_EQUAL_UINT8(0, b[2]);
  TEST_ASSERT_TRUE(nvslayout::decodeResume(b, sizeof(b), &r));
  assertSame(f, r);
}

// Version 1 (v0.5.0's 24 bytes): still read, with no anchor.
void test_resume_blob_v1_still_read() {
  uint8_t b[nvslayout::kResumeV1Bytes] = {1, 0, 0, 0, 0x04, 0x03, 0x02, 0x01, 0xFF, 0xFF, 0xFF, 0xFF,
                                          0xEF, 0xBE, 0xAD, 0xDE, 0x40, 0xE2, 0x01, 0x00, 0x08, 0xBD, 0x03, 0x00};
  QueueResume r;
  r.anchor.kind = ResumeAnchor::Kind::Mp3;  // (overwritten)
  TEST_ASSERT_TRUE(nvslayout::decodeResume(b, sizeof(b), &r));
  assertSame(sample(), r);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(ResumeAnchor::Kind::None), static_cast<int>(r.anchor.kind));
}

// v0.5.0-beta.1's blob (its struct of five uint32/int32, written as is by
// the little-endian ESP32): still read after the update, with no anchor.
void test_resume_blob_v0_still_read() {
  struct OldBlob {
    uint32_t generation;
    int32_t entry;
    uint32_t pathHash;
    uint32_t positionMs;
    uint32_t durationMs;
  };
  static_assert(sizeof(OldBlob) == nvslayout::kResumeV0Bytes, "beta.1's blob was 20 bytes");
  const QueueResume s = sample();
  const OldBlob old{s.generation, s.entry, s.pathHash, s.positionMs, s.durationMs};
  uint8_t b[sizeof(old)];
  std::memcpy(b, &old, sizeof(old));  // (the host is little-endian, as the ESP32)
  QueueResume r;
  TEST_ASSERT_TRUE(nvslayout::decodeResume(b, sizeof(b), &r));
  assertSame(s, r);
}

// Anything else is no resume point, and leaves *out alone: a later version,
// a version-2 blob of the wrong size, version 1's byte on 64 bytes.
void test_resume_blob_unknown_is_ignored() {
  uint8_t b[nvslayout::kResumeBytes + 1];
  nvslayout::encodeResume(anchored(), b);
  QueueResume r;
  r.positionMs = 7;
  b[0] = 3;  // a later version
  TEST_ASSERT_FALSE(nvslayout::decodeResume(b, 64, &r));
  b[0] = 2;
  TEST_ASSERT_FALSE(nvslayout::decodeResume(b, 63, &r));
  TEST_ASSERT_FALSE(nvslayout::decodeResume(b, 65, &r));
  TEST_ASSERT_FALSE(nvslayout::decodeResume(b, 24, &r));  // version 2's byte on version 1's size
  b[0] = 1;
  TEST_ASSERT_FALSE(nvslayout::decodeResume(b, 64, &r));  // version 1's byte on version 2's size
  TEST_ASSERT_FALSE(nvslayout::decodeResume(b, 23, &r));
  TEST_ASSERT_FALSE(nvslayout::decodeResume(b, 0, &r));
  TEST_ASSERT_FALSE(r.valid);
  TEST_ASSERT_EQUAL_UINT32(7, r.positionMs);
}

// An Opus anchor (kind 3, docs/OPUS.md section 9): the FLAC model's fields
// (the sample, the size, the exact length's low bits in the frame hash,
// the byte fields 0), a round trip byte for byte; it is what
// oggopus::makeAnchor() makes and SeekIndex::anchorAt() gives for an Opus
// run, read back for oggopus::checkAnchor().
void test_resume_blob_opus_anchor() {
  QueueResume o = sample();
  ResumeAnchor& a = o.anchor;
  a.kind = ResumeAnchor::Kind::Opus;
  a.exact = true;
  a.rate = 48000;
  a.sample = 4075200;        // 84.9 s in
  a.fileSize = 3357890;
  a.frameHash = 10076160;    // the exact trimmed length (mStream's 3:30 transcode)
  uint8_t b[nvslayout::kResumeBytes];
  TEST_ASSERT_EQUAL_UINT32(64, nvslayout::encodeResume(o, b));
  TEST_ASSERT_EQUAL_UINT8(2, b[0]);
  TEST_ASSERT_EQUAL_UINT8(3, b[1]);  // the kind
  TEST_ASSERT_EQUAL_UINT8(1, b[2]);  // exact
  const uint8_t anchor[] = {
      0xC2, 0x3C, 0x33, 0x00,  // 24: the file size, 3357890
      0x80, 0xBB, 0x00, 0x00,  // 28: the rate, 48000
      0xC0, 0x2E, 0x3E, 0x00, 0x00, 0x00, 0x00, 0x00,  // 32: the sample, 4075200
      0, 0, 0, 0,              // 40: no preroll byte
      0, 0, 0, 0,              // 44: no frame byte
      0, 0, 0, 0,              // 48: no skip
      0x00, 0xC0, 0x99, 0x00,  // 52: the length, 10076160
      0, 0, 0, 0, 0, 0, 0, 0,  // 56: reserved
  };
  TEST_ASSERT_EQUAL_UINT8_ARRAY(anchor, b + 24, sizeof(anchor));
  QueueResume r;
  TEST_ASSERT_TRUE(nvslayout::decodeResume(b, sizeof(b), &r));
  assertSame(o, r);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(ResumeAnchor::Kind::Opus), static_cast<int>(r.anchor.kind));
  // 0.6.0's reader refused the whole blob on a kind above FLAC (its rule,
  // modelled here: `if (b[1] > 2) return false`), so a downgrade to it
  // from a pause saved on an Opus track finds no resume point, once: the
  // pattern SEEK.md section 5.2 documents for every blob version.
  auto oldRule = [](const uint8_t* blob, size_t n) { return n == 64 && blob[0] == 2 && blob[1] <= 2; };
  TEST_ASSERT_FALSE(oldRule(b, sizeof(b)));
  nvslayout::encodeResume(anchored(), b);  // (an MP3's anchor: read by both)
  TEST_ASSERT_TRUE(oldRule(b, sizeof(b)));
}

// A kind this firmware doesn't know (a later format's anchor, 4 and up)
// keeps the five words and drops the anchor: the point resumes by its
// second, as any anchor that fails its check does, instead of being lost
// as it was before Opus (the old rule above).
void test_resume_blob_unknown_kind_keeps_the_position() {
  uint8_t b[nvslayout::kResumeBytes];
  nvslayout::encodeResume(anchored(), b);
  b[1] = 4;  // no such kind
  QueueResume r;
  TEST_ASSERT_TRUE(nvslayout::decodeResume(b, sizeof(b), &r));
  QueueResume want = sample();  // the words, no anchor
  assertSame(want, r);
  TEST_ASSERT_TRUE(r.valid);
  TEST_ASSERT_FALSE(r.anchor.valid());
  TEST_ASSERT_EQUAL_UINT32(123456, r.positionMs);
  b[1] = 255;
  TEST_ASSERT_TRUE(nvslayout::decodeResume(b, sizeof(b), &r));
  assertSame(want, r);
  // The known kinds still read whole.
  for (uint8_t kind = 1; kind <= 3; ++kind) {
    b[1] = kind;
    TEST_ASSERT_TRUE(nvslayout::decodeResume(b, sizeof(b), &r));
    TEST_ASSERT_EQUAL_UINT8(kind, static_cast<uint8_t>(r.anchor.kind));
    TEST_ASSERT_EQUAL_UINT32(8737445, r.anchor.fileSize);
  }
}

// The blob gained its version 2 under schema 1 (its own version byte; every
// older version still read): no schema bump for that. A new key is a
// layout change: schema 2 is schema 1's keys and "queue"/"repeat", schema
// 3 schema 2's and "ui"/"lang", schema 4 schema 3's and the four of
// "autodj", schema 5 schema 4's and "autodj"/"moods", schema 6 schema 5's
// and "screen"/"touch_off", the three of "plays" and "clock"'s phase and
// set mark (PR #27's card transfer; its builds before it took schema 6
// wrote "plays" and the phase under 5: nvslayout's comment, and the matrix
// below), schema 7 schema 6's, "ui"/"search_keys" and "eq"/"setting" (the
// equalizer, merged after the search keys and before a release: it shares
// their number, as "touch_off", "plays" and "clock" share 6), released in
// 0.16.0; schema 8 schema 7's and "ui"/"lib_view" (the Library's view).
void test_the_schema_is_eight() {
  TEST_ASSERT_EQUAL_UINT16(8, nvslayout::kCurrent);
  TEST_ASSERT_EQUAL_UINT8(2, nvslayout::kResumeVersion);
  TEST_ASSERT_EQUAL_UINT32(64, nvslayout::kResumeMaxBytes);
}

// The equalizer as saved (schema 7): absent, or a word unpackSetting()
// refuses (0, a later firmware's preset or bits), is Off with a flat curve
// of their own; a valid word is itself. The keys fit NVS's 15 characters.
void test_eq_from_what_is_saved() {
  eqcurve::EqSetting bass;
  bass.preset = eqcurve::Preset::Bass;
  bass.custom.db[0] = 9;
  bass.custom.db[4] = -12;
  const uint32_t word = eqcurve::packSetting(bass);
  TEST_ASSERT_TRUE(nvslayout::eqFrom(true, word) == bass);
  const eqcurve::EqSetting off;
  TEST_ASSERT_TRUE(nvslayout::eqFrom(false, word) == off);  // (absent: whatever was read)
  TEST_ASSERT_TRUE(nvslayout::eqFrom(true, 0) == off);
  TEST_ASSERT_TRUE(nvslayout::eqFrom(true, (word & ~0xFu) | 9u) == off);  // a later firmware's preset
  TEST_ASSERT_TRUE(nvslayout::eqFrom(true, word | 0x80000000u) == off);   // ... or its bits
  TEST_ASSERT_TRUE(nvslayout::eqFrom(true, 0xFFFFFFFFu) == off);
  TEST_ASSERT_EQUAL_STRING("eq", nvslayout::kEqNamespace);
  TEST_ASSERT_EQUAL_STRING("setting", nvslayout::kEqSettingKey);
  TEST_ASSERT_TRUE(std::strlen(nvslayout::kEqNamespace) <= 15);
  TEST_ASSERT_TRUE(std::strlen(nvslayout::kEqSettingKey) <= 15);
}

// The repeat mode as saved: absent, or a value this firmware doesn't
// know, is Off; 0-2 are themselves. The key fits NVS's 15 characters.
void test_repeat_from_what_is_saved() {
  TEST_ASSERT_EQUAL_UINT8(0, nvslayout::repeatFrom(false, 0));
  TEST_ASSERT_EQUAL_UINT8(0, nvslayout::repeatFrom(false, 2));  // (absent: whatever was read)
  TEST_ASSERT_EQUAL_UINT8(0, nvslayout::repeatFrom(true, 0));
  TEST_ASSERT_EQUAL_UINT8(1, nvslayout::repeatFrom(true, 1));
  TEST_ASSERT_EQUAL_UINT8(2, nvslayout::repeatFrom(true, 2));
  TEST_ASSERT_EQUAL_UINT8(0, nvslayout::repeatFrom(true, 3));
  TEST_ASSERT_EQUAL_UINT8(0, nvslayout::repeatFrom(true, 255));
  TEST_ASSERT_EQUAL_STRING("repeat", nvslayout::kRepeatKey);
  TEST_ASSERT_TRUE(std::strlen(nvslayout::kRepeatKey) <= 15);
}

// "Touch when off" as saved: absent (every unit before schema 6), or a value
// this firmware doesn't know, is Nothing; 0-2 are themselves. The key fits
// NVS's 15 characters, and its namespace is the screen's.
void test_touch_when_off_from_what_is_saved() {
  TEST_ASSERT_EQUAL_UINT8(0, nvslayout::offTouchFrom(false, 0));
  TEST_ASSERT_EQUAL_UINT8(0, nvslayout::offTouchFrom(false, 2));  // (absent: whatever was read)
  TEST_ASSERT_EQUAL_UINT8(0, nvslayout::offTouchFrom(true, 0));
  TEST_ASSERT_EQUAL_UINT8(1, nvslayout::offTouchFrom(true, 1));
  TEST_ASSERT_EQUAL_UINT8(2, nvslayout::offTouchFrom(true, 2));
  TEST_ASSERT_EQUAL_UINT8(0, nvslayout::offTouchFrom(true, 3));
  TEST_ASSERT_EQUAL_UINT8(0, nvslayout::offTouchFrom(true, 255));
  TEST_ASSERT_EQUAL_STRING("screen", nvslayout::kScreenNamespace);
  TEST_ASSERT_EQUAL_STRING("touch_off", nvslayout::kOffTouchKey);
  TEST_ASSERT_TRUE(std::strlen(nvslayout::kOffTouchKey) <= 15);
  TEST_ASSERT_TRUE(std::strlen(nvslayout::kScreenNamespace) <= 15);
}

// The UI's language as saved: one of the ten by its tag; absent, or a tag
// this firmware hasn't (a later one's, after a downgrade), English. The
// keys fit NVS's 15 characters, and every tag its room.
void test_language_from_what_is_saved() {
  TEST_ASSERT_TRUE(nvslayout::langFrom(false, "de") == Lang::En);
  TEST_ASSERT_TRUE(nvslayout::langFrom(true, "de") == Lang::De);
  TEST_ASSERT_TRUE(nvslayout::langFrom(true, "zh") == Lang::Zh);
  TEST_ASSERT_TRUE(nvslayout::langFrom(true, "en") == Lang::En);
  TEST_ASSERT_TRUE(nvslayout::langFrom(true, "ko") == Lang::En);  // a later firmware's
  TEST_ASSERT_TRUE(nvslayout::langFrom(true, "DE") == Lang::En);  // tags as uistr::tag() writes them
  TEST_ASSERT_TRUE(nvslayout::langFrom(true, "") == Lang::En);
  TEST_ASSERT_TRUE(nvslayout::langFrom(true, nullptr) == Lang::En);
  for (unsigned i = 0; i < uistr::kLangs; ++i) {
    const Lang l = static_cast<Lang>(i);
    TEST_ASSERT_TRUE_MESSAGE(nvslayout::langFrom(true, uistr::tag(l)) == l, uistr::tag(l));
    TEST_ASSERT_TRUE(std::strlen(uistr::tag(l)) < nvslayout::kLangMaxBytes);
  }
  TEST_ASSERT_EQUAL_STRING("ui", nvslayout::kUiNamespace);
  TEST_ASSERT_EQUAL_STRING("lang", nvslayout::kLangKey);
  TEST_ASSERT_EQUAL_STRING("coach", nvslayout::kCoachKey);
}

// The first boot's picker: a fresh unit only (no language, the tips not
// seen); migrate() gives every older unit English before it can ask.
void test_language_picker_and_its_migration() {
  TEST_ASSERT_TRUE(nvslayout::langPickerDue(false, false));
  TEST_ASSERT_FALSE(nvslayout::langPickerDue(true, false));  // chosen (or an update's "en")
  TEST_ASSERT_FALSE(nvslayout::langPickerDue(false, true));  // the tips seen: not a fresh unit
  TEST_ASSERT_FALSE(nvslayout::langPickerDue(true, true));
  TEST_ASSERT_TRUE(nvslayout::migrateWritesLang(1, false));
  TEST_ASSERT_TRUE(nvslayout::migrateWritesLang(2, false));
  TEST_ASSERT_FALSE(nvslayout::migrateWritesLang(2, true));  // a downgrade left one: kept
  TEST_ASSERT_FALSE(nvslayout::migrateWritesLang(3, false));
  TEST_ASSERT_FALSE(nvslayout::migrateWritesLang(4, false));  // (the step to 4 writes nothing)
  TEST_ASSERT_FALSE(nvslayout::migrateWritesLang(5, false));  // (nor the step to 5)
  TEST_ASSERT_FALSE(nvslayout::migrateWritesLang(6, false));  // (nor the steps to 6 and 7)
}

// The search keys as saved (schema 7, "ui"/"search_keys"): absent (every
// unit before it), or a value this firmware doesn't know (a later one's
// keys, after a downgrade), is Letters; 0-3 are themselves, the numbers
// of searchboards::Board, whose clamp() reads a stored value the same
// way. The key fits NVS's 15 characters, in the UI's namespace beside the
// language and the tips' flag.
void test_search_keys_from_what_is_saved() {
  using searchboards::Board;
  TEST_ASSERT_EQUAL_UINT8(0, nvslayout::searchKeysFrom(false, 0));
  TEST_ASSERT_EQUAL_UINT8(0, nvslayout::searchKeysFrom(false, 2));  // (absent: whatever was read)
  TEST_ASSERT_EQUAL_UINT8(0, nvslayout::searchKeysFrom(true, 0));
  TEST_ASSERT_EQUAL_UINT8(1, nvslayout::searchKeysFrom(true, 1));
  TEST_ASSERT_EQUAL_UINT8(2, nvslayout::searchKeysFrom(true, 2));
  TEST_ASSERT_EQUAL_UINT8(3, nvslayout::searchKeysFrom(true, 3));
  TEST_ASSERT_EQUAL_UINT8(0, nvslayout::searchKeysFrom(true, 4));
  TEST_ASSERT_EQUAL_UINT8(0, nvslayout::searchKeysFrom(true, 255));
  TEST_ASSERT_EQUAL_INT(searchboards::kBoards, nvslayout::kSearchBoards);
  TEST_ASSERT_EQUAL_UINT8(0, static_cast<uint8_t>(Board::Letters));
  TEST_ASSERT_EQUAL_UINT8(1, static_cast<uint8_t>(Board::Phone));
  TEST_ASSERT_EQUAL_UINT8(2, static_cast<uint8_t>(Board::Smart));
  TEST_ASSERT_EQUAL_UINT8(3, static_cast<uint8_t>(Board::Qwerty));
  for (int v = 0; v < 256; ++v) {
    TEST_ASSERT_EQUAL_UINT8(searchboards::clamp(v), nvslayout::searchKeysFrom(true, static_cast<uint8_t>(v)));
  }
  TEST_ASSERT_EQUAL_UINT8(0, searchboards::clamp(-1));
  TEST_ASSERT_EQUAL_UINT8(0, searchboards::clamp(256));
  TEST_ASSERT_EQUAL_STRING("search_keys", nvslayout::kSearchKeysKey);
  TEST_ASSERT_TRUE(std::strlen(nvslayout::kSearchKeysKey) <= 15);
  const char* others[] = {nvslayout::kLangKey, nvslayout::kCoachKey};
  for (const char* k : others) TEST_ASSERT_TRUE(std::strcmp(nvslayout::kSearchKeysKey, k) != 0);
}

// The Library's view as saved (schema 8, "ui"/"lib_view"): absent (every
// unit before it), or a value this firmware doesn't know (a later one's
// view, after a downgrade: a 5th view, say), is Artists, every boot's view
// before the key; 0-3 are themselves (LibrarySegment: Artists, Albums,
// Folders, Playlists; lib/core/ViewTiles' segmentOf()). The key fits NVS's
// 15 characters, in the UI's namespace, apart from its other keys.
void test_library_view_from_what_is_saved() {
  TEST_ASSERT_EQUAL_UINT8(0, nvslayout::libraryViewFrom(false, 0));
  TEST_ASSERT_EQUAL_UINT8(0, nvslayout::libraryViewFrom(false, 2));  // (absent: whatever was read)
  TEST_ASSERT_EQUAL_UINT8(0, nvslayout::libraryViewFrom(true, 0));
  TEST_ASSERT_EQUAL_UINT8(1, nvslayout::libraryViewFrom(true, 1));
  TEST_ASSERT_EQUAL_UINT8(2, nvslayout::libraryViewFrom(true, 2));
  TEST_ASSERT_EQUAL_UINT8(3, nvslayout::libraryViewFrom(true, 3));
  TEST_ASSERT_EQUAL_UINT8(0, nvslayout::libraryViewFrom(true, 4));
  TEST_ASSERT_EQUAL_UINT8(0, nvslayout::libraryViewFrom(true, 255));
  for (int v = 0; v < 256; ++v) {
    TEST_ASSERT_EQUAL_UINT8(v < 4 ? v : 0, nvslayout::libraryViewFrom(true, static_cast<uint8_t>(v)));
  }
  TEST_ASSERT_EQUAL_UINT8(4, nvslayout::kLibraryViews);
  for (int v = 0; v < nvslayout::kLibraryViews; ++v) TEST_ASSERT_TRUE(viewtiles::slotOf(v) >= 0);
  TEST_ASSERT_EQUAL_INT(-1, viewtiles::slotOf(nvslayout::kLibraryViews));
  TEST_ASSERT_EQUAL_STRING("lib_view", nvslayout::kLibraryViewKey);
  TEST_ASSERT_TRUE(std::strlen(nvslayout::kLibraryViewKey) <= 15);
  const char* others[] = {nvslayout::kLangKey, nvslayout::kCoachKey, nvslayout::kSearchKeysKey};
  for (const char* k : others) TEST_ASSERT_TRUE(std::strcmp(nvslayout::kLibraryViewKey, k) != 0);
}

// Each board's words (Output > Search keys: its pill and its line) and its
// name in the log, each board its own; a number past the boards has
// Letters'.
void test_search_boards_words() {
  const S labels[] = {S::settings_search_keys_letters, S::settings_search_keys_phone,
                      S::settings_search_keys_smart, S::settings_search_keys_qwerty};
  const S subs[] = {S::settings_search_keys_letters_sub, S::settings_search_keys_phone_sub,
                    S::settings_search_keys_smart_sub, S::settings_search_keys_qwerty_sub};
  const char* names[] = {"Letters", "Phone", "Smart", "QWERTY"};
  for (int b = 0; b < searchboards::kBoards; ++b) {
    const uint8_t n = static_cast<uint8_t>(b);
    TEST_ASSERT_TRUE(searchboards::label(n) == labels[b]);
    TEST_ASSERT_TRUE(searchboards::sub(n) == subs[b]);
    TEST_ASSERT_EQUAL_STRING(names[b], searchboards::name(n));
  }
  TEST_ASSERT_TRUE(searchboards::label(4) == S::settings_search_keys_letters);
  TEST_ASSERT_TRUE(searchboards::sub(255) == S::settings_search_keys_letters_sub);
  TEST_ASSERT_EQUAL_STRING("Letters", searchboards::name(7));
  // The words in English (the other languages draw English's until their
  // catalogues have them).
  TEST_ASSERT_EQUAL_STRING("Phone", uistr::tr(searchboards::label(1)));
  TEST_ASSERT_EQUAL_STRING("QWERTY", uistr::tr(searchboards::label(3)));
  TEST_ASSERT_EQUAL_STRING("Search keys", uistr::tr(S::settings_search_keys));
}

// Auto DJ's settings as saved (schema 4): absent, each key's default (off,
// Follow the vibe, 55 %, both matches off: the user's D2); a value this
// firmware doesn't take (a later one's), that key's default; the match
// bits each on their own, other bits ignored. What autoDjTo() writes reads
// back the same. The names fit NVS's 15 characters.
void test_auto_dj_from_what_is_saved() {
  using nvslayout::AutoDjSaved;
  using nvslayout::AutoDjStored;
  const AutoDjSaved none = nvslayout::autoDjFrom(AutoDjStored());
  TEST_ASSERT_FALSE(none.on);
  TEST_ASSERT_EQUAL_UINT8(0, none.mode);
  TEST_ASSERT_EQUAL_UINT8(55, none.floorPct);
  TEST_ASSERT_FALSE(none.matchTempo);  // D2: BPM continuity off
  TEST_ASSERT_FALSE(none.matchKey);    // D2: Harmonic mixing off
  // Absent keys, whatever was read into them.
  AutoDjStored junk;
  junk.on = 1;
  junk.mode = 1;
  junk.floor = 70;
  junk.match = 3;
  const AutoDjSaved j = nvslayout::autoDjFrom(junk);
  TEST_ASSERT_FALSE(j.on);
  TEST_ASSERT_EQUAL_UINT8(0, j.mode);
  TEST_ASSERT_EQUAL_UINT8(55, j.floorPct);
  TEST_ASSERT_FALSE(j.matchTempo || j.matchKey);
  // Each key.
  AutoDjStored st;
  st.haveOn = st.haveMode = st.haveFloor = st.haveMatch = true;
  st.on = 1;
  st.mode = 1;
  st.floor = 65;
  st.match = 1;
  AutoDjSaved a = nvslayout::autoDjFrom(st);
  TEST_ASSERT_TRUE(a.on);
  TEST_ASSERT_EQUAL_UINT8(1, a.mode);
  TEST_ASSERT_EQUAL_UINT8(65, a.floorPct);
  TEST_ASSERT_TRUE(a.matchTempo);
  TEST_ASSERT_FALSE(a.matchKey);
  st.match = 2;
  a = nvslayout::autoDjFrom(st);
  TEST_ASSERT_FALSE(a.matchTempo);
  TEST_ASSERT_TRUE(a.matchKey);
  st.match = 0xFC;  // a later firmware's bits only
  a = nvslayout::autoDjFrom(st);
  TEST_ASSERT_FALSE(a.matchTempo || a.matchKey);
  // Values this firmware doesn't take.
  st.on = 2;
  st.mode = 2;
  st.floor = 80;
  a = nvslayout::autoDjFrom(st);
  TEST_ASSERT_FALSE(a.on);
  TEST_ASSERT_EQUAL_UINT8(0, a.mode);
  TEST_ASSERT_EQUAL_UINT8(55, a.floorPct);
  const uint8_t floors[] = {0, 50, 54, 56, 62, 74, 76, 255};
  for (uint8_t f : floors) {
    st.floor = f;
    TEST_ASSERT_EQUAL_UINT8(55, nvslayout::autoDjFrom(st).floorPct);
    TEST_ASSERT_FALSE(nvslayout::autoDjFloorValid(f));
  }
  for (uint8_t f = 55; f <= 75; f += 5) {
    st.floor = f;
    TEST_ASSERT_EQUAL_UINT8(f, nvslayout::autoDjFrom(st).floorPct);
    TEST_ASSERT_TRUE(nvslayout::autoDjFloorValid(f));
  }
  // Round trips: every combination.
  for (int on = 0; on < 2; ++on)
    for (uint8_t mode = 0; mode < 2; ++mode)
      for (uint8_t f = 55; f <= 75; f += 5)
        for (int m = 0; m < 4; ++m) {
          AutoDjSaved w;
          w.on = on != 0;
          w.mode = mode;
          w.floorPct = f;
          w.matchTempo = (m & 1) != 0;
          w.matchKey = (m & 2) != 0;
          const AutoDjStored out = nvslayout::autoDjTo(w);
          TEST_ASSERT_TRUE(out.haveOn && out.haveMode && out.haveFloor && out.haveMatch);
          const AutoDjSaved r = nvslayout::autoDjFrom(out);
          TEST_ASSERT_EQUAL(w.on, r.on);
          TEST_ASSERT_EQUAL_UINT8(w.mode, r.mode);
          TEST_ASSERT_EQUAL_UINT8(w.floorPct, r.floorPct);
          TEST_ASSERT_EQUAL(w.matchTempo, r.matchTempo);
          TEST_ASSERT_EQUAL(w.matchKey, r.matchKey);
        }
  AutoDjSaved odd;
  odd.floorPct = 62;  // (nothing sets it: written as the default)
  odd.mode = 7;
  odd.moods = 0x800;
  TEST_ASSERT_EQUAL_UINT8(55, nvslayout::autoDjTo(odd).floor);
  TEST_ASSERT_EQUAL_UINT8(0, nvslayout::autoDjTo(odd).mode);
  TEST_ASSERT_EQUAL_HEX16(0, nvslayout::autoDjTo(odd).moods);
  TEST_ASSERT_EQUAL_STRING("autodj", nvslayout::kAutoDjNamespace);
  TEST_ASSERT_EQUAL_STRING("on", nvslayout::kAutoDjOnKey);
  TEST_ASSERT_EQUAL_STRING("mode", nvslayout::kAutoDjModeKey);
  TEST_ASSERT_EQUAL_STRING("floor", nvslayout::kAutoDjFloorKey);
  TEST_ASSERT_EQUAL_STRING("match", nvslayout::kAutoDjMatchKey);
  const char* names[] = {nvslayout::kAutoDjNamespace, nvslayout::kAutoDjOnKey,    nvslayout::kAutoDjModeKey,
                         nvslayout::kAutoDjFloorKey,   nvslayout::kAutoDjMatchKey, nvslayout::kAutoDjMoodsKey};
  for (const char* n : names) TEST_ASSERT_TRUE(std::strlen(n) <= 15);
}

// Auto DJ's mood filter as saved (schema 5; docs/MOOD-FILTERS.md 4.6, 5.4):
// "moods", a u16. Absent, or a q moodfilter::valid() refuses (a bit above
// 10, voice 3, level 3: a later firmware's, or junk), no filter; any valid q
// is itself, a level alone included (it filters nothing, but is the
// listener's level). What autoDjTo() writes reads back the same: each of
// the 1,152 valid q itself, any other value none; every key is written.
void test_auto_dj_mood_filter_from_what_is_saved() {
  using nvslayout::AutoDjSaved;
  using nvslayout::AutoDjStored;
  TEST_ASSERT_EQUAL_STRING("moods", nvslayout::kAutoDjMoodsKey);
  TEST_ASSERT_EQUAL_HEX16(0, nvslayout::autoDjFrom(AutoDjStored()).moods);
  AutoDjStored st;
  st.moods = 0x127;  // (absent: whatever was read)
  TEST_ASSERT_EQUAL_HEX16(0, nvslayout::autoDjFrom(st).moods);
  st.haveMoods = true;
  TEST_ASSERT_EQUAL_HEX16(0x127, nvslayout::autoDjFrom(st).moods);
  const uint16_t invalid[] = {0x800, 0x8127, 0xFFFF, 0x030, 0x0B0, 0x600, 0x7FF, 0x1000};
  for (uint16_t q : invalid) {
    st.moods = q;
    TEST_ASSERT_EQUAL_HEX16_MESSAGE(0, nvslayout::autoDjFrom(st).moods, "an invalid q");
  }
  st.moods = 0x200;  // Strict alone
  TEST_ASSERT_EQUAL_HEX16(0x200, nvslayout::autoDjFrom(st).moods);
  // The other keys don't move it, nor it them.
  st.haveOn = st.haveFloor = true;
  st.on = 1;
  st.floor = 70;
  const AutoDjSaved a = nvslayout::autoDjFrom(st);
  TEST_ASSERT_TRUE(a.on);
  TEST_ASSERT_EQUAL_UINT8(70, a.floorPct);
  TEST_ASSERT_EQUAL_HEX16(0x200, a.moods);
  int valid = 0;
  for (uint32_t q = 0; q < 0x10000; ++q) {
    AutoDjSaved w;
    w.moods = static_cast<uint16_t>(q);
    const AutoDjStored out = nvslayout::autoDjTo(w);
    TEST_ASSERT_TRUE(out.haveOn && out.haveMode && out.haveFloor && out.haveMatch && out.haveMoods);
    const bool ok = moodfilter::valid(w.moods);
    valid += ok;
    TEST_ASSERT_EQUAL_HEX16(ok ? q : 0, out.moods);
    TEST_ASSERT_EQUAL_HEX16(ok ? q : 0, nvslayout::autoDjFrom(out).moods);
  }
  TEST_ASSERT_EQUAL_INT(4 * 4 * 3 * 8 * 3, valid);  // valence, energy, voice, tags, level
}

// The play log's ids as saved (schema 6; docs/METADATA.md 2.20.4): no
// epoch (absent, or 0) is none, whatever seq and boot count are there (a
// new epoch cut after them: they are its 0s, or stale); with one, its seq
// and boot count, each absent 0. The names fit NVS's 15 characters.
void test_the_play_logs_ids_from_what_is_saved() {
  using nvslayout::PlaysIds;
  using nvslayout::PlaysStored;
  PlaysStored s;
  PlaysIds p = nvslayout::playsFrom(s);
  TEST_ASSERT_EQUAL_UINT64(0, p.epoch);
  s.haveSeq = s.haveBoots = true;
  s.seq = 41;
  s.boots = 3;
  p = nvslayout::playsFrom(s);  // (no epoch: a new one, from 0)
  TEST_ASSERT_EQUAL_UINT64(0, p.epoch);
  TEST_ASSERT_EQUAL_UINT32(0, p.seq);
  TEST_ASSERT_EQUAL_UINT32(0, p.boots);
  s.haveEpoch = true;
  s.epoch = 0;
  TEST_ASSERT_EQUAL_UINT64(0, nvslayout::playsFrom(s).epoch);
  s.epoch = 0xF0E1D2C3B4A59687ull;
  p = nvslayout::playsFrom(s);
  TEST_ASSERT_EQUAL_UINT64(0xF0E1D2C3B4A59687ull, p.epoch);
  TEST_ASSERT_EQUAL_UINT32(41, p.seq);
  TEST_ASSERT_EQUAL_UINT32(3, p.boots);
  s.haveSeq = false;
  TEST_ASSERT_EQUAL_UINT32(0, nvslayout::playsFrom(s).seq);
  TEST_ASSERT_EQUAL_UINT32(3, nvslayout::playsFrom(s).boots);
  TEST_ASSERT_EQUAL_STRING("plays", nvslayout::kPlaysNamespace);
  const char* names[] = {nvslayout::kPlaysNamespace, nvslayout::kPlaysEpochKey, nvslayout::kPlaysSeqKey,
                         nvslayout::kPlaysBootsKey};
  for (const char* n : names) TEST_ASSERT_TRUE(std::strlen(n) <= 15);
  // A namespace of its own, never another's.
  TEST_ASSERT_TRUE(std::strcmp(nvslayout::kPlaysNamespace, nvslayout::kAutoDjNamespace) != 0);
  TEST_ASSERT_TRUE(std::strcmp(nvslayout::kPlaysNamespace, nvslayout::kUiNamespace) != 0);
  TEST_ASSERT_TRUE(std::strcmp(nvslayout::kPlaysNamespace, nvslayout::kMetaNamespace) != 0);
}

// The RTC's phase (schema 6; docs/HOST-STATUS.md "@time"): a
// namespace of its own, the names within NVS's 15 characters. (What a
// stored value means, absent or out of range: test_rtc_sync's
// test_phase_from.)
void test_the_clocks_phase_names() {
  TEST_ASSERT_EQUAL_STRING("clock", nvslayout::kClockNamespace);
  TEST_ASSERT_EQUAL_STRING("phase", nvslayout::kClockPhaseKey);
  TEST_ASSERT_TRUE(std::strlen(nvslayout::kClockNamespace) <= 15);
  TEST_ASSERT_TRUE(std::strlen(nvslayout::kClockPhaseKey) <= 15);
  const char* others[] = {nvslayout::kPlaysNamespace, nvslayout::kAutoDjNamespace, nvslayout::kUiNamespace,
                          nvslayout::kMetaNamespace};
  for (const char* n : others) TEST_ASSERT_TRUE(std::strcmp(nvslayout::kClockNamespace, n) != 0);
}

// "clock"/"set" (schema 6, with the phase): whether the time in the RTC is
// one this player set. Its name; and the rule the boot reads it by: the
// mark there and 1, or a phase kept (written only after a @time's write
// was taken; PR #27's builds kept one and no mark). Neither: the chip's
// time is the factory's or another firmware's, and isn't believed.
void test_the_clocks_set_mark() {
  TEST_ASSERT_EQUAL_STRING("set", nvslayout::kClockSetKey);
  TEST_ASSERT_TRUE(std::strlen(nvslayout::kClockSetKey) <= 15);
  TEST_ASSERT_TRUE(std::strcmp(nvslayout::kClockSetKey, nvslayout::kClockPhaseKey) != 0);
  TEST_ASSERT_EQUAL_UINT8(1, nvslayout::kClockSet);
  TEST_ASSERT_FALSE(nvslayout::clockOursFrom(false, 0, false));  // a new unit, 0.13.0's, an NVS erase
  TEST_ASSERT_FALSE(nvslayout::clockOursFrom(false, 1, false));  // (no key: its value is nothing)
  TEST_ASSERT_TRUE(nvslayout::clockOursFrom(true, 1, false));    // set here, no phase (its tick not caught)
  TEST_ASSERT_TRUE(nvslayout::clockOursFrom(true, 1, true));     // set here, its phase kept
  TEST_ASSERT_TRUE(nvslayout::clockOursFrom(false, 0, true));    // PR #27's builds: the phase alone
  TEST_ASSERT_FALSE(nvslayout::clockOursFrom(true, 0, false));   // a value this firmware doesn't write
  TEST_ASSERT_FALSE(nvslayout::clockOursFrom(true, 2, false));   // ... a later one's
  TEST_ASSERT_TRUE(nvslayout::clockOursFrom(true, 2, true));
}

// The migration matrix: every unit this firmware can boot on, and what
// the boot keeps of each. The Opus work added the resume blob's kind 3
// under schema 1 (a blob's kinds are its own version's business, no
// bump), and the queue modes moved the schema to 2 for "queue"/"repeat";
// a unit may have run either build before this one, or 0.6.0, or 0.9.0
// (schema 2), or 0.10.0 (schema 3), or 0.11.0 to 0.12.0 (schema 4), or PR
// #27's card transfer builds before it took schema 6 (schema 5, with
// "plays" and "clock", without "moods"), or 0.13.0 (schema 5), or 0.14.0
// to 0.15.0 or the letter grid's builds (PR #82, before the setting:
// schema 6), or 0.16.0 or main's builds before the equalizer (schema 7),
// or a later firmware (schema 9: a downgrade to this one), or none; schema
// 3 added "ui"/"lang", schema 4 "autodj", schema 5 "autodj"/"moods",
// schema 6 "screen"/"touch_off", "plays" and "clock", schema 7
// "ui"/"search_keys" and "eq"/"setting", schema 8 "ui"/"lib_view". The
// schema's step, the repeat mode, the resume point, the UI's language,
// Auto DJ's settings, "Touch when off", the play log's ids, the RTC's
// phase, the search keys, the equalizer and the Library's view, as the
// boot reads them (NvsSchema::check(),
// QueueStore::loadRepeat() and loadResume(), app/UiLang, app/AutoDjStore,
// app/ScreenControl, app/PlayHistory, app/BoardClock, main.cpp's search
// keys, app/EqSettings, Ui::begin()'s view): the resume
// point survives whole on every row, the mode where a unit had one, every
// unit but a fresh one is in English with no language picker unless it
// chose a language, Auto DJ is off with its defaults unless a firmware
// with it saved it, with no mood filter unless 0.13.0 or later saved one,
// a touch on the off screen does nothing unless 0.14.0 or later saved
// another choice, and the play log keeps its epoch and the clock its phase
// where 0.14.0 or later or one of PR #27's builds left them (every other
// unit draws an epoch at its first boot here, and has no phase until a
// @time); the RTC's time is this player's where 0.14.0 or later marked it
// or such a build kept a phase, and nobody's on every other unit (0.13.0's
// and older, a new one), whose clock is unset until a @time; the search
// types on the letter grid unless 0.16.0 or later saved other keys; the
// equalizer is off unless 0.16.0 or later saved a setting it can read (a
// build of main from before the equalizer wrote 7 too, with no "eq": off);
// and the Library opens on Artists unless this firmware saved a view it
// knows.
void test_migration_matrix() {
  using A = SchemaStep::Action;
  using Kind = ResumeAnchor::Kind;
  struct Unit {
    const char* ran;
    bool haveSchema;
    uint16_t schema;
    bool haveRepeat;
    uint8_t repeat;
    Kind kind;  // its saved resume point's anchor
    const char* lang;  // "ui"/"lang" (nullptr: none)
    bool coachSeen;    // "ui"/"coach"
    A want;
    uint8_t wantRepeat;
    Lang wantLang;
    bool wantPicker;  // the first boot's language picker shows
    nvslayout::AutoDjStored dj;      // "autodj" (schema 4; none before it)
    nvslayout::AutoDjSaved wantDj;   // what the boot reads of it (app/AutoDjStore)
    // "screen"/"touch_off" (schema 6; none before it) and what the boot
    // reads of it (app/ScreenControl): left out, none, so Nothing.
    bool haveTouch = false;
    uint8_t touch = 0;
    uint8_t wantTouch = 0;
    // "plays" (schema 6, and PR #27's builds under 5; none before them)
    // and the epoch the boot keeps (0: it draws one).
    nvslayout::PlaysStored plays = {};
    uint64_t wantEpoch = 0;
    // "clock"/"phase" (the same two): the last @time's, none without one.
    bool havePhase = false;
    int32_t phase = 0;
    // "clock"/"set" (schema 6: 0.14.0's and later), and whether the boot
    // takes the RTC's time for this player's (app/BoardClock).
    bool haveSet = false;
    uint8_t set = 0;
    bool wantOurs = false;
    // "ui"/"search_keys" (schema 7: 0.16.0's and later) and the keys
    // the boot reads (main.cpp): left out, none, so Letters.
    bool haveSearchKeys = false;
    uint8_t searchKeys = 0;
    uint8_t wantSearchKeys = 0;
    // "eq"/"setting" (schema 7 too: 0.16.0's and later) and what the
    // boot reads of it (app/EqSettings): left out, none, so Off.
    bool haveEq = false;
    uint32_t eq = 0;
    eqcurve::EqSetting wantEq{};
    // "ui"/"lib_view" (schema 8: this firmware's and later) and the view
    // the boot opens the Library on (Ui::begin()): left out, none, so
    // Artists.
    bool haveLibView = false;
    uint8_t libView = 0;
    uint8_t wantLibView = 0;
  };
  // This firmware's equalizer: Loudness, with a curve of their own kept.
  eqcurve::EqSetting loud;
  loud.preset = eqcurve::Preset::Loudness;
  loud.custom.db[1] = 4;
  loud.custom.db[3] = -2;
  const uint32_t loudWord = eqcurve::packSetting(loud);
  eqcurve::EqSetting custom = loud;
  custom.preset = eqcurve::Preset::Custom;
  const uint32_t customWord = eqcurve::packSetting(custom);
  // This firmware's Auto DJ: on, Stay on seed, 70 %, Harmonic mixing.
  nvslayout::AutoDjStored stayOnSeed;
  stayOnSeed.haveOn = stayOnSeed.haveMode = stayOnSeed.haveFloor = stayOnSeed.haveMatch = true;
  stayOnSeed.on = 1;
  stayOnSeed.mode = 1;
  stayOnSeed.floor = 70;
  stayOnSeed.match = 2;
  nvslayout::AutoDjSaved stayOnSeedRead;
  stayOnSeedRead.on = true;
  stayOnSeedRead.mode = 1;
  stayOnSeedRead.floorPct = 70;
  stayOnSeedRead.matchKey = true;
  // ... and a mood filter: Sad, Relaxed, Vocals, Danceable at Standard.
  nvslayout::AutoDjStored moody = stayOnSeed;
  moody.haveMoods = true;
  moody.moods = 0x127;
  nvslayout::AutoDjSaved moodyRead = stayOnSeedRead;
  moodyRead.moods = 0x127;
  nvslayout::AutoDjStored junkMoods = stayOnSeed;  // (a later firmware's q: no filter here)
  junkMoods.haveMoods = true;
  junkMoods.moods = 0x927;
  const nvslayout::AutoDjStored none;
  const nvslayout::AutoDjSaved off;
  // This firmware's play log, some plays in.
  nvslayout::PlaysStored logged;
  logged.haveEpoch = logged.haveSeq = logged.haveBoots = true;
  logged.epoch = 0x1122334455667788ull;
  logged.seq = 97;
  logged.boots = 12;
  const Unit units[] = {
      {"a fresh unit", false, 0, false, 0, Kind::None, nullptr, false, A::Write, 0, Lang::En, true, none, off},
      {"v0.5.0-beta.1 (no schema, the tips seen)", false, 0, false, 0, Kind::None, nullptr, true, A::Write, 0,
       Lang::En, false, none, off},
      {"v0.5.0 (schema 1, no anchor)", true, 1, false, 0, Kind::None, nullptr, true, A::Migrate, 0, Lang::En, false,
       none, off},
      {"0.6.0 (schema 1, an MP3 anchor)", true, 1, false, 0, Kind::Mp3, nullptr, true, A::Migrate, 0, Lang::En, false,
       none, off},
      {"0.6.0 (schema 1, a FLAC anchor, the tips never seen)", true, 1, false, 0, Kind::Flac, nullptr, false,
       A::Migrate, 0, Lang::En, false, none, off},
      {"the Opus build before the merge (schema 1, an Opus anchor)", true, 1, false, 0, Kind::Opus, nullptr, true,
       A::Migrate, 0, Lang::En, false, none, off},
      {"the queue modes build before the merge (schema 2, Repeat One)", true, 2, true, 2, Kind::Mp3, nullptr, true,
       A::Migrate, 2, Lang::En, false, none, off},
      {"0.9.0 (schema 2, Repeat All, an Opus anchor, the tips never seen)", true, 2, true, 1, Kind::Opus, nullptr,
       false, A::Migrate, 1, Lang::En, false, none, off},
      {"0.10.0, back from a downgrade to 0.9.0 (schema 3 kept, German)", true, 3, true, 1, Kind::Mp3, "de", true,
       A::Migrate, 1, Lang::De, false, none, off},
      {"0.10.0 (schema 3, Polish, Repeat One)", true, 3, true, 2, Kind::Flac, "pl", true, A::Migrate, 2, Lang::Pl,
       false, none, off},
      {"0.10.0, its picker left without a choice (the tips not seen yet)", true, 3, false, 0, Kind::None, nullptr,
       false, A::Migrate, 0, Lang::En, true, none, off},
      {"0.11.0 (schema 4, Auto DJ never touched)", true, 4, true, 1, Kind::Opus, "de", true, A::Migrate, 1,
       Lang::De, false, none, off},
      {"0.12.0 (schema 4, Auto DJ on in Stay on seed)", true, 4, true, 0, Kind::Mp3, "en", true, A::Migrate, 0,
       Lang::En, false, stayOnSeed, stayOnSeedRead},
      {"0.12.0, back from a downgrade to 0.10.0 (schema 4 kept, Auto DJ on)", true, 4, true, 2, Kind::Flac, "pl",
       true, A::Migrate, 2, Lang::Pl, false, stayOnSeed, stayOnSeedRead},
      {"0.12.0, its picker left without a choice (the tips not seen yet)", true, 4, false, 0, Kind::None, nullptr,
       false, A::Migrate, 0, Lang::En, true, none, off},
      {"PR #27's builds (schema 5, a play log and a @time's phase, no mood filter key, Auto DJ on)", true, 5, true, 1,
       Kind::Mp3, "de", true, A::Migrate, 1, Lang::De, false, stayOnSeed, stayOnSeedRead, false, 0, 0, logged,
       0x1122334455667788ull, true, -412, false, 0, true},
      {"PR #27's builds, no @time yet (schema 5, a play log)", true, 5, false, 0, Kind::Opus, "en", true, A::Migrate,
       0, Lang::En, false, none, off, false, 0, 0, logged, 0x1122334455667788ull},
      {"0.13.0 (schema 5, a mood filter)", true, 5, true, 0, Kind::Opus, "en", true, A::Migrate, 0, Lang::En,
       false, moody, moodyRead},
      {"0.13.0, back from a downgrade to 0.12.0 (schema 5 kept, its filter too)", true, 5, true, 2, Kind::Flac, "pl",
       true, A::Migrate, 2, Lang::Pl, false, moody, moodyRead},
      {"0.13.0 after a later one's (schema 5, a q it can't read)", true, 5, true, 0, Kind::None, "en", true,
       A::Migrate, 0, Lang::En, false, junkMoods, stayOnSeedRead},
      {"0.13.0, its picker left without a choice (the tips not seen yet)", true, 5, false, 0, Kind::None, nullptr,
       false, A::Migrate, 0, Lang::En, true, none, off},
      {"0.15.0 (schema 6, Touch when off: Track, a play log, a @time's phase)", true, 6, true, 0, Kind::Opus, "en",
       true, A::Migrate, 0, Lang::En, false, moody, moodyRead, true, 2, 2, logged, 0x1122334455667788ull, true, 37,
       true, 1, true},
      {"0.15.0, back from a downgrade to 0.13.0 (schema 6 kept, Wake, its play log and the RTC it set too)", true, 6,
       true, 2, Kind::Flac, "pl", true, A::Migrate, 2, Lang::Pl, false, moody, moodyRead, true, 1, 1, logged,
       0x1122334455667788ull, false, 0, true, 1, true},
      {"0.15.0, no @time yet (schema 6, a play log; the RTC's time the factory's)", true, 6, true, 0, Kind::Mp3, "en",
       true, A::Migrate, 0, Lang::En, false, none, off, false, 0, 0, logged, 0x1122334455667788ull},
      {"0.15.0 after a later one's (schema 6, a set mark it doesn't know)", true, 6, false, 0, Kind::None, "en", true,
       A::Migrate, 0, Lang::En, false, none, off, false, 0, 0, logged, 0x1122334455667788ull, false, 0, true, 2,
       false},
      {"0.14.0 after a later one's (schema 6, a touch_off it can't read)", true, 6, true, 0, Kind::None, "en", true,
       A::Migrate, 0, Lang::En, false, junkMoods, stayOnSeedRead, true, 7, 0},
      {"0.14.0, Touch when off never changed, no play yet (schema 6, no key)", true, 6, false, 0, Kind::None, nullptr,
       false, A::Migrate, 0, Lang::En, true, none, off},
      {"the letter grid's builds (PR #82, before the setting: schema 6, no search_keys)", true, 6, true, 1, Kind::Mp3,
       "de", true, A::Migrate, 1, Lang::De, false, moody, moodyRead, true, 2, 2, logged, 0x1122334455667788ull, true,
       -5, true, 1, true},
      {"0.16.0 (schema 7, Search keys: Phone, Touch when off: Track, a play log, a @time's phase)", true, 7,
       true, 0, Kind::Opus, "en", true, A::Migrate, 0, Lang::En, false, moody, moodyRead, true, 2, 2, logged,
       0x1122334455667788ull, true, 37, true, 1, true, true, 1, 1},
      {"0.16.0, back from a downgrade to 0.15.0 (schema 7 kept, QWERTY too)", true, 7, true, 2, Kind::Flac,
       "pl", true, A::Migrate, 2, Lang::Pl, false, moody, moodyRead, true, 1, 1, logged, 0x1122334455667788ull, false, 0,
       true, 1, true, true, 3, 3},
      {"0.16.0, Smart, no play yet (schema 7)", true, 7, false, 0, Kind::None, "en", true, A::Migrate, 0, Lang::En,
       false, none, off, false, 0, 0, {}, 0, false, 0, false, 0, false, true, 2, 2},
      {"0.16.0, back on Letters (schema 7, the key 0)", true, 7, true, 1, Kind::Mp3, "en", true, A::Migrate, 1,
       Lang::En, false, none, off, false, 0, 0, {}, 0, false, 0, false, 0, false, true, 0, 0},
      {"0.16.0, Search keys never changed (schema 7, no key)", true, 7, false, 0, Kind::None, nullptr, false,
       A::Migrate, 0, Lang::En, true, none, off},
      {"0.16.0 (schema 7, the equalizer on Loudness, a curve of their own kept)", true, 7, true, 0, Kind::Mp3,
       "en", true, A::Migrate, 0, Lang::En, false, moody, moodyRead, true, 2, 2, logged, 0x1122334455667788ull, true, 37,
       true, 1, true, true, 1, 1, true, loudWord, loud},
      {"0.16.0, back from a downgrade to 0.15.0 (schema 7 kept, their own curve playing)", true, 7, true, 1,
       Kind::Opus, "de", true, A::Migrate, 1, Lang::De, false, stayOnSeed, stayOnSeedRead, false, 0, 0, {}, 0, false, 0,
       false, 0, false, false, 0, 0, true, customWord, custom},
      {"0.16.0 after a later one's (schema 7, an equalizer setting it can't read)", true, 7, true, 0,
       Kind::None, "en", true, A::Migrate, 0, Lang::En, false, none, off, false, 0, 0, {}, 0, false, 0, false, 0, false,
       false, 0, 0, true, 0x80000000u | loudWord, eqcurve::EqSetting{}},
      {"main's builds from before the equalizer (schema 7, Search keys: Phone, no \"eq\")", true, 7, true, 2,
       Kind::Flac, "en", true, A::Migrate, 2, Lang::En, false, moody, moodyRead, true, 2, 2, logged,
       0x1122334455667788ull, true, 37, true, 1, true, true, 1, 1},
      {"this firmware (schema 8, the Library on Albums, Search keys: Phone, the equalizer on Loudness)", true, 8,
       true, 0, Kind::Opus, "en", true, A::None, 0, Lang::En, false, moody, moodyRead, true, 2, 2, logged,
       0x1122334455667788ull, true, 37, true, 1, true, true, 1, 1, true, loudWord, loud, true, 1, 1},
      {"this firmware, back from a downgrade to 0.16.0 (schema 8 kept, the Library on Folders)", true, 8, true, 2,
       Kind::Flac, "pl", true, A::None, 2, Lang::Pl, false, none, off, false, 0, 0, {}, 0, false, 0, false, 0, false,
       false, 0, 0, false, 0, eqcurve::EqSetting{}, true, 2, 2},
      {"this firmware, back on Artists (schema 8, the key 0)", true, 8, true, 1, Kind::Mp3, "en", true, A::None, 1,
       Lang::En, false, none, off, false, 0, 0, {}, 0, false, 0, false, 0, false, false, 0, 0, false, 0,
       eqcurve::EqSetting{}, true, 0, 0},
      {"this firmware, the Library's view never picked (schema 8, no key)", true, 8, false, 0, Kind::None, nullptr,
       false, A::None, 0, Lang::En, true, none, off},
      {"this firmware, the Library on Playlists (schema 8, the key 3)", true, 8, true, 0, Kind::Mp3, "en", true,
       A::None, 0, Lang::En, false, none, off, false, 0, 0, {}, 0, false, 0, false, 0, false, false, 0, 0, false, 0,
       eqcurve::EqSetting{}, true, 3, 3},
      {"a later firmware's, back on this one (schema 9, a Library view this firmware doesn't know)", true, 9, true,
       0, Kind::Mp3, "en", true, A::Newer, 0, Lang::En, false, none, off, false, 0, 0, {}, 0, false, 0, false, 0,
       false, false, 0, 0, false, 0, eqcurve::EqSetting{}, true, 4, 0},
      {"a later firmware's, back on this one (schema 9, keys this firmware doesn't know)", true, 9, true, 1,
       Kind::Opus, "en", true, A::Newer, 1, Lang::En, false, moody, moodyRead, true, 1, 1, logged,
       0x1122334455667788ull, true, 37, true, 1, true, true, 4, 0},
      {"a later firmware's, back on this one (schema 9, Smart kept)", true, 9, false, 0, Kind::None, "de", true,
       A::Newer, 0, Lang::De, false, none, off, false, 0, 0, {}, 0, false, 0, false, 0, false, true, 2, 2},
      {"a later firmware's, back on this one (schema 9, the equalizer's setting kept)", true, 9, true, 0, Kind::Mp3,
       "en", true, A::Newer, 0, Lang::En, false, none, off, false, 0, 0, {}, 0, false, 0, false, 0, false, false, 0, 0,
       true, loudWord, loud},
  };
  for (const Unit& u : units) {
    const SchemaStep s = nvslayout::schemaStep(u.haveSchema, u.schema);
    TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(u.want), static_cast<int>(s.action), u.ran);
    if (u.want == A::Migrate) TEST_ASSERT_EQUAL_UINT16_MESSAGE(u.schema, s.from, u.ran);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(u.wantRepeat, nvslayout::repeatFrom(u.haveRepeat, u.repeat), u.ran);
    // The language after the boot's step (NvsSchema's migrate()) and its
    // read (app/UiLang); the picker, as Ui::begin() asks.
    const char* lang = u.lang;
    if (u.want == A::Migrate && nvslayout::migrateWritesLang(s.from, lang != nullptr)) lang = "en";
    TEST_ASSERT_TRUE_MESSAGE(nvslayout::langFrom(lang != nullptr, lang) == u.wantLang, u.ran);
    TEST_ASSERT_EQUAL_MESSAGE(u.wantPicker, nvslayout::langPickerDue(lang != nullptr, u.coachSeen), u.ran);
    // Auto DJ (app/AutoDjStore): migrate(3, 4) and (4, 5) write nothing;
    // absent is off, with the defaults, and no mood filter.
    const nvslayout::AutoDjSaved dj = nvslayout::autoDjFrom(u.dj);
    TEST_ASSERT_EQUAL_MESSAGE(u.wantDj.on, dj.on, u.ran);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(u.wantDj.mode, dj.mode, u.ran);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(u.wantDj.floorPct, dj.floorPct, u.ran);
    TEST_ASSERT_EQUAL_MESSAGE(u.wantDj.matchTempo, dj.matchTempo, u.ran);
    TEST_ASSERT_EQUAL_MESSAGE(u.wantDj.matchKey, dj.matchKey, u.ran);
    TEST_ASSERT_EQUAL_HEX16_MESSAGE(u.wantDj.moods, dj.moods, u.ran);
    // "Touch when off": migrate(5, 6) writes nothing; absent is Nothing.
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(u.wantTouch, nvslayout::offTouchFrom(u.haveTouch, u.touch), u.ran);
    // The play log (app/PlayHistory): migrate(5, 6) writes nothing; no
    // epoch, the first boot draws one, and one of PR #27's builds' is kept.
    const nvslayout::PlaysIds ids = nvslayout::playsFrom(u.plays);
    TEST_ASSERT_EQUAL_UINT64_MESSAGE(u.wantEpoch, ids.epoch, u.ran);
    if (u.wantEpoch) TEST_ASSERT_EQUAL_UINT32_MESSAGE(u.plays.seq, ids.seq, u.ran);
    // The RTC's phase (app/BoardClock): no step writes one; absent, none.
    TEST_ASSERT_EQUAL_INT32_MESSAGE(u.havePhase ? u.phase : rtcsync::kNoPhase,
                                    rtcsync::phaseFrom(u.havePhase, u.phase), u.ran);
    // Whose time the RTC keeps: no step writes the mark; this player's
    // where 0.14.0 or later set it, or one of PR #27's builds kept a phase.
    TEST_ASSERT_EQUAL_MESSAGE(u.wantOurs, nvslayout::clockOursFrom(u.haveSet, u.set, u.havePhase), u.ran);
    // The search keys (main.cpp): migrate(6, 7) writes nothing; absent, or
    // a later firmware's keys, is Letters.
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(u.wantSearchKeys, nvslayout::searchKeysFrom(u.haveSearchKeys, u.searchKeys),
                                    u.ran);
    // The equalizer (app/EqSettings): migrate(6, 7) writes nothing; absent,
    // or a later firmware's word, is Off.
    TEST_ASSERT_TRUE_MESSAGE(nvslayout::eqFrom(u.haveEq, u.eq) == u.wantEq, u.ran);
    // The Library's view (Ui::begin()): migrate(7, 8) writes nothing;
    // absent, or a later firmware's view, is Artists.
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(u.wantLibView, nvslayout::libraryViewFrom(u.haveLibView, u.libView), u.ran);
    QueueResume saved = u.kind == Kind::None ? sample() : anchored();
    saved.anchor.kind = u.kind;
    if (u.kind == Kind::Flac || u.kind == Kind::Opus) {  // the FLAC model: no byte fields
      saved.anchor.prerollByte = saved.anchor.frameByte = saved.anchor.skip = 0;
    }
    uint8_t b[nvslayout::kResumeBytes];
    nvslayout::encodeResume(saved, b);
    QueueResume r;
    TEST_ASSERT_TRUE_MESSAGE(nvslayout::decodeResume(b, sizeof(b), &r), u.ran);
    assertSame(saved, r);
    TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(u.kind), static_cast<int>(r.anchor.kind), u.ran);
  }
  // The downgrade to 0.9.0 (schema 2) from 0.10.0 or later: "newer, left
  // as it is", every key as 0.9.0 wrote it ("lang" never read: English).
  // To 0.10.0 (schema 3) from 0.11.0 or later: the same, "autodj" never
  // read (no Auto DJ there), and back here it is as it was.
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::Newer), static_cast<int>(nvslayout::schemaStep(true, 3, 2).action));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::Newer), static_cast<int>(nvslayout::schemaStep(true, 4, 2).action));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::Newer), static_cast<int>(nvslayout::schemaStep(true, 4, 3).action));
  // To 0.12.0 (schema 4) from 0.13.0 or later: the same, "moods" never
  // read (its picks unfiltered), and back here the filter is as it was. To
  // 0.13.0 (schema 5) from 0.14.0 or later: the same, "touch_off", "plays"
  // and "clock" never read (a touch wakes the screen there, it keeps no
  // play log and reads the RTC to the second), and back here each is as it
  // was. To 0.15.0 (schema 6) from 0.16.0 or later: the same,
  // "search_keys" and "eq" never read (it has no search and no equalizer),
  // and back here the keys and the setting are as they were. To 0.16.0
  // (schema 7) from this firmware: the same, "lib_view" never read (it
  // opens the Library on Artists), and back here the view is as it was.
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::Newer), static_cast<int>(nvslayout::schemaStep(true, 5, 4).action));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::Newer), static_cast<int>(nvslayout::schemaStep(true, 6, 4).action));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::Newer), static_cast<int>(nvslayout::schemaStep(true, 6, 5).action));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::Newer), static_cast<int>(nvslayout::schemaStep(true, 7, 6).action));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::Newer), static_cast<int>(nvslayout::schemaStep(true, 7, 5).action));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::Newer), static_cast<int>(nvslayout::schemaStep(true, 8, 7).action));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::Newer), static_cast<int>(nvslayout::schemaStep(true, 8, 6).action));
  // The downgrades from schema 2 (perhaps an Opus anchor),
  // each modelled by the rule that build has: to the queue modes build
  // (schema 2: nothing to do; its reader knew the kinds up to FLAC, so an
  // Opus anchor's blob is refused and that resume point is lost once, as
  // with 0.6.0; "repeat" kept), to the Opus build (schema 1: "newer, left
  // as it is", the repeat key never read; its reader is this one's, so the
  // resume point stays whole), to 0.6.0 (both).
  uint8_t opus[nvslayout::kResumeBytes], mp3[nvslayout::kResumeBytes];
  QueueResume o = anchored();
  o.anchor.kind = Kind::Opus;
  nvslayout::encodeResume(o, opus);
  nvslayout::encodeResume(anchored(), mp3);
  auto upToFlac = [](const uint8_t* blob) { return blob[0] == 2 && blob[1] <= 2; };  // 0.6.0's and the queue modes'
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::None), static_cast<int>(nvslayout::schemaStep(true, 2, 2).action));
  TEST_ASSERT_FALSE(upToFlac(opus));
  TEST_ASSERT_TRUE(upToFlac(mp3));
  TEST_ASSERT_EQUAL_UINT8(2, nvslayout::repeatFrom(true, 2));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(A::Newer), static_cast<int>(nvslayout::schemaStep(true, 2, 1).action));
  QueueResume r;
  TEST_ASSERT_TRUE(nvslayout::decodeResume(opus, sizeof(opus), &r));  // the Opus build's reader
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Kind::Opus), static_cast<int>(r.anchor.kind));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_schema_steps);
  RUN_TEST(test_resume_blob_v2);
  RUN_TEST(test_resume_blob_v1_still_read);
  RUN_TEST(test_resume_blob_v0_still_read);
  RUN_TEST(test_resume_blob_unknown_is_ignored);
  RUN_TEST(test_resume_blob_opus_anchor);
  RUN_TEST(test_resume_blob_unknown_kind_keeps_the_position);
  RUN_TEST(test_the_schema_is_eight);
  RUN_TEST(test_eq_from_what_is_saved);
  RUN_TEST(test_touch_when_off_from_what_is_saved);
  RUN_TEST(test_repeat_from_what_is_saved);
  RUN_TEST(test_language_from_what_is_saved);
  RUN_TEST(test_language_picker_and_its_migration);
  RUN_TEST(test_search_keys_from_what_is_saved);
  RUN_TEST(test_library_view_from_what_is_saved);
  RUN_TEST(test_search_boards_words);
  RUN_TEST(test_auto_dj_from_what_is_saved);
  RUN_TEST(test_auto_dj_mood_filter_from_what_is_saved);
  RUN_TEST(test_the_play_logs_ids_from_what_is_saved);
  RUN_TEST(test_the_clocks_phase_names);
  RUN_TEST(test_the_clocks_set_mark);
  RUN_TEST(test_migration_matrix);
  return UNITY_END();
}
