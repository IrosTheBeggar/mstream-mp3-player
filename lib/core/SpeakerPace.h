// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <atomic>
#include <cstdint>

// Whether the speaker's path kept time: the count the ring's own figures
// can't give. `underruns=` is an output finding the ring short; a speaker
// held off with the ring full plays its gaps with none of those counted
// (the stutter of 2026-12-01, M5.Speaker's task under a moving list:
// src/audio/SpeakerSink.h).
//
// SpeakerSink's pump queues buffers of the ring's audio to M5.Speaker, whose
// own task mixes each into the I2S's DMA and releases it once all of it is
// in. A buffer queued behind another is released a buffer's length after it
// (23.2 ms for the sink's 1,024 frames) while nothing holds that task off,
// nor the pump with nothing queued behind. A hold-off puts at least its own
// length between two releases, and meanwhile the DMA plays what it holds
// (its depth: 46.4 ms as the sink sets it up) and after that silence. So a
// release more than the depth after the one before is counted LATE: every
// hold-off longer than the depth gives one, and so may one up to a buffer's
// length shorter (the wait counts from the release before, not from where
// the hold-off began). Not late, then: the path was never held off for
// longer than a full DMA covers.
//
// Only a buffer that FOLLOWS is timed: a full one pulled behind a full one,
// with no pass between them in which the pump went without audio (paused,
// stopped, the refill after a start or a seek, an underrun, the ring handed
// to Bluetooth). The wait before any other is the audio's doing and not the
// speaker's: `underruns=` counts it, or it is no fault at all.
//
// Three tasks, each with its own calls: the pump (quiet(), pulled()),
// M5.Speaker's (released()) and the loop (late(), take()). A take reads its
// three figures one after another, so a release between two of them would
// count in this window for one and in the next for the other (nothing is
// lost or counted twice). Not on the device as it is: M5.Speaker's task is
// above the loop on the same core and writes all three without a wait.
// Portable, host-tested (test_speaker_pace).
class SpeakerPace {
public:
  // The loop's two readers, a window each: the status line, and a list's
  // motion.
  enum class Window : uint8_t { Status, Motion };
  struct Taken {
    uint32_t timed;     // releases timed against the one before
    uint32_t late;      // ... of them late
    uint32_t maxGapUs;  // the longest of those waits (0: none timed)
  };

  // ---- the pump ----

  // A pass with nothing to queue for want of audio, or a buffer M5.Speaker
  // didn't take: whatever is queued next doesn't follow.
  void quiet() { flowing_ = false; }
  // The pump's pull came back. `full`: a whole buffer of the ring's audio
  // (a short one ends in its fade to 0, and the audio's own gap comes after
  // it). True: the buffer follows the one before, and its release is to be
  // timed.
  bool pulled(bool full) {
    const bool follows = flowing_ && full;
    flowing_ = full;
    return follows;
  }

  // ---- M5.Speaker's task ----

  // A queued buffer was released at `nowUs` (any microsecond clock: its
  // wrap comes out in the subtraction). `follows`: what pulled() said of
  // it. `depthUs`: what the I2S's DMA holds.
  void released(uint32_t nowUs, bool follows, uint32_t depthUs) {
    const uint32_t gapUs = nowUs - lastUs_;
    lastUs_ = nowUs;
    if (!follows) return;
    const bool isLate = gapUs > depthUs;
    if (isLate) late_.fetch_add(1, std::memory_order_relaxed);
    for (Counts& c : windows_) {
      c.timed.fetch_add(1, std::memory_order_relaxed);
      if (isLate) c.late.fetch_add(1, std::memory_order_relaxed);
      if (gapUs > c.maxGapUs.load(std::memory_order_relaxed)) c.maxGapUs.store(gapUs, std::memory_order_relaxed);
    }
  }

  // ---- the loop ----

  // Late releases since the boot.
  uint32_t late() const { return late_.load(std::memory_order_relaxed); }
  // A window's figures since it was last taken.
  Taken take(Window w) {
    Counts& c = windows_[static_cast<uint8_t>(w)];
    Taken t;
    t.timed = c.timed.exchange(0, std::memory_order_relaxed);
    t.late = c.late.exchange(0, std::memory_order_relaxed);
    t.maxGapUs = c.maxGapUs.exchange(0, std::memory_order_relaxed);
    return t;
  }

private:
  struct Counts {
    std::atomic<uint32_t> timed{0};
    std::atomic<uint32_t> late{0};
    std::atomic<uint32_t> maxGapUs{0};
  };

  bool flowing_ = false;  // the pump's: the last pull was a full buffer, and no quiet pass since
  uint32_t lastUs_ = 0;   // M5.Speaker's task's: the last release
  std::atomic<uint32_t> late_{0};
  Counts windows_[2];
};
