// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstdint>

#include "InputEvent.h"

// One finger on the glass, sampled every loop pass, turned into the
// InputEvents the screens use, as the tab bar spec (§5) defines them:
//
//   Down       at once, for the press highlight
//   Tap        lifted within slopPx of where it landed, before holdMs
//   LongPress  holdMs down without moving slopPx (fires while still down,
//              once); the lift that follows is a Release, never a tap
//   DragStart  moved more than slopPx (Chebyshev) before a LongPress (a touch
//              that grabbed something moving: more than kGrabSlopPx, grab()); then
//   DragMove   each time the point changes, and on the lift
//   DragEnd    with the release velocity over the last velocityWindowMs,
//              capped at maxFlingPxPerS, and a
//   Fling      after it when that speed is at least flickPxPerS
//
// The fling cap (2,000 px/s) kept a flicked list on the hardware scroll's
// cheap path at the 25-30 frames a second the lists had then: above ~2,500
// px/s every frame moved more than the 84-line step, and each became a full
// redraw (docs/UI-SPIKE.md). (At a frame a refresh it is 28 lines a frame.)
//
// A touch that lands on the button strip (raw y >= stripY: the buttons,
// which StripButtons makes from the same points) is the buttons': it makes
// no glass events, unless StripButtons finds it is a swipe up from the
// strip and hands it over (fromStrip()). From that sample on it is a drag
// that starts there: DragStart (dx, dy 0; no Down before it), DragMove,
// then DragEnd and Fling as any drag's, every event flagged
// InputEvent::fromStrip; never a Tap or a LongPress. One that lands on the
// glass and slides onto the strip stays a glass touch (its y goes on past
// the glass), and never presses a button.
//
// Portable: fed with timestamps and corrected points, no clock of its own.
class TouchRecognizer {
public:
  struct Config {
    int slopPx = 12;
    uint32_t holdMs = 500;
    float flickPxPerS = 400.0f;
    float maxFlingPxPerS = 2000.0f;
    uint32_t velocityWindowMs = 60;
    int stripY = 240;  // touches landing here or lower (raw y) belong to the buttons
  };

  // One sample: the finger (if any) at corrected (x, y), what the panel
  // read, and the Edge bits. `scripted`: the console's scripted finger, not
  // one on the panel; from the first such sample of a touch every event of
  // that touch says so (InputEvent::scripted), its lift's and a Cancel too.
  struct Sample {
    bool pressed = false;
    bool scripted = false;
    int16_t x = 0, y = 0;
    int16_t rawX = 0, rawY = 0;
    uint8_t edges = 0;
  };

  static constexpr int kMaxEvents = 3;  // per update: e.g. DragMove, DragEnd, Fling
  // The slop of a touch that grabbed something moving (grab()): what a finger
  // set down to stop a list smears by, no more. (A constant, not Config's: the
  // recognizer sits in internal RAM with the input layer.)
  static constexpr int kGrabSlopPx = 2;

  TouchRecognizer() = default;
  explicit TouchRecognizer(const Config& c) : config_(c) {}
  void setConfig(const Config& c) { config_ = c; }
  const Config& config() const { return config_; }

  // Writes up to kMaxEvents events to `out`; returns how many.
  int update(uint32_t ms, const Sample& s, InputEvent* out);
  // Drops the touch in progress (a screen changed under the finger):
  // returns a Cancel event if there was one (else None), and ignores the
  // finger until it lifts.
  InputEvent cancel(uint32_t ms);
  // The touch in progress has nothing to hold (the A-Z rail: a finger that
  // rests on it to read the letter, then slides, must still scrub): no
  // LongPress for it; it stays a press until it moves past the slop (a
  // drag) or lifts (a tap). The next touch has its hold again.
  void noHold() { holdOff_ = true; }
  // The touch in progress took hold of something that was moving (a list in
  // its fling or its snap, which the Down stopped): there is nothing under it
  // to tap or to hold, so it needn't cross slopPx to be a drag, 12 px of
  // finger with the list standing still under it. It is one once it moves
  // more than kGrabSlopPx, and it never becomes a LongPress: a finger that
  // rests on the list it stopped, then slides, still scrolls it. Lifted
  // within kGrabSlopPx it is a Tap as ever (the list takes it for the stop it
  // was). The next touch has its slop and its hold again.
  void grab() { grabbed_ = true; }
  // The touch in progress is on a slider whose letter follows the finger
  // (the A-Z rail with its letter over the list: nothing moves until the
  // lift, and nothing under the finger is tapped but the rail itself). It
  // needn't cross slopPx to be a drag: 12 px are two of the rail's 27
  // letters, and a hand that set off slowly waited 0.5 to 1.7 s there with
  // nothing following it (measured on the Core2). Down kSlideAfterMs, it
  // is a drag as soon as it has moved more than kSlideSlopPx; down
  // kSlideHoldMs, wherever it is (a finger that rests on the rail is shown
  // the letter under it). Sooner than kSlideAfterMs slopPx holds as ever: a
  // tap smears, and stays a tap. Lifted before any of this, it is a Tap.
  // Never a LongPress. The next touch has its slop and its hold again.
  // (The times: that hand's taps were down some 50 ms, one in twelve 160;
  // with 200 ms to rest, twelve of its fourteen scrubs began by resting.)
  void slide() { slide_ = true; }
  static constexpr int kSlideSlopPx = 5;
  static constexpr uint32_t kSlideAfterMs = 60;
  static constexpr uint32_t kSlideHoldMs = 120;
  // The touch in progress, which landed on the button strip, is a swipe up
  // from it (StripButtons' `scroll`): the next update, with the same
  // sample, makes it a drag from that point. Nothing for any other touch
  // (one on the glass, or one cancel() dropped).
  void fromStrip() {
    if (state_ == State::Strip) handOver_ = true;
  }

  bool active() const { return state_ != State::Idle && state_ != State::Strip && state_ != State::Ignored; }
  bool dragging() const { return state_ == State::Dragging; }

private:
  // Strip: landed on the button strip (the buttons' until fromStrip()).
  enum class State : uint8_t { Idle, Pressed, LongPressed, Dragging, Strip, Ignored };
  struct Point {
    uint32_t ms;
    int16_t x, y;
  };
  static constexpr int kHistory = 16;

  InputEvent make(InputEvent::Type t, uint32_t ms, const Sample& s) const;
  void remember(uint32_t ms, int x, int y);
  void releaseVelocity(float* vx, float* vy) const;

  Config config_;
  State state_ = State::Idle;
  bool holdOff_ = false;  // noHold(): this touch never becomes a LongPress
  bool grabbed_ = false;  // grab(): this touch drags past kGrabSlopPx, and never becomes a LongPress
  bool slide_ = false;    // slide(): this touch drags past kSlideSlopPx after a moment, or by resting
  bool handOver_ = false;  // fromStrip(): the next update starts the drag
  bool strip_ = false;     // this touch is a swipe from the strip (its events say so)
  bool scripted_ = false;  // this touch was the scripted finger's, in part at least (its events say so)
  uint32_t downMs_ = 0;
  int16_t downX_ = 0, downY_ = 0, downRawX_ = 0, downRawY_ = 0;
  uint8_t downEdges_ = 0;
  int16_t lastX_ = 0, lastY_ = 0;
  Sample last_;
  Point hist_[kHistory] = {};
  int head_ = 0;
  int count_ = 0;
};
