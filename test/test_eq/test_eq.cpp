// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// Host test of the equalizer (docs/EQ.md): EqCurve's bands, presets,
// response, peak and words, and EqStage on stereo int16 in 128-frame calls,
// as BtSink::onData runs it. The reference is the RBJ biquad in double with
// exact coefficients (transposed direct form II).
// Run: pio test -e native -f test_eq
#include <unity.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

#include "EqCurve.h"
#include "EqStage.h"

using eqcurve::Gains;
using eqcurve::kBand;
using eqcurve::kBands;
using eqcurve::Kind;
using eqcurve::Preset;

namespace {

constexpr double kFs = 44100.0;
constexpr uint32_t kCall = 128;  // frames per data callback

Gains curve(int a, int b, int c, int d, int e) {
  Gains g;
  const int v[kBands] = {a, b, c, d, e};
  for (int i = 0; i < kBands; ++i) g.db[i] = static_cast<int8_t>(v[i]);
  return g;
}

// ---- the reference: RBJ biquads in double, exact coefficients ----
struct Biquad {
  double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, s1 = 0, s2 = 0;
  double run(double x) {
    const double y = b0 * x + s1;
    s1 = b1 * x - a1 * y + s2;
    s2 = b2 * x - a2 * y;
    return y;
  }
};

Biquad rbj(Kind kind, double f, double q, double db) {
  const double A = std::pow(10.0, db / 40.0), w0 = 2 * M_PI * f / kFs;
  const double c = std::cos(w0), alpha = std::sin(w0) / (2 * q);
  double b0, b1, b2, a0, a1, a2;
  if (kind == Kind::Peak) {
    b0 = 1 + alpha * A, b1 = -2 * c, b2 = 1 - alpha * A;
    a0 = 1 + alpha / A, a1 = -2 * c, a2 = 1 - alpha / A;
  } else {
    const double sA = 2 * std::sqrt(A) * alpha;
    if (kind == Kind::LowShelf) {
      b0 = A * ((A + 1) - (A - 1) * c + sA), b1 = 2 * A * ((A - 1) - (A + 1) * c);
      b2 = A * ((A + 1) - (A - 1) * c - sA), a0 = (A + 1) + (A - 1) * c + sA;
      a1 = -2 * ((A - 1) + (A + 1) * c), a2 = (A + 1) + (A - 1) * c - sA;
    } else {
      b0 = A * ((A + 1) + (A - 1) * c + sA), b1 = -2 * A * ((A - 1) + (A + 1) * c);
      b2 = A * ((A + 1) + (A - 1) * c - sA), a0 = (A + 1) - (A - 1) * c + sA;
      a1 = 2 * ((A - 1) - (A + 1) * c), a2 = (A + 1) - (A - 1) * c - sA;
    }
  }
  Biquad bq;
  bq.b0 = b0 / a0, bq.b1 = b1 / a0, bq.b2 = b2 / a0, bq.a1 = a1 / a0, bq.a2 = a2 / a0;
  return bq;
}

// The digital filters' response in double, dB.
double digitalDb(const Gains& g, double hz) {
  const double w = 2 * M_PI * hz / kFs;
  double power = 1;
  for (int b = 0; b < kBands; ++b) {
    const Biquad q = rbj(kBand[b].kind, kBand[b].hz, kBand[b].q, g.db[b]);
    const double br = q.b0 + q.b1 * std::cos(w) + q.b2 * std::cos(2 * w);
    const double bi = -q.b1 * std::sin(w) - q.b2 * std::sin(2 * w);
    const double ar = 1 + q.a1 * std::cos(w) + q.a2 * std::cos(2 * w);
    const double ai = -q.a1 * std::sin(w) - q.a2 * std::sin(2 * w);
    power *= (br * br + bi * bi) / (ar * ar + ai * ai);
  }
  return 10 * std::log10(power);
}

double densePeakDb(const Gains& g) {
  double best = 0;
  for (int i = 0; i <= 8000; ++i) best = std::max(best, digitalDb(g, 16.0 * std::pow(20000.0 / 16.0, i / 8000.0)));
  return best;
}

Gains randomCurve(std::mt19937& rng) {
  std::uniform_int_distribution<int> d(eqcurve::kMinDb, eqcurve::kMaxDb);
  return curve(d(rng), d(rng), d(rng), d(rng), d(rng));
}

// A stereo signal: the same tone on both channels, `amp` peak, from frame `start`.
std::vector<int16_t> tone(double hz, double amp, uint32_t frames, uint32_t start = 0) {
  std::vector<int16_t> v(2 * frames);
  for (uint32_t i = 0; i < frames; ++i) {
    const double x = amp * std::sin(2 * M_PI * hz * (i + start) / kFs);
    v[2 * i] = v[2 * i + 1] = static_cast<int16_t>(std::lround(x));
  }
  return v;
}

// Runs the stage over a whole buffer, kCall frames per call.
void run(EqStage& eq, std::vector<int16_t>& v) {
  const uint32_t frames = static_cast<uint32_t>(v.size() / 2);
  for (uint32_t i = 0; i < frames; i += kCall) eq.process(&v[2 * i], std::min(kCall, frames - i));
}

double peakAbs(const std::vector<int16_t>& v, size_t from, size_t to) {
  double m = 0;
  for (size_t i = from; i < to; ++i) m = std::max(m, std::fabs(static_cast<double>(v[i])));
  return m;
}

// A stage already on curve `g` (restart(): no ramp).
void snapTo(EqStage& eq, const Gains& g) {
  eq.set(g);
  eq.restart();
}

}  // namespace

void setUp() {}
void tearDown() {}

// ---------------------------------------------------------------------------
// EqCurve
// ---------------------------------------------------------------------------

void test_presets_in_range_and_recognized() {
  TEST_ASSERT_TRUE(eqcurve::presetGains(Preset::Off).flat());
  TEST_ASSERT_TRUE(eqcurve::presetGains(Preset::Custom).flat());
  for (int p = 0; p < eqcurve::kPresets; ++p) {
    const Gains g = eqcurve::presetGains(static_cast<Preset>(p));
    TEST_ASSERT_TRUE(g == eqcurve::clamp(g));
    if (p == static_cast<int>(Preset::Custom)) continue;
    TEST_ASSERT_EQUAL_INT(p, static_cast<int>(eqcurve::presetOf(g)));
    // No two presets are the same curve.
    for (int o = 0; o < p; ++o) TEST_ASSERT_TRUE(g != eqcurve::presetGains(static_cast<Preset>(o)));
  }
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Preset::Custom), static_cast<int>(eqcurve::presetOf(curve(1, 0, 0, 0, 0))));
  const Gains wild = eqcurve::clamp(curve(-40, 40, 0, 12, -12));
  TEST_ASSERT_TRUE(wild == curve(-12, 12, 0, 12, -12));
}

