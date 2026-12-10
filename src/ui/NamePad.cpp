// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#include "ui/NamePad.h"

#include <algorithm>
#include <cstdio>

#include "PlaylistName.h"
#include "SearchLayout.h"
#include "SheetLayout.h"
#include "UiStrings.h"
#include "UiText.h"
#include "ui/Fonts.h"
#include "ui/Gfx.h"
#include "ui/Icons.h"
#include "ui/Input.h"
#include "ui/Overlays.h"
#include "ui/Theme.h"

namespace ui {

using uistr::S;
namespace sl = searchlayout;

namespace {

constexpr int kPanelH = sheet::kPanelH;  // 204: the overlays' panel, all of it
static_assert(NamePad::kY + kPanelH == kH, "the pad is the content area, to the screen's bottom");
static_assert(kHeaderH == sl::kGridTop - NamePad::kY, "its header is the keys page's");
static_assert(sl::keyY(sl::kKeys - 1) + sl::kKeyH <= kH, "the last key row in the panel");

// Save: its word, the font it is drawn in (Bold within
// uitext::kNameSaveTextW, else Small), the pill's width and x, and the
// field's width beside it (searchlayout::name). The word's width counts at
// most the room: a Small one wider still is cut in its pill, and the field
// keeps the room the static_asserts there give it.
struct SaveBox {
  const char* label;
  Font font;
  int w, x, fw;
};

SaveBox saveBox() {
  Fonts& f = Fonts::instance();
  SaveBox b;
  b.label = tr(S::playlist_name_save);
  b.font = f.fitting(Font::Bold, b.label, uitext::kNameSaveTextW);
  b.w = sl::name::saveW(std::min(f.width(b.font, b.label), uitext::kNameSaveTextW));
  b.x = sl::name::saveX(b.w);
  b.fw = sl::fieldW(b.w);
  return b;
}

}  // namespace

void NamePad::open(For what, uint16_t defaultN, uint16_t accent, bool ownsList) {
  for_ = what;
  defaultN_ = defaultN;
  accent_ = accent;
  ownsList_ = ownsList;
  down_ = kDownNone;
  text_[0] = '\0';
  id_ = 0;
}

void NamePad::prefill(const char* name, uint32_t playlistId) {
  playlistname::trimmed(name, text_, sizeof(text_));
  id_ = playlistId;
}

bool NamePad::saves() const {
  const char* c = text_;
  while (*c == ' ') ++c;
  return *c != '\0';
}

// ---- drawing ----

void NamePad::render() {
  M5Canvas* panel = overlayPanel();
  if (!panel) return;
  setPanelOwner(this);
  renderHeader(down_ == kDownSave);
  panel->fillRect(0, kHeaderH, kW, kPanelH - kHeaderH, col::BG);
  for (int k = 0; k < sl::kKeys; ++k) renderKey(k);
}

// ‹, the field (the text, its end after "…" when it is too long, the caret,
// the default name dim while nothing is typed), Save, the rule: the keys
// page's header, in the panel's rows 0-35 (searchlayout's strip numbers).
void NamePad::renderHeader(bool pressedSave) {
  M5Canvas& s = *overlayPanel();
  Fonts& f = Fonts::instance();
  const SaveBox b = saveBox();
  s.fillRect(0, 0, kW, kHeaderH, col::HEAD);
  icons::drawCentred(s, icons::kChevronLeft, sl::kBackX, sl::kBackY, accent_);
  s.fillRoundRect(sl::kFieldX, sl::kFieldY, b.fw, sl::kFieldH, sl::kFieldR, col::CARD);
  const int room = sl::name::textRoom(b.fw);
  int tw = 0;
  if (text_[0]) {
    // (Its tail by whole characters: a rename's prefill may be UTF-8.)
    char tail[sizeof(text_) + 4];
    const char* shown = text_;
    if (const size_t from = playlistname::tailFrom(f.fit(Font::Bold), text_, room)) {
      snprintf(tail, sizeof(tail), "\xE2\x80\xA6%s", text_ + from);
      shown = tail;
    }
    tw = f.draw(s, Font::Bold, shown, sl::name::kTextX, sl::kFieldTextY, room, col::TXT, col::CARD);
  }
  s.fillRect(sl::name::caretX(tw), sl::kCaretY, sl::kCaretW, sl::kCaretH, accent_);
  // (A rename has no default: its empty field's Save is refused.)
  if (!text_[0] && for_ != For::Rename) {
    char hint[32];
    trf(hint, sizeof(hint), S::playlist_name_default, defaultN_);
    f.draw(s, Font::Body, hint, sl::name::kHintX, sl::kFieldTextY, sl::name::hintRoom(b.fw), col::DIM, col::CARD);
  }
  // (The search's count pill's colours: the accent, DARK on it; pressed,
  // BTN_HI and TXT.)
  const uint16_t fill = pressedSave ? col::BTN_HI : accent_;
  s.fillRoundRect(b.x, sl::kPillY, b.w, sl::kPillH, sl::kPillR, fill);
  f.draw(s, b.font, b.label, b.x + b.w / 2, sl::kFieldTextY, b.w - 2 * sl::kPillTextPad,
         pressedSave ? col::TXT : col::DARK, fill, Fonts::Align::Centre);
  s.fillRect(0, sl::kRuleY, kW, 2, accent_);
}

// Every key live (the canvas's Name frame: a letter not in any name yet
// still types), pressed in the accent.
void NamePad::renderKey(int k) {
  const char label[2] = {k < 26 ? static_cast<char>('A' + k) : '\0', '\0'};
  const icons::Icon* icon = k == sl::kSpaceKey    ? &icons::kSpace
                            : k == sl::kDeleteKey ? &icons::kBackspace
                                                  : nullptr;
  paintKey(*overlayPanel(), sl::keyX(k), sl::keyY(k) - kY, label, icon, /*live=*/true, down_ == k,
           /*outlined=*/false, accent_);
}

void NamePad::draw() {
  M5Canvas* panel = overlayPanel();
  if (!panel) return;
  render();
  // (Not `over`: a toast over its header stays on top.)
  gfx::push(*panel, 0, kY, kW, kPanelH, false);
}

void NamePad::drawTop() {
  M5Canvas* panel = overlayPanel();
  if (!panel) return;
  if (panelOwner() != this) render();
  gfx::pushRows(*panel, 0, kY, kW, 0, kHeaderH, false);
}

void NamePad::pushHeader() {
  M5Canvas* panel = overlayPanel();
  if (!panel) return;
  if (panelOwner() != this) {
    render();
  } else {
    renderHeader(down_ == kDownSave);
  }
  gfx::pushRows(*panel, 0, kY, kW, 0, kHeaderH, false);
}

void NamePad::pushKey(int k) {
  M5Canvas* panel = overlayPanel();
  if (!panel || k < 0 || k >= sl::kKeys) return;
  if (panelOwner() != this) {
    render();
  } else {
    renderKey(k);
  }
  const int x = sl::keyX(k), y = sl::keyY(k);
  gfx::pushRect(*panel, x, y - kY, sl::kKeyW, sl::kKeyH, x, y, false);
}

void NamePad::unpress() {
  const int8_t was = down_;
  down_ = kDownNone;
  if (was == kDownSave) {
    pushHeader();
  } else if (was >= 0 && was < sl::kKeys) {
    pushKey(was);
  }
}

// ---- touch ----

NamePad::Did NamePad::key(int k) {
  if (k < 0 || k >= sl::kKeys) return Did::Nothing;
  if (!playlistname::type(text_, k)) return Did::Refused;
  pushHeader();
  return Did::Typed;
}

NamePad::Did NamePad::hold() {
  if (!playlistname::clear(text_)) return Did::Refused;
  pushHeader();
  return Did::Typed;
}

NamePad::Did NamePad::onEvent(const InputEvent& e, bool skewed, Input& input) {
  using T = InputEvent::Type;
  switch (e.type) {
    case T::Down: {
      unpress();
      if (e.y < sl::kGridTop) {
        // The header: ‹ (no press look, as every page's), Save, or the
        // field (no control).
        const int hit = sl::name::hit(e.x, e.atRightEdge(), saveBox().x);
        if (hit == sl::kHitBack) {
          down_ = kDownBack;
        } else if (hit == sl::kHitPill) {
          down_ = kDownSave;
          pushHeader();
        }
        return Did::Nothing;
      }
      // The keys as the search's letter grid hits them (the splits moved
      // right on a panel with no correction saved).
      const int k = sl::keyAt(e.x, e.y, e.atRightEdge(), skewed);
      if (k < 0) return Did::Nothing;
      if (k != sl::kDeleteKey) input.noHold();  // (a slow tap types; delete's hold empties the field)
      down_ = static_cast<int8_t>(k);
      pushKey(k);
      return Did::Nothing;
    }
    case T::Tap: {
      // (Where its Down landed: the key or the control pressed.)
      const int8_t d = down_;
      unpress();
      if (d == kDownBack) return Did::Cancel;
      // (A rename's empty field: nothing to save, the buzz.)
      if (d == kDownSave) return for_ == For::Rename && !saves() ? Did::Refused : Did::Save;
      return key(d);
    }
    case T::LongPress:
      // Delete's hold: the field emptied, its own double tick (the Ui adds
      // no tap tick to it). Held on Save or ‹, its press stays: the lift
      // there is a slow tap (Ui::onEvent()).
      if (down_ != sl::kDeleteKey) return Did::Nothing;
      unpress();
      if (!playlistname::clear(text_)) return Did::Refused;  // (nothing to empty: the double buzz)
      input.holdTick();
      pushHeader();
      return Did::Nothing;
    case T::DragStart:  // (no list here: a drag ends a press)
    case T::Release:
    case T::Cancel:
      unpress();
      return Did::Nothing;
    default:
      return Did::Nothing;
  }
}

}  // namespace ui
