// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstddef>
#include <cstdint>

#include "PlaylistText.h"
#include "SearchLayout.h"
#include "TextFit.h"

// A playlist's name: the name pad's typing rules (the playlists design's
// Name frame, Library.dc.html:732-739; ui/NamePad), what the store writes
// and how it tells two names apart ("name in use"), the default name's
// number, and the field's tail when the text outgrows it. Portable,
// host-tested (test_playlist_name).
namespace playlistname {

inline constexpr size_t kMaxNameBytes = 24;  // typed: 24 letters (the grid's ASCII), NUL after

// A key of the name pad (searchlayout's ids: letters 0-25, kSpaceKey, kDeleteKey) on `buf`
// (NUL-terminated, at least kMaxNameBytes + 1 bytes: the pad's is playlist::kNameBytes, so 2c's
// rename can prefill a stored name of up to 63 bytes; typing still stops at 24), the canvas's
// rules (Library.dc.html:732-739): a letter appends while under 24 bytes, a capital when the
// text is empty, else lowercase (after a space too: "Road trip"); a space only after a
// character that isn't one, under 24; delete drops the last code point (a prefilled rename may
// be UTF-8: 2c). False: nothing changed (the Ui's double buzz).
bool type(char* buf, int key);
// The delete key's hold: the text emptied (false: it was).
bool clear(char* buf);
// Without leading and trailing spaces, into out (size >= 1), cut at a character boundary
// when `out` is short. Returns the bytes written.
size_t trimmed(const char* in, char* out, size_t size);
// A name the store writes: 1 to playlist::kNameBytes - 1 bytes, no control character, no
// leading or trailing space.
bool valid(const char* name);
// Two names one "in use" rule treats as the same: ASCII letters case-blind, every other byte exact.
bool sameName(const char* a, const char* b);
// The default name's number: the listed count + 1, or the first number after it whose name
// (`nameOf`: "Playlist 5" in the UI's language) no listed playlist has. 1 with no listing.
using NameOf = size_t (*)(uint16_t n, char* out, size_t size, void* ctx);
uint16_t defaultNumber(const playlist::Catalogue* c, NameOf nameOf, void* ctx);
// The field's text too wide for `room`: the byte it is drawn from after "…" so "…" and the rest fit,
// stepping whole code points (SearchPage.cpp:175-181 steps bytes: ASCII only). 0: it fits whole.
// None fits: the last code point's (the draw cuts it). Measured as "…" and the tail apart
// (textfit::drawnWidth(): a font's widths add up).
size_t tailFrom(const textfit::Font& font, const char* text, int room);

}  // namespace playlistname
