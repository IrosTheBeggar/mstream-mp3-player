// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstddef>
#include <cstdint>

#include "EqCurve.h"
#include "UiStrings.h"

// Output > Equalizer (docs/EQ.md section 8): what its rows show, what a tap
// on one does and which rows a change draws again. Portable, host-tested in
// test_ui_output (the texts in every language in test_ui_library);
// ui/EqPage draws it, and a tap's setting goes to UiHost::setEq()
// (app/EqSettings: applied at once, saved once the taps rest).
//
//   Preset   the preset's name in a pill at the right ("Bass boost"), the
//            curve that plays under the title ("+6 +3 0 0 0 dB",
//            eqcurve::curveText()); a tap takes the next preset
//            (eqcurve::nextPreset())
//   60 Hz    one row a band: its frequency, its name under it ("Bass"),
//   ...      and the stepper at the right: [-] the gain [+], a dB a tap
//   14 kHz   (eqcurve::stepBand(): the curve becomes Custom, from the preset's)
//   Level    the precut ("-6 dB" at the right, as text: no control), and
//            why, under the title
namespace eqview {

enum PageRow : uint8_t { PresetRow, Band0Row, Band1Row, Band2Row, Band3Row, Band4Row, LevelRow, kPageRows };
// The band a row is (0-4), or -1.
inline int bandOf(uint32_t row) {
  return row >= Band0Row && row <= Band4Row ? static_cast<int>(row - Band0Row) : -1;
}

uistr::S presetText(eqcurve::Preset p);
uistr::S bandText(int band);
// A band's frequency in the language's numbers: "60 Hz", "3.6 kHz" ("3,6 kHz").
void bandLabel(int band, char* buf, size_t size);
// "+6 dB", "0 dB", "-12 dB" (the minus a hyphen: the fonts draw U+2212 as one).
void gainText(int db, char* buf, size_t size);
// The precut as the level, from its quarter dB (eqcurve::precutQuartersOf():
// what the curve's word keeps): "0 dB", "-6 dB", "-15.75 dB" (the
// language's decimal mark).
void levelText(int precutQuarters, char* buf, size_t size);
// The Level row's line: lowered for a boost, or the full level.
uistr::S levelLine(int precutQuarters);

// A band's row: its stepper's left edge (from the row's `right`), and what a
// touch at `x` is on (`rightEdge`: at the screen's right edge, which the
// panel can read short of the row's right). The halves of the gain's room
// go to the pill beside them, so a tap a little off a pill still steps;
// left of the stepper (the band's name) is nothing.
enum class Hit : uint8_t { None, Minus, Plus };
int stepperX(int right);
Hit stepHit(int x, int right, bool rightEdge);

// A tap on `row` at `x` (`right`: the rows' right edge), with setting `s`:
// the Preset row takes the next preset, a band's stepper moves the band a
// dB (Custom, from the curve that played). False: the tap changes nothing
// (the band's name, a sign with the band at its end, the Level row), and
// `next` is untouched: the row is no control there, so the list neither
// lights it nor ticks (pressable() below asks this).
bool tap(const eqcurve::EqSetting& s, uint32_t row, int x, int right, bool rightEdge, eqcurve::EqSetting& next);
inline bool pressable(const eqcurve::EqSetting& s, uint32_t row, int x, int right, bool rightEdge) {
  eqcurve::EqSetting next;
  return tap(s, row, x, right, rightEdge, next);
}

// The rows that show something else once the setting is `to` and its precut
// `toPrecutQ`, drawn for `from` and `fromPrecutQ`: bit `row` each. The
// Preset row shows the preset and the curve that plays, a band's row its
// gain, the Level row the precut; the listener's own curve, kept while a
// preset plays, shows nowhere.
uint32_t changedRows(const eqcurve::EqSetting& from, int fromPrecutQ, const eqcurve::EqSetting& to, int toPrecutQ);

}  // namespace eqview
