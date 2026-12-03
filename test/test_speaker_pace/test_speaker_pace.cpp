// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// Host tests for SpeakerPace, the count of speaker buffers released later
// than the I2S's DMA holds (lib/core/SpeakerPace.h): an even pace is never
// late, a wait over the depth is and exactly the depth is not, only a full
// buffer behind a full one is timed (never the first after a quiet pass,
// nor a short one, nor the one after either, however long they waited), a
// held-off stretch counts once and its catch-up not at all, the two windows
// are taken apart and the total stays, and the clock may wrap. The speaker
// is modelled as SpeakerSink drives the class: the pump says of each buffer
// whether it follows as it queues it, and M5.Speaker's task releases them in
// that order, each with what was said of it.
// Run: pio test -e native -f test_speaker_pace
#include <unity.h>

#include <cstdint>
#include <deque>

#include "SpeakerPace.h"

namespace {
constexpr uint32_t kDepthUs = 46440;   // the sink's DMA: 8 x 256 frames at 44.1 kHz
constexpr uint32_t kBufferUs = 23220;  // 1,024 frames

using Window = SpeakerPace::Window;

// The sink's two sides around a SpeakerPace: what the pump queued and has
// not seen released yet, and M5.Speaker's clock.
struct Speaker {
  SpeakerPace pace;
  std::deque<bool> queued;  // each buffer's "follows", as SpeakerSink keeps it beside the buffer
  uint32_t nowUs = 1000000;

  // The pump: a buffer pulled and queued.
  void queue(bool full) { queued.push_back(pace.pulled(full)); }
  // The pump: a pass with no audio.
  void quiet() { pace.quiet(); }
  // M5.Speaker's task: the oldest queued buffer released `afterUs` after
  // the release before.
  void release(uint32_t afterUs) {
    nowUs += afterUs;
    const bool follows = queued.front();
    queued.pop_front();
    pace.released(nowUs, follows, kDepthUs);
  }
  // A buffer queued and released at once (the queue never more than one deep).
  void play(bool full, uint32_t afterUs) {
    queue(full);
    release(afterUs);
  }
};

void expect(const SpeakerPace::Taken& t, uint32_t timed, uint32_t late, uint32_t maxGapUs) {
  TEST_ASSERT_EQUAL_UINT32(timed, t.timed);
  TEST_ASSERT_EQUAL_UINT32(late, t.late);
  TEST_ASSERT_EQUAL_UINT32(maxGapUs, t.maxGapUs);
}
}  // namespace

void setUp() {}
void tearDown() {}

// Nothing released yet: nothing timed, nothing late, in either window.
void test_nothing_released_is_nothing_timed() {
  Speaker s;
  TEST_ASSERT_EQUAL_UINT32(0, s.pace.late());
  expect(s.pace.take(Window::Status), 0, 0, 0);
  expect(s.pace.take(Window::Motion), 0, 0, 0);
}

// A track playing with nothing in its way: every buffer but the first is
// timed, a buffer's length after the one before, and none is late.
void test_an_even_pace_is_never_late() {
  Speaker s;
  for (int i = 0; i < 100; ++i) s.play(true, kBufferUs);
  TEST_ASSERT_EQUAL_UINT32(0, s.pace.late());
  expect(s.pace.take(Window::Status), 99, 0, kBufferUs);
  expect(s.pace.take(Window::Motion), 99, 0, kBufferUs);
}

// The rule's edge: exactly what the DMA holds is in time, a microsecond
// more is late.
void test_over_the_depth_is_late_and_the_depth_is_not() {
  Speaker s;
  s.play(true, kBufferUs);
  s.play(true, kDepthUs);
  TEST_ASSERT_EQUAL_UINT32(0, s.pace.late());
  expect(s.pace.take(Window::Status), 1, 0, kDepthUs);
  s.play(true, kDepthUs + 1);
  TEST_ASSERT_EQUAL_UINT32(1, s.pace.late());
  expect(s.pace.take(Window::Status), 1, 1, kDepthUs + 1);
}

// The stutter's shape (2026-12-01): M5.Speaker's task held off for 113 ms
// with buffers queued, then the DMA filled again as fast as it writes. One
// late release, the longest wait its own; the quick ones after it are timed
// and in time.
void test_a_hold_off_is_late_once_and_its_catch_up_is_not() {
  Speaker s;
  s.queue(true);
  s.queue(true);
  s.queue(true);
  s.release(kBufferUs);
  s.release(kBufferUs);
  s.queue(true);
  s.queue(true);
  s.release(112900);  // held off
  s.release(900);     // the DMA empty: two buffers go in at once
  s.release(1100);
  s.queue(true);
  s.release(kBufferUs);
  TEST_ASSERT_EQUAL_UINT32(1, s.pace.late());
  expect(s.pace.take(Window::Motion), 5, 1, 112900);
}

// The pump held off instead, M5.Speaker's task with nothing queued behind
// the buffer it finished: the buffer that comes at last still follows (the
// pump waited for no audio), and its release is late.
void test_a_pump_held_off_is_late_too() {
  Speaker s;
  s.play(true, kBufferUs);
  s.play(true, kBufferUs);
  s.play(true, 95000);  // queued 70 ms late, released as soon as it was mixed
  s.play(true, kBufferUs);
  TEST_ASSERT_EQUAL_UINT32(1, s.pace.late());
  expect(s.pace.take(Window::Status), 3, 1, 95000);
}

