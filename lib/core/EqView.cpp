// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#include "EqView.h"

#include <cstdio>

#include "UiText.h"

namespace eqview {

using uistr::S;

S presetText(eqcurve::Preset p) {
  switch (p) {
    case eqcurve::Preset::Bass: return S::eq_preset_bass;
    case eqcurve::Preset::Treble: return S::eq_preset_treble;
    case eqcurve::Preset::Vocal: return S::eq_preset_vocal;
    case eqcurve::Preset::Loudness: return S::eq_preset_loudness;
    case eqcurve::Preset::LessBass: return S::eq_preset_less_bass;
    case eqcurve::Preset::Custom: return S::eq_preset_custom;
    case eqcurve::Preset::Off:
    case eqcurve::Preset::Count: break;
  }
  return S::eq_preset_off;
}

S bandText(int band) {
  switch (band) {
    case 1: return S::eq_band_low_mids;
    case 2: return S::eq_band_mids;
    case 3: return S::eq_band_presence;
    case 4: return S::eq_band_treble;
    default: return S::eq_band_bass;
  }
}

void bandLabel(int band, char* buf, size_t size) {
  // The labels a 5-band EQ has (EqCurve's kBand[].label), in this
  // language's numbers.
  switch (band) {
    case 1: uistr::trf(buf, size, S::format_hz, 230); break;
    case 2: uistr::trf(buf, size, S::format_hz, 910); break;
    case 3: uistr::trf(buf, size, S::format_khz, uistr::fixed(36, 1)); break;
    case 4: uistr::trf(buf, size, S::format_khz, 14); break;
    default: uistr::trf(buf, size, S::format_hz, 60); break;
  }
}

void gainText(int db, char* buf, size_t size) { snprintf(buf, size, db ? "%+d dB" : "0 dB", db); }

void levelText(int quarters, char* buf, size_t size) {
  if (quarters <= 0) {
    snprintf(buf, size, "0 dB");
    return;
  }
  char n[16];
  if (quarters % 4 == 0) {
    snprintf(n, sizeof(n), "%d", quarters / 4);
  } else {
    // The quarter dB as a decimal: x.25, x.5, x.75 (uistr::fixed writes the
    // language's mark).
    const int places = quarters % 2 ? 2 : 1;
    const int scaled = places == 2 ? quarters * 25 : quarters * 5 / 2;
    uistr::format(n, sizeof(n), "{0}", uistr::fixed(scaled, places));
  }
  snprintf(buf, size, "-%s dB", n);
}

S levelLine(int precutQuarters) { return precutQuarters > 0 ? S::eq_level_cut : S::eq_level_full; }

int stepperX(int right) { return right - 8 - uitext::kEqStepperW; }

Hit stepHit(int x, int right, bool rightEdge) {
  if (rightEdge) return Hit::Plus;
  const int left = stepperX(right);
  const int middle = left + uitext::kEqStepW + uitext::kEqValueW / 2;
  if (x < left - 6) return Hit::None;  // the band's name: nothing
  return x < middle ? Hit::Minus : Hit::Plus;
}

bool tap(const eqcurve::EqSetting& s, uint32_t row, int x, int right, bool rightEdge, eqcurve::EqSetting& next) {
  if (row == PresetRow) {
    next = s;
    next.preset = eqcurve::nextPreset(s.preset);
    return true;
  }
  const int band = bandOf(row);
  if (band < 0) return false;  // Level: no control
  const Hit hit = stepHit(x, right, rightEdge);
  if (hit == Hit::None) return false;
  const eqcurve::EqSetting stepped = eqcurve::stepBand(s, band, hit == Hit::Plus ? 1 : -1);
  // At its end (+12 or -12) the step leaves the curve that plays as it is:
  // nothing to do, even from a preset (no Custom of the same curve).
  if (stepped.gains() == s.gains()) return false;
  next = stepped;
  return true;
}

uint32_t changedRows(const eqcurve::EqSetting& from, int fromPrecutQ, const eqcurve::EqSetting& to, int toPrecutQ) {
  uint32_t rows = 0;
  const eqcurve::Gains a = from.gains(), b = to.gains();
  for (int band = 0; band < eqcurve::kBands; ++band) {
    if (a.db[band] != b.db[band]) rows |= 1u << (Band0Row + band);
  }
  if (rows || from.preset != to.preset) rows |= 1u << PresetRow;
  if (fromPrecutQ != toPrecutQ) rows |= 1u << LevelRow;
  return rows;
}

}  // namespace eqview
