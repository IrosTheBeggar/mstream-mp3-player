// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstdint>

// What arrived of a run of numbered frames: which numbers came, which came
// more than once, which came out of order and which never did. The link
// spike's receiving end keeps one for each `Et` it hears
// (src/spike/EspNowSpike.h; docs/SWAP-MODE.md section 9), and swap mode's
// receive window will need the same bookkeeping.
//
// A sender numbers its frames from `first` upwards, one each. The receiver
// notes every number as it arrives, and the tally says of each:
//   Fresh   its first arrival, above every number before it;
//   Late    its first arrival, below a number that came earlier (out of
//           order);
//   Repeat  it came before: a retry of a frame whose acknowledgement was
//           lost, or the sender's own resend;
//   Old     below `first`, or kWindow or more below the highest: too far
//           back to tell a first arrival from a repeat. Counted apart, as
//           neither.
// It keeps the highest number and a bit for each of the kWindow numbers up
// to it, so its state is 40 bytes however long the run.
//
// Numbers stay below 2^32 - 1 (next() is one above the highest). Not
// thread-safe: one writer, or the caller's lock around it.
class SeqTally {
 public:
  static constexpr uint32_t kWindow = 64;

  enum class Kind : uint8_t { Fresh, Late, Repeat, Old };

  explicit constexpr SeqTally(uint32_t first = 0) : first_(first), next_(first) {}

  Kind note(uint32_t seq) {
    if (seq >= next_) {
      // Numbers passed over: lost, unless they still come (Late).
      const uint32_t over = seq - next_;
      if (over > 0) {
        ++jumps_;
        if (over > longestJump_) longestJump_ = over;
      }
      seen_ = over + 1 >= kWindow ? 0 : seen_ << (over + 1);
      seen_ |= 1;
      next_ = seq + 1;
      ++arrived_;
      return Kind::Fresh;
    }
    const uint32_t back = next_ - 1 - seq;  // how far below the highest
    if (seq < first_ || back >= kWindow) {
      ++old_;
      return Kind::Old;
    }
    const uint64_t bit = uint64_t{1} << back;
    if (seen_ & bit) {
      ++repeats_;
      return Kind::Repeat;
    }
    seen_ |= bit;
    ++arrived_;
    ++late_;
    return Kind::Late;
  }

  // Frames noted, of every kind.
  uint32_t frames() const { return arrived_ + repeats_ + old_; }
  // Numbers that arrived: their first arrivals, Fresh and Late.
  uint32_t arrived() const { return arrived_; }
  // ... of which Late.
  uint32_t late() const { return late_; }
  uint32_t repeats() const { return repeats_; }
  uint32_t old() const { return old_; }
  // One above the highest number that arrived (`first` before any did).
  uint32_t next() const { return next_; }
  // Numbers from `first` to the highest that arrived which did not arrive
  // themselves: lost so far (one inside the window may still come Late; one
  // that came Old stays counted here).
  uint32_t missing() const { return next_ - first_ - arrived_; }
  // The same of a whole run of `total` numbers, its unheard end included.
  uint32_t missingOf(uint32_t total) const { return total > arrived_ ? total - arrived_ : 0; }
  // The times the numbers went up by more than one, and the most numbers
  // passed over at once: the longest burst of losses, unless some of them
  // came Late.
  uint32_t jumps() const { return jumps_; }
  uint32_t longestJump() const { return longestJump_; }

 private:
  uint32_t first_;
  uint32_t next_;
  uint64_t seen_ = 0;  // bit k: the number next_ - 1 - k arrived
  uint32_t arrived_ = 0;
  uint32_t late_ = 0;
  uint32_t repeats_ = 0;
  uint32_t old_ = 0;
  uint32_t jumps_ = 0;
  uint32_t longestJump_ = 0;
};