// The analog prototypes the curve is computed from give the digital filters' response.
void test_response_is_the_filters() {
  std::mt19937 rng(7);
  for (int n = 0; n < 50; ++n) {
    const Gains g = randomCurve(rng);
    for (double hz :
         {20.0, 45.0, 60.0, 120.0, 230.0, 500.0, 910.0, 2000.0, 3600.0, 6000.0, 10000.0, 14000.0, 19000.0}) {
      TEST_ASSERT_FLOAT_WITHIN(0.01, digitalDb(g, hz), eqcurve::responseDb(g, static_cast<float>(hz)));
    }
  }
  TEST_ASSERT_EQUAL_FLOAT(0.0f, eqcurve::responseDb(Gains{}, 1000.0f));
}

// The precut is the curve's peak (a dense search in double), and the word's
// quarter dB rounds it up. peakDb()'s sweep reads a peak between two of its
// points a little low (0.0051 dB at worst, measured apart), so it looks
// again closely around each top: by how much it then reads low at worst is
// printed, and held under 0.0002 here. The precut still adds 0.01 dB.
// (Apart, 2026-12-03, on every curve there is, 9,765,625: none has a precut
// under its true peak, none a peak and no precut, none a precut and no
// peak; the sweep reads 0.00002 dB low at worst. With the sweep alone 51
// curves had a peak and no precut.)
void test_peak_and_precut() {
  std::mt19937 rng(11);
  std::vector<Gains> curves;
  for (int p = 0; p < eqcurve::kPresets; ++p) curves.push_back(eqcurve::presetGains(static_cast<Preset>(p)));
  curves.push_back(curve(12, 12, 12, 12, 12));
  curves.push_back(curve(-12, -12, -12, -12, -12));
  curves.push_back(curve(12, -12, 12, -12, 12));
  // (The first grid read this one's peak, at 3,679 Hz, 0.0063 dB low: once
  // under the quarter. The next was the sweep's worst of those 60,000
  // before its closer look, 0.0051 dB low.)
  curves.push_back(curve(-5, -5, -10, 12, -3));
  curves.push_back(curve(-6, 5, -11, 12, -12));
  // A top of 0.00044 dB between two points of the sweep, the curve under
  // 0 dB at both: read as no peak, it played with no precut, a hair above
  // 0 dB (as first built too). It has one now.
  const Gains hidden = curve(-8, -11, -7, 2, -9);
  TEST_ASSERT_TRUE(densePeakDb(hidden) > 0.0003);
  TEST_ASSERT_EQUAL_FLOAT(0.25f, eqcurve::precutDbOf(eqcurve::pack(hidden)));
  curves.push_back(hidden);
  for (int n = 0; n < 1500; ++n) curves.push_back(randomCurve(rng));
  double low = 0, high = 0;
  for (const Gains& g : curves) {
    const double truth = densePeakDb(g);
    const float pk = eqcurve::peakDb(g);
    TEST_ASSERT_TRUE(pk >= 0.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.01, truth, pk);
    low = std::max(low, truth - pk);
    high = std::max(high, pk - truth);
    const uint32_t word = eqcurve::pack(g);
    TEST_ASSERT_TRUE(eqcurve::gainsOf(word) == g);
    const float precut = eqcurve::precutDbOf(word);
    TEST_ASSERT_EQUAL_FLOAT(precut, 0.25f * static_cast<float>(eqcurve::precutQuartersOf(word)));
    TEST_ASSERT_TRUE(precut >= truth);  // never under the true peak
    TEST_ASSERT_TRUE(pk == 0.0f ? precut == 0.0f : precut < pk + 0.01f + 0.25f + 1e-4f);
    TEST_ASSERT_TRUE(precut <= eqcurve::kMaxPrecutDb);
  }
  std::printf("the peak's sweep on %u curves: low by %.4f dB at worst, high by %.4f\n",
              static_cast<unsigned>(curves.size()), low, high);
  TEST_ASSERT_TRUE(low < 0.0002);   // (the precut's allowance is 0.01)
  TEST_ASSERT_TRUE(high < 0.0005);  // (float against the search in double)
  TEST_ASSERT_EQUAL_FLOAT(0.0f, eqcurve::peakDb(Gains{}));
  // Cuts only: no peak, no precut. Every one-band cut (a shelf's alone once
  // read a rounding's 1e-6 dB as a peak: a 0.25 dB precut), and a sample of
  // the rest.
  for (int b = 0; b < kBands; ++b) {
    for (int db = eqcurve::kMinDb; db < 0; ++db) {
      Gains g;
      g.db[b] = static_cast<int8_t>(db);
      TEST_ASSERT_EQUAL_FLOAT(0.0f, eqcurve::peakDb(g));
      TEST_ASSERT_EQUAL_FLOAT(0.0f, eqcurve::precutDbOf(eqcurve::pack(g)));
    }
  }
  std::uniform_int_distribution<int> cut(eqcurve::kMinDb, 0);
  for (int n = 0; n < 2000; ++n) {
    const Gains g = curve(cut(rng), cut(rng), cut(rng), cut(rng), cut(rng));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, eqcurve::precutDbOf(eqcurve::pack(g)));
  }
  TEST_ASSERT_EQUAL_UINT32(eqcurve::flatWord(), eqcurve::pack(Gains{}));
  // The worst case, all five at +12, is far inside the word's 31.75 dB.
  const float all12 = eqcurve::peakDb(curve(12, 12, 12, 12, 12));
  std::printf("all five at +12: peak %.2f dB\n", all12);
  TEST_ASSERT_FLOAT_WITHIN(0.05, 15.66, all12);
}

// All five bands at +6 are close to a flat +6, and each band reaches its
// gain at its label.
void test_ripple_and_reach() {
  const Gains all6 = curve(6, 6, 6, 6, 6);
  double lo = 1e9, hi = -1e9;
  for (int i = 0; i <= 2000; ++i) {
    const double r = digitalDb(all6, 40.0 * std::pow(16000.0 / 40.0, i / 2000.0));
    lo = std::min(lo, r);
    hi = std::max(hi, r);
  }
  std::printf("all five at +6: %.2f .. %.2f dB from 40 Hz to 16 kHz\n", lo, hi);
  TEST_ASSERT_TRUE(hi - lo < 1.8);
  const double label[kBands] = {60, 230, 910, 3600, 14000};
  for (int b = 0; b < kBands; ++b) {
    Gains one;
    one.db[b] = 6;
    TEST_ASSERT_TRUE(digitalDb(one, label[b]) > 5.5);
    TEST_ASSERT_TRUE(digitalDb(one, label[b]) < 6.05);
  }
}

