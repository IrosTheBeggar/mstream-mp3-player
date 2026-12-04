// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#include "EqStage.h"

#include <cmath>

// This file's functions at -O2 on the ESP32 (the build is -Os; GCC leaves
// the constructor there, which runs once). Measured with Qb on a Core2 at
// 240 MHz (docs/EQ.md sections 4 and 9): Loudness steady 362.7 -> 256.0
// cycles a stereo frame (6.67 % -> 4.70 % of a core), ramping 509.4 ->
// 426.0. The steady path went from ~233 instructions a frame to ~206:
// runBand's five loops 165 -> 155 (-Os left that loop unrotated, a branch
// and a jump a frame; -O2 runs it under the zero-overhead loop
// instruction) and filter()'s conversions 68 -> 51; and from ~1.56 cycles
// an instruction to ~1.24. The float operations are the same at both
// levels (the same fused multiply-adds): the output is bit for bit the
// same. (The host builds keep their own flags; the bypass, a flat curve,
// runs no filter.)
#if defined(__XTENSA__)
#pragma GCC optimize("O2")
#endif

using eqcurve::kBand;
using eqcurve::kBands;
using eqcurve::Kind;

namespace {

constexpr float kPi = 3.14159265358979f;
constexpr float kLn10Over80 = 0.0287823137f;  // ln(10) / 80: dB to sqrt(A) = 10^(dB/80)
constexpr float kLn10Over20 = 0.115129255f;   // ln(10) / 20: dB to a gain, 10^(dB/20)
constexpr float kQuiet = 1e-3f;               // filter memory below this is gone (in LSB)

}  // namespace

// One band over a block, in place: Simper's trapezoidal SVF with the band's
// gain folded into m1 and m2 (out = in + m1 * band-pass + m2 * low-pass).
// Both channels in one pass, so their chains overlap.
void EqStage::runBand(const Coef& c, float* s, float* f, uint32_t n) {
  const float a1 = c.a1, a2 = c.a2, a3 = c.a3, m1 = c.m1, m2 = c.m2;
  float ic1L = s[0], ic2L = s[1], ic1R = s[2], ic2R = s[3];
  for (uint32_t i = 0; i < n; ++i) {
    const float xL = f[2 * i], xR = f[2 * i + 1];
    const float v3L = xL - ic2L, v3R = xR - ic2R;
    const float v1L = a1 * ic1L + a2 * v3L, v1R = a1 * ic1R + a2 * v3R;
    const float v2L = ic2L + a2 * ic1L + a3 * v3L, v2R = ic2R + a2 * ic1R + a3 * v3R;
    ic1L = 2.0f * v1L - ic1L;
    ic1R = 2.0f * v1R - ic1R;
    ic2L = 2.0f * v2L - ic2L;
    ic2R = 2.0f * v2R - ic2R;
    f[2 * i] = xL + m1 * v1L + m2 * v2L;
    f[2 * i + 1] = xR + m1 * v1R + m2 * v2R;
  }
  s[0] = ic1L;
  s[1] = ic2L;
  s[2] = ic1R;
  s[3] = ic2R;
}

// The same with the coefficients moved per frame from c0 to c1 (c1 at the
// block's last frame): a ramp's blocks.
void EqStage::runBandMoving(const Coef& c0, const Coef& c1, float* s, float* f, uint32_t n) {
  const float da1 = c1.a1 - c0.a1, da2 = c1.a2 - c0.a2, da3 = c1.a3 - c0.a3;
  const float dm1 = c1.m1 - c0.m1, dm2 = c1.m2 - c0.m2;
  const float inv = 1.0f / static_cast<float>(n);
  float ic1L = s[0], ic2L = s[1], ic1R = s[2], ic2R = s[3];
  for (uint32_t i = 0; i < n; ++i) {
    const float t = static_cast<float>(i + 1) * inv;
    const float a1 = c0.a1 + t * da1, a2 = c0.a2 + t * da2, a3 = c0.a3 + t * da3;
    const float m1 = c0.m1 + t * dm1, m2 = c0.m2 + t * dm2;
    const float xL = f[2 * i], xR = f[2 * i + 1];
    const float v3L = xL - ic2L, v3R = xR - ic2R;
    const float v1L = a1 * ic1L + a2 * v3L, v1R = a1 * ic1R + a2 * v3R;
    const float v2L = ic2L + a2 * ic1L + a3 * v3L, v2R = ic2R + a2 * ic1R + a3 * v3R;
    ic1L = 2.0f * v1L - ic1L;
    ic1R = 2.0f * v1R - ic1R;
    ic2L = 2.0f * v2L - ic2L;
    ic2R = 2.0f * v2R - ic2R;
    f[2 * i] = xL + m1 * v1L + m2 * v2L;
    f[2 * i + 1] = xR + m1 * v1R + m2 * v2R;
  }
  s[0] = ic1L;
  s[1] = ic2L;
  s[2] = ic1R;
  s[3] = ic2R;
}

