// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstdint>

#include "UiStringIds.h"

// The keys the Library's search types with (Output > Search keys, saved as
// "ui"/"search_keys": nvslayout's schema 7), by number: the letter grid (A
// to Z in the jump grid's cells: the default, and the search's only keys
// before the setting), a phone's keypad (2 to 9, three or four letters a
// key: librarysearch's phone mode), the smart keys (only the keys that
// still find something: the letters, then the space and delete once
// something is typed; as large as their count allows) and QWERTY (a
// finger slides to the letter and lifts). lib/core/SearchLayout has their
// geometry, ui/SearchPage draws them. Pure: test_nvs_layout checks the
// numbers against the key's.
namespace searchboards {

enum class Board : uint8_t { Letters = 0, Phone = 1, Smart = 2, Qwerty = 3 };
inline constexpr int kBoards = 4;

// A board's number: 0-3 as it is, anything else Letters (the default).
constexpr uint8_t clamp(int b) { return b >= 0 && b < kBoards ? static_cast<uint8_t>(b) : 0; }

// The setting's value pill (Output > Search keys): the board's word.
constexpr uistr::S label(uint8_t b) {
  switch (static_cast<Board>(clamp(b))) {
    case Board::Phone: return uistr::S::settings_search_keys_phone;
    case Board::Smart: return uistr::S::settings_search_keys_smart;
    case Board::Qwerty: return uistr::S::settings_search_keys_qwerty;
    case Board::Letters: break;
  }
  return uistr::S::settings_search_keys_letters;
}

// The setting's second line: what the board's keys are.
constexpr uistr::S sub(uint8_t b) {
  switch (static_cast<Board>(clamp(b))) {
    case Board::Phone: return uistr::S::settings_search_keys_phone_sub;
    case Board::Smart: return uistr::S::settings_search_keys_smart_sub;
    case Board::Qwerty: return uistr::S::settings_search_keys_qwerty_sub;
    case Board::Letters: break;
  }
  return uistr::S::settings_search_keys_letters_sub;
}

// Its name in the log and the console's lines (English whatever the UI's
// language: "[ui] search keys: Phone").
constexpr const char* name(uint8_t b) {
  switch (static_cast<Board>(clamp(b))) {
    case Board::Phone: return "Phone";
    case Board::Smart: return "Smart";
    case Board::Qwerty: return "QWERTY";
    case Board::Letters: break;
  }
  return "Letters";
}

}  // namespace searchboards