// A ramp moves the gains and the precut in dB on a straight line. The
// line's precut is not always the peak of the curve between: the peak is
// only nearly convex in the gains. On these 200 random lines it is within
// 0.1 dB of it all along (at the ends it is at or above), and within 0.15
// dB on a line that starts mid-ramp (a change while one ramps: its start
// is no precut's, but a point on the line before); the worst line found
// (480,000 random ones and a climb from the worst of them, apart,
// 2026-12-03) is 0.23 dB under, and is held here to that.
void test_a_ramps_line_against_the_peak_between() {
  std::mt19937 rng(23);
  double worst = 1e9;
  for (int n = 0; n < 200; ++n) {
    const Gains a = randomCurve(rng), b = randomCurve(rng);
    const double pa = eqcurve::precutDbOf(eqcurve::pack(a)), pb = eqcurve::precutDbOf(eqcurve::pack(b));
    for (int k = 1; k < 16; ++k) {
      const double t = k / 16.0;
      // The curve between (fractional gains): its peak, in double.
      double peak = 0;
      for (int i = 0; i <= 1500; ++i) {
        const double hz = 16.0 * std::pow(20000.0 / 16.0, i / 1500.0), w = 2 * M_PI * hz / kFs;
        double power = 1;
        for (int band = 0; band < kBands; ++band) {
          const double db = a.db[band] + t * (b.db[band] - a.db[band]);
          const Biquad q = rbj(kBand[band].kind, kBand[band].hz, kBand[band].q, db);
          const double br = q.b0 + q.b1 * std::cos(w) + q.b2 * std::cos(2 * w);
          const double bi = -q.b1 * std::sin(w) - q.b2 * std::sin(2 * w);
          const double ar = 1 + q.a1 * std::cos(w) + q.a2 * std::cos(2 * w);
          const double ai = -q.a1 * std::sin(w) - q.a2 * std::sin(2 * w);
          power *= (br * br + bi * bi) / (ar * ar + ai * ai);
        }
        peak = std::max(peak, 10 * std::log10(power));
      }
      worst = std::min(worst, (pa + t * (pb - pa)) - peak);
    }
  }
  std::printf("ramps: the line's precut less the peak, at worst %.3f dB\n", worst);
  TEST_ASSERT_TRUE(worst > -0.1);
  // A change mid-ramp starts its line where the last one was (EqStage's
  // from_ = at(rampDone_)): from a point between a and b, to c.
  double worstMid = 1e9;
  for (int n = 0; n < 150; ++n) {
    const Gains a = randomCurve(rng), b = randomCurve(rng), c = randomCurve(rng);
    const double pa = eqcurve::precutDbOf(eqcurve::pack(a)), pb = eqcurve::precutDbOf(eqcurve::pack(b));
    const double pc = eqcurve::precutDbOf(eqcurve::pack(c));
    const double t0 = (1 + n % 7) / 8.0;
    double from[kBands];
    for (int band = 0; band < kBands; ++band) from[band] = a.db[band] + t0 * (b.db[band] - a.db[band]);
    const double pFrom = pa + t0 * (pb - pa);
    for (int k = 1; k < 12; ++k) {
      const double t = k / 12.0;
      double peak = 0;
      for (int i = 0; i <= 1200; ++i) {
        const double hz = 16.0 * std::pow(20000.0 / 16.0, i / 1200.0), w = 2 * M_PI * hz / kFs;
        double power = 1;
        for (int band = 0; band < kBands; ++band) {
          const double db = from[band] + t * (c.db[band] - from[band]);
          const Biquad q = rbj(kBand[band].kind, kBand[band].hz, kBand[band].q, db);
          const double br = q.b0 + q.b1 * std::cos(w) + q.b2 * std::cos(2 * w);
          const double bi = -q.b1 * std::sin(w) - q.b2 * std::sin(2 * w);
          const double ar = 1 + q.a1 * std::cos(w) + q.a2 * std::cos(2 * w);
          const double ai = -q.a1 * std::sin(w) - q.a2 * std::sin(2 * w);
          power *= (br * br + bi * bi) / (ar * ar + ai * ai);
        }
        peak = std::max(peak, 10 * std::log10(power));
      }
      worstMid = std::min(worstMid, (pFrom + t * (pc - pFrom)) - peak);
    }
  }
  std::printf("ramps from mid-ramp: at worst %.3f dB\n", worstMid);
  TEST_ASSERT_TRUE(worstMid > -0.15);
  // The worst line found.
  const Gains a = curve(2, -5, -12, 6, -12), b = curve(10, -8, 10, 8, 8);
  const double pa = eqcurve::precutDbOf(eqcurve::pack(a)), pb = eqcurve::precutDbOf(eqcurve::pack(b));
  double worstFound = 1e9;
  for (int k = 1; k < 32; ++k) {  // (the stage's own points: a block's end each)
    const double t = k / 32.0;
    double peak = 0;
    for (int i = 0; i <= 1500; ++i) {
      const double hz = 16.0 * std::pow(20000.0 / 16.0, i / 1500.0), w = 2 * M_PI * hz / kFs;
      double power = 1;
      for (int band = 0; band < kBands; ++band) {
        const double db = a.db[band] + t * (b.db[band] - a.db[band]);
        const Biquad q = rbj(kBand[band].kind, kBand[band].hz, kBand[band].q, db);
        const double br = q.b0 + q.b1 * std::cos(w) + q.b2 * std::cos(2 * w);
        const double bi = -q.b1 * std::sin(w) - q.b2 * std::sin(2 * w);
        const double ar = 1 + q.a1 * std::cos(w) + q.a2 * std::cos(2 * w);
        const double ai = -q.a1 * std::sin(w) - q.a2 * std::sin(2 * w);
        power *= (br * br + bi * bi) / (ar * ar + ai * ai);
      }
      peak = std::max(peak, 10 * std::log10(power));
    }
    worstFound = std::min(worstFound, (pa + t * (pb - pa)) - peak);
  }
  std::printf("the worst line found: %.3f dB\n", worstFound);
  TEST_ASSERT_TRUE(worstFound < -0.2);  // (if it is gone, so is EqStage.h's and EQ.md's figure)
  TEST_ASSERT_TRUE(worstFound > -0.3);
}

void test_setting_word() {
  eqcurve::EqSetting s;
  s.preset = Preset::Vocal;
  s.custom = curve(-12, 12, 0, 5, -3);
  eqcurve::EqSetting back;
  TEST_ASSERT_TRUE(eqcurve::unpackSetting(eqcurve::packSetting(s), back));
  TEST_ASSERT_TRUE(back == s);
  TEST_ASSERT_TRUE(back.gains() == eqcurve::presetGains(Preset::Vocal));
  s.preset = Preset::Custom;
  TEST_ASSERT_TRUE(eqcurve::unpackSetting(eqcurve::packSetting(s), back));
  TEST_ASSERT_TRUE(back.gains() == curve(-12, 12, 0, 5, -3));
  // Refused: 0, no marker, bits above it, a preset past Custom, a gain past +12.
  const eqcurve::EqSetting before = back;
  TEST_ASSERT_FALSE(eqcurve::unpackSetting(0, back));
  TEST_ASSERT_FALSE(eqcurve::unpackSetting(eqcurve::packSetting(s) & ~(1u << 29), back));
  TEST_ASSERT_FALSE(eqcurve::unpackSetting(eqcurve::packSetting(s) | (1u << 30), back));
  TEST_ASSERT_FALSE(eqcurve::unpackSetting((eqcurve::packSetting(s) & ~0xFu) | 7u, back));
  TEST_ASSERT_FALSE(eqcurve::unpackSetting(eqcurve::packSetting(s) | (31u << 4), back));
  TEST_ASSERT_TRUE(back == before);  // untouched by a refusal
}