bool EqStage::Point::flat() const {
  if (precut != 0.0f) return false;
  for (int b = 0; b < kBands; ++b)
    if (db[b] != 0.0f) return false;
  return true;
}

EqStage::EqStage() : word_(eqcurve::flatWord()), seen_(eqcurve::flatWord()) {
  for (int b = 0; b < kBands; ++b) {
    warp_[b] = std::tan(kPi * kBand[b].hz / eqcurve::kRate);
    invQ_[b] = 1.0f / kBand[b].q;
  }
  clear();
}

EqStage::Point EqStage::pointOf(uint32_t word) {
  const eqcurve::Gains g = eqcurve::gainsOf(word);
  Point p{};
  for (int b = 0; b < kBands; ++b) p.db[b] = static_cast<float>(g.db[b]);
  p.precut = eqcurve::precutDbOf(word);
  return p;
}

EqStage::Point EqStage::at(uint32_t done) const {
  if (done >= kRampFrames) return to_;  // exactly the curve (from + (to - from) may miss it by a bit)
  const float t = static_cast<float>(done) / static_cast<float>(kRampFrames);
  Point p{};
  for (int b = 0; b < kBands; ++b) p.db[b] = from_.db[b] + t * (to_.db[b] - from_.db[b]);
  p.precut = from_.precut + t * (to_.precut - from_.precut);
  return p;
}

// The SVF's coefficients for a curve (Simper, SvfLinearTrapOptimised2):
// g = tan(pi f / fs), k = 1 / Q, a1 = 1 / (1 + g (g + k)), a2 = g a1,
// a3 = g a2. A = 10^(dB/40). A flat band comes out exactly m1 = m2 = 0
// (sqrt(A) = exp(0) = 1), so the flat curve passes its input exactly.
void EqStage::design(const Point& p, Coef* c, float& inGain) const {
  float shelfDb = 0.0f;
  for (int b = 0; b < kBands; ++b) {
    const float sA = std::exp(p.db[b] * kLn10Over80);
    const float A = sA * sA;
    float g = warp_[b], k = invQ_[b], m1 = 0.0f, m2 = 0.0f;
    switch (kBand[b].kind) {
      case Kind::Peak:  // bell: k = 1 / (Q A), m1 = k (A^2 - 1)
        k = invQ_[b] / A;
        m1 = k * (A * A - 1.0f);
        break;
      case Kind::LowShelf:  // g / sqrt(A), m1 = k (A - 1), m2 = A^2 - 1
        g = g / sA;
        m1 = k * (A - 1.0f);
        m2 = A * A - 1.0f;
        break;
      case Kind::HighShelf:  // g sqrt(A); m0 = A^2, m1 = k (1 - A) A, m2 = 1 - A^2, all over m0
        g = g * sA;
        m1 = k * (1.0f - A) / A;
        m2 = 1.0f / (A * A) - 1.0f;
        shelfDb = p.db[b];  // m0 = A^2 = 10^(dB/20), applied with the precut
        break;
    }
    const float a1 = 1.0f / (1.0f + g * (g + k));
    c[b] = Coef{a1, g * a1, g * g * a1, m1, m2};
  }
  // (expf, as the bands' own: powf is two frames deeper on the callback's
  // stack and slower, and exp(0) is exactly 1 too.)
  inGain = std::exp((shelfDb - p.precut) * kLn10Over20);
}

void EqStage::forget() {
  for (auto& s : state_)
    for (float& v : s) v = 0.0f;
}

void EqStage::clear() {
  forget();
  design(Point{}, coef_, gain_);
}

float EqStage::memoryPeak(int channel) const {
  float m = 0.0f;
  for (const auto& s : state_) {
    for (int k = 0; k < 4; ++k) {
      if (channel >= 0 && k / 2 != channel) continue;
      m = std::fabs(s[k]) > m ? std::fabs(s[k]) : m;
    }
  }
  return m;
}

bool EqStage::settle(int at) {
  for (const auto& s : state_) {
    if (std::fabs(s[at]) > kQuiet || std::fabs(s[at + 1]) > kQuiet) return false;
  }
  for (auto& s : state_) s[at] = s[at + 1] = 0.0f;
  return true;
}

