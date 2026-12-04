// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// Output > Equalizer (docs/EQ.md section 8; the page's shape is in Pages.h,
// its rows, texts, taps and what a change draws again lib/core's EqView):
// the preset, a stepper a band, and the level the curve plays at.
#include <cstdio>
#include <cstring>

#include "EqView.h"
#include "UiStrings.h"
#include "UiText.h"
#include "ui/Fonts.h"
#include "ui/Icons.h"
#include "ui/OutputParts.h"
#include "ui/Pages.h"
#include "ui/Theme.h"
#include "ui/Ui.h"

namespace ui {

using uistr::S;
namespace ev = eqview;

void EqPage::enter(NavModel::PageRef& ref) {
  drawn_ = ui_.state().eq;
  drawnPrecutQ_ = ui_.state().eqPrecutQ;
  show(ref);
}

Header EqPage::header() const {
  Header h;
  h.subWhole = true;  // (a phrase: whole beside the title, or not at all)
  h.back = true;
  h.title = tr(S::output_eq);
  h.sub = tr(S::eq_subtitle);
  return h;
}

bool EqPage::update(uint32_t nowMs, bool frameDue, bool wholeRows) {
  ListView& list = ui_.list();
  // A tap's change (or the console's Q): the rows it changed, in place, from
  // this pass's snapshot, which has the tap's setting (a tap is a pass of its
  // own: the next one steps from it).
  const AppState& s = ui_.state();
  if (!list.animating()) {
    const uint32_t changed = ev::changedRows(drawn_, drawnPrecutQ_, s.eq, s.eqPrecutQ);
    drawn_ = s.eq;
    drawnPrecutQ_ = s.eqPrecutQ;
    for (uint32_t row = 0; changed >> row; ++row) {
      if (changed >> row & 1u) list.refreshRow(row);
    }
  }
  return list.update(nowMs, frameDue, wholeRows);
}

void EqPage::describe(char* buf, size_t size) const {
  const AppState& s = ui_.state();
  char curve[32], level[24];
  eqcurve::curveText(s.eq.gains(), curve, sizeof(curve));
  ev::levelText(s.eqPrecutQ, level, sizeof(level));
  snprintf(buf, size, "Output (Eq): %s, %s, level %s (their own curve kept)", eqcurve::presetWord(s.eq.preset), curve,
           level);
}

// ---- the list ----

uint32_t EqPage::rows() { return ev::kPageRows; }

// The Level row is no control: no press, no tick.
bool EqPage::pressable(uint32_t row) { return row != ev::LevelRow; }

// A band's row is a control only on its stepper, and a sign at its end
// (+12, -12: drawn dim) is none: there a touch neither lights nor ticks.
bool EqPage::pressableAt(uint32_t row, int x, bool rightEdge) {
  return ev::pressable(ui_.state().eq, row, x, ui_.list().rowRight(), rightEdge);
}

// A row of the page: the Preset row (the preset's name in a pill: a tap
// takes the next), a band's (its frequency and name, the stepper [-] the
// gain [+], the pill under the finger lit, a dim sign at its end), the
// Level row (the precut as text: no control).
void EqPage::drawRow(ListView::Row& r) {
  using namespace uitext;
  const AppState& s = ui_.state();
  Fonts& f = Fonts::instance();
  const eqcurve::Gains g = s.eq.gains();
  const int x = r.x + kEqX;
  const int band = ev::bandOf(r.row);
  if (band >= 0) {
    char label[24];
    ev::bandLabel(band, label, sizeof(label));
    const char* name = tr(ev::bandText(band));
    const int sx = ev::stepperX(r.right);
    ListView::lines(r, x, sx - 8, label, strlen(label), name, strlen(name), col::TXT);
    const ev::Hit down = r.pressX >= 0 ? ev::stepHit(r.pressX, r.right, false) : ev::Hit::None;
    const int db = g.db[band];
    const int plusX = sx + kEqStepW + kEqValueW;
    r.c.fillRoundRect(sx, 7, kEqStepW, 28, 8, down == ev::Hit::Minus ? col::BTN_HI : col::BTN);
    r.c.fillRoundRect(plusX, 7, kEqStepW, 28, 8, down == ev::Hit::Plus ? col::BTN_HI : col::BTN);
    icons::drawCentred(r.c, icons::kMinus, sx + kEqStepW / 2, 21, db <= eqcurve::kMinDb ? col::FAINT : col::TXT);
    icons::drawCentred(r.c, icons::kPlus, plusX + kEqStepW / 2, 21, db >= eqcurve::kMaxDb ? col::FAINT : col::TXT);
    char value[16];
    ev::gainText(db, value, sizeof(value));
    f.draw(r.c, Font::Body, value, sx + kEqStepW + kEqValueW / 2, 21, kEqValueW - 4, db ? accent::Output : col::DIM,
           r.bg, Fonts::Align::Centre);
    return;
  }
  const int pillX = r.right - 8 - kEqPillW;
  if (r.row == ev::PresetRow) {
    char curve[32];
    eqcurve::curveText(g, curve, sizeof(curve));
    const char* title = tr(S::eq_preset);
    ListView::lines(r, x, pillX - 8, title, strlen(title), curve, strlen(curve), col::TXT);
    outputparts::valuePill(r, pillX, kEqPillW, tr(ev::presetText(s.eq.preset)), col::TXT,
                           r.pressed ? col::BTN_HI : col::BTN);
    return;
  }
  // Level: how far the curve is lowered (its precut), as text: no control.
  const char* title = tr(S::eq_level);
  const char* line = tr(ev::levelLine(s.eqPrecutQ));
  ListView::lines(r, x, pillX - 8, title, strlen(title), line, strlen(line), col::TXT);
  char level[24];
  ev::levelText(s.eqPrecutQ, level, sizeof(level));
  f.draw(r.c, Font::Body, level, r.right - 8 - kSettingPillPad, 21, kEqPillW - kSettingPillPad,
         s.eqPrecutQ > 0 ? accent::Output : col::DIM, r.bg, Fonts::Align::Right);
}

// A tap on a row: applied at once on the headphones (ramped there: no
// click) and saved once the taps rest (UiHost::setEq(); app/EqSettings).
// The rows follow from the next pass's snapshot (update()).
ListView::Tap EqPage::onTapAt(uint32_t row, int x, bool rightEdge) {
  const eqcurve::EqSetting& from = ui_.state().eq;
  eqcurve::EqSetting next;
  if (!ev::tap(from, row, x, ui_.list().rowRight(), rightEdge, next)) return ListView::Tap::Handled;
  const int band = ev::bandOf(row);
  if (band >= 0) {
    char value[16];
    ev::gainText(next.custom.db[band], value, sizeof(value));
    Serial.printf("[ui] output: equalizer: %s %s\n", eqcurve::kBand[band].label, value);
  } else {
    Serial.printf("[ui] output: equalizer: %s\n", eqcurve::presetWord(next.preset));
  }
  ui_.host().setEq(next);
  return ListView::Tap::Handled;
}

}  // namespace ui