// A band's step: Custom from the curve that played, held to -12..+12.
void test_steps_and_presets() {
  eqcurve::EqSetting s;  // Off
  s.custom = curve(9, 9, 9, 9, 9);  // (their old curve: a step from Off starts from Off's)
  s = eqcurve::stepBand(s, 0, 1);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Preset::Custom), static_cast<int>(s.preset));
  TEST_ASSERT_TRUE(s.custom == curve(1, 0, 0, 0, 0));
  s.preset = Preset::Bass;  // a preset plays: its curve is the start
  s = eqcurve::stepBand(s, 4, -1);
  TEST_ASSERT_TRUE(s.gains() == curve(6, 3, 0, 0, -1));
  for (int i = 0; i < 30; ++i) s = eqcurve::stepBand(s, 2, 1);
  TEST_ASSERT_EQUAL_INT8(12, s.custom.db[2]);  // held at +12
  for (int i = 0; i < 30; ++i) s = eqcurve::stepBand(s, 2, -1);
  TEST_ASSERT_EQUAL_INT8(-12, s.custom.db[2]);
  const eqcurve::EqSetting same = eqcurve::stepBand(s, 7, 1);  // no such band: unchanged
  TEST_ASSERT_TRUE(same == s);
  // The presets' order, round.
  Preset p = Preset::Off;
  for (int i = 0; i < eqcurve::kPresets; ++i) p = eqcurve::nextPreset(p);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Preset::Off), static_cast<int>(p));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Preset::Custom), static_cast<int>(eqcurve::nextPreset(Preset::LessBass)));
}

// The console's words.
void test_console_words() {
  for (int i = 0; i < eqcurve::kPresets; ++i) {
    Preset p = Preset::Off;
    TEST_ASSERT_TRUE(eqcurve::presetByWord(eqcurve::presetWord(static_cast<Preset>(i)), p));
    TEST_ASSERT_EQUAL_INT(i, static_cast<int>(p));
  }
  Preset p = Preset::Vocal;
  TEST_ASSERT_TRUE(eqcurve::presetByWord("LessBass", p));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Preset::LessBass), static_cast<int>(p));
  TEST_ASSERT_FALSE(eqcurve::presetByWord("bas", p));
  TEST_ASSERT_FALSE(eqcurve::presetByWord("bassx", p));
  TEST_ASSERT_FALSE(eqcurve::presetByWord("", p));
  Gains g;
  TEST_ASSERT_TRUE(eqcurve::parseGains("6,3,0,0,0", g));
  TEST_ASSERT_TRUE(g == curve(6, 3, 0, 0, 0));
  TEST_ASSERT_TRUE(eqcurve::parseGains(" -2 0 +3, 3 -12 ", g));
  TEST_ASSERT_TRUE(g == curve(-2, 0, 3, 3, -12));
  const Gains before = g;
  TEST_ASSERT_FALSE(eqcurve::parseGains("6,3,0,0", g));      // four
  TEST_ASSERT_FALSE(eqcurve::parseGains("6,3,0,0,0,1", g));  // six
  TEST_ASSERT_FALSE(eqcurve::parseGains("13,0,0,0,0", g));   // past +12
  TEST_ASSERT_FALSE(eqcurve::parseGains("6,3,x,0,0", g));
  TEST_ASSERT_FALSE(eqcurve::parseGains("6,3,1.5,0,0", g));
  TEST_ASSERT_FALSE(eqcurve::parseGains("- 3,0,0,0,0", g));
  TEST_ASSERT_TRUE(g == before);  // untouched by a refusal
}

