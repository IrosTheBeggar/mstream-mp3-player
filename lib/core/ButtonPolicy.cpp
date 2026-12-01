// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#include "ButtonPolicy.h"

ButtonGesture::Config ButtonPolicy::gestureFor(int button) {
  ButtonGesture::Config c;
  c.holdMs = kHoldMs;
  c.repeatMs = button == kButtonB ? 0 : kVolumeRepeatMs;
  return c;
}

void ButtonPolicy::note(Feedback f, uint32_t ms) {
  f.ms = ms;
  f.seq = feedback_.seq + 1;
  feedback_ = f;
}

void ButtonPolicy::stepVolume(int button, Transport& t, uint32_t ms) {
  t.stepVolume(button == kButtonA ? -kVolumeStep : kVolumeStep);
  Feedback f;
  f.kind = Hud::Volume;
  f.volume = t.volume();
  note(f, ms);
}

bool ButtonPolicy::handle(const InputEvent& e, Transport& t) {
  using T = InputEvent::Type;
  if (!e.isButton()) return false;
  const int b = e.button;
  if (e.type == T::Click) {
    // A and C: the volume, whatever plays (nothing queued too).
    if (b == kButtonA || b == kButtonC) {
      stepVolume(b, t, e.ms);
      return true;
    }
    if (b != kButtonB) return false;
    if (t.clickOff()) return false;  // inert: the screen has its own play button
    if (t.idle()) return false;  // inert: nothing to play
    // Not out loud from a pocket: pausing is fine, starting isn't.
    if (!t.playing() && t.startRefused()) return false;
    t.playPause();
    return true;
  }
  if (e.type != T::Hold && e.type != T::Repeat) return false;
  if (b == kButtonA || b == kButtonC) {
    stepVolume(b, t, e.ms);
    return true;
  }
  if (b != kButtonB || e.type != T::Hold) return false;
  Feedback f;
  f.kind = Hud::Output;
  f.toBluetooth = !t.onBluetooth();
  if (!f.toBluetooth && t.playing() && t.audioOnBluetooth()) {
    t.pause();  // never on to the speaker still playing
    f.paused = true;
  }
  f.refused = !t.switchOutput();
  note(f, e.ms);
  return true;
}
