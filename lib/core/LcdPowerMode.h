// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstdint>

// What the LCD says it is doing: Read Display Power Mode (0Ah), the same bits
// on the Core2's two controllers, the ILI9342C and the ILI9342E. Asked once,
// after M5.begin(): did the panel keep the setup it was just sent, or did a
// restart with the screen on lose it? app/BoardLcd asks, and sends the setup
// again (docs/ARCHITECTURE.md, "The LCD's setup check", has the why and the
// measurements).
//
// Portable (host-tested: test_lcd_power_mode).
namespace lcdpower {

inline constexpr uint8_t kReadPowerMode = 0x0A;

// M5GFX's setup ends by setting both (29h, then 11h); a reset clears both.
inline constexpr uint8_t kDisplayOn = 0x04;  // D2
inline constexpr uint8_t kSleepOut = 0x10;   // D4

// The register, from what M5GFX's readCommand() gives for it. The panel has
// D7 on the bus right behind the command, and M5GFX skips dummyBits clocks
// before it takes the byte: that many of the top bits are gone, and as many
// that aren't the register's come after it. (One, on a Core2: D7 is the
// booster, which nothing here needs.)
constexpr uint8_t fromRead(uint32_t raw, unsigned dummyBits) {
  return static_cast<uint8_t>((raw & 0xFF) >> dummyBits);
}

// The panel's memory is on the glass: out of sleep, and the display on.
constexpr bool showing(uint8_t mode) { return (mode & kSleepOut) && (mode & kDisplayOn); }

}  // namespace lcdpower
