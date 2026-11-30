// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstdint>

// When the list under a rail scrub (a finger dragging the A-Z rail's thumb)
// is drawn again. Every position a scrub asks for is a jump: the band's
// whole 168 lines are drawn again (50-78 ms on the device with nothing
// playing, 80-110 ms with an MP3), far too slow to follow a finger at the
// frame rate, and while it draws no touch is sampled (ui/ListView). So the
// rail alone (the thumb and its letter: a frame of a few ms) follows the
// finger on every frame, and the band catches up:
//
//   - at once when the finger has rested for settleMs (the position asked
//     for unchanged that long): the listener stopped to look;
//   - otherwise no sooner than cadenceMs after the last band draw ENDED,
//     so a slow draw never has the next one due before the loop has
//     sampled the finger again.
//
// Since 0.14.0 ui/ListView draws a scrub's band a row a loop pass (the
// loop reads the finger and draws the thumb between two rows), so a band
// no longer holds the loop, and it sets cadenceMs to 0: the next band is
// due as soon as the last is done. The cadence is what a caller that draws
// the band in one go still needs.
//
// Portable (the caller's millis()), host-tested in test_scrub_pacer.
class ScrubPacer {
public:
  struct Config {
    uint32_t cadenceMs = 60;  // from the end of a band draw to the next
    uint32_t settleMs = 40;   // a finger still this long: the band at once
  };

  ScrubPacer() = default;
  explicit ScrubPacer(const Config& c) : config_(c) {}
  void setConfig(const Config& c) { config_ = c; }
  const Config& config() const { return config_; }

  // The finger landed on the rail: nothing is owed, and the first position
  // it asks for is due at once.
  void begin(uint32_t nowMs);
  // The scrub asks for a position the band doesn't show.
  void targetChanged(uint32_t nowMs);
  // The band was drawn at the latest position; `endMs` is when that ended.
  void bandDrawn(uint32_t endMs);
  // A position is owed and the finger rested, or the cadence allows.
  bool bandDue(uint32_t nowMs) const;
  // A position is owed (asked for and not drawn yet).
  bool owed() const { return owed_; }
  // The finger has asked for no other position for `ms` (since it landed,
  // or since its last move): it rests there. (A scrub's letter prepares
  // the rows of where it rests: ui/ListView.)
  bool rested(uint32_t nowMs, uint32_t ms) const;
  // The caller took note of where the finger rests (the letter's rows of
  // that place): the moves from here on are counted.
  void settled() { sinceSettled_ = 0; }
  // The finger's lift comes on the heels of a move or two that followed a
  // rest: they were its leaving the glass, not a place it asked for (a
  // fingertip rolls as it lifts: on the Core2 seven of fourteen lifts came
  // 9 to 18 ms after a last move, a sample or two of the panel's). True:
  // a place was settled() on, the position has changed at most `moves`
  // times since (and has), the last of them no more than `ms` ago.
  bool smeared(uint32_t nowMs, uint8_t moves, uint32_t ms) const;
  // The moves since settled() (kUnsettled: no place was; it stops at 254).
  uint8_t sinceSettled() const { return sinceSettled_; }
  static constexpr uint8_t kUnsettled = 255;

private:
  Config config_;
  bool owed_ = false;
  uint8_t sinceSettled_ = kUnsettled;  // (in the padding: the pacer is ListView's, whose size is pinned)
  uint32_t changedMs_ = 0;  // the last targetChanged()
  uint32_t drawnMs_ = 0;    // the last bandDrawn() (or begin()'s stand-in)
};
