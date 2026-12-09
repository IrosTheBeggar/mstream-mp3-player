// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#include "ui/Overlays.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "IdlePolicy.h"
#include "SearchLayout.h"
#include "SleepTimer.h"
#include "UiStrings.h"
#include "UiText.h"
#include "app/Psram.h"
#include "ui/Fonts.h"
#include "ui/Gfx.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

namespace ui {

using uistr::S;

namespace {

M5Canvas* panel_ = nullptr;  // PSRAM, 320 x 204: a sheet, a dialog, the jump grid
// Whose picture the panel holds (its last whole render): a press look draws
// one control again over it, and renders it all first if it is another's.
const void* panelOwner_ = nullptr;

// A text too long for its buffer is cut at a character boundary, never
// through a UTF-8 sequence (a translation's longer text; i18n/en.json's
// "bytes" says each buffer, and test_ui_strings checks every language).
void copy(char* dst, size_t size, const char* src) { uistr::copy(dst, size, src); }

// A sheet's card: rounded at the top only, with its handle.
void sheetCard(M5Canvas& s, int h) {
  s.fillRect(0, 0, kW, h, col::BG);
  s.fillRoundRect(0, 0, kW, h + 12, 12, col::CARD);
  s.fillRoundRect(kW / 2 - 18, 4, 36, 4, 2, col::FAINT);
}

}  // namespace

bool overlaysBegin() {
  if (panel_) return true;
  panel_ = psramNew<M5Canvas>();
  if (!panel_) return false;
  panel_->setPsram(true);  // before createSprite(): otherwise internal RAM
  panel_->setColorDepth(16);
  if (!panel_->createSprite(kW, sheet::kPanelH)) {
    psramDelete(panel_);
    panel_ = nullptr;
    return false;
  }
  return true;
}

M5Canvas* overlayPanel() { return panel_; }
const void* panelOwner() { return panelOwner_; }
void setPanelOwner(const void* owner) { panelOwner_ = owner; }

// The jump grid's cells and the search's keys are one geometry: the keys
// page pushes and hits searchlayout's numbers, which this paints.
static_assert(JumpGrid::kCellW == searchlayout::kPitchX && JumpGrid::kCellH == searchlayout::kPitchY,
              "the jump grid's cells are the search's key pitch");
static_assert(JumpGrid::kGridX + 2 == searchlayout::kKeysX && JumpGrid::kGridY + 2 == searchlayout::kKeysY,
              "a key sits 2 px inside its cell, as searchlayout's");
static_assert(JumpGrid::kCellW - 4 == searchlayout::kKeyW && JumpGrid::kCellH - 4 == searchlayout::kKeyH,
              "the key's plate is searchlayout's");

void paintKey(M5Canvas& s, int x, int y, const char* label, const icons::Icon* icon, bool live, bool down,
              bool outlined, uint16_t accent) {
  constexpr int w = searchlayout::kKeyW, h = searchlayout::kKeyH, r = searchlayout::kKeyR;
  s.fillRect(x, y, w, h, col::BG);
  if (!icon && !label[0]) return;
  uint16_t fg = col::FAINT, bg = col::BG;
  if (live) {
    bg = down ? accent : col::BTN;
    fg = down ? col::DARK : col::TXT;
    s.fillRoundRect(x, y, w, h, r, bg);
  }
  if (outlined && live) {
    s.drawRoundRect(x, y, w, h, r, col::TXT);
    s.drawRoundRect(x + 1, y + 1, w - 2, h - 2, r - 1, col::TXT);
  }
  if (icon) {
    icons::drawCentred(s, *icon, x + w / 2, y + h / 2, fg);
    return;
  }
  const Font font = label[1] ? Font::Bold : Font::Title;  // "Ka" smaller than "K"
  Fonts::instance().draw(s, font, label, x + w / 2, y + h / 2, w - 2, fg, bg, Fonts::Align::Centre);
}

// ---- Toast ----

namespace {
// Undo at x 256-309 (its hit area 250 to the edge); View at 186-241 (its
// hit area 180-249: a tap on its centre that reads ~28 px right, as on the
// lab's panel uncorrected, is still View). The text has what's left of them.
// Two lines ("Plays next" over a long name): the buttons as icons (Undo's
// arrow, View as the Queue tab's icon, or the playlist glyph on a
// playlist's toast), so the name has most of the width
// (uitext::kToastCompactTextRight; test_ui_library measures). The icons
// too when a label doesn't fit its pill (uitext::toastIcons(): German's
// "Rückgängig"), the text then on one line beside them if it fits. The
// geometry and the hit test are UiText's (toastButtonAt(), host-tested).
constexpr int kUndoX = uitext::kToastUndoX, kUndoW = uitext::kToastUndoW;
constexpr int kViewX = uitext::kToastViewX, kViewW = uitext::kToastViewW;
constexpr int kUndoCX = uitext::kToastUndoCX, kUndoCW = uitext::kToastUndoCW;
constexpr int kViewCX = uitext::kToastViewCX, kViewCW = uitext::kToastViewCW;
constexpr int kTextX = uitext::kToastTextX;
constexpr int kBackZone = 56;  // the page header's ‹ (Header::hit)

int textRightOf(bool icons, bool undo, bool view) {
  if (icons) return view ? uitext::kToastCompactTextRight : undo ? kUndoCX - 6 : 306;
  return view ? kViewX - 6 : undo ? kUndoX - 6 : 306;
}
}  // namespace

static_assert(Toast::kH == uitext::kToastH, "the two lines' rows (uitext::toastLines()) are the toast's");

void Toast::show(const char* text, bool undo, bool view, uint16_t accent, uint32_t nowMs, uint32_t holdMs,
                 uint8_t look) {
  copy(text_, sizeof(text_), text);
  sleep_ = idle_ = false;
  look_ = look;
  undo_ = undo;
  view_ = view;
  accent_ = accent;
  up_ = true;
  untilMs_ = nowMs + (holdMs ? holdMs : undo ? 4000 : 1800);
  // The buttons as icons when a label doesn't fit its pill. One line if it
  // fits beside the buttons; else "what: <name>" on two, with the buttons
  // as icons (and on one, cut, if the two lines' ink can't share the
  // toast: placeLines()). A playlist's (kLookTwoLines) on two lines
  // whatever its width: "Made" over the playlist's name.
  Fonts& f = Fonts::instance();
  const bool labels = uitext::toastIcons(undo, undo ? f.width(Font::Bold, tr(S::toast_undo)) : 0, view,
                                         view ? f.width(Font::Bold, tr(S::toast_view)) : 0);
  const bool split = strstr(text_, ": ") && ((look_ & kLookTwoLines) ||
                                             f.width(Font::Body, text_) > textRightOf(labels, undo, view) - kTextX);
  icons_ = labels || split;
  compact_ = split && placeLines();
  draw();
}

bool Toast::placeLines() {
  Fonts& f = Fonts::instance();
  const int textW = textRightOf(true, undo_, view_) - kTextX;
  const char* colon = strstr(text_, ": ");
  const char* name = colon + 2;
  const size_t nameLen = strlen(name);
  // Each line's ink rows, as drawn (fitted to textW): the what in Small,
  // the rest in Body (when it fits the width) and in Small
  // (uitext::toastLines() takes Small when Body's rows don't fit).
  const auto line = [&](Font font, const char* t, size_t len) {
    const textink::Rows r = f.ink(font, t, len, textW);
    uitext::ToastLine l;
    l.top = r.top;
    l.bottom = r.bottom;
    l.lineH = f.height(font);
    return l;
  };
  const bool bodyFits = f.width(Font::Body, name) <= textW;
  const uitext::ToastLine what = line(Font::Small, text_, static_cast<size_t>(colon - text_));
  const uitext::ToastLine restBody = bodyFits ? line(Font::Body, name, nameLen) : uitext::ToastLine();
  const uitext::ToastLine restSmall = line(Font::Small, name, nameLen);
  const uitext::ToastLines at = uitext::toastLines(what, restBody, restSmall, bodyFits);
  if (!at.fits) return false;
  nameSmall_ = at.restSmall;
  boxTop_ = static_cast<int8_t>(at.boxTop);
  boxH_ = static_cast<int8_t>(at.boxH);
  border_ = at.border;
  y1_ = static_cast<int8_t>(at.y1);
  y2_ = static_cast<int8_t>(at.y2);
  return true;
}

void Toast::showSleep(uint16_t accent, uint32_t nowMs) {
  copy(text_, sizeof(text_), tr(S::sleep_fading_toast));
  sleep_ = true;
  idle_ = false;
  look_ = 0;
  undo_ = view_ = compact_ = icons_ = false;
  accent_ = accent;
  up_ = true;
  untilMs_ = nowMs + 0x40000000u;  // until the fade ends (the Ui hides it)
  draw();
}

void Toast::showIdle(uint32_t seconds, uint16_t accent, uint32_t nowMs) {
  idle_ = true;
  sleep_ = undo_ = view_ = compact_ = icons_ = false;
  look_ = 0;
  accent_ = accent;
  up_ = true;
  untilMs_ = nowMs + 0x40000000u;  // until the warning ends (the Ui hides it)
  setIdleSeconds(seconds);
}

void Toast::setIdleSeconds(uint32_t seconds) {
  idleSeconds_ = seconds;
  IdlePolicy::warnText(seconds, text_, sizeof(text_));
  draw();
}

void Toast::draw(int pressed) {
  if (!up_) return;
  M5Canvas& s = gfx::strip();
  Fonts& f = Fonts::instance();
  // The card: rows 2-33, or all 36 for two lines that need them, without
  // its outline's top and bottom lines for two lines of 17-row CJK
  // (placeLines(): their ink takes those rows); its sides and corners, in
  // the toast's colour, stay (left of x 22 and right of the text).
  const int boxTop = compact_ ? boxTop_ : uitext::kToastBoxTop;
  const int boxH = compact_ ? boxH_ : uitext::kToastBoxH;
  s.fillRect(0, 0, kW, kH, col::BG);
  s.fillRoundRect(4, boxTop, 312, boxH, 8, col::CARD);
  s.drawRoundRect(4, boxTop, 312, boxH, 8, accent_);
  if (compact_ && !border_) {
    s.drawFastHLine(4 + 8, boxTop, 312 - 16, col::CARD);
    s.drawFastHLine(4 + 8, boxTop + boxH - 1, 312 - 16, col::CARD);
  }
  s.fillRect(10, 10, 4, 16, accent_);
  if (sleep_) {
    // "Sleep timer: fading" [+10 min] [Turn off]: only these act on the
    // timer (a stray touch elsewhere doesn't undo it).
    using namespace uitext;
    f.draw(s, Font::Small, text_, kTextX, 18, kSleepToastPlusX - 6 - kTextX, col::TXT, col::CARD);
    const uint16_t pb = pressed == kHitExtend ? col::BTN_HI : col::BTN;
    s.fillRoundRect(kSleepToastPlusX, 6, kSleepToastPlusW, 24, 6, pb);
    f.draw(s, Font::Body, tr(S::sleep_extend), kSleepToastPlusX + kSleepToastPlusW / 2, 18,
           kSleepToastPlusW - kSleepToastPad, accent_, pb, Fonts::Align::Centre);
    const uint16_t ob = pressed == kHitTurnOff ? col::BTN_HI : col::BTN;
    s.fillRoundRect(kSleepToastOffX, 6, kSleepToastOffW, 24, 6, ob);
    f.draw(s, Font::Body, tr(S::sleep_turn_off), kSleepToastOffX + kSleepToastOffW / 2, 18,
           kSleepToastOffW - kSleepToastPad, col::RED, ob, Fonts::Align::Centre);
    gfx::push(s, 0, kY, kW, kH, true);
    return;
  }
  if (idle_) {
    // "Turning off in 30 s" [Keep on]: any touch keeps it on; the button
    // says so.
    using namespace uitext;
    f.draw(s, Font::Body, text_, kTextX, 18, kIdleToastKeepX - 6 - kTextX, col::TXT, col::CARD);
    const uint16_t kb = pressed == kHitKeepOn ? col::BTN_HI : col::BTN;
    s.fillRoundRect(kIdleToastKeepX, 6, kIdleToastKeepW, 24, 6, kb);
    f.draw(s, Font::Body, tr(S::settings_idle_keep_on), kIdleToastKeepX + kIdleToastKeepW / 2, 18,
           kIdleToastKeepW - kIdleToastPad, accent_, kb, Fonts::Align::Centre);
    gfx::push(s, 0, kY, kW, kH, true);
    return;
  }
  const int textW = textRightOf(icons_, undo_, view_) - kTextX;
  if (!compact_) {
    f.draw(s, Font::Body, text_, kTextX, 18, textW, col::TXT, col::CARD);
  } else {
    // "Plays next: <a long name>": what happened (small) over the name, in
    // Body if it fits, else Small ("Harder, Better, Faster, Stronger"),
    // each where its ink goes (placeLines()).
    const char* colon = strstr(text_, ": ");
    const char* name = colon + 2;
    // Glyphs only (no line fill): each line's fill cut the other's
    // descenders and the box's border (seen on the device).
    f.draw(s, Font::Small, text_, static_cast<size_t>(colon - text_), kTextX, y1_, textW, col::DIM, col::DIM);
    f.draw(s, nameSmall_ ? Font::Small : Font::Body, name, kTextX, y2_, textW, col::TXT, col::TXT);
  }
  if (undo_) {
    const uint16_t b = pressed == 2 ? col::BTN_HI : col::BTN;
    if (icons_) {
      s.fillRoundRect(kUndoCX, 6, kUndoCW, 24, 6, b);
      icons::drawCentred(s, icons::kUndo, kUndoCX + kUndoCW / 2, 18, accent_);
    } else {
      s.fillRoundRect(kUndoX, 6, kUndoW, 24, 6, b);
      f.draw(s, Font::Bold, tr(S::toast_undo), kUndoX + kUndoW / 2, 18, kUndoW - uitext::kToastLabelPad, accent_, b,
             Fonts::Align::Centre);
    }
  }
  if (view_) {
    const uint16_t b = pressed == 3 ? col::BTN_HI : col::BTN;
    if (icons_) {
      s.fillRoundRect(kViewCX, 6, kViewCW, 24, 6, b);
      // (A playlist's View: the playlist glyph, 22 x 18 in the 28 px pill.)
      icons::drawCentred(s, (look_ & kLookPlaylist) ? icons::kPlaylist : icons::kQueue, kViewCX + kViewCW / 2, 18,
                         col::TXT);
    } else {
      s.fillRoundRect(kViewX, 6, kViewW, 24, 6, b);
      f.draw(s, Font::Bold, tr(S::toast_view), kViewX + kViewW / 2, 18, kViewW - uitext::kToastLabelPad, col::TXT, b,
             Fonts::Align::Centre);
    }
  }
  gfx::push(s, 0, kY, kW, kH, true);
}

int Toast::hit(const InputEvent& e, bool slop) const {
  const int below = slop && (sleep_ || idle_) ? uitext::kToastButtonSlop : 0;
  if (!up_ || e.y < kY || e.y >= kY + kH + below) return 0;
  if (e.y >= kY + kH) {
    // The slop below it: its buttons only (the page's own touch otherwise).
    InputEvent in = e;
    in.y = kY + kH - 1;
    const int h = hit(in);
    return h >= kHitExtend ? h : 0;
  }
  if (sleep_) {
    // Turn off reaches the screen's edge; a clamped reading is neither
    // (SleepTimer::toastTap(): both raise the level). Whether this touch
    // may act (the pocket rule) is the Ui's, on the tap.
    switch (SleepTimer::toastTap(e.x, e.atRightEdge(), false)) {
      case SleepTimer::ToastButton::TurnOff: return kHitTurnOff;
      case SleepTimer::ToastButton::Extend: return kHitExtend;
      case SleepTimer::ToastButton::None: return 1;
    }
    return 1;
  }
  if (idle_) return e.x >= uitext::kIdleToastKeepX - 6 || e.inRightEdgeZone(uitext::kIdleToastKeepX) ? kHitKeepOn : 1;
  // Undo reaches the screen's edge (and takes a clamped reading).
  return uitext::toastButtonAt(e.x, e.atRightEdge(), icons_, undo_, view_);
}

bool Toast::passesThrough(const InputEvent& e) const {
  if (!up_ || e.y < kY || e.y >= kY + kHeaderH) return false;  // the header row only
  if (e.x < kBackZone) return true;
  // The header pill's zone (x 240 to the edge), unless Undo or View (or
  // the sleep timer's buttons) is there. The toast covers the whole header
  // row, the pill too, so this is where a pill is in every language; a
  // wider one's own left end (Header::hit()) shows again with the header.
  return !undo_ && !view_ && !sleep_ && !idle_ && e.inRightEdgeZone(240);
}

// ---- Hud ----

void Hud::showVolume(int percent, bool bluetooth, uint32_t nowMs) {
  kind_ = Kind::Volume;
  volume_ = std::max(0, std::min(100, percent));
  bluetooth_ = bluetooth;
  up_ = true;
  untilMs_ = nowMs + kShowMs;
  draw();
}

void Hud::showOutput(bool bluetooth, const char* line, uint32_t nowMs) {
  kind_ = Kind::Output;
  bluetooth_ = bluetooth;
  copy(line_, sizeof(line_), line);
  up_ = true;
  untilMs_ = nowMs + kShowMs + 500;  // a sentence: a little longer
  draw();
}

void Hud::draw() {
  if (!up_) return;
  M5Canvas& s = gfx::strip();
  Fonts& f = Fonts::instance();
  s.fillRect(0, 0, kW, kBarH, col::HUD);
  const uint16_t ic = bluetooth_ ? col::CYAN : col::SOFT;
  icons::draw(s, bluetooth_ ? icons::kHeadphones : icons::kSpeaker, 8, 8, ic);
  if (kind_ == Kind::Volume) {
    // 20 blocks of 5 %, lit up to the level.
    const int lit = (volume_ + 2) / 5;
    for (int i = 0; i < 20; ++i) s.fillRect(38 + i * 11, 10, 9, 14, i < lit ? col::CORAL : col::BTN);
    char v[16];
    trf(v, sizeof(v), S::format_percent, volume_);
    f.draw(s, Font::Bold, v, 312, 17, 60, col::TXT, col::HUD, Fonts::Align::Right);
  } else {
    f.draw(s, Font::Body, line_, 38, 17, 274, col::TXT, col::HUD);
  }
  s.fillRect(0, kBarH - 2, kW, 2, col::CORAL);
  gfx::push(s, 0, 0, kW, kBarH, true);
}

// ---- Sheet ----

void Sheet::open(const char* title, const char* const* rows, int n, uint16_t accent, const char* const* details,
                 int primary, int danger, const uint16_t* inks, bool split) {
  copy(title_, sizeof(title_), title);
  primary_ = primary;
  danger_ = danger;
  n_ = std::max(0, std::min(kMaxRows, n));
  for (int i = 0; i < n_; ++i) {
    copy(rows_[i], sizeof(rows_[i]), rows[i]);
    copy(details_[i], sizeof(details_[i]), details ? details[i] : "");
    inks_[i] = inks ? inks[i] : col::DIM;
  }
  accent_ = accent;
  pressed_ = -1;
  up_ = true;
  split_ = split && n_ > 0;
  // Every row 40 px: 3 rows from y 80 (SheetLayout.h).
  y0_ = sheet::top(n_);
  draw();
}

bool Sheet::setDetail(int i, const char* text) { return setDetail(i, text, col::DIM); }

bool Sheet::setDetail(int i, const char* text, uint16_t ink) {
  if (!up_ || i < 0 || i >= n_ || (std::strcmp(details_[i], text ? text : "") == 0 && inks_[i] == ink)) return false;
  if (split_ && i == n_ - 1) return false;  // (its detail is the right half's label)
  copy(details_[i], sizeof(details_[i]), text);
  inks_[i] = ink;
  if (!panel_) return false;
  drawRow(i);
  return true;
}

void Sheet::drawRow(int i) {
  if (!up_ || !panel_) return;
  if (panelOwner_ != this) render();
  if (i == kCross) {
    renderTitle();
    pushTitle();
    return;
  }
  // A split row's right half (n_): its press and release are the row's render and push.
  if (split_ && i == n_) i = n_ - 1;
  if (i < 0 || i >= n_) return;
  renderRow(i);
  pushRow(i);
}

// The ✕ pill: x 262-311 of the title row (its hit area 250 to the edge).
namespace {
constexpr int kSheetCrossX = 262, kSheetCrossW = 50, kSheetCrossHitX = 250;
static_assert(16 + sheet::kTitleW == kSheetCrossHitX - 8, "the title ends 8 px before the cross's hit area");
}  // namespace

void Sheet::render() {
  sheetCard(*panel_, kH - y0_);
  panelOwner_ = this;
  renderTitle();
  for (int i = 0; i < n_; ++i) renderRow(i);
}

void Sheet::renderTitle() {
  M5Canvas& s = *panel_;
  Fonts& f = Fonts::instance();
  f.draw(s, Font::Small, title_, 16, 22, sheet::kTitleW, col::DIM, col::CARD);
  const uint16_t pill = pressed_ == kCross ? col::BTN_HI : col::BTN;
  s.fillRoundRect(kSheetCrossX, 9, kSheetCrossW, 24, 12, pill);
  icons::drawCentred(s, icons::kCross, kSheetCrossX + kSheetCrossW / 2, 21, col::TXT);
}

void Sheet::renderRow(int i) {
  M5Canvas& s = *panel_;
  Fonts& f = Fonts::instance();
  const int y = kTitleH + i * kRowH;
  if (split_ && i == n_ - 1) {
    // "+ Queue | + Playlist…": each half its own press look, the rule between them.
    const uint16_t left = pressed_ == i ? col::ROW_SEL : col::CARD;
    const uint16_t right = pressed_ == n_ ? col::ROW_SEL : col::CARD;
    s.fillRect(0, y, sheet::kSplitX, kRowH, left);
    s.fillRect(sheet::kSplitX, y, kW - sheet::kSplitX, kRowH, right);
    s.drawFastHLine(16, y, kW - 32, col::DIV);
    s.drawFastVLine(sheet::kSplitX, y + sheet::kSplitRuleY, sheet::kSplitRuleH, col::DIV);
    constexpr int room = sheet::kSplitLabelW;
    f.draw(s, f.fitting(Font::Body, rows_[i], room), rows_[i], sheet::kSplitX / 2, y + kRowH / 2, room, col::TXT,
           left, Fonts::Align::Centre);
    f.draw(s, f.fitting(Font::Body, details_[i], room), details_[i], (sheet::kSplitX + kW) / 2, y + kRowH / 2, room,
           col::TXT, right, Fonts::Align::Centre);
    return;
  }
  const uint16_t bg = i == pressed_ ? col::ROW_SEL : col::CARD;
  s.fillRect(0, y, kW, kRowH, bg);
  s.drawFastHLine(16, y, kW - 32, col::DIV);
  // Every row alike, but the main choice (Bold, the accent) and the one
  // that can't be taken back (red).
  const bool primary = i == primary_;
  const uint16_t ink = primary ? accent_ : i == danger_ ? col::RED : col::TXT;
  const Font lf = primary ? Font::Bold : Font::Body;
  // The detail, right-aligned in what the label leaves; under the label
  // when it doesn't fit whole there (the label's words in the UI's
  // language: Spanish's "Temporizador de apagado" leaves 60 px), never
  // cut (sheet::detailOnTwoLines(), as measured). A name the page cut to
  // the room first stays beside it (and Auto DJ's mood filter: the Ui
  // cuts it). In its own ink (dim, as most are).
  const int dw = details_[i][0] ? f.width(Font::Small, details_[i]) : -1;
  if (dw >= 0 && sheet::detailOnTwoLines(std::min(f.width(lf, rows_[i]), sheet::kTwoLineW), dw)) {
    f.draw(s, lf, rows_[i], 16, y + sheet::kTwoLineLabelY, sheet::kTwoLineW, ink, bg);
    f.draw(s, Font::Small, details_[i], 16, y + sheet::kTwoLineDetailY, sheet::kTwoLineW, inks_[i], bg);
    return;
  }
  const int w = f.draw(s, lf, rows_[i], 16, y + kRowH / 2, kW - 32, ink, bg);
  if (dw >= 0) {
    // (Whole, should the label draw a pixel wider than measured.)
    const int room = std::max(sheet::detailRoom(w), dw);
    f.draw(s, Font::Small, details_[i], kW - 16, y + kRowH / 2, room, inks_[i], bg, Fonts::Align::Right);
  }
}

void Sheet::draw() {
  if (!up_ || !panel_) return;
  render();
  gfx::push(*panel_, 0, y0_, kW, kH - y0_, true);
}

void Sheet::pushRow(int i) {
  if (i == kCross) {
    pushTitle();
    return;
  }
  if (i < 0 || !panel_) return;
  const int y = kTitleH + i * kRowH;
  gfx::pushRows(*panel_, 0, y0_, kW, y, y + kRowH, true);
}

void Sheet::pushTitle() {
  if (panel_) gfx::pushRows(*panel_, 0, y0_, kW, 0, kTitleH, true);
}

int Sheet::onEvent(const InputEvent& e, bool skewed) {
  using T = InputEvent::Type;
  if (!up_) return -1;
  const int row = e.y >= y0_ + kTitleH ? (e.y - y0_ - kTitleH) / kRowH : -1;
  const bool onCross = e.y >= y0_ && e.y < y0_ + kTitleH && e.inRightEdgeZone(kSheetCrossHitX);
  // (A split row's right half: n_, sheet::answer(). A Down lights the half that will act; the
  // Tap answers where it landed.)
  const int inRow = onCross                ? kCross
                    : row >= 0 && row < n_ ? sheet::answer(row, n_, split_, e.x, e.atRightEdge(), skewed)
                                           : -1;
  // Presses draw the row (or the pill) alone: the whole sheet rendered
  // and the row pushed was 39 ms, twice a tap (MEASURED).
  if (e.type == T::Down) {
    pressed_ = inRow;
    drawRow(inRow);
    return -1;
  }
  if (e.type == T::DragStart || e.type == T::Cancel || e.type == T::Release) {
    const int was = pressed_;
    pressed_ = -1;
    drawRow(was);
    return -1;
  }
  if (e.type != T::Tap) return -1;
  const int was = pressed_;
  pressed_ = -1;
  if (e.y < y0_ || was == kCross) return -2;  // outside, or ✕: close
  return inRow == kCross ? -1 : inRow;
}

// ---- SleepSheet ----
//
// Panel rows (the sheet from y 72, 168 tall):
//   0-35     the title ("Sleep timer: 23 min left") and the close pill
//   40-75    15 | 30 | 45 | 60 | 90 min
//   84-119   End of track | End of album | End of queue   (Small)
//   128-163  +10 min | Turn off (red), while a timer runs; else a line

namespace {
constexpr int kSleepH = kH - SleepSheet::kY;  // 168
constexpr int kSleepRow0 = 40, kSleepPitch = 44, kSleepPillH = 36;
constexpr int kSleepCrossX = 262, kSleepCrossW = 50, kSleepCrossHitX = 250;

// The pill of row `row` (0-2) under x: its index in that row, -1 none.
// Each pill's hit area reaches half the gap to its neighbours; the last one
// the screen's edge.
int pillIn(const int* xs, int n, const InputEvent& e) {
  if (e.atRightEdge()) return n - 1;
  for (int i = n - 1; i >= 0; --i) {
    if (e.x >= xs[i] - 3) return i;
  }
  return 0;
}
}  // namespace

void SleepSheet::open(int current, bool running, bool extend, const char* state, uint16_t accent) {
  current_ = current;
  running_ = running;
  extend_ = extend;
  copy(state_, sizeof(state_), state);
  accent_ = accent;
  pressed_ = -1;
  up_ = true;
  draw();
}

void SleepSheet::refresh(int current, bool running, bool extend, const char* state) {
  if (!up_) return;
  if (current == current_ && running == running_ && extend == extend_ && std::strcmp(state, state_) == 0) return;
  current_ = current;
  running_ = running;
  extend_ = extend;
  copy(state_, sizeof(state_), state);
  draw();
}

int SleepSheet::pillAt(const InputEvent& e) const {
  using namespace uitext;
  const int y = e.y - kY;
  if (y < kSleepRow0 - 4) return -1;
  const int row = (y - (kSleepRow0 - 4)) / kSleepPitch;
  switch (row) {
    case 0: return pillIn(kSleepMinX, 5, e);
    case 1: return kTrack + pillIn(kSleepEndX, 3, e);
    case 2: {
      if (!running_) return -1;
      const int xs[2] = {kSleepExtendX, kSleepOffX};
      if (pillIn(xs, 2, e) != 0) return kTurnOff;
      return extend_ ? kExtend : -1;  // dim: nothing to add to (inert)
    }
    default: return -1;
  }
}

bool SleepSheet::pillRect(int id, int& x, int& y, int& w) const {
  using namespace uitext;
  if (id >= 0 && id < 5) {
    x = kSleepMinX[id];
    w = kSleepMinW[id];
    y = kSleepRow0;
    return true;
  }
  if (id >= kTrack && id <= kQueue) {
    x = kSleepEndX[id - kTrack];
    w = kSleepEndW[id - kTrack];
    y = kSleepRow0 + kSleepPitch;
    return true;
  }
  if (running_ && (id == kExtend || id == kTurnOff)) {
    x = id == kExtend ? kSleepExtendX : kSleepOffX;
    w = id == kExtend ? kSleepExtendW : kSleepOffW;
    y = kSleepRow0 + 2 * kSleepPitch;
    return true;
  }
  return false;
}

void SleepSheet::renderTitle() {
  using namespace uitext;
  M5Canvas& s = *panel_;
  Fonts& f = Fonts::instance();
  f.draw(s, Font::Small, state_, 16, 22, kSleepTitleW, col::DIM, col::CARD);
  const uint16_t cross = pressed_ == kCross ? col::BTN_HI : col::BTN;
  s.fillRoundRect(kSleepCrossX, 9, kSleepCrossW, 24, 12, cross);
  icons::drawCentred(s, icons::kCross, kSleepCrossX + kSleepCrossW / 2, 21, col::TXT);
}

void SleepSheet::renderPill(int id) {
  using namespace uitext;
  int x, y, w;
  if (!pillRect(id, x, y, w)) return;
  M5Canvas& s = *panel_;
  Fonts& f = Fonts::instance();
  static const S kEnds[3] = {S::sleep_end_track, S::sleep_end_album, S::sleep_end_queue};
  // +10 min dim when there is nothing to add to (End of album / queue
  // before its last track: what is left isn't known).
  const char* label = id < 4          ? kSleepMinutes[id]
                      : id == 4       ? tr(S::sleep_minutes_90)
                      : id <= kQueue  ? tr(kEnds[id - kTrack])
                      : id == kExtend ? tr(S::sleep_extend)
                                      : tr(S::sleep_turn_off);
  const Font font = id >= kTrack && id <= kQueue ? Font::Small : Font::Body;
  const uint16_t ink = id == kTurnOff ? col::RED : id == kExtend ? (extend_ ? accent_ : col::FAINT) : col::TXT;
  const uint16_t bg = pressed_ == id ? col::BTN_HI : col::BTN;
  s.fillRect(x, y, w, kSleepPillH, col::CARD);  // (its corners, drawn again alone)
  s.fillRoundRect(x, y, w, kSleepPillH, 10, bg);
  if (id == current_) {
    // The running choice, outlined in the accent (2 px).
    s.drawRoundRect(x, y, w, kSleepPillH, 10, accent_);
    s.drawRoundRect(x + 1, y + 1, w - 2, kSleepPillH - 2, 9, accent_);
  }
  f.draw(s, f.fitting(font, label, w - kSleepPillPad), label, x + w / 2, y + kSleepPillH / 2, w - kSleepPillPad, ink,
         bg, Fonts::Align::Centre);
}

void SleepSheet::render() {
  using namespace uitext;
  M5Canvas& s = *panel_;
  Fonts& f = Fonts::instance();
  sheetCard(s, kSleepH);
  panelOwner_ = this;
  renderTitle();
  for (int i = 0; i < 5; ++i) renderPill(i);
  for (int i = kTrack; i <= kQueue; ++i) renderPill(i);
  if (running_) {
    renderPill(kExtend);
    renderPill(kTurnOff);
  } else {
    const int y2 = kSleepRow0 + 2 * kSleepPitch;
    f.draw(s, Font::Small, tr(S::sleep_hint), kW / 2, y2 + kSleepPillH / 2, kSleepHintW, col::DIM, col::CARD,
           Fonts::Align::Centre);
  }
}

void SleepSheet::draw() {
  if (!up_ || !panel_) return;
  render();
  gfx::push(*panel_, 0, kY, kW, kSleepH, true);
}

void SleepSheet::drawPill(int id) {
  if (!up_ || !panel_) return;
  if (panelOwner_ != this) render();
  if (id == kCross) {
    renderTitle();
    gfx::pushRows(*panel_, 0, kY, kW, 0, 36, true);
    return;
  }
  int x, y, w;
  if (!pillRect(id, x, y, w)) return;
  renderPill(id);
  gfx::pushRect(*panel_, x, y, w, kSleepPillH, x, kY + y, true);
}

int SleepSheet::onEvent(const InputEvent& e) {
  using T = InputEvent::Type;
  if (!up_) return -1;
  const bool onCross = e.y >= kY && e.y < kY + 36 && e.inRightEdgeZone(kSleepCrossHitX);
  const int at = onCross ? kCross : pillAt(e);
  // Presses draw the pill alone (the whole sheet was 55 ms, twice a tap:
  // MEASURED).
  if (e.type == T::Down) {
    pressed_ = at;
    if (at != -1) drawPill(at);
    return -1;
  }
  if (e.type == T::DragStart || e.type == T::Cancel || e.type == T::Release) {
    const int was = pressed_;
    pressed_ = -1;
    if (was != -1) drawPill(was);
    return -1;
  }
  if (e.type != T::Tap) return -1;
  const int was = pressed_;
  pressed_ = -1;
  if (e.y < kY || was == kCross) return -2;  // above it, or the close pill
  if (at < 0) {
    if (was != -1) drawPill(was);
    return -1;
  }
  return at;
}

// ---- VolumeSheet ----
//
// Screen y (the sheet from 124):
//   124-162  the output's icon and name, "volume", the value (Bold 22)
//   166-218  [ − ]  slider 76-243 (10 % ticks, a 22 px knob)  [ + ]
//   220-239  a hint

namespace {
constexpr int kVolH = kH - VolumeSheet::kY;  // 116
constexpr int kRowY = 44;                   // the controls' row, sheet coordinates
constexpr int kCtlH = 50;
constexpr int kTrackX = 76, kTrackW = 168;
constexpr int kMinusX = 8, kPlusX = 260, kButtonW = 52;
constexpr int kPlusHitX = 250;
}  // namespace

void VolumeSheet::open(bool bluetooth, const char* name, int volume, uint16_t accent, uint32_t nowMs) {
  bluetooth_ = bluetooth;
  copy(name_, sizeof(name_), name);
  volume_ = std::max(0, std::min(100, volume));
  accent_ = accent;
  pressed_ = None;
  touching_ = false;
  ignoring_ = false;
  ownUntilMs_ = 0;
  up_ = true;
  openedMs_ = nowMs;
  untilMs_ = nowMs + kCloseMs;
  draw();
}

int VolumeSheet::valueAt(int x) {
  const int v = (x - kTrackX) * 100 / kTrackW;
  const int stepped = (std::max(0, std::min(100, v)) + kStep / 2) / kStep * kStep;
  return std::min(100, stepped);
}

VolumeSheet::Part VolumeSheet::partAt(const InputEvent& e) const {
  const int y = e.y - kY;
  if (y < kRowY - 4 || y >= kRowY + kCtlH + 6) return None;
  if (e.inRightEdgeZone(kPlusHitX)) return Plus;  // + reaches the screen's edge
  if (e.x < kTrackX - 8) return Minus;
  return Slider;
}

void VolumeSheet::render() {
  M5Canvas& s = *panel_;
  Fonts& f = Fonts::instance();
  sheetCard(s, kVolH);
  panelOwner_ = this;
  renderTop();
  renderControls();
  // The hint.
  f.draw(s, Font::Small, tr(bluetooth_ ? S::volume_hint_headphones : S::volume_hint_speaker), kW / 2,
         kRowY + kCtlH + 12, kW - 24, col::FAINT, col::CARD, Fonts::Align::Centre);
}

void VolumeSheet::renderTop() {
  M5Canvas& s = *panel_;
  Fonts& f = Fonts::instance();
  s.fillRect(0, 12, kW, kRowY - 12, col::CARD);  // (under the card's corners and handle)
  // The output and the value.
  const uint16_t ic = bluetooth_ ? col::CYAN : col::SOFT;
  icons::drawCentred(s, bluetooth_ ? icons::kHeadphones : icons::kSpeaker, 28, 26, ic);
  char v[16];
  trf(v, sizeof(v), S::format_percent, volume_);
  const int vw = f.draw(s, Font::Title, v, kW - 12, 26, 90, col::TXT, col::CARD, Fonts::Align::Right);
  const int nameW = f.draw(s, Font::Bold, name_, 46, 26, kW - 12 - vw - 12 - 46, col::TXT, col::CARD);
  // "volume" after the name, whole or not at all (a long name leaves no room).
  const int room = kW - 12 - vw - 12 - (46 + nameW + 6);
  const char* label = tr(S::volume_label);
  if (room >= f.width(Font::Small, label)) f.draw(s, Font::Small, label, 46 + nameW + 6, 27, room, col::DIM, col::CARD);
}

void VolumeSheet::renderControls() {
  M5Canvas& s = *panel_;
  s.fillRect(0, kRowY, kW, kCtlH, col::CARD);
  // − and +.
  const uint16_t minus = pressed_ == Minus ? col::BTN_HI : col::BTN;
  const uint16_t plus = pressed_ == Plus ? col::BTN_HI : col::BTN;
  s.fillRoundRect(kMinusX, kRowY + 3, kButtonW, 44, 10, minus);
  icons::drawCentred(s, icons::kMinus, kMinusX + kButtonW / 2, kRowY + 25, col::TXT);
  s.fillRoundRect(kPlusX, kRowY + 3, kButtonW, 44, 10, plus);
  icons::drawCentred(s, icons::kPlus, kPlusX + kButtonW / 2, kRowY + 25, col::TXT);
  // The slider: its track, the level in the accent, ticks every 10 %, the knob.
  const int ty = kRowY + 23;
  const int kx = kTrackX + volume_ * kTrackW / 100;
  s.fillRoundRect(kTrackX, ty, kTrackW, 5, 2, col::DIV);
  if (kx > kTrackX) s.fillRoundRect(kTrackX, ty, kx - kTrackX, 5, 2, accent_);
  for (int t = 0; t <= 10; ++t) s.fillRect(kTrackX + t * kTrackW / 10, ty + 13, 1, 2, col::FAINT);
  s.fillCircle(kx, ty + 2, 11, pressed_ == Slider ? col::SOFT : col::TXT);
  s.fillCircle(kx, ty + 2, 5, accent_);
}

void VolumeSheet::draw() {
  if (!up_ || !panel_) return;
  render();
  gfx::push(*panel_, 0, kY, kW, kVolH, true);
}

void VolumeSheet::drawPart(bool value) {
  if (!up_ || !panel_) return;
  // The controls' row rendered and pushed again, and the output's row (its
  // value) when it changed; the hint under them stays. The whole sheet was
  // 36 ms a press, its texts rendered again 28 (MEASURED).
  if (panelOwner_ != this) render();
  if (value) renderTop();
  renderControls();
  if (value) gfx::pushRows(*panel_, 0, kY, kW, 0, kRowY, true);
  gfx::pushRows(*panel_, 0, kY, kW, kRowY, kRowY + kCtlH, true);
}

void VolumeSheet::setVolume(int volume, bool bluetooth, uint32_t nowMs) {
  if (!up_ || touching_ || static_cast<int32_t>(nowMs - ownUntilMs_) < 0) return;
  volume = std::max(0, std::min(100, volume));
  if (volume == volume_ && bluetooth == bluetooth_) return;
  volume_ = volume;
  bluetooth_ = bluetooth;
  draw();
}

VolumeSheet::Result VolumeSheet::onEvent(const InputEvent& e, uint32_t nowMs) {
  using T = InputEvent::Type;
  Result r;
  if (!up_) return r;
  untilMs_ = nowMs + kCloseMs;
  auto set = [&](int v) {
    v = std::max(0, std::min(100, v));
    if (v == volume_) return;
    volume_ = v;
    r.target = v;
    ownUntilMs_ = nowMs + 1000;  // the state catches up (Bluetooth applies it on its own task)
  };
  if (e.type == T::Down) {
    // A touch right after it opened is the finger that opened it coming
    // back (a double tap on the chip, or a retap): it lands on the slider.
    ignoring_ = static_cast<int32_t>(nowMs - openedMs_) < static_cast<int32_t>(kSettleMs);
  }
  if (ignoring_) {
    if (e.type == T::Tap || e.type == T::Release || e.type == T::DragEnd || e.type == T::Cancel) ignoring_ = false;
    return r;
  }
  switch (e.type) {
    case T::Down:
      // Only pressed: nothing changes until a tap or a drag (a finger
      // resting on the slider must not move the volume).
      touching_ = e.y >= kY;
      pressed_ = partAt(e);
      drawPart(false);
      break;
    case T::DragStart:
    case T::DragMove:
      if (pressed_ == Slider) {
        const int before = volume_;
        set(valueAt(e.x));
        if (volume_ != before) drawPart(true);
      } else if (pressed_ != None) {
        pressed_ = None;  // a drag off a button doesn't press it
        drawPart(false);
      }
      break;
    case T::Tap: {
      const int before = volume_;
      if (e.y < kY) {
        r.close = true;
      } else if (pressed_ == Minus) {
        set(volume_ - kStep);
        r.tapped = true;
      } else if (pressed_ == Plus) {
        set(volume_ + kStep);
        r.tapped = true;
      } else if (pressed_ == Slider) {
        set(valueAt(e.x));  // the knob to the tap
        r.tapped = true;
      }
      pressed_ = None;
      touching_ = false;
      if (!r.close) drawPart(volume_ != before);
      break;
    }
    case T::Release:
    case T::DragEnd:
    case T::Cancel:
      pressed_ = None;
      touching_ = false;
      drawPart(false);
      break;
    default:
      break;
  }
  return r;
}

// ---- JumpGrid ----

void JumpGrid::open(const char* title, const char (*labels)[4], const bool* enabled, int current, uint16_t accent) {
  copy(title_, sizeof(title_), title);
  for (int i = 0; i < jump::kGridCells; ++i) {
    copy(labels_[i], sizeof(labels_[i]), labels[i]);
    enabled_[i] = enabled[i];
  }
  current_ = current;
  accent_ = accent;
  pressed_ = -1;
  up_ = true;
  draw();
}

void JumpGrid::drawHeader() {
  M5Canvas& s = gfx::strip();
  Fonts& f = Fonts::instance();
  s.fillRect(0, 0, kW, kHeaderH, col::HEAD);
  const int w = f.draw(s, Font::Bold, tr(S::jump_title), 12, 17, uitext::kJumpTitleW, col::TXT, col::HEAD);
  f.draw(s, Font::Small, title_, 12 + w + 8, 18, uitext::jumpSubRoom(w), col::DIM, col::HEAD);
  const uint16_t pill = pressed_ == -2 ? col::BTN_HI : col::BTN;
  s.fillRoundRect(262, 5, 50, 26, 13, pill);
  icons::drawCentred(s, icons::kCross, 287, 18, col::TXT);
  s.fillRect(0, kHeaderH - 2, kW, 2, accent_);
  gfx::push(s, 0, kHeaderY, kW, kHeaderH, true);
}

void JumpGrid::renderGrid() {
  panel_->fillSprite(col::BG);
  panelOwner_ = this;
  for (int i = 0; i < jump::kGridCells; ++i) renderCell(i);
}

void JumpGrid::renderCell(int i) {
  const int x = kGridX + (i % 7) * kCellW + 2;
  const int y = kGridY - kListY + (i / 7) * kCellH + 2;
  // The last cell's own: back to the letters ('<'), the search (its mark).
  const icons::Icon* icon = nullptr;
  if (i == kBack && labels_[i][0] == '<') icon = &icons::kChevronLeft;
  if (i == kBack && labels_[i][0] == kSearchMark) icon = &icons::kSearch;
  paintKey(*panel_, x, y, labels_[i], icon, enabled_[i], pressed_ == i, i == current_, accent_);
}

void JumpGrid::draw() {
  if (!up_ || !panel_) return;
  drawHeader();
  renderGrid();
  gfx::push(*panel_, 0, kListY, kW, kListH, true);
}

void JumpGrid::drawCell(int i) {
  if (!up_ || !panel_ || i < 0 || i >= jump::kGridCells) return;
  if (panelOwner_ != this) renderGrid();
  renderCell(i);
  const int x = kGridX + (i % 7) * kCellW + 2;
  const int y = kGridY - kListY + (i / 7) * kCellH + 2;
  gfx::pushRect(*panel_, x, y, kCellW - 4, kCellH - 4, x, kListY + y, true);
}

int JumpGrid::cellAt(const InputEvent& e) const {
  int x = e.x;
  // The last column's hit area reaches the screen's edge.
  if (e.atRightEdge() || x >= kGridX + 7 * kCellW) x = kGridX + 7 * kCellW - 1;
  return jump::cellAt(x, e.y, kGridX, kGridY, kCellW, kCellH);
}

int JumpGrid::onEvent(const InputEvent& e) {
  using T = InputEvent::Type;
  if (!up_) return -1;
  const bool onCross = e.y >= kHeaderY && e.y < kHeaderY + kHeaderH && e.inRightEdgeZone(250);
  // Presses draw the cell (or the header's pill) alone: the whole grid
  // rendered and pushed was 58 ms, twice a tap (MEASURED).
  if (e.type == T::Down) {
    const int c = onCross ? -2 : cellAt(e);
    pressed_ = c == -2 || (c >= 0 && enabled_[c]) ? c : -1;
    if (pressed_ == -2) drawHeader();
    if (pressed_ >= 0) drawCell(pressed_);
    return -1;
  }
  if (e.type == T::DragStart || e.type == T::Cancel || e.type == T::Release) {
    const int was = pressed_;
    pressed_ = -1;
    if (was == -2) drawHeader();
    if (was >= 0) drawCell(was);
    return -1;
  }
  if (e.type != T::Tap) return -1;
  const int c = pressed_;
  pressed_ = -1;
  return c;
}

// ---- Dialog ----

namespace {
// The hold button's fill is drawn again at most this often while it grows
// (its button alone: 131 x 36 px).
constexpr uint32_t kFillFrameMs = 40;
}  // namespace

void Dialog::open(const char* title, const char* body, const char* const* buttons, int n, uint16_t accent,
                  bool danger, int primary, const char* holdHint) {
  copy(title_, sizeof(title_), title);
  copy(body_, sizeof(body_), body);
  // (1 or 2 buttons, the primary the last unless `primary` says: DialogTouch.)
  touch_.open(n, primary, holdHint != nullptr);
  for (int i = 0; i < touch_.n(); ++i) copy(buttons_[i], sizeof(buttons_[i]), buttons[i]);
  accent_ = accent;
  danger_ = danger;
  status_[0] = 0;
  icon_ = nullptr;
  slashed_ = false;
  news_ = HoldButton::News::None;
  fillDrawn_ = 0;
  copy(hint_, sizeof(hint_), holdHint ? holdHint : "");
  up_ = true;
  draw();
}

void Dialog::setIcon(const icons::Icon* icon, uint16_t colour, bool slashed) {
  icon_ = icon;
  iconColour_ = colour;
  slashed_ = slashed;
  draw();
}

void Dialog::setStatus(const char* text, uint16_t colour) {
  if (!text) text = "";
  if (strcmp(text, status_) == 0 && colour == statusColour_) return;
  copy(status_, sizeof(status_), text);
  statusColour_ = colour;
  draw();
}

int Dialog::titleRoom(bool icon) {
  // As render() lays it out: the icon (the headphones, 22 px) and a gap, the
  // title then to 12 px from the edge (uitext::kDialogIconTitleW); with no
  // icon, 16 px in at each end (kDialogTitleW).
  const int tx = icon ? 14 + icons::kHeadphones.w + 8 : 16;
  return kW - (icon ? 12 : 16) - tx;
}

void Dialog::render() {
  M5Canvas& s = *panel_;
  Fonts& f = Fonts::instance();
  s.fillRect(0, 0, kW, kH, col::CARD);
  s.drawRoundRect(0, 0, kW, kH, 12, accent_);
  s.drawRoundRect(1, 1, kW - 2, kH - 2, 11, accent_);
  int tx = 16;
  if (icon_) {
    icons::draw(s, *icon_, 14, 22 - icon_->h / 2, iconColour_);
    if (slashed_) s.drawLine(14, 22 + icon_->h / 2, 14 + icon_->w, 22 - icon_->h / 2, col::RED);
    tx = 14 + icon_->w + 8;
  }
  f.draw(s, Font::Bold, title_, tx, 22, kW - (icon_ ? 12 : 16) - tx, col::TXT, col::CARD);
  // (A line longer than its buffer loses its end: en.json's line_bytes for
  // the bodies, which test_ui_strings holds every language's lines to.)
  // The hold mode keeps the body's three lines: its hint has a row of its
  // own under them (dialog::kHintY), and it has no status line.
  const bool hold = touch_.holdMode();
  char lines[3][96];
  const int maxLines = status_[0] && !hold ? 2 : 3;
  const int nl =
      textfit::wrap(f.fit(Font::Small), body_, strlen(body_), kW - 32, maxLines, &lines[0][0], sizeof(lines[0]));
  for (int i = 0; i < nl; ++i) {
    f.draw(s, Font::Small, lines[i], 16, dialog::kBodyY + i * dialog::kLineH, kW - 32, col::SOFT, col::CARD);
  }
  if (status_[0] && !hold) {
    f.draw(s, Font::Small, status_, 16, dialog::kBodyY + nl * dialog::kLineH + dialog::kStatusGap, kW - 32,
           statusColour_, col::CARD);
  }
  if (hold) renderHint();
  panelOwner_ = this;
  for (int i = 0; i < touch_.n(); ++i) renderButton(i);
}

void Dialog::renderHint() {
  // How the hold button is answered: from the start, in the body's colour;
  // amber once a press on it fell short (a tap, a lift, a slide off:
  // DialogTouch::hintAlert()).
  M5Canvas& s = *panel_;
  s.fillRect(16, dialog::kHintY - dialog::kLineH / 2, kW - 32, dialog::kLineH, col::CARD);
  Fonts::instance().draw(s, Font::Small, hint_, 16, dialog::kHintY, kW - 32,
                         touch_.hintAlert() ? col::AMBER : col::SOFT, col::CARD);
}

void Dialog::renderButton(int i) {
  M5Canvas& s = *panel_;
  Fonts& f = Fonts::instance();
  const int n = touch_.n();
  const int bw = dialog::buttonW(n), bh = dialog::kButtonH;
  const int x = dialog::buttonX(i, n), y = dialog::kButtonTop;
  const bool primary = i == touch_.primary();
  s.fillRect(x, y, bw, bh, col::CARD);  // (its corners, drawn again alone)
  if (primary && touch_.holdMode()) {
    // The hold button: empty, outlined in red, red from the left as far as
    // the hold has come; its label (Bold, or Small past its room) over
    // both, the glyphs alone (bg == fg).
    s.fillRoundRect(x, y, bw, bh, 8, col::BTN);
    if (fillDrawn_ > 0) {
      s.setClipRect(x, y, std::min(fillDrawn_, bw), bh);
      s.fillRoundRect(x, y, bw, bh, 8, col::RED);
      s.clearClipRect();
    }
    static_assert(dialog::kHoldOutline == 2, "the outline: two rounded rectangles");
    s.drawRoundRect(x, y, bw, bh, 8, col::RED);
    s.drawRoundRect(x + 1, y + 1, bw - 2, bh - 2, 7, col::RED);
    // Kept dialog::kHoldPad px clear of the outline (uitext::kDialogHoldTextW).
    const int room = dialog::holdTextW(n);
    const Font font = f.fitting(Font::Bold, buttons_[i], room);
    f.draw(s, font, buttons_[i], x + bw / 2, y + bh / 2, room, col::TXT, col::TXT, Fonts::Align::Centre);
    return;
  }
  const int pressed = touch_.pressed();
  const uint16_t b = i == pressed ? col::BTN_HI : primary ? (danger_ ? col::RED : accent_) : col::BTN;
  s.fillRoundRect(x, y, bw, bh, 8, b);
  // A label too wide for its button ("Play on speaker": 127 px of 123)
  // in Small, not cut.
  const Font font = f.fitting(primary ? Font::Bold : Font::Body, buttons_[i], bw - 8);
  f.draw(s, font, buttons_[i], x + bw / 2, y + bh / 2, bw - 8, primary && i != pressed ? col::DARK : col::TXT, b,
         Fonts::Align::Centre);
}

void Dialog::draw() {
  if (!up_ || !panel_) return;
  render();
  gfx::push(*panel_, kX, kY, kW, kH, true);
}

void Dialog::drawButton(int i) {
  const int n = touch_.n();
  if (!up_ || !panel_ || i < 0 || i >= n) return;
  if (panelOwner_ != this) render();
  renderButton(i);
  const int x = dialog::buttonX(i, n), y = dialog::kButtonTop;
  gfx::pushRect(*panel_, x, y, dialog::buttonW(n), dialog::kButtonH, kX + x, kY + y, true);
}

void Dialog::drawHint() {
  if (!up_ || !panel_) return;
  if (panelOwner_ != this) render();
  renderHint();
  const int y = dialog::kHintY - dialog::kLineH / 2;
  gfx::pushRect(*panel_, 16, y, kW - 32, dialog::kLineH, kX + 16, kY + y, true);
}

void Dialog::drawHoldButton(int fillPx) {
  fillDrawn_ = fillPx;
  drawButton(touch_.primary());
}

// (Which touch answers what, the hold's included: DialogTouch, host-tested;
// this draws what it changed.)
int Dialog::onEvent(const InputEvent& e) {
  news_ = HoldButton::News::None;
  if (!up_) return -1;
  // Presses draw the button alone, the hold's fill and its emptying too, and
  // a hold cut short the hint's row (the whole dialog was 44 ms, twice a tap:
  // MEASURED).
  const DialogTouch::Result r = touch_.onEvent(e);
  news_ = r.news;
  if (r.news == HoldButton::News::Began) {
    fillDrawn_ = 0;  // (tick() draws it as it grows, from the first pass)
    fillDrawnMs_ = e.ms - kFillFrameMs;
  } else if (r.news == HoldButton::News::Short || r.news == HoldButton::News::Slid ||
             r.news == HoldButton::News::Stalled || r.news == HoldButton::News::Dropped) {
    fillDrawn_ = 0;  // empty again
  }
  if (r.drawHint) drawHint();
  if (r.drawButton >= 0) drawButton(r.drawButton);
  return r.answer;
}

HoldButton::News Dialog::tick(uint32_t nowMs, const HoldButton::Finger& finger) {
  using News = HoldButton::News;
  if (!up_ || !touch_.holdMode()) return News::None;
  const bool amber = touch_.hintAlert();
  const News n = touch_.tick(nowMs, finger);
  if (n == News::Confirmed) return n;
  if (n == News::Stalled || n == News::Slid || n == News::Scripted) {
    // The hold ended in this pass with nothing done: empty again, and the
    // hint amber (its row only when it wasn't).
    drawHoldButton(0);
    if (!amber) drawHint();
    return n;
  }
  if (!touch_.holding()) return News::None;
  // (The fill is the time the finger was seen on it, the time tick()
  // answers by: HoldButton::heldMs().)
  const int px = touch_.hold().fill(dialog::buttonW(touch_.n()));
  if (px != fillDrawn_ && static_cast<int32_t>(nowMs - fillDrawnMs_) >= static_cast<int32_t>(kFillFrameMs)) {
    fillDrawnMs_ = nowMs;
    drawHoldButton(px);
  }
  return HoldButton::News::None;
}

HoldButton::News Dialog::dropHold() {
  const HoldButton::News n = touch_.dropHold();
  if (n == HoldButton::News::Dropped) drawHoldButton(0);
  return n;
}

// ---- Coach (the first-boot tips) ----
//
// Screen y: 36-71 its header ("Tip 1 of 2", the Next / Got it pill), 72-239
// the card (the panel sprite).

void Coach::open(int card, uint16_t accent) {
  card_ = std::max(0, std::min(kCards - 1, card));
  accent_ = accent;
  pressed_ = false;
  up_ = true;
  draw();
}

void Coach::drawHeader() {
  using namespace uitext;
  M5Canvas& s = gfx::strip();
  Fonts& f = Fonts::instance();
  s.fillRect(0, 0, kW, kHeaderH, col::HEAD);
  char t[48];
  trf(t, sizeof(t), S::coach_header_tip, card_ + 1, kCards);
  const int w = f.draw(s, Font::Bold, t, kCoachTipX, 17, kCoachTipW, col::TXT, col::HEAD);
  const char* label = tr(card_ + 1 < kCards ? S::coach_next : S::coach_got_it);
  const int lw = f.width(Font::Bold, label);
  // The hint only whole, in what the tip and this card's pill leave it
  // (coachHintRoom(), as measured): never under the pill, never cut. Left
  // out, the pill still says what it said.
  const char* hint = tr(S::coach_header_hint);
  if (f.width(Font::Small, hint) <= coachHintRoom(std::min(f.width(Font::Bold, t), kCoachTipW), lw)) {
    f.draw(s, Font::Small, hint, kCoachTipX + w + 8, 18, kCoachHintW, col::DIM, col::HEAD);
  }
  const int pw = lw + kCoachPillPad;
  const uint16_t pill = pressed_ ? col::SOFT : accent_;
  s.fillRoundRect(kW - 6 - pw, 5, pw, 26, 13, pill);
  f.draw(s, Font::Bold, label, kW - 6 - pw / 2, 17, pw - 6, col::DARK, pill, Fonts::Align::Centre);
  s.fillRect(0, kHeaderH - 2, kW, 2, accent_);
  gfx::push(s, 0, kHeaderY, kW, kHeaderH, true);
}

void Coach::render() {
  using namespace uitext;
  M5Canvas& s = *panel_;
  Fonts& f = Fonts::instance();
  s.fillSprite(col::BG);
  panelOwner_ = this;
  if (card_ == 0) {
    // The three red dots under the glass, and what each does (spec §4).
    // Every text fits its room (test_ui_library measures them).
    f.draw(s, Font::Bold, tr(S::coach_title), kW / 2, 14, kCoachTextW, col::TXT, col::BG, Fonts::Align::Centre);
    f.draw(s, Font::Small, tr(S::coach_line), kW / 2, 34, kCoachTextW, col::DIM, col::BG, Fonts::Align::Centre);
    // A and C step the volume (a click a step, a hold keeps going), B plays
    // and pauses (a hold: the output): ButtonPolicy.
    static const S kClick[3] = {S::coach_click_down, S::coach_click_play, S::coach_click_up};
    static const S kHold[3] = {S::coach_hold_more, S::coach_hold_play, S::coach_hold_more};
    for (int b = 0; b < 3; ++b) {
      const int cx = 54 + b * 106;  // boxes of 102 with 4 px between them
      s.fillRoundRect(cx - kCoachBoxW / 2, 48, kCoachBoxW, 90, 10, col::CARD);
      const int tw = kCoachBoxTextW;
      f.draw(s, Font::Bold, tr(kClick[b]), cx, 64, tw, col::TXT, col::CARD, Fonts::Align::Centre);
      f.draw(s, Font::Small, tr(S::coach_hold_label), cx, 86, tw, col::DIM, col::CARD, Fonts::Align::Centre);
      // What the hold does, on one line or two ("speaker or" over "headphones").
      for (int k = 0; k < 2; ++k) {
        char line[64];
        if (!uistr::line(tr(kHold[b]), k, line, sizeof(line))) continue;
        f.draw(s, Font::Small, line, cx, 103 + 16 * k, tw, col::SOFT, col::CARD, Fonts::Align::Centre);
      }
      // An arrow down to its dot.
      s.fillRect(cx - 2, 142, 4, 12, col::RED);
      s.fillTriangle(cx - 8, 152, cx + 8, 152, cx, 164, col::RED);
    }
  } else {
    // Tap the tab you're on again: back to its start.
    const int cx = kW / 2;
    s.fillTriangle(cx - 12, 16, cx + 12, 16, cx, 2, accent_);
    s.fillRect(cx - 3, 14, 6, 16, accent_);
    char line[96];
    for (int k = 0; k < 2; ++k) {
      uistr::line(tr(S::coach_tab), k, line, sizeof(line));
      f.draw(s, Font::Title, line, cx, 52 + 26 * k, kCoachTextW, col::TXT, col::BG, Fonts::Align::Centre);
      uistr::line(tr(S::coach_tab_more), k, line, sizeof(line));
      f.draw(s, Font::Small, line, cx, 108 + 17 * k, kCoachTextW, col::DIM, col::BG, Fonts::Align::Centre);
    }
    f.draw(s, Font::Small, tr(S::coach_tips_where), cx, 152, kCoachTextW, col::FAINT, col::BG, Fonts::Align::Centre);
  }
}

void Coach::draw() {
  if (!up_ || !panel_) return;
  drawHeader();
  render();
  gfx::push(*panel_, 0, kListY, kW, kListH, true);
}

Coach::Result Coach::onEvent(const InputEvent& e) {
  using T = InputEvent::Type;
  if (!up_) return Result::None;
  const bool onPill = e.y >= kHeaderY && e.y < kHeaderY + kHeaderH && e.inRightEdgeZone(200);
  if (e.type == T::Down) {
    if (onPill) {
      pressed_ = true;
      drawHeader();
    }
    return Result::None;
  }
  if (e.type == T::DragStart || e.type == T::Release || e.type == T::Cancel) {
    if (pressed_) {
      pressed_ = false;
      drawHeader();
    }
    return Result::None;
  }
  if (e.type != T::Tap) return Result::None;
  pressed_ = false;
  // Anywhere on the card goes on: the pill is only the obvious place.
  if (card_ + 1 < kCards) {
    ++card_;
    draw();
    return Result::Next;
  }
  up_ = false;
  return Result::Done;
}

}  // namespace ui
