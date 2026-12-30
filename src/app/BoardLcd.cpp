// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#include "app/BoardLcd.h"

#include <M5Unified.h>

#include "LcdPowerMode.h"

namespace board {
namespace {

// (The first was enough every time: docs/ARCHITECTURE.md.)
constexpr int kTries = 2;

uint8_t readPowerMode() {
  auto* panel = M5.Display.getPanel();
  return lcdpower::fromRead(panel->readCommand(lcdpower::kReadPowerMode, 0, 1), panel->config().dummy_read_bits);
}

// What M5.begin() sends (LGFX_Device::init_impl()), without the reset, so the
// panel has no reload to lose it in. Nor the clear (the panel's memory took
// M5.begin()'s: only its registers are reloaded) or the touch controller.
// init() turns the backlight off first and ends with the sleep-out's 120 ms.
void sendSetup() {
  auto& d = M5.Display;
  auto* panel = d.getPanel();
  const uint8_t brightness = d.getBrightness();
  panel->init(false);
  d.invertDisplay(panel->getInvert());
  d.setColorDepth(panel->getWriteDepth());
  d.setRotation(panel->getRotation());
  d.setBrightness(brightness);
}

}  // namespace

void checkLcd() {
  const uint8_t found = readPowerMode();
  if (lcdpower::showing(found)) return;
  const uint32_t t0 = millis();
  uint8_t mode = found;
  int sent = 0;
  while (!lcdpower::showing(mode) && sent < kTries) {
    sendSetup();
    ++sent;
    mode = readPowerMode();
  }
  Serial.printf("[lcd] the panel lost its setup in the restart (%s, the display %s: 0Ah %02Xh): sent again%s in %lu "
                "ms, %s (%02Xh)\n",
                (found & lcdpower::kSleepOut) ? "awake" : "asleep",
                (found & lcdpower::kDisplayOn) ? "on" : "off", found, sent > 1 ? " twice" : "",
                static_cast<unsigned long>(millis() - t0),
                lcdpower::showing(mode) ? "the display on" : "STILL NOT ON: the screen may stay blank", mode);
}

}  // namespace board
