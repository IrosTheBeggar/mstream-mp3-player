// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#include "ui/EditBar.h"

#include "UiStrings.h"
#include "UiText.h"
#include "ui/Fonts.h"
#include "ui/Gfx.h"
#include "ui/Icons.h"
#include "ui/Pages.h"
#include "ui/Theme.h"

namespace ui {
namespace editbar {

using uistr::S;

namespace {

constexpr int kEditBarH = kH - QueuePage::kBarY;  // 42

// ▲, ▼ or …: its icon centred in a plain button.
void drawIconButton(M5Canvas& c, int x, const icons::Icon& icon, uint16_t ink, bool pressed) {
  c.fillRoundRect(x, 5, uitext::kPlIconW, 32, 8, pressed ? col::BTN_HI : col::BTN);
  icons::drawCentred(c, icon, x + uitext::kPlIconW / 2, 21, ink);
}

}  // namespace

void drawRemove(M5Canvas& c, uint32_t ticked, bool pressed) {
  constexpr int kX = uitext::kRemoveX, kBtnW = uitext::kRemoveW;
  Fonts& f = Fonts::instance();
  // Red, or an outline while nothing is ticked.
  const bool on = ticked > 0;
  const uint16_t fill = !on ? col::SURF : pressed ? col::SOFT : col::RED;
  if (on) {
    c.fillRoundRect(kX, 5, kBtnW, 32, 8, fill);
  } else {
    c.drawRoundRect(kX, 5, kBtnW, 32, 8, col::FAINT);
  }
  const uint16_t ink = on ? col::DARK : col::FAINT;
  char t[48];
  if (on) {
    trf(t, sizeof(t), S::queue_remove_n, ticked);
  } else {
    trf(t, sizeof(t), S::queue_remove);
  }
  // The count must show (it's what the finger is about to remove): the
  // icon makes way for a big one ("Remove 120"), and Bold for a bigger one
  // (German's "5000 entfernen").
  switch (uitext::removeLabel(f.width(Font::Bold, t))) {
    case uitext::RemoveLabel::BesideIcon:
      icons::drawCentred(c, icons::kTrash, kX + 18, 21, ink);
      f.draw(c, Font::Bold, t, kX + uitext::kRemoveTextX, 21, uitext::kRemoveIconTextW, ink, fill);
      break;
    case uitext::RemoveLabel::Bold:
      f.draw(c, Font::Bold, t, kX + kBtnW / 2, 21, uitext::kRemoveAloneW, ink, fill, Fonts::Align::Centre);
      break;
    case uitext::RemoveLabel::Small:
      f.draw(c, Font::Small, t, kX + kBtnW / 2, 21, uitext::kRemoveAloneW, ink, fill, Fonts::Align::Centre);
      break;
  }
}

void drawPlaylistBar(uint32_t ticked, bool canUp, bool canDown, int pressed) {
  M5Canvas& c = gfx::strip();
  c.fillRect(0, 0, kW, kEditBarH, col::SURF);
  c.drawFastHLine(0, 0, kW, col::DIV);
  drawRemove(c, ticked, pressed == 0);
  drawIconButton(c, uitext::kPlUpX, icons::kChevronUp, canUp ? col::TXT : col::FAINT, pressed == 1);
  drawIconButton(c, uitext::kPlDownX, icons::kChevronDown, canDown ? col::TXT : col::FAINT, pressed == 2);
  drawIconButton(c, uitext::kPlMoreX, icons::kMore, col::TXT, pressed == 3);
  gfx::push(c, 0, QueuePage::kBarY, kW, kEditBarH);
}

}  // namespace editbar
}  // namespace ui
