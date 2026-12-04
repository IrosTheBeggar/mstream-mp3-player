// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#include "EqCurve.h"

#include <cmath>
#include <cstdio>

namespace eqcurve {

const Band kBand[kBands] = {
    {Kind::LowShelf, 120.0f, 0.7071f, "60"},
    {Kind::Peak, 230.0f, 0.7f, "230"},
    {Kind::Peak, 910.0f, 0.7f, "910"},
    {Kind::Peak, 3600.0f, 0.7f, "3.6k"},
    {Kind::HighShelf, 6000.0f, 0.7071f, "14k"},
};

namespace {

constexpr float kPi = 3.14159265358979f;

// The bilinear transform's prewarp: frequency f maps to tan(pi f / fs).
float warp(float hz) { return std::tan(kPi * hz / kRate); }

// One band's |H|^2 over frequency, from its analog prototype (RBJ's; the
// same response as the digital filter, and stable in float at every
// frequency: no 1 - cos near-cancellation), with all that depends on the
// gain alone worked out once: a sweep then costs a few multiplications and a
// division a point, and no libm call. With w = warp(f) / warp(f0) and
// A = 10^(dB/40):
//   a peak        ((1 - w^2)^2 + (w A / Q)^2) / ((1 - w^2)^2 + (w / (A Q))^2)
//   a low shelf   A^2 ((A - w^2)^2 + A w^2 / Q^2) / ((1 - A w^2)^2 + A w^2 / Q^2)
//   a high shelf  A^2 ((1 - A w^2)^2 + A w^2 / Q^2) / ((A - w^2)^2 + A w^2 / Q^2)
struct Shape {
  Kind kind;
  float A;
  float up;     // a peak's (A / Q)^2; a shelf's A / Q^2
  float down;   // a peak's 1 / (A Q)^2
  float scale;  // 1 / warp(f0)^2: w^2 is warp(f)^2 times this
  // At the squared prewarped frequency warp(f)^2.
  float power(float warp2) const {
    const float w2 = warp2 * scale;
    if (kind == Kind::Peak) {
      const float d = 1.0f - w2, d2 = d * d;
      return (d2 + w2 * up) / (d2 + w2 * down);
    }
    const float t2 = w2 * up, lo = A - w2, hi = 1.0f - A * w2;
    const float lo2 = lo * lo + t2, hi2 = hi * hi + t2;
    return A * A * (kind == Kind::LowShelf ? lo2 / hi2 : hi2 / lo2);
  }
};

Shape shapeOf(int band, int db) {
  const Band& b = kBand[band];
  const float A = std::pow(10.0f, static_cast<float>(db) / 40.0f);
  const float w0 = warp(b.hz);
  Shape s{};
  s.kind = b.kind;
  s.A = A;
  if (b.kind == Kind::Peak) {
    s.up = (A / b.q) * (A / b.q);
    s.down = 1.0f / ((A * b.q) * (A * b.q));
  } else {
    s.up = A / (b.q * b.q);
  }
  s.scale = 1.0f / (w0 * w0);
  return s;
}

// The peak's sweep: kGrid points from 16 Hz to 20 kHz, evenly apart in the
// log of the prewarped frequency, so each point is the one before times a
// constant (1/30 octave apart up to ~1 kHz, closer above: tan() stretches
// the top). A curve's top lies between two points, up to 0.0051 dB above
// the higher (MEASURED on 60,000 random curves), so around each point that
// tops its neighbours and comes within kNear of the highest so far, the
// sweep looks again kFine times as closely: 2e-5 dB then. Without that a
// top under 0.005 dB that fell between two points read as none, and its
// curve played with no precut (-8 -11 -7 +2 -9: 0.00044 dB above 0 at its
// top, on the first grid too).
constexpr int kGrid = 384;
constexpr int kFine = 16;
constexpr float kNear = 0.99541f;  // 0.02 dB under, as a power ratio
constexpr float kLoHz = 16.0f, kHiHz = 20000.0f;
// What the precut allows over the sweep's reading (test_eq measures how
// low it reads on random curves, and checks every precut against a dense
// search in double): float's own rounding, and the response beyond the
// sweep's ends (a shelf's last 0.005 dB below 16 Hz).
constexpr float kGridErrorDb = 0.01f;
// A peak under this is float's rounding, not the curve (a boost its
// neighbours' cuts outweigh computes a hair either side of 1.0). The
// smallest real peak on the 1 dB grid is 1.6e-5 dB.
constexpr float kNoiseDb = 1e-5f;

constexpr uint32_t kGainMask = (1u << kGainBits) - 1;
constexpr uint32_t kPrecutShift = kBands * kGainBits;  // 25
constexpr uint32_t kSettingMarker = 1u << 29;

}  // namespace

bool Gains::flat() const {
  for (int b = 0; b < kBands; ++b)
    if (db[b] != 0) return false;
  return true;
}

bool Gains::operator==(const Gains& o) const {
  for (int b = 0; b < kBands; ++b)
    if (db[b] != o.db[b]) return false;
  return true;
}

Gains clamp(const Gains& g) {
  Gains out;
  for (int b = 0; b < kBands; ++b) {
    const int v = g.db[b];
    out.db[b] = static_cast<int8_t>(v < kMinDb ? kMinDb : (v > kMaxDb ? kMaxDb : v));
  }
  return out;
}

float responseDb(const Gains& g, float hz) {
  if (g.flat()) return 0.0f;
  const float wf = warp(hz);
  float power = 1.0f;
  for (int b = 0; b < kBands; ++b) {
    if (g.db[b] != 0) power *= shapeOf(b, g.db[b]).power(wf * wf);
  }
  return 10.0f * std::log10(power);
}

float peakDb(const Gains& g) {
  // The bands that do something. With none boosted there is no peak: a cut
  // never rises above 0 dB (the shelves' Q gives no overshoot), nor do
  // several.
  Shape shape[kBands];
  int n = 0;
  bool boost = false;
  for (int b = 0; b < kBands; ++b) {
    if (g.db[b] == 0) continue;
    shape[n++] = shapeOf(b, g.db[b]);
    boost = boost || g.db[b] > 0;
  }
  if (!boost) return 0.0f;
  auto powerAt = [&shape, n](float warp2) {
    float power = 1.0f;
    for (int k = 0; k < n; ++k) power *= shape[k].power(warp2);
    return power;
  };
  const float lo = warp(kLoHz), hi = warp(kHiHz);
  // (Squared: the points' warp(f)^2, each the one before times `ratio2`; a
  // closer look's, times `fine2`.)
  const float logStep = 2.0f * std::log(hi / lo) / static_cast<float>(kGrid - 1);
  const float ratio2 = std::exp(logStep), fine2 = std::exp(logStep / static_cast<float>(kFine));
  float bestPower = 1.0f;  // as a power ratio: never below 0 dB
  // The closer look between two points of the sweep (not the two themselves).
  auto look = [&](float from2, float to2) {
    float warp2 = from2 * fine2;
    for (int j = 1; j < kFine && warp2 < to2; ++j, warp2 *= fine2) {
      const float power = powerAt(warp2);
      if (power > bestPower) bestPower = power;
    }
  };
  float before2 = 0.0f, at2 = 0.0f;  // the two points before this one...
  float before = 0.0f, at = 0.0f;    // ... and the curve there (`at`: the last one)
  for (int i = 0; i < kGrid; ++i) {
    // (The last point exactly at the sweep's end, whatever 383 products made.)
    const float warp2 = i == 0 ? lo * lo : i == kGrid - 1 ? hi * hi : at2 * ratio2;
    const float power = powerAt(warp2);
    if (power > bestPower) bestPower = power;
    // The point before tops both its neighbours (the first one: its one),
    // near enough the highest: the curve's own top is beside it.
    if (i >= 1 && at >= power && (i == 1 || at >= before) && at >= bestPower * kNear) {
      if (i >= 2) look(before2, at2);
      look(at2, warp2);
    }
    before2 = at2, before = at;
    at2 = warp2, at = power;
  }
  // The last point tops the one before it: the curve may turn between them.
  if (at >= before && at >= bestPower * kNear) look(before2, at2);
  const float db = 10.0f * std::log10(bestPower);
  return db < kNoiseDb ? 0.0f : db;
}

Gains presetGains(Preset p) {
  Gains g;
  auto set = [&g](int a, int b, int c, int d, int e) {
    g.db[0] = static_cast<int8_t>(a);
    g.db[1] = static_cast<int8_t>(b);
    g.db[2] = static_cast<int8_t>(c);
    g.db[3] = static_cast<int8_t>(d);
    g.db[4] = static_cast<int8_t>(e);
  };
  switch (p) {
    case Preset::Bass: set(6, 3, 0, 0, 0); break;
    case Preset::Treble: set(0, 0, 0, 3, 6); break;
    case Preset::Vocal: set(-2, 0, 3, 3, 0); break;
    case Preset::Loudness: set(5, 2, 0, 2, 4); break;
    case Preset::LessBass: set(-6, -3, 0, 0, 0); break;
    case Preset::Off:
    case Preset::Custom:
    case Preset::Count: break;
  }
  return g;
}

Preset presetOf(const Gains& g) {
  for (int p = 0; p < static_cast<int>(Preset::Custom); ++p)
    if (presetGains(static_cast<Preset>(p)) == g) return static_cast<Preset>(p);
  return Preset::Custom;
}

uint32_t pack(const Gains& in) {
  const Gains g = clamp(in);
  uint32_t word = 0;
  for (int b = 0; b < kBands; ++b)
    word |= static_cast<uint32_t>(g.db[b] - kMinDb) << (kGainBits * static_cast<uint32_t>(b));
  // Up by what the grid can miss, then to the quarter dB: never under the
  // true peak. No peak (cuts only, or flat): no precut, so flat stays the
  // bypass.
  const float pk = peakDb(g);
  float quarters = pk > 0.0f ? std::ceil((pk + kGridErrorDb) * 4.0f) : 0.0f;
  if (quarters > kMaxPrecutDb * 4.0f) quarters = kMaxPrecutDb * 4.0f;
  return word | (static_cast<uint32_t>(quarters) << kPrecutShift);
}

Gains gainsOf(uint32_t word) {
  Gains g;
  for (int b = 0; b < kBands; ++b) {
    const int v = static_cast<int>((word >> (kGainBits * static_cast<uint32_t>(b))) & kGainMask) + kMinDb;
    g.db[b] = static_cast<int8_t>(v > kMaxDb ? kMaxDb : v);
  }
  return g;
}

uint8_t precutQuartersOf(uint32_t word) { return static_cast<uint8_t>(word >> kPrecutShift); }

float precutDbOf(uint32_t word) { return static_cast<float>(precutQuartersOf(word)) * 0.25f; }

EqSetting stepBand(const EqSetting& s, int band, int deltaDb) {
  EqSetting out = s;
  if (band < 0 || band >= kBands) return out;
  out.custom = s.gains();  // a preset's curve is where the listener's own starts
  out.preset = Preset::Custom;
  out.custom.db[band] = static_cast<int8_t>(out.custom.db[band] + deltaDb);
  out.custom = clamp(out.custom);
  return out;
}

Preset nextPreset(Preset p) {
  const int next = static_cast<int>(p) + 1;
  return next >= kPresets ? Preset::Off : static_cast<Preset>(next);
}

namespace {
const char* const kPresetWords[kPresets] = {"off", "bass", "treble", "vocal", "loudness", "lessbass", "custom"};
}

const char* presetWord(Preset p) {
  const int i = static_cast<int>(p);
  return i >= 0 && i < kPresets ? kPresetWords[i] : "?";
}

bool presetByWord(const char* word, Preset& out) {
  if (!word) return false;
  for (int p = 0; p < kPresets; ++p) {
    const char* a = word;
    const char* b = kPresetWords[p];
    while (*a && *b && (*a | 0x20) == *b) ++a, ++b;
    if (!*a && !*b) {
      out = static_cast<Preset>(p);
      return true;
    }
  }
  return false;
}

bool parseGains(const char* text, Gains& out) {
  if (!text) return false;
  Gains g;
  int n = 0;
  const char* p = text;
  while (*p) {
    while (*p == ' ' || *p == ',') ++p;
    if (!*p) break;
    bool negative = false;
    if (*p == '+' || *p == '-') negative = *p++ == '-';
    if (*p < '0' || *p > '9') return false;
    int v = 0;
    while (*p >= '0' && *p <= '9') {
      v = v * 10 + (*p++ - '0');
      if (v > 99) return false;
    }
    if (*p && *p != ' ' && *p != ',') return false;
    if (negative) v = -v;
    if (n == kBands || v < kMinDb || v > kMaxDb) return false;
    g.db[n++] = static_cast<int8_t>(v);
  }
  if (n != kBands) return false;
  out = g;
  return true;
}

void curveText(const Gains& g, char* buf, size_t size) {
  size_t len = 0;
  for (int b = 0; b < kBands && len < size; ++b) {
    const int m = snprintf(buf + len, size - len, g.db[b] ? "%+d " : "0 ", g.db[b]);
    if (m > 0) len += static_cast<size_t>(m);
  }
  if (len < size) snprintf(buf + len, size - len, "dB");
}

uint32_t packSetting(const EqSetting& s) {
  const Gains g = clamp(s.custom);
  uint32_t word = kSettingMarker | (static_cast<uint32_t>(s.preset) & 0xFu);
  for (int b = 0; b < kBands; ++b)
    word |= static_cast<uint32_t>(g.db[b] - kMinDb) << (4u + kGainBits * static_cast<uint32_t>(b));
  return word;
}

bool unpackSetting(uint32_t word, EqSetting& out) {
  if ((word & ~((kSettingMarker << 1) - 1)) != 0 || !(word & kSettingMarker)) return false;
  const uint32_t preset = word & 0xFu;
  if (preset > static_cast<uint32_t>(Preset::Custom)) return false;
  EqSetting s;
  s.preset = static_cast<Preset>(preset);
  for (int b = 0; b < kBands; ++b) {
    const uint32_t v = (word >> (4u + kGainBits * static_cast<uint32_t>(b))) & kGainMask;
    if (v > static_cast<uint32_t>(kMaxDb - kMinDb)) return false;
    s.custom.db[b] = static_cast<int8_t>(static_cast<int>(v) + kMinDb);
  }
  out = s;
  return true;
}

}  // namespace eqcurve