// A curve as the log and the editor write it; a buffer too short cuts it,
// and nothing is written past it.
void test_curve_text() {
  char buf[32];
  eqcurve::curveText(eqcurve::presetGains(Preset::Bass), buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("+6 +3 0 0 0 dB", buf);
  eqcurve::curveText(eqcurve::presetGains(Preset::Vocal), buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("-2 0 +3 +3 0 dB", buf);
  eqcurve::curveText(Gains{}, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("0 0 0 0 0 dB", buf);
  eqcurve::curveText(curve(12, 12, 12, 12, 12), buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("+12 +12 +12 +12 +12 dB", buf);  // the longest: 22 characters
  eqcurve::curveText(curve(-12, -12, -12, -12, -12), buf, 23);
  TEST_ASSERT_EQUAL_STRING("-12 -12 -12 -12 -12 dB", buf);
  for (size_t size : {1u, 2u, 5u, 8u, 20u, 22u}) {
    char small[24];
    std::memset(small, 0x7F, sizeof(small));
    eqcurve::curveText(curve(12, 12, 12, 12, 12), small, size);
    TEST_ASSERT_TRUE(std::strlen(small) < size);
    TEST_ASSERT_EQUAL_INT(0, std::strncmp(small, "+12 +12 +12 +12 +12 dB", std::strlen(small)));
    for (size_t i = size; i < sizeof(small); ++i) TEST_ASSERT_EQUAL_HEX8(0x7F, small[i]);
  }
}

// ---------------------------------------------------------------------------
// EqStage
// ---------------------------------------------------------------------------

void test_flat_is_bit_exact() {
  EqStage eq;
  std::mt19937 rng(3);
  std::uniform_int_distribution<int> d(-32768, 32767);
  std::vector<int16_t> v(2 * 4096);
  for (int16_t& s : v) s = static_cast<int16_t>(d(rng));
  std::vector<int16_t> in = v;
  run(eq, v);
  TEST_ASSERT_TRUE(v == in);
  TEST_ASSERT_FALSE(eq.engaged());
  eq.restart();
  run(eq, v);
  TEST_ASSERT_TRUE(v == in);
}

// On a steady tone the stage's gain is the curve's response less the precut.
void test_steady_response() {
  const Gains curves[] = {eqcurve::presetGains(Preset::Bass), eqcurve::presetGains(Preset::Loudness),
                          eqcurve::presetGains(Preset::LessBass), curve(-12, 12, -12, 12, -12), curve(4, -3, 7, 0, -9)};
  for (const Gains& g : curves) {
    const double precut = eqcurve::precutDbOf(eqcurve::pack(g));
    for (double hz : {40.0, 60.0, 120.0, 230.0, 910.0, 3600.0, 10000.0, 14000.0}) {
      EqStage eq;
      snapTo(eq, g);
      const double want = digitalDb(g, hz) - precut;
      const double amp = 20000.0 * std::pow(10.0, std::min(0.0, -want) / 20.0) * 0.5;
      std::vector<int16_t> v = tone(hz, amp, 44100);
      run(eq, v);
      const double got = 20 * std::log10(peakAbs(v, 2 * 22050, v.size()) / peakAbs(tone(hz, amp, 44100), 0, 2 * 44100));
      TEST_ASSERT_FLOAT_WITHIN(0.05, want, got);
      TEST_ASSERT_TRUE(want <= 1e-6);  // never above the input
    }
  }
}

// Near full scale, no tone through any curve comes out louder than it went in.
void test_tones_never_louder() {
  std::mt19937 rng(5);
  std::vector<Gains> curves;
  for (int p = 0; p < eqcurve::kPresets; ++p) curves.push_back(eqcurve::presetGains(static_cast<Preset>(p)));
  for (int n = 0; n < 12; ++n) curves.push_back(randomCurve(rng));
  curves.push_back(curve(-5, -5, -10, 12, -3));  // its peak, 3,679 Hz, is in the list below
  for (const Gains& g : curves) {
    for (double hz : {25.0, 50.0, 100.0, 300.0, 1000.0, 3000.0, 3679.0, 8000.0, 16000.0}) {
      EqStage eq;
      snapTo(eq, g);
      std::vector<int16_t> v = tone(hz, 32000, 22050);
      run(eq, v);
      TEST_ASSERT_TRUE(peakAbs(v, 2 * 11025, v.size()) <= 32000.0 + 1.0);
    }
  }
}

// The filters' own noise is under the int16 rounding at the end (-101 dBFS)
// even on the worst case (bass +12 on full-scale bass): the error against the
// exact filters in double.
void test_noise_floor() {
  struct Case {
    Gains g;
    double hz;
  };
  const Case cases[] = {{curve(12, 0, 0, 0, 0), 30}, {curve(12, 0, 0, 0, 0), 60}, {curve(-12, 0, 0, 0, 0), 60},
                        {curve(6, 3, 0, 3, 6), 41},  {curve(0, 12, 0, 0, 0), 120}, {curve(0, 0, 0, -12, 12), 9000}};
  for (const Case& c : cases) {
    EqStage eq;
    snapTo(eq, c.g);
    const double precut = eqcurve::precutDbOf(eqcurve::pack(c.g));
    Biquad ref[kBands];
    for (int b = 0; b < kBands; ++b) ref[b] = rbj(kBand[b].kind, kBand[b].hz, kBand[b].q, c.g.db[b]);
    const double pre = std::pow(10.0, -precut / 20.0);
    const uint32_t frames = 2 * 44100;
    std::vector<int16_t> v = tone(c.hz, 32000, frames);
    const std::vector<int16_t> in = v;
    run(eq, v);
    double e2 = 0;
    uint32_t count = 0;
    for (uint32_t i = 0; i < frames; ++i) {
      double y = in[2 * i] * pre;
      for (Biquad& q : ref) y = q.run(y);
      if (i < frames / 4) continue;  // past the start
      const double e = v[2 * i] - y;
      e2 += e * e;
      ++count;
    }
    const double dbfs = 20 * std::log10(std::sqrt(e2 / count) / 32768.0);
    std::printf("noise: curve %d %d %d %d %d, %.0f Hz: %.1f dBFS\n", c.g.db[0], c.g.db[1], c.g.db[2], c.g.db[3],
                c.g.db[4], c.hz, dbfs);
    TEST_ASSERT_TRUE(dbfs < -99.0);
  }
}

// Out of the bypass: kWarmFrames pass exactly, then the curve ramps in over
// kRampFrames and holds.
void test_warm_then_ramp() {
  EqStage eq;
  const uint32_t frames = 16384;
  std::vector<int16_t> v = tone(80, 12000, frames);
  const std::vector<int16_t> in = v;
  eq.set(eqcurve::presetGains(Preset::Bass));
  run(eq, v);
  TEST_ASSERT_TRUE(eq.engaged());
  for (uint32_t i = 0; i < 2 * EqStage::kWarmFrames; ++i) TEST_ASSERT_EQUAL_INT16(in[i], v[i]);
  // Past the ramp: the steady curve, as a stage that started on it.
  EqStage steady;
  snapTo(steady, eqcurve::presetGains(Preset::Bass));
  std::vector<int16_t> w = in;
  run(steady, w);
  const size_t settled = 2 * (EqStage::kWarmFrames + EqStage::kRampFrames + 2048);
  for (size_t i = settled; i < v.size(); ++i) TEST_ASSERT_INT_WITHIN(1, w[i], v[i]);
  // And the change itself is gradual: no frame jumps (a 80 Hz tone at
  // 12000 moves at most ~140 a frame; the curve adds at most a few dB).
  int worst = 0;
  for (size_t i = 2; i < v.size(); i += 2) worst = std::max(worst, std::abs(v[i] - v[i - 2]));
  TEST_ASSERT_TRUE(worst < 300);
}

// A click shows as a spike in the second difference: a step of s LSB in the
// waveform is a spike of s. A 100 Hz tone at 20000 has |d2| ~ 4 of its own
// (20000 x (2 pi 100 / 44100)^2); a ramp's start bends the gain's envelope
// (its slope 0 -> ~13 LSB a frame on a 24 dB swing), never steps it. With a
// step per block (no per-frame coefficients) the worst was 2,355. The gaps
// put changes in every place one can land: out of the bypass, mid-warm (to
// a new curve, and to flat), mid-ramp (to a curve, and to flat), from a
// steady curve.
void test_changes_never_click() {
  struct Change {
    uint32_t at;  // frames after the one before
    Gains to;
  };
  const Change seq[] = {
      {0, eqcurve::presetGains(Preset::Bass)},         // out of the bypass: warms
      {300, eqcurve::presetGains(Preset::Treble)},     // mid-warm: a new curve
      {2500, curve(12, -12, 12, -12, 12)},             // mid-ramp
      {6000, curve(-12, 12, -12, 12, -12)},            // from steady
      {300, Gains{}},                                  // mid-ramp, to flat
      {6000, curve(12, 12, 12, 12, 12)},               // out of the bypass again
      {2500, Gains{}},                                 // mid-ramp, to flat
      {8000, eqcurve::presetGains(Preset::Loudness)},  // out of the bypass
      {256, Gains{}},                                  // mid-warm, to flat: straight back to the bypass
  };
  EqStage eq;
  const uint32_t frames = 44100 * 2;
  std::vector<int16_t> v = tone(100, 20000, frames);
  uint32_t next = 0;
  size_t k = 0;
  for (uint32_t i = 0; i < frames; i += kCall) {
    while (k < sizeof(seq) / sizeof(seq[0]) && i >= next + seq[k].at) {
      next += seq[k].at;
      eq.set(seq[k++].to);
    }
    eq.process(&v[2 * i], std::min(kCall, frames - i));
  }
  TEST_ASSERT_EQUAL_UINT32(sizeof(seq) / sizeof(seq[0]), k);
  double worst = 0;
  for (size_t i = 4; i < v.size(); i += 2)
    worst = std::max(worst, std::fabs(static_cast<double>(v[i]) - 2.0 * v[i - 2] + v[i - 4]));
  std::printf("changes: the second difference at worst %.0f (the tone's own ~4)\n", worst);
  TEST_ASSERT_TRUE(worst < 30.0);
  // The last change, to flat mid-warm, went straight back to the bypass.
  TEST_ASSERT_FALSE(eq.engaged());
}

// The device's click test (docs/EQ.md section 10), its fast part: a band
// stepped a dB every 150 ms to +12, the other band too, both down to -12,
// then Bass and Treble in turn every 50 ms for 2 s (each change lands
// mid-ramp: the stage never settles), then off. Each change takes effect
// at the next call, as in the data callback.
void test_fast_changes_never_click() {
  struct Change {
    double at;  // seconds
    Gains to;
  };
  std::vector<Change> seq;
  for (int i = 1; i <= 12; ++i) seq.push_back({0.5 + 0.15 * (i - 1), curve(i, 0, 0, 0, 0)});
  for (int i = 1; i <= 12; ++i) seq.push_back({4.5 + 0.15 * (i - 1), curve(12, 0, 0, 0, i)});
  for (int k = 0, g = 11; g >= -12; --g, ++k) seq.push_back({8.5 + 0.15 * k, curve(g, 0, 0, 0, g)});
  for (int k = 0; k < 40; ++k)
    seq.push_back({14.5 + 0.05 * k, eqcurve::presetGains(k % 2 ? Preset::Treble : Preset::Bass)});
  seq.push_back({18.5, Gains{}});
  EqStage eq;
  const uint32_t frames = static_cast<uint32_t>(19.5 * kFs);
  std::vector<int16_t> v = tone(100, 20000, frames);
  size_t k = 0;
  for (uint32_t i = 0; i < frames; i += kCall) {
    while (k < seq.size() && i >= seq[k].at * kFs) eq.set(seq[k++].to);
    eq.process(&v[2 * i], std::min(kCall, frames - i));
  }
  TEST_ASSERT_EQUAL_UINT32(seq.size(), k);
  double worst = 0;
  for (size_t i = 4; i < v.size(); i += 2)
    worst = std::max(worst, std::fabs(static_cast<double>(v[i]) - 2.0 * v[i - 2] + v[i - 4]));
  std::printf("fast changes: the second difference at worst %.0f (the tone's own ~4)\n", worst);
  TEST_ASSERT_TRUE(worst < 30.0);
  TEST_ASSERT_EQUAL_UINT32(0, eq.clipped());  // the precut kept up with every line
  TEST_ASSERT_FALSE(eq.engaged());           // off: back in the bypass
}

// A second curve during the warm-up: once settled, the output is a stage's
// that started on the second curve (the first one was never heard).
void test_retarget_mid_warm() {
  EqStage a;
  std::vector<int16_t> v = tone(150, 15000, 16384);
  a.set(eqcurve::presetGains(Preset::Bass));
  a.process(&v[0], kCall);  // one call into the warm-up
  TEST_ASSERT_TRUE(a.engaged());
  a.set(eqcurve::presetGains(Preset::Vocal));
  for (uint32_t i = kCall; i < 16384; i += kCall) a.process(&v[2 * i], kCall);
  EqStage b;
  snapTo(b, eqcurve::presetGains(Preset::Vocal));
  std::vector<int16_t> w = tone(150, 15000, 16384);
  run(b, w);
  const size_t settled = 2 * (EqStage::kWarmFrames + EqStage::kRampFrames + 2048);
  for (size_t i = settled; i < v.size(); ++i) TEST_ASSERT_INT_WITHIN(1, w[i], v[i]);
}

// Calls of any size: steady, the output is the same bit for bit whatever
// the calls' sizes (a call longer than kBlock is cut into blocks); a ramp in
// 512-frame calls is the 128-frame one's; in 100-frame calls, its blocks
// differ but it is as smooth and lands on the same curve.
void test_calls_of_any_size() {
  auto through = [](uint32_t call, bool ramp) {
    EqStage eq;
    snapTo(eq, eqcurve::presetGains(Preset::Loudness));
    std::vector<int16_t> v = tone(220, 20000, 22050);
    const uint32_t frames = static_cast<uint32_t>(v.size() / 2);
    for (uint32_t i = 0; i < frames; i += call) {
      // The change at frame 4096 (a multiple of 128 and 512: the same frame for both).
      if (ramp && i <= 4096 && i + call > 4096) eq.set(eqcurve::presetGains(Preset::LessBass));
      eq.process(&v[2 * i], std::min(call, frames - i));
    }
    return v;
  };
  const std::vector<int16_t> ref = through(kCall, false);
  for (uint32_t call : {512u, 100u, 1u, 333u}) TEST_ASSERT_TRUE(through(call, false) == ref);
  const std::vector<int16_t> ramp = through(kCall, true);
  TEST_ASSERT_TRUE(through(512, true) == ramp);
  const std::vector<int16_t> odd = through(100, true);
  // Past the tone's onset (the filters' answer to its first frames is 63 in
  // either): the ramp in 100-frame blocks peaks at 17, in 128-frame ones 16.
  double worst = 0;
  for (size_t i = 2 * 1024; i < odd.size(); i += 2)
    worst = std::max(worst, std::fabs(static_cast<double>(odd[i]) - 2.0 * odd[i - 2] + odd[i - 4]));
  TEST_ASSERT_TRUE(worst < 30.0);
  for (size_t i = odd.size() - 2 * 4096; i < odd.size(); ++i) TEST_ASSERT_INT_WITHIN(1, ramp[i], odd[i]);
}

// Off again: the ramp back to flat ends in the bypass, bit-exact.
void test_off_returns_to_the_bypass() {
  EqStage eq;
  snapTo(eq, eqcurve::presetGains(Preset::Loudness));
  std::vector<int16_t> v = tone(440, 15000, 4096);
  run(eq, v);
  TEST_ASSERT_TRUE(eq.engaged());
  eq.set(Gains{});
  v = tone(440, 15000, EqStage::kRampFrames + kCall);
  run(eq, v);
  TEST_ASSERT_FALSE(eq.engaged());
  v = tone(440, 15000, 4096);
  const std::vector<int16_t> in = v;
  run(eq, v);
  TEST_ASSERT_TRUE(v == in);
  // Out of it again: the warm-up passes the audio exactly (the bypass left
  // the flat curve's coefficients, whichever way it was entered; no design
  // on the way out), and the curve then lands where a fresh stage's does.
  eq.set(eqcurve::presetGains(Preset::Treble));
  std::vector<int16_t> again = tone(440, 15000, 16384);
  const std::vector<int16_t> dry = again;
  run(eq, again);
  for (uint32_t i = 0; i < 2 * EqStage::kWarmFrames; ++i) TEST_ASSERT_EQUAL_INT16(dry[i], again[i]);
  EqStage fresh;
  snapTo(fresh, eqcurve::presetGains(Preset::Treble));
  std::vector<int16_t> want = dry;
  run(fresh, want);
  for (size_t i = 2 * (EqStage::kWarmFrames + EqStage::kRampFrames + 2048); i < again.size(); ++i) {
    TEST_ASSERT_INT_WITHIN(1, want[i], again[i]);
  }
}

// restart(): the curve at once, as a stage that was on it all along (a new
// stream starts from silence, so there is nothing to ramp from).
void test_restart_snaps() {
  EqStage a, b;
  a.set(eqcurve::presetGains(Preset::Treble));
  a.restart();
  b.set(eqcurve::presetGains(Preset::Treble));
  b.restart();
  std::vector<int16_t> silence(2 * 1024, 0), v = tone(5000, 10000, 8192), w = v;
  run(a, silence);
  run(a, v);
  run(b, w);
  TEST_ASSERT_TRUE(v == w);
  TEST_ASSERT_TRUE(a.engaged());
  // And a change that came in while nothing played applies at the restart
  // without a ramp either.
  EqStage c;
  snapTo(c, eqcurve::presetGains(Preset::Bass));
  c.set(eqcurve::presetGains(Preset::Treble));
  c.restart();
  std::vector<int16_t> x = tone(5000, 10000, 8192);
  run(c, x);
  TEST_ASSERT_TRUE(x == w);
}

// Silence after audio: the filters ring down, then zeros stay zeros (and
// the next audio starts from a clear memory).
void test_silence_rings_down_to_zeros() {
  EqStage eq;
  snapTo(eq, curve(12, 0, 0, 0, 0));
  std::vector<int16_t> v = tone(50, 30000, 8192);
  run(eq, v);
  std::vector<int16_t> quiet(2 * 44100, 0);
  run(eq, quiet);
  // The tail is over well within the second, and the memory cleared, not
  // merely decayed (no denormal left to linger).
  for (size_t i = 2 * 22050; i < quiet.size(); ++i) TEST_ASSERT_EQUAL_INT16(0, quiet[i]);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, eq.memoryPeak());
  // Clear memory: the next tone is what a stage restarted on the curve makes.
  EqStage fresh;
  snapTo(fresh, curve(12, 0, 0, 0, 0));
  std::vector<int16_t> x = tone(300, 8000, 4096), y = x;
  run(eq, x);
  run(fresh, y);
  TEST_ASSERT_TRUE(x == y);
}

// Overshoot past full scale is held there and counted, never wrapped: the
// output is the exact filters' (in double) held to int16.
void test_clipping_is_held_and_counted() {
  const Gains g = curve(0, 0, 0, 0, 12);  // treble +12: the precut takes 12 dB off the rest
  EqStage eq;
  snapTo(eq, g);
  // A full-scale square wave: its edges ring past full scale through the shelf.
  const uint32_t frames = 8192;
  std::vector<int16_t> v(2 * frames);
  for (uint32_t i = 0; i < frames; ++i) v[2 * i] = v[2 * i + 1] = ((i / 50) & 1) ? 32767 : -32768;
  const std::vector<int16_t> in = v;
  run(eq, v);
  Biquad ref[kBands];
  for (int b = 0; b < kBands; ++b) ref[b] = rbj(kBand[b].kind, kBand[b].hz, kBand[b].q, g.db[b]);
  const double pre = std::pow(10.0, -eqcurve::precutDbOf(eqcurve::pack(g)) / 20.0);
  uint32_t over = 0;
  for (uint32_t i = 0; i < frames; ++i) {
    double y = in[2 * i] * pre;
    for (Biquad& q : ref) y = q.run(y);
    if (y > 32767.0 || y < -32768.0) ++over;
    const double held = std::max(-32768.0, std::min(32767.0, y));
    TEST_ASSERT_TRUE(std::fabs(v[2 * i] - held) <= 2.0);
  }
  std::printf("square wave through treble +12: %u samples held at full scale\n", static_cast<unsigned>(eq.clipped()));
  TEST_ASSERT_TRUE(over > 0);
  TEST_ASSERT_INT_WITHIN(8, 2 * over, eq.clipped());  // both channels
}

// The level through a real ramp. Along its line the precut may be under the
// peak of the curve between (by 0.23 dB at worst found: the test above),
// and the filters' memory holds the level the input had a moment before,
// so a tone can come out over its input for part of a ramp though neither
// curve passes it over: by 0.75 dB at worst found (searches, 2026-12-03:
// these lines; 0.001 dB at worst between two presets). Held under 1 dB
// here, and under full scale behind the gain stage's 2 dB of headroom (the
// stage's hottest input: vol::kHeadroomQ15). The envelope is read from a
// tone in quadrature on the two channels, which the stage filters alike.
void test_a_ramp_adds_under_a_db() {
  struct Line {
    Gains from, to;
    double hz;
    const char* what;
  };
  const Line lines[] = {
      {curve(-12, 12, -12, -11, 9), curve(2, 12, 11, 7, -12), 231, "the memory's lag"},
      {curve(12, -9, -12, -12, 12), curve(12, -12, -12, -12, -12), 16, "the memory's lag, at the low end"},
      {curve(2, -5, -12, 6, -12), curve(10, -8, 10, 8, 8), 3548, "the line's precut under the peak between"},
      {curve(10, -8, 10, 8, 8), curve(2, -5, -12, 6, -12), 3548, "the same line, back"},
      {eqcurve::presetGains(Preset::LessBass), curve(12, 7, -8, -11, -12), 45, "one tap: Less bass to their own"},
      {curve(-11, 3, -12, 1, 0), Gains{}, 228, "one tap: their own to Off"},
      {eqcurve::presetGains(Preset::Bass), eqcurve::presetGains(Preset::Treble), 60, "two presets"},
  };
  const double amp = 32767.0 * std::pow(10.0, -2.0 / 20.0);  // -2 dBFS
  constexpr uint32_t kSettle = 172 * kCall, kAfter = EqStage::kRampFrames + 2048;
  double worst = -1e9;
  for (const Line& l : lines) {
    EqStage eq;
    snapTo(eq, l.from);
    const uint32_t frames = kSettle + kAfter;
    std::vector<int16_t> v(2 * frames);
    for (uint32_t i = 0; i < frames; ++i) {
      const double w = 2 * M_PI * l.hz * i / kFs;
      v[2 * i] = static_cast<int16_t>(std::lround(amp * std::sin(w)));
      v[2 * i + 1] = static_cast<int16_t>(std::lround(amp * std::cos(w)));
    }
    for (uint32_t i = 0; i < frames; i += kCall) {
      if (i == kSettle) eq.set(l.to);
      eq.process(&v[2 * i], std::min(kCall, frames - i));
    }
    double top = 0;
    for (uint32_t i = kSettle; i < frames; ++i) top = std::max(top, std::hypot(v[2 * i], v[2 * i + 1]));
    const double over = 20 * std::log10(top / amp);
    std::printf("a ramp's level: %+.3f dB over the input at %.0f Hz (%s)\n", over, l.hz, l.what);
    worst = std::max(worst, over);
    TEST_ASSERT_EQUAL_UINT32(0, eq.clipped());  // under full scale, behind the headroom
  }
  TEST_ASSERT_TRUE(worst > 0.5);  // (the lag is real: if this goes, say so in EqStage.h and EQ.md)
  TEST_ASSERT_TRUE(worst < 1.0);
}

// A change between two curves far apart bends the tone's envelope more at
// the ramp's two ends than the sequences above do (the ramp's slope starts
// and stops at once, and a treble boost passes that corner more than it
// passes the tone): 39 and 37 on the second difference here, 41 at worst
// found with a second change mid-ramp. A corner, not a step: a step per
// block was 2,355.
void test_a_far_change_bends_and_never_steps() {
  const Gains pairs[][2] = {{curve(-12, -12, 12, 12, 12), curve(12, 8, 7, 7, 12)},
                            {curve(-12, -12, -11, 12, 12), curve(12, 9, 8, 7, 12)},
                            {eqcurve::presetGains(Preset::LessBass), curve(12, 12, 0, 12, 12)}};
  double worst = 0;
  for (const auto& pair : pairs) {
    EqStage eq;
    snapTo(eq, pair[0]);
    const uint32_t frames = 3 * 8192;
    std::vector<int16_t> v = tone(100, 20000, frames);
    for (uint32_t i = 0; i < frames; i += kCall) {
      if (i == 8192) eq.set(pair[1]);
      eq.process(&v[2 * i], kCall);
    }
    // (Past the tone's onset through the first curve: the filters' answer to it.)
    for (size_t i = 2 * 4096; i < v.size(); i += 2)
      worst = std::max(worst, std::fabs(static_cast<double>(v[i]) - 2.0 * v[i - 2] + v[i - 4]));
  }
  std::printf("far changes: the second difference at worst %.0f (the tone's own ~4)\n", worst);
  TEST_ASSERT_TRUE(worst < 60.0);
}

// The two channels are filtered apart: each comes out as it does with the
// same signal on both. And one that is silent while the other plays stays
// exactly silent, its filters' memory cleared once they have rung down (it
// stayed denormal for as long as the other channel played).
void test_the_channels_are_apart_and_a_silent_one_rests() {
  const Gains g = curve(12, -6, 9, -12, 12);
  const uint32_t frames = 44100;
  const std::vector<int16_t> a = tone(70, 9000, frames), b = tone(2500, 14000, frames);
  auto through = [&g](std::vector<int16_t> v) {
    EqStage eq;
    snapTo(eq, g);
    run(eq, v);
    return v;
  };
  const std::vector<int16_t> bothA = through(a), bothB = through(b);
  std::vector<int16_t> mixed(2 * frames);
  for (uint32_t i = 0; i < frames; ++i) mixed[2 * i] = a[2 * i], mixed[2 * i + 1] = b[2 * i + 1];
  const std::vector<int16_t> out = through(mixed);
  for (uint32_t i = 0; i < frames; ++i) {
    TEST_ASSERT_EQUAL_INT16(bothA[2 * i], out[2 * i]);
    TEST_ASSERT_EQUAL_INT16(bothB[2 * i + 1], out[2 * i + 1]);
  }
  // The left channel plays, then falls silent while the right goes on (and
  // the other way round).
  for (int silent = 0; silent < 2; ++silent) {
    EqStage eq;
    snapTo(eq, g);
    std::vector<int16_t> v = a;
    run(eq, v);  // both channels play
    TEST_ASSERT_TRUE(eq.memoryPeak(silent) > 1.0f);
    std::vector<int16_t> w = b;
    for (uint32_t i = 0; i < frames; ++i) w[2 * i + silent] = 0;
    run(eq, w);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, eq.memoryPeak(silent));     // cleared, not merely decayed
    TEST_ASSERT_TRUE(eq.memoryPeak(1 - silent) > 1.0f);       // the other still plays
    for (uint32_t i = frames / 2; i < frames; ++i) TEST_ASSERT_EQUAL_INT16(0, w[2 * i + silent]);
    // ... and the playing channel is none the worse: as a stage that had
    // the tone on both channels all along.
    EqStage ref;
    snapTo(ref, g);
    std::vector<int16_t> x = a, y = b;
    run(ref, x);
    run(ref, y);
    for (uint32_t i = 0; i < frames; ++i) TEST_ASSERT_EQUAL_INT16(y[2 * i + 1 - silent], w[2 * i + 1 - silent]);
    TEST_ASSERT_TRUE(eq.engaged());
  }
}

// Whatever comes, in whatever order: any word at all (a later firmware's,
// noise), curves, flat, restarts, calls of any length (none too), full-
// scale noise, a square wave and DC. The filters' memory stays finite, and
// once the flat curve has had a ramp's time the stage is in its bypass,
// bit for bit.
void test_any_sequence_keeps_the_stage_sound() {
  std::mt19937 rng(41);
  EqStage eq;
  constexpr uint32_t kMost = 700;
  std::vector<int16_t> buf(2 * kMost), in(2 * kMost);
  bool flat = true;
  uint32_t sinceFlat = EqStage::kRampFrames + EqStage::kWarmFrames + EqStage::kBlock;
  int bypassed = 0;
  for (int n = 0; n < 6000; ++n) {
    const uint32_t op = rng() % 24;
    if (op == 0) {
      const uint32_t word = rng();
      eq.setWord(word);
      flat = word == eqcurve::flatWord();
      sinceFlat = 0;
    } else if (op == 1 || op == 2) {
      const Gains g = randomCurve(rng);
      eq.set(g);
      flat = g.flat();
      sinceFlat = 0;
    } else if (op == 3) {
      eq.set(Gains{});
      if (!flat) sinceFlat = 0;
      flat = true;
    } else if (op == 4) {
      eq.restart();  // (flat: the bypass at once)
      if (flat) sinceFlat = EqStage::kRampFrames + EqStage::kWarmFrames + EqStage::kBlock;
    }
    const uint32_t frames = op == 5 ? 0 : rng() % (kMost + 1);
    const uint32_t kind = rng() % 4;
    for (uint32_t i = 0; i < 2 * frames; ++i) {
      buf[i] = kind == 0   ? static_cast<int16_t>(rng())
               : kind == 1 ? static_cast<int16_t>((i / 40) & 1 ? 32767 : -32768)
               : kind == 2 ? static_cast<int16_t>(-32768)
                           : static_cast<int16_t>(0);
    }
    std::copy(buf.begin(), buf.begin() + 2 * frames, in.begin());
    const bool resting = flat && sinceFlat >= EqStage::kRampFrames + EqStage::kWarmFrames + EqStage::kBlock;
    eq.process(buf.data(), frames);
    TEST_ASSERT_TRUE(std::isfinite(eq.memoryPeak()));
    if (resting) {
      TEST_ASSERT_FALSE(eq.engaged());
      TEST_ASSERT_TRUE(std::equal(buf.begin(), buf.begin() + 2 * frames, in.begin()));
      ++bypassed;
    }
    if (flat) sinceFlat += frames;
  }
  TEST_ASSERT_TRUE(bypassed > 100);  // (the bypass was reached, and checked, often)
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_presets_in_range_and_recognized);
  RUN_TEST(test_response_is_the_filters);
  RUN_TEST(test_peak_and_precut);
  RUN_TEST(test_ripple_and_reach);
  RUN_TEST(test_a_ramps_line_against_the_peak_between);
  RUN_TEST(test_setting_word);
  RUN_TEST(test_steps_and_presets);
  RUN_TEST(test_console_words);
  RUN_TEST(test_curve_text);
  RUN_TEST(test_flat_is_bit_exact);
  RUN_TEST(test_steady_response);
  RUN_TEST(test_tones_never_louder);
  RUN_TEST(test_noise_floor);
  RUN_TEST(test_warm_then_ramp);
  RUN_TEST(test_changes_never_click);
  RUN_TEST(test_fast_changes_never_click);
  RUN_TEST(test_retarget_mid_warm);
  RUN_TEST(test_calls_of_any_size);
  RUN_TEST(test_off_returns_to_the_bypass);
  RUN_TEST(test_restart_snaps);
  RUN_TEST(test_silence_rings_down_to_zeros);
  RUN_TEST(test_clipping_is_held_and_counted);
  RUN_TEST(test_a_ramp_adds_under_a_db);
  RUN_TEST(test_a_far_change_bends_and_never_steps);
  RUN_TEST(test_the_channels_are_apart_and_a_silent_one_rests);
  RUN_TEST(test_any_sequence_keeps_the_stage_sound);
  return UNITY_END();
}
