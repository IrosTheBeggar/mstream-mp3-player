// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstddef>
#include <cstdint>

// The equalizer's curve (docs/EQ.md): five bands, their design, the presets,
// the curve's response and its peak. Portable, host-tested in test_eq; the
// audio side is EqStage, which runs it on the Bluetooth output.
//
// The bands carry a 5-band graphic EQ's labels (60, 230, 910, 3.6k, 14k)
// and go from -12 to +12 dB in 1 dB steps. The ends are shelves, the three
// between RBJ peaking filters (Q 0.7). A shelf's design frequency is its
// half-gain point, so the shelves sit at 120 Hz and 6 kHz: each band then
// reaches its gain at its label (the low shelf all but 0.4 dB at 60 Hz),
// and all five at +6 dB stay within 1.7 dB of a flat +6 from 40 Hz to
// 16 kHz (shelves at 60 Hz and 14 kHz left gaps: 5.7 dB; EQ.md section 3).
//
// The precut: the curve plays less its own peak (peakDb(): at least 0), so
// its response never goes above 0 dB. A boost lowers everything else
// instead of raising the band, and the output chain still never adds level
// at any frequency (BtSink::onData). The listener makes the level up with
// the volume.
namespace eqcurve {

constexpr int kBands = 5;
constexpr int kMinDb = -12;
constexpr int kMaxDb = 12;
constexpr float kRate = 44100.0f;  // the ring's rate (AudioShared::kRingRate)
// The precut's range in the word (quarter dB, 7 bits): every curve's peak
// is far below it (all five at +12: 15.66 dB).
constexpr float kMaxPrecutDb = 31.75f;

enum class Kind : uint8_t { LowShelf, Peak, HighShelf };

struct Band {
  Kind kind;
  float hz;           // the design frequency: a peak's centre, a shelf's half-gain point
  float q;            // a peak's Q; a shelf's (0.7071: slope 1, no overshoot)
  const char* label;  // what the editor writes under the band ("60", "3.6k"), in Hz
};
extern const Band kBand[kBands];

struct Gains {
  int8_t db[kBands] = {0, 0, 0, 0, 0};
  bool flat() const;
  bool operator==(const Gains& o) const;
  bool operator!=(const Gains& o) const { return !(*this == o); }
};

// Each band held to kMinDb..kMaxDb.
Gains clamp(const Gains& g);

// The curve's response at `hz` in dB: the five bands, before the precut.
// Exactly 0 for a flat curve.
float responseDb(const Gains& g, float hz);
// Its highest point from 16 Hz to 20 kHz, or 0 if that is below 0 (a curve
// that only cuts: exactly 0; under 1e-5 dB: float's rounding). A sweep,
// with a closer look around each top: within 0.0001 dB of a dense search
// in double (test_eq measures how far under it reads at worst), and a top
// between two of the sweep's points is found however low it is. No libm
// call a point: a change's cost on the loop.
float peakDb(const Gains& g);

// The presets, in the editor's order. Off is the flat curve (the stage then
// passes the audio bit-exact); Custom is the listener's own curve, kept
// apart (EqSetting).
enum class Preset : uint8_t { Off, Bass, Treble, Vocal, Loudness, LessBass, Custom, Count };
constexpr int kPresets = static_cast<int>(Preset::Count);
// A preset's curve; Custom's is flat (the listener's own is EqSetting's).
Gains presetGains(Preset p);
// The preset a curve is (Custom if none).
Preset presetOf(const Gains& g);

// The word EqStage reads: the five gains, 5 bits each from bit 0 (kMinDb is
// 0), then the precut in quarter dB (7 bits, bits 25-31): peakDb() plus
// what its grid can miss (0.01 dB), rounded up to the quarter, so never
// under the curve's true peak (test_eq checks it against a dense search in
// double); 0 when nothing peaks above 0 dB.
constexpr uint32_t kGainBits = 5;
uint32_t pack(const Gains& g);
Gains gainsOf(uint32_t word);
// The word's precut: in quarter dB (0-127), and in dB.
uint8_t precutQuartersOf(uint32_t word);
float precutDbOf(uint32_t word);
// The word of the flat curve (no precut): pack(Gains{}).
constexpr uint32_t flatWord() {
  uint32_t word = 0;
  for (uint32_t b = 0; b < static_cast<uint32_t>(kBands); ++b) {
    word |= static_cast<uint32_t>(-kMinDb) << (kGainBits * b);
  }
  return word;
}

// What the listener chose: a preset, and their own curve (kept while a
// preset plays, so Custom comes back as they left it).
struct EqSetting {
  Preset preset = Preset::Off;
  Gains custom;
  // The curve that plays.
  Gains gains() const { return preset == Preset::Custom ? custom : presetGains(preset); }
  bool operator==(const EqSetting& o) const { return preset == o.preset && custom == o.custom; }
  bool operator!=(const EqSetting& o) const { return !(*this == o); }
};

// The setting after a band's step (the editor's - and +): the curve that
// plays with band `band` moved by `deltaDb` (held to -12..+12), as the
// listener's own curve: Custom, starting from the preset's curve when a
// preset played.
EqSetting stepBand(const EqSetting& s, int band, int deltaDb);
// The next preset in the editor's order (a tap on its row): Off, Bass,
// Treble, Vocal, Loudness, Less bass, Custom, then Off again.
Preset nextPreset(Preset p);

// The console's words (the Q command): a preset's ("off", "bass",
// "treble", "vocal", "loudness", "lessbass", "custom"; any case), and a
// curve as five whole dB, comma or space apart ("6,3,0,0,0", "-2 0 3 3 0"),
// each in -12..+12. False: not one (out untouched).
const char* presetWord(Preset p);
bool presetByWord(const char* word, Preset& out);
bool parseGains(const char* text, Gains& out);
// A curve as the log and the editor write it, from 60 Hz up:
// "+6 +3 0 0 0 dB" (22 characters at most; the minus a hyphen).
void curveText(const Gains& g, char* buf, size_t size);

// The setting as one word for NVS (app/EqSettings): the preset (bits 0-3), the
// custom curve's gains (5 bits each from bit 4, kMinDb as 0), and 1 in
// bit 29 (0 is never a valid word). unpackSetting() refuses anything else
// (a preset past Custom, a gain past +12, the marker missing): false, and
// `out` untouched.
uint32_t packSetting(const EqSetting& s);
bool unpackSetting(uint32_t word, EqSetting& out);

}  // namespace eqcurve