void EqStage::retarget(uint32_t word) {
  seen_ = word;
  const Point target = pointOf(word);
  switch (mode_) {
    case Mode::Bypass:
      if (target.flat()) return;
      // (The coefficients are the flat curve's here: every way into the
      // bypass leaves them so, and a design now would be the callback's
      // deepest stack. Only the memory starts afresh.)
      forget();
      from_ = Point{};
      to_ = target;
      warmLeft_ = kWarmFrames;
      mode_ = Mode::Warm;
      engaged_.store(true, std::memory_order_relaxed);
      return;
    case Mode::Warm:  // nothing heard has changed yet
      if (target.flat()) {
        mode_ = Mode::Bypass;
        engaged_.store(false, std::memory_order_relaxed);
        return;
      }
      to_ = target;
      return;
    case Mode::Ramp:
      from_ = at(rampDone_);
      break;
    case Mode::Steady:
      from_ = to_;
      break;
  }
  to_ = target;
  rampDone_ = 0;
  mode_ = Mode::Ramp;
}

void EqStage::restart() {
  const uint32_t word = word_.load(std::memory_order_acquire);
  seen_ = word;
  clear();
  to_ = from_ = pointOf(word);
  if (to_.flat()) {
    mode_ = Mode::Bypass;
    engaged_.store(false, std::memory_order_relaxed);
    return;
  }
  design(to_, coef_, gain_);
  mode_ = Mode::Steady;
  engaged_.store(true, std::memory_order_relaxed);
}

void EqStage::process(int16_t* lr, uint32_t frames) {
  const uint32_t word = word_.load(std::memory_order_acquire);
  if (word != seen_) retarget(word);
  while (frames > 0 && mode_ != Mode::Bypass) {
    const uint32_t n = frames < kBlock ? frames : kBlock;
    const float gain0 = gain_;
    Coef before[kBands];
    const Coef* from = nullptr;
    if (mode_ == Mode::Warm) {
      // The flat curve (clear()'s), so the block passes exactly; the ramp
      // starts with the next one.
      if (warmLeft_ > n) {
        warmLeft_ -= n;
      } else {
        warmLeft_ = 0;
        rampDone_ = 0;
        mode_ = Mode::Ramp;
      }
    } else if (mode_ == Mode::Ramp) {
      // The block ends on the ramp's point after it: the gain and the
      // coefficients move there across the block, frame by frame.
      for (int b = 0; b < kBands; ++b) before[b] = coef_[b];
      from = before;
      rampDone_ = rampDone_ + n < kRampFrames ? rampDone_ + n : kRampFrames;
      design(at(rampDone_), coef_, gain_);
      if (rampDone_ == kRampFrames) mode_ = Mode::Steady;
    }
    filter(lr, n, gain0, gain_, from);
    lr += 2 * n;
    frames -= n;
    if (mode_ == Mode::Steady && to_.flat()) {
      mode_ = Mode::Bypass;  // the block just played was the flat curve: exact
      engaged_.store(false, std::memory_order_relaxed);
    }
  }
}

void EqStage::filter(int16_t* lr, uint32_t n, float gain0, float gain1, const Coef* from) {
  float* f = scratch_;
  const uint32_t samples = 2 * n;
  // Into float with the input's gain, moved per frame to gain1 at the end.
  const float step = (gain1 - gain0) / static_cast<float>(n);
  int32_t anyL = 0, anyR = 0;
  for (uint32_t i = 0; i < n; ++i) {
    const float g = gain0 + step * static_cast<float>(i + 1);
    anyL |= lr[2 * i];
    anyR |= lr[2 * i + 1];
    f[2 * i] = static_cast<float>(lr[2 * i]) * g;
    f[2 * i + 1] = static_cast<float>(lr[2 * i + 1]) * g;
  }
  // A channel with silence in, once its filters have rung down: their memory
  // zeroed, so its zeros stay exactly zeros through them (a track with one
  // channel silent kept that channel's memory denormal for as long as the
  // other played). Both channels: zeros out, as they are, and no work.
  const bool restL = anyL == 0 && settle(0);
  const bool restR = anyR == 0 && settle(2);
  if (restL && restR) return;
  for (int b = 0; b < kBands; ++b) {
    if (from)
      runBandMoving(from[b], coef_[b], state_[b], f, n);
    else
      runBand(coef_[b], state_[b], f, n);
  }
  // Back to int16: rounded half away from zero, held at full scale.
  uint32_t clipped = 0;
  for (uint32_t i = 0; i < samples; ++i) {
    float v = f[i];
    if (v > 32767.0f) {
      v = 32767.0f;
      ++clipped;
    } else if (v < -32768.0f) {
      v = -32768.0f;
      ++clipped;
    }
    lr[i] = static_cast<int16_t>(static_cast<int32_t>(v + (v >= 0.0f ? 0.5f : -0.5f)));
  }
  if (clipped) clipped_.fetch_add(clipped, std::memory_order_relaxed);
}
