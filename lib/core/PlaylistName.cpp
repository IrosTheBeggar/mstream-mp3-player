// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#include "PlaylistName.h"

#include <cstring>

#include "CardContract.h"

namespace playlistname {

namespace {

bool control(char c) { return static_cast<unsigned char>(c) < 0x20 || c == 0x7F; }
bool continuation(char c) { return (static_cast<unsigned char>(c) & 0xC0) == 0x80; }
char folded(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

void append(char* buf, size_t len, char c) {
  buf[len] = c;
  buf[len + 1] = 0;
}

}  // namespace

bool type(char* buf, int key) {
  if (!buf) return false;
  const size_t len = std::strlen(buf);
  if (key >= 0 && key < 26) {
    if (len >= kMaxNameBytes) return false;
    append(buf, len, static_cast<char>((len == 0 ? 'A' : 'a') + key));
    return true;
  }
  if (key == searchlayout::kSpaceKey) {
    if (len == 0 || len >= kMaxNameBytes || buf[len - 1] == ' ') return false;
    append(buf, len, ' ');
    return true;
  }
  if (key == searchlayout::kDeleteKey) {
    if (len == 0) return false;
    size_t at = len - 1;
    while (at > 0 && continuation(buf[at])) --at;
    buf[at] = 0;
    return true;
  }
  return false;
}

bool clear(char* buf) {
  if (!buf || !buf[0]) return false;
  buf[0] = 0;
  return true;
}

size_t trimmed(const char* in, char* out, size_t size) {
  if (!out || size == 0) return 0;
  out[0] = 0;
  if (!in) return 0;
  while (*in == ' ') ++in;
  size_t len = std::strlen(in);
  while (len && in[len - 1] == ' ') --len;
  const size_t n = cardcontract::utf8CutLength(in, len, size - 1);
  std::memcpy(out, in, n);
  out[n] = 0;
  return n;
}

bool valid(const char* name) {
  if (!name) return false;
  const void* end = std::memchr(name, 0, playlist::kNameBytes);
  const size_t n = end ? static_cast<size_t>(static_cast<const char*>(end) - name) : playlist::kNameBytes;
  if (n == 0 || n >= playlist::kNameBytes || name[0] == ' ' || name[n - 1] == ' ') return false;
  for (size_t i = 0; i < n; ++i) {
    if (control(name[i])) return false;
  }
  return true;
}

bool sameName(const char* a, const char* b) {
  if (!a || !b) return false;
  for (;; ++a, ++b) {
    if (folded(*a) != folded(*b)) return false;
    if (!*a) return true;
  }
}

uint16_t defaultNumber(const playlist::Catalogue* c, NameOf nameOf, void* ctx) {
  const uint32_t count = c && c->entries ? c->count : 0;
  uint32_t n = count + 1;
  if (count == 0 || !nameOf) return static_cast<uint16_t>(n);
  // `count` names take `count` numbers at most: one of the next count + 1 is free.
  char name[playlist::kNameBytes];
  for (uint32_t tries = 0; tries <= count && n <= 0xFFFF; ++tries, ++n) {
    name[0] = 0;
    nameOf(static_cast<uint16_t>(n), name, sizeof(name), ctx);
    bool taken = false;
    for (uint32_t i = 0; i < count && !taken; ++i) taken = sameName(c->entries[i].name, name);
    if (!taken) return static_cast<uint16_t>(n);
  }
  return static_cast<uint16_t>(n > 0xFFFF ? 0xFFFF : n);
}

size_t tailFrom(const textfit::Font& font, const char* text, int room) {
  if (!text || !text[0] || textfit::drawnWidth(font, text) <= room) return 0;
  const int dots = textfit::drawnWidth(font, "\xE2\x80\xA6");
  size_t last = 0;
  for (size_t from = 1; text[from]; ++from) {
    if (continuation(text[from])) continue;  // inside a character
    last = from;
    if (dots + textfit::drawnWidth(font, text + from) <= room) return from;
  }
  return last;
}

}  // namespace playlistname