// A pause, a stop, the ring handed to Bluetooth and back: the pump's quiet
// passes. The first buffer after them is not timed, however long ago the
// one before it was released; the next one is.
void test_the_first_buffer_after_a_quiet_pass_is_not_timed() {
  Speaker s;
  s.play(true, kBufferUs);
  s.play(true, kBufferUs);
  s.quiet();
  s.quiet();
  s.play(true, 3000000);  // three seconds paused
  s.play(true, kBufferUs);
  TEST_ASSERT_EQUAL_UINT32(0, s.pace.late());
  expect(s.pace.take(Window::Status), 2, 0, kBufferUs);
}

// A track's end without a join, an underrun: a short buffer (its fade to 0
// behind it), then the wait for audio, which no quiet pass need mark. Not
// the short one, nor the full one after it, is timed.
void test_a_short_buffer_and_the_one_after_it_are_not_timed() {
  Speaker s;
  s.play(true, kBufferUs);
  s.play(true, kBufferUs);
  s.play(false, kBufferUs);  // the track's last frames
  s.play(true, 400000);      // the next track's first buffer
  s.play(true, kBufferUs);
  s.play(true, kBufferUs);
  TEST_ASSERT_EQUAL_UINT32(0, s.pace.late());
  expect(s.pace.take(Window::Status), 3, 0, kBufferUs);
}

// A seek: the ring emptied and refilled between two full buffers. The pump
// waits for the audio (a quiet pass), so the full buffer after it does not
// follow, though both it and the one before were full.
void test_a_wait_for_audio_between_two_full_buffers_breaks_the_chain() {
  Speaker s;
  s.play(true, kBufferUs);
  s.play(true, kBufferUs);
  s.quiet();
  s.play(true, 180000);
  TEST_ASSERT_EQUAL_UINT32(0, s.pace.late());
  expect(s.pace.take(Window::Status), 1, 0, kBufferUs);
}

// A buffer M5.Speaker didn't take is never released: the sink says quiet(),
// and the next one is not timed against a release that is two buffers back.
void test_a_buffer_not_taken_breaks_the_chain() {
  Speaker s;
  s.play(true, kBufferUs);
  s.play(true, kBufferUs);
  (void)s.pace.pulled(true);  // pulled, refused by playRaw()
  s.quiet();
  s.play(true, 2 * kBufferUs + 5000);
  TEST_ASSERT_EQUAL_UINT32(0, s.pace.late());
  expect(s.pace.take(Window::Status), 1, 0, kBufferUs);
}

// What is said of a buffer as it is queued holds when it is released, three
// buffers later: the queue is as deep as the sink's.
void test_what_was_said_of_a_buffer_goes_with_it() {
  Speaker s;
  s.queue(true);   // the first: doesn't follow
  s.queue(true);   // follows
  s.queue(false);  // short: doesn't
  s.release(kBufferUs);
  s.release(60000);  // timed, and late
  s.queue(true);     // behind the short one: doesn't follow
  s.queue(true);     // follows
  s.release(70000);  // the short one: not timed
  s.release(80000);  // not timed
  s.release(50000);  // timed, and late
  TEST_ASSERT_EQUAL_UINT32(2, s.pace.late());
  expect(s.pace.take(Window::Status), 2, 2, 60000);
}

// The status line's window and a motion's are taken apart; the total since
// the boot is neither's, and no take moves it.
void test_the_windows_are_taken_apart_and_the_total_stays() {
  Speaker s;
  s.play(true, kBufferUs);
  s.play(true, 60000);
  expect(s.pace.take(Window::Status), 1, 1, 60000);
  s.play(true, kBufferUs);
  s.play(true, 70000);
  expect(s.pace.take(Window::Motion), 3, 2, 70000);
  expect(s.pace.take(Window::Status), 2, 1, 70000);
  expect(s.pace.take(Window::Status), 0, 0, 0);
  expect(s.pace.take(Window::Motion), 0, 0, 0);
  s.play(true, kBufferUs);
  expect(s.pace.take(Window::Motion), 1, 0, kBufferUs);
  TEST_ASSERT_EQUAL_UINT32(2, s.pace.late());
}

// The microsecond clock is the low 32 bits of the device's: it wraps every
// 71.6 minutes, between two releases as anywhere.
void test_the_clock_may_wrap() {
  Speaker s;
  s.nowUs = UINT32_MAX - 60000;
  s.play(true, kBufferUs);
  s.play(true, kBufferUs);  // 13,560 us before the wrap
  s.play(true, kBufferUs);  // past it: timed across the wrap, and in time
  TEST_ASSERT_TRUE(s.nowUs < kBufferUs);
  s.play(true, 50000);
  TEST_ASSERT_EQUAL_UINT32(1, s.pace.late());
  expect(s.pace.take(Window::Status), 3, 1, 50000);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_nothing_released_is_nothing_timed);
  RUN_TEST(test_an_even_pace_is_never_late);
  RUN_TEST(test_over_the_depth_is_late_and_the_depth_is_not);
  RUN_TEST(test_a_hold_off_is_late_once_and_its_catch_up_is_not);
  RUN_TEST(test_a_pump_held_off_is_late_too);
  RUN_TEST(test_the_first_buffer_after_a_quiet_pass_is_not_timed);
  RUN_TEST(test_a_short_buffer_and_the_one_after_it_are_not_timed);
  RUN_TEST(test_a_wait_for_audio_between_two_full_buffers_breaks_the_chain);
  RUN_TEST(test_a_buffer_not_taken_breaks_the_chain);
  RUN_TEST(test_what_was_said_of_a_buffer_goes_with_it);
  RUN_TEST(test_the_windows_are_taken_apart_and_the_total_stays);
  RUN_TEST(test_the_clock_may_wrap);
  return UNITY_END();
}
