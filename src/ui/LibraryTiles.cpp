// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#include "ui/LibraryTiles.h"

#include "ui/Fonts.h"
#include "ui/Gfx.h"
#include "ui/Overlays.h"
#include "ui/Theme.h"

namespace ui {

namespace vt = viewtiles;

namespace {
bool shown(const LibraryTiles::Face& f) { return f.label && f.label[0]; }
}  // namespace

void LibraryTiles::open(int current, const Face* faces) {
  current_ = static_cast<int8_t>(current);
  pressed_ = -1;
  up_ = true;
  draw(faces);
}

void LibraryTiles::render(const Face* faces) {
  M5Canvas& p = *overlayPanel();
  p.fillSprite(col::BG);
  setPanelOwner(this);
  for (int s = 0; s < vt::kSlots; ++s) renderTile(s, faces[s]);
}

// A tile at rest: a BTN plate, its icon in its own ink, the label TXT, the
// count DIM; the view shown: a BTN_HI plate ringed in the accent, its icon
// and label in the accent; pressed: the accent, DARK on it; dead (Stats
// with no hub to open): a CARD plate, all FAINT.
void LibraryTiles::renderTile(int slot, const Face& f) {
  M5Canvas& p = *overlayPanel();
  const int x = vt::tileX(slot), y = vt::tileY(slot) - vt::kTop;
  p.fillRect(x, y, vt::kW, vt::kH, col::BG);
  if (!shown(f)) return;
  const bool down = f.live && pressed_ == slot;
  const bool cur = f.live && current_ == slot;
  uint16_t bg = col::CARD, ink = col::FAINT, text = col::FAINT, sub = col::FAINT;
  if (f.live) {
    bg = down ? accent::Library : cur ? col::BTN_HI : col::BTN;
    ink = down ? col::DARK : cur ? accent::Library : f.ink;
    text = down ? col::DARK : cur ? accent::Library : col::TXT;
    sub = down ? col::DARK : col::DIM;
  }
  p.fillRoundRect(x, y, vt::kW, vt::kH, vt::kR, bg);
  if (cur && !down) {
    for (int k = 0; k < vt::kRing; ++k) {
      p.drawRoundRect(x + k, y + k, vt::kW - 2 * k, vt::kH - 2 * k, vt::kR - k, accent::Library);
    }
  }
  if (f.icon) icons::drawCentred(p, *f.icon, x + vt::kIconX, y + vt::kIconY, ink);
  Fonts& fo = Fonts::instance();
  const bool count = f.count[0] != 0;
  fo.draw(p, fo.fitting(Font::Bold, f.label, vt::kLabelRoom), f.label, x + vt::kLabelX,
          y + (count ? vt::kLabelY : vt::kLabelOnlyY), vt::kLabelRoom, text, bg);
  if (count) fo.draw(p, Font::Small, f.count, x + vt::kLabelX, y + vt::kCountY, vt::kLabelRoom, sub, bg);
}

void LibraryTiles::draw(const Face* faces) {
  M5Canvas* p = overlayPanel();
  if (!up_ || !p) return;
  render(faces);
  gfx::push(*p, 0, kListY, kW, kListH, true);
}

void LibraryTiles::drawTile(int slot, const Face* faces) {
  M5Canvas* p = overlayPanel();
  if (!up_ || !p || slot < 0 || slot >= vt::kSlots) return;
  if (panelOwner() != this) render(faces);
  renderTile(slot, faces[slot]);
  const int x = vt::tileX(slot), y = vt::tileY(slot) - vt::kTop;
  gfx::pushRect(*p, x, y, vt::kW, vt::kH, x, vt::kTop + y, true);
}

int LibraryTiles::onEvent(const InputEvent& e, const Face* faces, bool skewed) {
  using T = InputEvent::Type;
  if (!up_) return -1;
  if (e.type == T::Down) {
    const int s = vt::slotAt(e.x, e.y, e.atRightEdge(), skewed);
    pressed_ = static_cast<int8_t>(s < 0 ? -2 : shown(faces[s]) ? s : -1);
    if (pressed_ >= 0 && faces[pressed_].live) drawTile(pressed_, faces);
    return -1;
  }
  if (e.type == T::DragStart || e.type == T::Cancel || e.type == T::Release) {
    const int was = pressed_;
    pressed_ = -1;
    if (was >= 0 && faces[was].live) drawTile(was, faces);
    return -1;
  }
  if (e.type != T::Tap) return -1;
  const int s = pressed_;
  pressed_ = -1;
  return s;
}

}  // namespace ui
