// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <atomic>
#include <cstdint>

#include "EqCurve.h"

// The equalizer on the Bluetooth output (docs/EQ.md): EqCurve's five bands
// on interleaved stereo int16 frames, in place. BtSink::onData runs it
// after the gain stage and before the sleep timer's fade (after the beat
// tracker's tap, which keeps the music as decoded).
//
// The filters: a state-variable filter per band and channel (Simper's
// trapezoidal SVF, the same response as the RBJ biquad), in float, the
// audio in int16 units. On the bass, float biquads measured -60..-67 dBFS
// of noise in direct form II (ESP-DSP's kernels) and -86 transposed; the
// SVF -127 or better (EQ.md section 4). The precut and the high shelf's own
// gain are one gain on the way into float, so every band is
// out = in + m1 * band + m2 * low.
//
// Never a click:
//   - A flat curve is a bypass: the audio passes bit-exact, nothing runs.
//   - Out of the bypass the filters first settle on the music for
//     kWarmFrames (~12 ms) with the flat curve, which passes the audio
//     exactly, then the new curve ramps in.
//   - From one curve to the next, every band's gain and the precut move in
//     dB along a straight line in kRampFrames (~93 ms): the coefficients
//     are designed afresh at each block's end and moved there per frame
//     from the block before's (the SVF takes moving coefficients smoothly;
//     a step per block was a 2,300 LSB click on a 24 dB swing), and so is
//     the input's gain (a change mid-ramp starts a new line from the point
//     reached, mid-warm replaces the curve waiting). A ramp to the flat
//     curve ends in the bypass.
//   - restart() (a new or resumed stream: the listener heard silence) goes
//     to the curve at once, the filters' memory cleared.
// On the way the stage may pass a little more level than either curve does:
// the line's precut is under the peak of the curve between by up to 0.23 dB
// (found; between two far-apart curves of the listener's own), and the
// filters' memory holds the level the input had a moment before, so a tone
// has come out up to 0.75 dB over its input for part of a ramp (found;
// 0.001 dB between two presets, nothing on a 1 dB step). Under the gain
// stage's 2 dB of headroom that reaches no full scale; a sample that does
// is held there and counted (clipped()). EQ.md section 5; test_eq.
// A channel's silent block (a pause plays zeros) once its filters have rung
// down to under 1e-3 of an LSB clears them, and with both channels so the
// block skips them: no denormals (in a channel that is silent while the
// other plays either), no work.
//
// Two sides on different tasks:
//   control (one task at a time): set(), setWord()
//   audio (one task, the Bluetooth data callback): process(), restart()
// The curve is one atomic word (eqcurve::pack()), so process() never
// blocks; when several arrive between two blocks, the latest counts.
class EqStage {
public:
  static constexpr uint32_t kBlock = 128;        // frames per pass through the filters
  static constexpr uint32_t kRampFrames = 4096;  // ~93 ms from one curve to the next
  static constexpr uint32_t kWarmFrames = 512;   // ~12 ms out of the bypass

  EqStage();

  // ---- control side ----
  void set(const eqcurve::Gains& g) { setWord(eqcurve::pack(g)); }
  void setWord(uint32_t word) { word_.store(word, std::memory_order_release); }
  // (Not word(): Arduino.h has a word() macro.)
  uint32_t curveWord() const { return word_.load(std::memory_order_relaxed); }

  // ---- audio side ----
  // Equalizes `frames` stereo frames in place.
  void process(int16_t* lr, uint32_t frames);
  // A new or resumed stream: the curve applies at once, from silence.
  void restart();

  // ---- stats (any task) ----
  // Filtering: not in the bypass.
  bool engaged() const { return engaged_.load(std::memory_order_relaxed); }
  // Samples held at full scale since the start. The precut keeps a steady
  // tone below it; a peak that the filters' phase shifts raise can reach it.
  uint32_t clipped() const { return clipped_.load(std::memory_order_relaxed); }
  // The largest of the filters' memory, in LSB: both channels', or one's
  // (0 left, 1 right). Audio side; for test_eq: a silent block clears it to
  // exactly 0.
  float memoryPeak(int channel = -1) const;

private:
  enum class Mode : uint8_t { Bypass, Warm, Ramp, Steady };
  struct Coef {
    float a1, a2, a3, m1, m2;
  };
  struct Point {  // a curve in float: the gains and the precut, in dB
    float db[eqcurve::kBands];
    float precut;
    bool flat() const;
  };

  static Point pointOf(uint32_t word);
  void retarget(uint32_t word);
  Point at(uint32_t done) const;  // the ramp's point `done` frames in
  void design(const Point& p, Coef* c, float& inGain) const;
  void forget();  // memory zeroed
  void clear();   // ... and the flat curve's coefficients, unity gain
  // A channel (its memory at `at`: 0 left, 2 right) with silence in: once
  // its filters have rung down, their memory zeroed. True: it is zero.
  bool settle(int at);
  // A block through the five bands: their coefficients moved per frame from
  // `from` to coef_ (a ramp), or coef_ throughout (from == nullptr).
  void filter(int16_t* lr, uint32_t n, float gain0, float gain1, const Coef* from);
  static void runBand(const Coef& c, float* s, float* f, uint32_t n);
  static void runBandMoving(const Coef& c0, const Coef& c1, float* s, float* f, uint32_t n);

  std::atomic<uint32_t> word_;
  std::atomic<bool> engaged_{false};
  std::atomic<uint32_t> clipped_{0};

  // ---- audio side ----
  uint32_t seen_;
  Mode mode_ = Mode::Bypass;
  Point from_{}, to_{};
  uint32_t rampDone_ = 0;
  uint32_t warmLeft_ = 0;
  float gain_ = 1.0f;  // the input's gain at the end of the last block
  float warp_[eqcurve::kBands];
  float invQ_[eqcurve::kBands];
  Coef coef_[eqcurve::kBands];
  // Each band's memory: the two integrators' states, left then right.
  float state_[eqcurve::kBands][4];
  float scratch_[kBlock * 2];
};
