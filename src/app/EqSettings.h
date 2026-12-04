// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstdint>

#include "EqCurve.h"

class BtSink;

// The equalizer's setting on the Core2 (docs/EQ.md): the preset and the
// listener's own curve, kept in NVS "eq"/"setting" (schema 7; nvslayout's
// rule: absent or unreadable is Off) and handed to BtSink, whose data
// callback plays the curve (EqStage). A change applies at once (ramped
// there in ~93 ms, no click) and is written once the taps rest
// (app/NvsLater), with a log line:
//   [eq] Bass boost: +6 +3 0 0 0 dB, precut 6.25 dB (ui)
// Bluetooth only: the speaker plays without it. Loop task only.
class EqSettings {
public:
  // setup(), once NVS's schema is checked: the saved setting, applied.
  void begin(BtSink& bt);
  const eqcurve::EqSetting& setting() const { return setting_; }
  // The curve that plays as BtSink has it (eqcurve::pack(): its gains and
  // its precut, worked out once a change).
  uint32_t curveWord() const { return curve_; }
  // Applied and queued for NVS. Unchanged: nothing, and false. `why` ends
  // the log line.
  bool set(const eqcurve::EqSetting& s, const char* why);
  // The console's Q (app/SerialConsole.h lists it): Q the status, Q<preset>
  // and Q<5 gains> a change (the Output tab's: applied, saved, logged), Qb
  // the filters' bench on this core, Q? the list.
  void command(const char* a);

private:
  void apply(const char* why);
  void printStatus() const;
  static void bench();

  BtSink* bt_ = nullptr;
  eqcurve::EqSetting setting_;
  uint32_t curve_ = eqcurve::flatWord();
};
