// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#include "ui/ListView.h"

#include <M5Unified.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <new>

#include <esp_timer.h>

#include "PixelZoom.h"
#include "ScrubLetter.h"
#include "UiText.h"
#include "app/Psram.h"
#include "ui/Gfx.h"
#include "ui/HotMem.h"
#include "ui/Icons.h"
#include "ui/Overlays.h"
#include "ui/PanelScan.h"
#include "ui/Theme.h"

namespace ui {

namespace {
constexpr int kPitch = ListLayout::kPitch;
constexpr int kRailW = 36;   // the rail's column, x 284-319 (its touch zone starts at kEdgeHitX)
constexpr int kThumbH = 30;
constexpr size_t kRowBytes = static_cast<size_t>(kW) * kRowH * 2;
constexpr size_t kRailBytes = static_cast<size_t>(kRailW) * ListView::kHeight * 2;
constexpr size_t line32(size_t n) { return (n + 31) & ~static_cast<size_t>(31); }

// ---- frames on the panel's scan (lib/core ScanSync, ListFrames) ----
// A frame's sleep for its window ends this long before it: the hold takes
// the bus and waits out the rest there. (How near a window a frame is taken
// up, how long a list sleeps for one, what counts as late and what a hold
// takes besides its lines are listframes'.)
constexpr int32_t kSpinUs = 250;
// (The hold's priority and sleepUntil() are ui/PanelScan's: a picture put
// in place goes by them too.)

// ---- a scrub's letter over the list (lib/core ScrubLetter has its rules) ----
namespace sl = scrubletter;
// Where the overlays' panel holds its pictures: the card at the top left,
// the glyph's line beside it, the spinner under that.
constexpr int kLineX = sl::kCardPx + 8;
constexpr int kSpinY = sl::kGlyphLine + 8;
// The panel holds the letter's picture: its owner's tag (ui/Overlays).
constexpr char kLetterOwner = 0;
// ... and, in five of its own pixels under the spinner's box, what the card
// shows: the letter and its ink's box on the card. Read back at the next
// letter, so that only what the two inked is drawn and pushed (the list has
// no byte to keep them in: ListView's size is pinned).
constexpr int kStashX = kLineX;
constexpr int kStashY = kSpinY + sl::kSpinBox + 4;

// A colour as the sprites hold it (the bytes swapped).
constexpr uint16_t storedOf(uint16_t rgb565) { return static_cast<uint16_t>((rgb565 >> 8) | (rgb565 << 8)); }

// The card with `key` on it, at the panel's top left. The fonts' largest is
// the 22 px Title: its glyph is drawn at that size beside the card, white
// on black (its coverage), and laid in three times as large in the card's
// two colours, each pixel mixed from the four it lies between
// (pixelzoom::tinted(): a smooth edge, where a zoom that repeats pixels
// steps by three). Its ink's box alone (scrubletter::zoom()): the letter
// that was there is filled over first, the panel knows its box. `card`:
// the card too (else it is there, with another letter).
// Returns the part of the card that changed (card coordinates; x1 and y1
// one past): the whole card, or what the letter before and this one inked
// between them (a third of the card on the bus, for most pairs of letters).
pixelzoom::Box drawLetter(M5Canvas& p, char key, uint16_t accent, bool card) {
  auto* px = static_cast<uint16_t*>(p.getBuffer());
  if (!px) return sl::kCard;
  const int stride = p.width();
  uint16_t* const stash = px + static_cast<int32_t>(kStashY) * stride + kStashX;
  pixelzoom::Box changed = sl::kCard;
  if (card) {
    p.fillRect(0, 0, sl::kCardPx, sl::kCardPx, col::BG);
    p.fillRoundRect(0, 0, sl::kCardPx, sl::kCardPx, sl::kCardR, accent);
  } else {
    // (Nothing known of the letter there: its whole box.)
    changed = pixelzoom::Box{stash[1], stash[2], stash[3], stash[4]};
    if (!sl::onCard(changed)) changed = sl::kGlyphBox;
    p.fillRect(changed.x0, changed.y0, changed.x1 - changed.x0, changed.y1 - changed.y0, accent);
  }
  p.fillRect(kLineX, 0, sl::kGlyphLine, sl::kGlyphLine, TFT_BLACK);
  const char text[2] = {key, 0};
  Fonts::instance().draw(p, Font::Title, text, kLineX + sl::kGlyphLine / 2, sl::kGlyphLine / 2, sl::kGlyphLine,
                         TFT_WHITE, TFT_BLACK, Fonts::Align::Centre);
  const uint16_t* line = px + kLineX;
  stash[0] = static_cast<uint16_t>(key);
  stash[1] = stash[2] = stash[3] = stash[4] = 0;
  pixelzoom::Box ink;
  if (!pixelzoom::inked(line, sl::kGlyphLine, sl::kGlyphLine, stride, storedOf(TFT_BLACK), &ink)) return changed;
  const sl::Zoom z = sl::zoom(ink);
  if (z.sw <= 0 || z.sh <= 0) return changed;
  pixelzoom::tinted(line + static_cast<int32_t>(z.sy) * stride + z.sx, z.sw, z.sh, stride,
                    px + static_cast<int32_t>(z.on.y0) * stride + z.on.x0, z.on.x1 - z.on.x0, z.on.y1 - z.on.y0, stride,
                    storedOf(accent), storedOf(col::DARK));
  stash[1] = static_cast<uint16_t>(z.on.x0);
  stash[2] = static_cast<uint16_t>(z.on.y0);
  stash[3] = static_cast<uint16_t>(z.on.x1);
  stash[4] = static_cast<uint16_t>(z.on.y1);
  return card ? sl::kCard : sl::joined(changed, z.on);
}

// The spinner at its place in the panel: eight dots on a ring, the one at
// `step` lit.
void drawSpinner(M5Canvas& p, uint8_t step, uint16_t accent) {
  static const int8_t kDot[8][2] = {{0, -9}, {6, -6}, {9, 0}, {6, 6}, {0, 9}, {-6, 6}, {-9, 0}, {-6, -6}};
  p.fillRect(kLineX, kSpinY, sl::kSpinBox, sl::kSpinBox, col::BG);
  for (int k = 0; k < 8; ++k) {
    p.fillCircle(kLineX + sl::kSpinBox / 2 + kDot[k][0], kSpinY + sl::kSpinBox / 2 + kDot[k][1], 2,
                 k == (step & 7) ? accent : col::DIV);
  }
}
}  // namespace

// ui::Ui holds one (Ui.h): S3b's staging state sits in its padding, so the
// UI's object keeps main's carve (LISTENING-STATS.md 7.2, "Where S3b's UI
// bytes live"; call 2).
static_assert(sizeof(ListView) == 432, "ListView grew: ui::Ui's carve moves with it");
static_assert(ListView::kMaxStep == listframes::kMaxStep, "the list's step and lib/core's rules for it are one figure");

size_t ListView::hotBytes() {
  return line32(kSlots * sizeof(Slot)) + kSlots * line32(kRowBytes) + line32(sizeof(M5Canvas)) + line32(kRailBytes);
}

bool ListView::begin(ListScroller& scroller, Input& input) {
  vs_ = &scroller;
  input_ = &input;
  // The sprites and their pixels from the block reserved at boot (the fast
  // half of the PSRAM: ui/HotMem), else their own, wherever the heap has room.
  if (!slots_) {
    void* mem = hotmem::take(kSlots * sizeof(Slot));
    slotsHot_ = mem != nullptr;
    if (!mem) mem = psramAlloc(kSlots * sizeof(Slot));
    if (!mem) return false;
    slots_ = static_cast<Slot*>(mem);
    for (int i = 0; i < kSlots; ++i) new (&slots_[i]) Slot();
    for (int i = 0; i < kSlots; ++i) {
      M5Canvas& s = slots_[i].sprite;
      if (void* px = hotmem::take(kRowBytes)) {
        s.setBuffer(px, kW, kRowH, 16);
        continue;
      }
      s.setPsram(true);  // before createSprite(): otherwise internal RAM
      s.setColorDepth(16);
      if (!s.createSprite(kW, kRowH)) {
        dropSlots();
        return false;
      }
    }
  }
  if (!rail_) {
    void* mem = hotmem::take(sizeof(M5Canvas));
    railHot_ = mem != nullptr;
    rail_ = mem ? new (mem) M5Canvas() : psramNew<M5Canvas>();
    if (!rail_) return false;
    if (void* px = hotmem::take(kRailBytes)) {
      rail_->setBuffer(px, kRailW, kHeight, 16);
    } else {
      rail_->setPsram(true);
      rail_->setColorDepth(16);
      if (!rail_->createSprite(kRailW, kHeight)) {  // the tallest band
        if (railHot_) {
          rail_->~M5Canvas();
        } else {
          psramDelete(rail_);
        }
        rail_ = nullptr;
        return false;
      }
    }
  }
  if (scan_) scan_->setBand(kTop, height_);
  // A scrub's bands follow one another: each is drawn a row a loop pass
  // (bandStep()), so none holds the loop, and the next may start when the
  // last is done. (uir0's bands, drawn in one go, come as the finger moves.)
  ScrubPacer::Config pc = pacer_.config();
  pc.cadenceMs = 0;
  pacer_.setConfig(pc);
  return true;
}

void ListView::setScan(PanelScan* scan) {
  scan_ = scan;
  if (scan_) scan_->setBand(kTop, height_);
}

void ListView::setHeight(int h) {
  h = std::max(kPitch, std::min(kHeight, h));
  if (h == height_) return;
  height_ = h;
  if (scan_) scan_->setBand(kTop, height_);
  if (src_) {
    setEdge();
    scroll_.setExtent(static_cast<float>(layout_.contentPx()), height_);
    scroll_.jumpTo(static_cast<float>(ListLayout::clamp(offset(), layout_.maxOffset(height_))));
    jumped_ = true;
  }
  invalidate();
}

void ListView::dropSlots() {
  if (!slots_) return;
  for (int i = 0; i < kSlots; ++i) {
    slots_[i].sprite.deleteSprite();
    slots_[i].~Slot();
  }
  if (!slotsHot_) psramFree(slots_);  // (the reserved block's is never given back)
  slots_ = nullptr;
}

// ---- attaching, data changes ----

void ListView::setEdge() {
  // (Sorted by name, with rows on its rail: a source with that part.)
  Rail* const rail = src_ ? src_->rail() : nullptr;
  const uint32_t railRows = rail ? rail->railRows() : 0;
  edge_ = listlayout::edgeOf(layout_.contentPx(), height_, railRows > 0, railRows);
}

void ListView::attach(Source* src, NavModel::PageRef* ref, int32_t defaultOffset) {
  src_ = src;
  ref_ = ref;
  listtouch::attached(touch_);
  railKeyShown_ = -1;
  layout_ = ListLayout();
  layout_.set(src->rows(), src->topBar(), leadRow());  // (src_ is `src` by now)
  const int32_t exp = ref ? ref->expanded : -1;
  if (exp >= 0 && static_cast<uint32_t>(exp) < layout_.rows()) layout_.setExpanded(exp, 0, height_);
  setEdge();
  scroll_.setExtent(static_cast<float>(layout_.contentPx()), height_);
  const int32_t want = ref && ref->scrollPx >= 0 ? ref->scrollPx : defaultOffset;
  scroll_.jumpTo(static_cast<float>(ListLayout::clamp(want, layout_.maxOffset(height_))));
  jumped_ = true;
  invalidate();
}

void ListView::saveRef() {
  // Rows pending (a stats shelf before its ask lands: 7.2): the 0-row
  // scroll would be written over the place its rows land at. Here, so every
  // caller is covered (detach(), the frames at rest, a band's end).
  if (!ref_ || (src_ && src_->pending())) return;
  ref_->scrollPx = static_cast<int32_t>(std::lround(scroll_.rowTarget(scroll_.offset(), 0.0f)));
  ref_->expanded = layout_.expanded();
}

void ListView::detach() {
  if (!src_) return;
  saveRef();
  src_ = nullptr;
  ref_ = nullptr;
  touch_.on = listframes::Touch::None;
  letter_ &= sl::kOn;
}

void ListView::invalidate() {
  if (slots_) {
    for (int i = 0; i < kSlots; ++i) slots_[i].item = -1;
  }
  force_ = true;
  band_.active = false;  // (a band a row a pass: the frame draws it whole)
  railUp_ = false;  // the frame redraws the band; the rail with it if it's wanted
  railOffset_ = -1;
  dropStaging();  // (and a recount's stale items with it)
  letter_ &= sl::kOn;  // (a scrub's letter: the frame draws the rows over it)
}

void ListView::redraw() {
  force_ = true;
  band_.active = false;
  railUp_ = false;
  railOffset_ = -1;
  dropStaging();  // (a stale item's slot was dropped at the recount: rendered again)
  letter_ &= sl::kOn;  // (a scrub's letter: the frame draws the rows over it)
}

void ListView::dropStaging() {
  stageLead_ = false;
  stageEmpty_ = false;
  stageLeft_ = 0;
  stageBand_ = false;
}

bool ListView::inPlace() const {
  return vs_ && vs_->active() && vs_->map().valid() && drawnOffset_ >= 0 && !force_ && !gfx::dark();
}

// The source's parts, asked of a source that may have none (Source::
// headRows(), rail()): no such row, and the rail's '#'.
bool ListView::topBarIsRow() const {
  HeadRows* const h = src_->headRows();
  return h && h->topBarIsRow();
}

bool ListView::leadRow() const {
  HeadRows* const h = src_->headRows();
  return h && h->leadRow();
}

char ListView::railKey(uint32_t row) const {
  Rail* const r = src_->rail();
  return r ? r->railKey(row) : '#';
}

bool ListView::emptyUnderLead() const {
  return src_ && layout_.rows() == 0 &&
         listlayout::emptyLine(layout_, layout_.topBar() && topBarIsRow()).kind == listlayout::Empty::Line;
}

bool ListView::pushOnRow(uint32_t row, M5Canvas& c, int sx, int sy, int w, int h, int x, int y) {
  if (!src_ || !slots_ || row >= layout_.rows() || !vs_->active() || !vs_->map().valid() || drawnOffset_ < 0 ||
      force_ || gfx::dark()) {
    return false;
  }
  const int32_t off = vs_->map().offset();
  const int32_t top = static_cast<int32_t>(layout_.itemOfRow(row)) * kPitch + y;  // the piece's first content line
  const int32_t c0 = std::max(top, off);
  const int32_t c1 = std::min(top + h, off + height_);
  if (c0 >= c1) return false;  // off screen
  Whole whole(scan_, kTop + static_cast<int>(c0 - off), static_cast<int>(c1 - c0), w, !moving());
  vs_->pushRectAtScreen(c, sx, sy + static_cast<int>(c0 - top), w, static_cast<int>(c1 - c0), x,
                        kTop + static_cast<int>(c0 - off), &gfx::holds());
  return true;
}

int32_t ListView::pressedRow() const {
  if (touch_.pressedItem < 0) return -1;
  const ListLayout::Item it = layout_.item(static_cast<uint32_t>(touch_.pressedItem));
  return it.kind == ListLayout::Kind::Row ? it.row : -1;
}

int ListView::heldRows(uint32_t rows[kSlots]) const {
  int n = 0;
  if (!src_ || !slots_) return 0;
  for (int i = 0; i < kSlots; ++i) {
    const int32_t item = slots_[i].item;
    if (item < 0 || static_cast<uint32_t>(item) >= layout_.itemCount()) continue;
    const ListLayout::Item it = layout_.item(static_cast<uint32_t>(item));
    if (it.kind == ListLayout::Kind::Row) rows[n++] = static_cast<uint32_t>(it.row);
  }
  return n;
}

bool ListView::patchRow(uint32_t row, int x, int y, int w, int h, void (*paint)(M5Canvas& sprite, void* ctx),
                        void* ctx) {
  if (!src_ || !slots_ || row >= layout_.rows()) return false;
  const auto item = static_cast<int32_t>(layout_.itemOfRow(row));
  for (int i = 0; i < kSlots; ++i) {
    if (slots_[i].item != item) continue;
    paint(slots_[i].sprite, ctx);
    // (Off screen, or the band owed whole: nothing to push, the frame that
    // shows the row pushes it as it is now.)
    pushOnRow(row, slots_[i].sprite, x, y, w, h, x, y);
    return true;
  }
  return false;
}

void ListView::reload() {
  if (!src_) return;
  const int32_t exp = layout_.expanded();
  layout_.set(src_->rows(), src_->topBar(), leadRow());
  if (exp >= 0 && layout_.expanded() < 0) touch_.pressedItem = -1;
  setEdge();
  scroll_.setExtent(static_cast<float>(layout_.contentPx()), height_);
  if (!scroll_.moving()) scroll_.jumpTo(static_cast<float>(ListLayout::clamp(offset(), layout_.maxOffset(height_))));
  invalidate();
}

void ListView::refreshAll() {
  if (!src_) return;
  invalidate();
}

void ListView::refreshRow(uint32_t row) {
  if (!src_ || row >= layout_.rows()) return;
  const uint32_t item = layout_.itemOfRow(row);
  for (int i = 0; i < kSlots; ++i) {
    if (slots_[i].item == static_cast<int32_t>(item)) slots_[i].item = -1;
  }
  pushItemInPlace(item);
}

void ListView::refreshTopRow() {
  if (!src_ || !slots_ || layout_.leads() == 0) return;
  for (int i = 0; i < kSlots; ++i) {
    if (slots_[i].item == 0) slots_[i].item = -1;
  }
  // (A recount's lead push owed: this is it. Not drawn now, the next frame
  // draws the band whole.)
  if (pushItemInPlace(0)) stageLead_ = false;
}

// 7.2 item 4 as decided: no whole-band reload() from an arrival, the edge
// staged too, the scroll kept (listlayout::wayOf() for a place that moves).
void ListView::recountStaged(int32_t target, int32_t expanded, uint32_t changedRow, bool leadChanged,
                             bool keepPresses) {
  if (!src_) return;
  const ListLayout from = layout_;
  const Edge fromEdge = edge_;
  layout_.set(src_->rows(), src_->topBar(), leadRow());
  // (The offset is the caller's: arrival() counted the bar's item.)
  if (layout_.expanded() != expanded) layout_.setExpanded(expanded, 0, height_);
  setEdge();
  scroll_.setExtent(static_cast<float>(layout_.contentPx()), height_);
  // A finger on an item the recount changed (its kind or row, or a data row
  // from changedRow on) no longer presses it, nor is its Down an inert
  // row's (listtouch::pressKept()).
  listtouch::recounted(touch_, from, layout_, changedRow, keepPresses);
  const int32_t want = ListLayout::clamp(target >= 0 ? target : offset(), layout_.maxOffset(height_));
  // Nothing on screen to keep (the first frame owed, the screen dark, a
  // band half drawn: a scrub's, or a recount's own, Way::Band below): the
  // next frame draws the band whole anyway. (Inside a recount's band that
  // is one whole-band draw; no planned caller recounts there: ListView.h.)
  if (!slots_ || band_.active || !inPlace()) {
    if (!scroll_.moving()) {
      scroll_.jumpTo(static_cast<float>(want));
      jumped_ = true;
    }
    invalidate();
    return;
  }
  // A list in motion stays with the finger or the fling (its frames bring
  // the new lines on from slots rendered for the new rows); a still one
  // stands at the target.
  const bool inMotion = scroll_.moving();
  const listlayout::Staging s = listlayout::staging(from, fromEdge, layout_, edge_, drawnOffset_,
                                                    inMotion ? offset() : want, height_, changedRow, leadChanged);
  // Every slot is rendered again when next needed (one rendered ahead, off
  // screen, holds the old picture too), but an unchanged lead item's.
  const bool leadKept = liststage::leadKept(from, layout_, leadChanged, s.edge);
  for (int i = 0; i < kSlots; ++i) {
    if (!(leadKept && slots_[i].item == 0)) slots_[i].item = -1;
  }
  // What a recount before this one still owes stays owed, with what this
  // one makes stale (liststage::recount()). No items now, and the source's
  // empty state (or its body: drawEmpty()) covers the band whole when it is
  // drawn, last: the ground under it isn't filled a position a pass first.
  EmptyState es;
  const bool covered = layout_.itemCount() == 0 && src_->emptyState(es);
  const bool emptyLine =
      layout_.rows() == 0 &&
      listlayout::emptyLine(layout_, layout_.topBar() && topBarIsRow()).kind != listlayout::Empty::None;
  setOwed(liststage::recount(owed(), s, drawnOffset_, height_, covered, emptyLine));
  // The scrollbar or the rail is drawn again once the items are (7.10: "the
  // scrollbar at rest"): still up meanwhile, so the rows keep beside it,
  // and hidden as ever if the list moves.
  if (s.rail && railUp_) {
    railOffset_ = -1;
    railY_ = -1;  // (pushRail(): the whole rail, not the thumb's rows)
  }
  if (inMotion) return;
  // (Still: the scroll stands at the target, whatever a jump owed before
  // said.)
  scroll_.jumpTo(static_cast<float>(s.offset));
  switch (listlayout::wayOf(s, drawnOffset_, kMaxStep)) {
    case listlayout::Way::InPlace:
      break;
    case listlayout::Way::Move:
      // One move there at the next frame (one bus hold of new lines, on the
      // panel's scan), then the stale items still on screen.
      break;
    case listlayout::Way::Band:
      // The band in place there a row a pass (listframes::bandInRows(), startBand()):
      // every line on screen is drawn again, so nothing else is owed. The
      // edge is drawn again at rest after it, for the new offset, whatever
      // staging() said (the same content can stand elsewhere): the band
      // pushes no thumb without a finger on the rail, and startBand()
      // shows the rail only when it isn't up (a move's frame puts it back
      // itself: prepareFixed(), pushFixed()).
      dropStaging();
      stageBand_ = true;
      jumped_ = true;
      if (railUp_) {
        railOffset_ = -1;
        railY_ = -1;
      }
      break;
  }
}

int32_t ListView::offset() const { return static_cast<int32_t>(std::lround(scroll_.offset())); }

void ListView::scrollTo(int32_t off) {
  scroll_.jumpTo(static_cast<float>(ListLayout::clamp(off, layout_.maxOffset(height_))));
  jumped_ = true;
}

bool ListView::visibleRows(uint32_t* first, uint32_t* last) const {
  if (!src_ || layout_.rows() == 0) return false;
  const int32_t off = std::max<int32_t>(0, offset());
  const int32_t i0 = layout_.itemAt(off);
  int32_t i1 = layout_.itemAt(off + height_ - 1);
  if (i1 < 0) i1 = static_cast<int32_t>(layout_.itemCount()) - 1;
  if (i0 < 0 || i1 < i0) return false;
  int32_t r0 = -1, r1 = -1;
  for (int32_t i = i0; i <= i1; ++i) {
    const ListLayout::Item it = layout_.item(static_cast<uint32_t>(i));
    if (it.kind != ListLayout::Kind::Row) continue;
    if (r0 < 0) r0 = it.row;
    r1 = it.row;
  }
  if (r0 < 0) return false;
  *first = static_cast<uint32_t>(r0);
  *last = static_cast<uint32_t>(r1);
  return true;
}

void ListView::scrollToRow(uint32_t row) { scrollTo(layout_.topOf(layout_.itemOfRow(row), height_)); }

void ListView::revealRow(uint32_t row) { scrollTo(layout_.reveal(layout_.itemOfRow(row), offset(), height_)); }

void ListView::collapse() {
  if (layout_.expanded() >= 0) setExpanded(-1);
}

void ListView::setExpanded(int32_t row) {
  const int32_t o = layout_.setExpanded(row, offset(), height_);
  scroll_.setExtent(static_cast<float>(layout_.contentPx()), height_);
  scroll_.jumpTo(static_cast<float>(o));
  jumped_ = true;
  setEdge();
  // Every item from the row down moved: the band is redrawn in place.
  invalidate();
  if (ref_) ref_->expanded = layout_.expanded();
}

// ---- rendering ----

// Which item each sprite holds and which range is kept are the list's (the
// sprites' block and two words here); what to do with them is lib/core's
// (RowSlots, host-tested): the sprite an item takes, the range a frame keeps,
// the rows rendered ahead.
rowslots::Held ListView::held() const {
  rowslots::Held h;
  for (int i = 0; i < kSlots; ++i) h.item[i] = slots_[i].item;
  return h;
}

void ListView::setKeep(rowslots::Keep k) {
  keepFirst_ = k.first;
  keepLast_ = k.last;
}

ListView::Slot* ListView::slotFor(uint32_t item) {
  const rowslots::Claim c = rowslots::claim(held(), keep(), static_cast<int32_t>(item));
  if (c.fresh) slots_[c.slot].item = -1;
  return &slots_[c.slot];
}

ListView::Slot* ListView::renderedSlot(uint32_t item) {
  Slot* s = slotFor(item);
  if (s->item != static_cast<int32_t>(item)) {
    const uint32_t t0 = micros();
    renderItem(s->sprite, item);
    const uint32_t us = micros() - t0;
    ++cost_.renders;
    cost_.renderUs += us;
    noteRowTime(us);
    s->item = static_cast<int32_t>(item);
  }
  return s;
}

void ListView::renderBar(M5Canvas& c, int32_t row, bool inline_) {
  Fonts& f = Fonts::instance();
  const uint16_t bg = inline_ ? col::ROW_SEL : col::BG;
  c.fillSprite(bg);
  const char* labels[3] = {"", "", ""};
  const int n = std::min(3, src_->actions(row, labels));
  if (n <= 0) return;
  const int x0 = 8, x1 = layoutWidth() - 8, gap = 6;
  const int bw = (x1 - x0 - gap * (n - 1)) / n;
  // This bar is the item pressed (the top bar, or row's inline bar; not the
  // lead top row, whose row is -1 too).
  const ListLayout::Item at =
      touch_.pressedItem >= 0 ? layout_.item(static_cast<uint32_t>(touch_.pressedItem)) : ListLayout::Item{};
  const bool thisPressed =
      at.row == row && at.kind == (inline_ ? ListLayout::Kind::InlineBar : ListLayout::Kind::TopBar);
  for (int i = 0; i < n; ++i) {
    const int x = x0 + i * (bw + gap);
    const bool primary = i == 0;
    const bool down = thisPressed && touch_.pressedButton == i;
    const uint16_t fill = primary ? (down ? col::SOFT : src_->accent()) : (down ? col::BTN_HI : col::BTN);
    c.fillRoundRect(x, 5, bw, 32, 8, fill);
    // Centred, in Small when its font doesn't fit ("Play all 19410" beside
    // the rail fits in Bold: uitext::kListBarPad).
    const int room = bw - uitext::kListBarPad;
    f.draw(c, f.fitting(primary ? Font::Bold : Font::Body, labels[i], room), labels[i], x + bw / 2, 21, room,
           primary ? col::DARK : col::TXT, fill, Fonts::Align::Centre);
  }
}

void ListView::renderItem(M5Canvas& c, uint32_t item) {
  const ListLayout::Item it = layout_.item(item);
  switch (it.kind) {
    case ListLayout::Kind::TopRow:
    case ListLayout::Kind::TopBar:
      if (sourceRow(it)) {
        // The source's row ahead of the top bar (LISTENING-STATS.md 7.2
        // item 1), or in the bar's place (MOOD-FILTERS.md 7.6): a row's
        // press and divider, no checkbox, never expanded.
        const bool pressed = touch_.pressedItem == static_cast<int32_t>(item);
        const uint16_t bg = pressed ? col::ROW_SEL : col::BG;
        c.fillSprite(bg);
        Row r{c, 0, 0, layoutWidth(), bg, pressed, false, false, pressed ? touch_.pressedX : -1};
        HeadRows* const head = src_->headRows();
        if (!head) {
          // (No such row without the part: the layout had none.)
        } else if (it.kind == ListLayout::Kind::TopRow) {
          head->drawLeadRow(r);
        } else {
          head->drawTopRow(r);
        }
        c.drawFastHLine(8, kRowH - 1, layoutWidth() - 8, col::ROW_DIV);
        return;
      }
      renderBar(c, -1, false);
      return;
    case ListLayout::Kind::InlineBar:
      renderBar(c, it.row, true);
      return;
    case ListLayout::Kind::Row:
      break;
    default:
      c.fillSprite(col::BG);
      return;
  }
  const auto row = static_cast<uint32_t>(it.row);
  Selection* const selection = src_->selection();
  const bool selecting = selection && selection->selecting();
  const bool selected = selecting && selection->selected(row);
  const bool pressed = touch_.pressedItem == static_cast<int32_t>(item);
  const bool expanded = layout_.expanded() == it.row;
  const uint16_t bg = pressed || expanded ? col::ROW_SEL
                     : selected           ? col::SELECTED
                     : src_->tinted(row)  ? col::ROW_SEL
                                          : col::BG;
  c.fillSprite(bg);
  Row r{c, row, 0, layoutWidth(), bg, pressed, expanded, selected, pressed ? touch_.pressedX : -1};
  if (selecting) {
    // The checkbox: an empty ring, or the accent disc with a check.
    if (selected) {
      c.fillCircle(22, 21, 11, src_->accent());
      icons::drawCentred(c, icons::kCheck, 22, 21, col::DARK);
    } else {
      c.drawCircle(22, 21, 10, col::FAINT);
      c.drawCircle(22, 21, 11, col::FAINT);
    }
    r.x = 40;
  }
  src_->drawRow(r);
  if (!expanded) c.drawFastHLine(r.x + 8, kRowH - 1, layoutWidth() - r.x - 8, col::ROW_DIV);
}

// `gate`: when a move's hold starts (ListScroller::Gate). Returns the
// lines pushed.
int ListView::render(int32_t off, ListScroller::Gate* gate) {
  const uint32_t n = layout_.itemCount();
  // A page with no items drawing its own body (7.2 item 6: Last 7 days)
  // covers the band with it, so the band's lines aren't filled under it
  // (push()): its push costs its own strips alone. It goes first, and the
  // band is then planned in place (the start address kept), so the strips
  // stay where they show.
  bodyUp_ = n == 0 && src_->drawBody(gfx::strip(), kTop, height_);
  if (force_ || bodyUp_) vs_->invalidate();
  setKeep(rowslots::shown(off, height_, n));
  const int lines = vs_->scrollTo(off, *this, nullptr, gate);
  const bool body = bodyUp_;
  bodyUp_ = false;
  // The band drawn whole in place: nothing a recount left stale is.
  if (vs_->map().lastPlanFull()) dropStaging();
  // A recount's empty line still owed is drawn after its stale items
  // (stageStep()), not by a move's frame before them: their fills would cut
  // it (a shrink to the tray alone, the line at y 114-169 and the fill of
  // y 156-197) until it came again.
  if (!body && !stageEmpty_ && (n == 0 || emptyUnderLead())) drawEmpty();
  return lines;
}

// A move's new lines, before its commit: every item they come from, drawn now.
void ListView::prepare(const VScrollMap::Span* spans, int n) {
  if (n <= 0) return;
  const rowslots::Items on = rowslots::ofLines(spans[0].contentY, spans[n - 1].contentY + spans[n - 1].h,
                                               static_cast<int32_t>(layout_.itemCount()));
  if (on.none()) return;
  setKeep(rowslots::Keep{static_cast<uint32_t>(on.first), static_cast<uint32_t>(on.last)});
  for (int32_t i = on.first; i <= on.last; ++i) renderedSlot(static_cast<uint32_t>(i));
}

// Content lines [contentY, + h) into GRAM lines [gramY, + h), item by item.
// Committing (a move): whole runs, no yields; otherwise (a full redraw in
// place) in 14-line slices, each its own bus hold, with yields.
void ListView::push(const VScrollMap::Span& span, bool committing) {
  auto& d = M5.Display;
  const auto items = static_cast<int32_t>(layout_.itemCount());
  const int w = pushWidth();
  int32_t c = span.contentY;
  const int32_t end = span.contentY + span.h;
  int g = span.gramY;
  constexpr int kSlice = 14;
  while (c < end) {
    const int32_t item = c >= 0 ? c / kPitch : -1;
    const int32_t itemTop = item * kPitch;
    const int32_t stop = std::min<int32_t>(end, c >= 0 ? itemTop + kPitch : 0);
    const int lines = static_cast<int>(stop - c);
    const int step = committing ? lines : kSlice;
    if (item < 0 || item >= items) {
      if (!bodyUp_) {  // (a body's strips are there already: render())
        LcdLock lock(&gfx::holds());
        d.fillRect(0, g, w, lines, col::BG);
      }
    } else {
      Slot* slot = renderedSlot(static_cast<uint32_t>(item));
      const int spriteY = g - static_cast<int>(c - itemTop);
      for (int k = 0; k < lines; k += step) {
        const int h = std::min(step, lines - k);
        {
          LcdLock lock(&gfx::holds());
          d.setClipRect(0, g + k, w, h);
          slot->sprite.pushSprite(&d, 0, spriteY);
          d.clearClipRect();
        }
        if (!committing) taskYIELD();
      }
    }
    g += lines;
    c = stop;
  }
}

void ListView::prepareFixed(int32_t off) {
  railDue_ = edge_ != Edge::None && railWanted_ && rail_;
  if (!railDue_) return;
  railY_ = drawRailSprite(off);
  railOffset_ = off;  // (pushFixed() follows in the same frame)
}

// Under a scrub the rail stays up: it goes back to its place after every
// move, in the move's bus hold (~2 ms).
void ListView::pushFixed() {
  if (!railDue_) return;
  railDue_ = false;
  vs_->pushAtScreen(*rail_, railX(), kTop, &gfx::holds(), height_);
  railUp_ = true;
}

// Redraws an item where the panel shows it now (a press, a toggle), without
// moving anything: its lines go to the GRAM lines they live at. A position
// past the items is the ground, filled (a recount's: where the old rows or
// the old empty line were). False: nothing pushed (off screen, or the band
// isn't as drawn).
bool ListView::pushItemInPlace(uint32_t item) {
  // (The screen off: nothing drawn; the band is redrawn whole on the wake.)
  if (!inPlace()) return false;
  const int32_t off = vs_->map().offset();
  const int32_t top = static_cast<int32_t>(item) * kPitch;
  int32_t c = std::max(top, off);
  const int32_t end = std::min(top + kPitch, off + height_);
  if (c >= end) return false;
  Slot* slot = item < layout_.itemCount() ? renderedSlot(item) : nullptr;
  auto& d = M5.Display;
  const int w = pushWidth();
  const int bandEnd = vs_->map().top() + vs_->map().height();
  // Its rows on the glass as one picture (ui/PanelScan's Whole): begun where
  // the panel's scan won't see them half written, the decoder kept off the
  // loop until the last of them. (It is rendered by now: only the push is
  // held.) Under a list that moves (a fling, a finger that drags it: the
  // press lifted at the drag's start too), at once: the next frame's own
  // window comes first.
  Whole whole(scan_, kTop + static_cast<int>(c - off), static_cast<int>(end - c), w, !moving());
  while (c < end) {
    const int g = vs_->map().gramLineForContent(c);
    const int n = std::min<int32_t>(end - c, bandEnd - g);  // up to the wrap
    {
      LcdLock lock(&gfx::holds());
      if (slot) {
        d.setClipRect(0, g, w, n);
        slot->sprite.pushSprite(&d, 0, g - static_cast<int>(c - top));
        d.clearClipRect();
      } else {
        d.fillRect(0, g, w, n, col::BG);
      }
    }
    c += n;
  }
  return true;
}

// A recount's next stale item, in place (recountStaged()): the lead item
// first, then the positions top first, then the empty line. One the list
// moved off screen meanwhile is passed over in the same pass. True:
// something was pushed.
bool ListView::stageStep() {
  if (!inPlace()) {  // (not as drawn: the next frame draws the band whole)
    invalidate();
    return false;
  }
  cost_ = FrameCost{};
  cost_.kind = FrameCost::Kind::Stage;
  cost_.from = cost_.to = drawnOffset_;
  bool pushed = false;
  while (!pushed && staged()) {
    // (Taken off what is owed before it is pushed: liststage::take().)
    liststage::Owed o = owed();
    const liststage::Step step = liststage::take(o);
    setOwed(o);
    switch (step.what) {
      case liststage::What::Lead:
        pushed = pushItemInPlace(0);
        cost_.item = 0;
        break;
      case liststage::What::Position:
        pushed = pushItemInPlace(step.item);
        cost_.item = static_cast<uint16_t>(step.item < FrameCost::kEmptyLine ? step.item : FrameCost::kEmptyLine - 1);
        break;
      case liststage::What::EmptyLine:
        drawEmpty();
        pushed = true;
        cost_.item = FrameCost::kEmptyLine;
        break;
      case liststage::What::None:
        break;
    }
  }
  if (pushed) ++frames_;
  return pushed;
}

void ListView::drawEmpty() {
  if (!src_) return;
  // Under lead items that are rows (the Albums list's filters, nothing
  // fits: MOOD-FILTERS.md 7.6; Most played's tray over no rows:
  // LISTENING-STATS.md 7.2 item 5), the line alone: the strip from their
  // foot (y 114 under one, the text at y 150; y 156 under two). Its buttons
  // couldn't be pressed there (onEvent()). Else a page with no items draws
  // its body (7.2 item 6), or its empty state, or the line at y 112.
  const bool under = emptyUnderLead();
  if (!under && layout_.itemCount() == 0 && src_->drawBody(gfx::strip(), kTop, height_)) return;
  EmptyState e;
  if (!under && src_->emptyState(e)) {
    drawEmptyState(e, kTop, height_, src_->accent(), touch_.emptyPressed);
    return;
  }
  const listlayout::EmptyLine line = listlayout::emptyLine(layout_, layout_.topBar() && topBarIsRow());
  const int top = kTop + static_cast<int>(line.top);  // the strip's
  // (Cut at the band's foot: under two lead items, a shorter band.)
  const int h = std::min(gfx::kStripH, kTop + height_ - top);
  if (h <= 0) return;
  M5Canvas& s = gfx::strip();
  s.fillSprite(col::BG);
  Fonts::instance().draw(s, Font::Body, src_->emptyText(), kW / 2, static_cast<int>(line.textY), uitext::kListLineW,
                         col::DIM, col::BG, Fonts::Align::Centre);
  gfx::push(s, 0, top, kW, h);
}

// ---- the rail / scrollbar ----

// Returns the A-Z thumb's top row in it (-1: the scrollbar's sprite).
int ListView::drawRailSprite(int32_t off) {
  M5Canvas& s = *rail_;
  s.fillSprite(col::BG);
  const int32_t maxOff = layout_.maxOffset(height_);
  if (edge_ == Edge::Bar) {
    // A thin scrollbar, its thumb as long as the share of the list on screen.
    const int track = height_ - 8;
    const int th = std::max(16, static_cast<int>(static_cast<int64_t>(track) * height_ / layout_.contentPx()));
    const int y = 4 + ListLayout::thumbTop(off, maxOff, track, th);
    s.fillRoundRect(2, y, 3, th, 1, col::FAINT);
    return -1;
  }
  const int y = 2 + ListLayout::thumbTop(off, maxOff, height_ - 4, kThumbH);
  const char key[2] = {railKey(listband::railRow(layout_, off)), 0};
  s.drawFastVLine(22, 4, height_ - 8, col::DIV);
  const uint16_t thumb = touch_.on == listframes::Touch::Rail ? src_->accent() : col::BTN_HI;
  s.fillRoundRect(11, y, 22, kThumbH, 5, thumb);
  Fonts::instance().draw(s, Font::Bold, key, 22, y + kThumbH / 2, 20,
                         touch_.on == listframes::Touch::Rail ? col::DARK : col::TXT, thumb, Fonts::Align::Centre);
  return y;
}

void ListView::hideRail() {
  gfx::fill(railX(), kTop, kW - railX(), height_, col::BG);
  railUp_ = false;
  railOffset_ = -1;
  railY_ = -1;
}

void ListView::showRail(int32_t off) {
  if (!rail_ || !vs_->active()) return;
  railY_ = drawRailSprite(off);
  gfx::push(*rail_, railX(), kTop, kW - railX(), height_);
  railUp_ = true;
  railOffset_ = off;
}

// A scrub's frame between two band draws: the thumb and its letter where
// the finger is now, over the band as it stands (through the scroll
// mapping, like pushFixed()). With the rail on the glass, only the rows
// the thumb left and the rows it takes (the rail's other rows are the same
// pixels: the whole column was 12 KB on the bus, 2.4-2.9 ms; a thumb moved
// a few rows is a tenth of that).
void ListView::pushRail(int32_t off) {
  if (!rail_ || !vs_->active()) return;
  const int was = railUp_ ? railY_ : -1;
  const int y = drawRailSprite(off);
  if (was >= 0 && y >= 0) {
    const int y0 = std::max(0, std::min(was, y));
    const int y1 = std::min(height_, std::max(was, y) + kThumbH);
    if (y1 > y0) vs_->pushRectAtScreen(*rail_, 0, y0, kW - railX(), y1 - y0, railX(), kTop + y0, &gfx::holds());
  } else {
    vs_->pushAtScreen(*rail_, railX(), kTop, &gfx::holds(), height_);
  }
  railY_ = y;
  railUp_ = true;
  railOffset_ = off;
}

void ListView::scrub(uint32_t ms, int y) {
  const int32_t o = ListLayout::scrubOffset(y - kTop, layout_.maxOffset(height_), height_, kThumbH);
  if (o != offset()) pacer_.targetChanged(ms);
  scroll_.jumpTo(static_cast<float>(o));
  jumped_ = true;
  // (The letter the thumb shows, drawRailSprite()'s: a lead item or a top
  // bar reads the first row's, so reaching one is no new letter and no
  // tick: listband::railRow().)
  const int key = railKey(listband::railRow(layout_, o));
  if (listband::letterTicks(railKeyShown_, key)) input_->railTick();  // a tick at each new letter
  railKeyShown_ = key;
  letterTake();  // (the letter takes the band, where it shows)
}

// ---- a scrub's letter over the band ----
//
// From the finger's first move on the rail the rows are off the glass: the
// letter the finger is at stands in the middle of the band, on a card, and
// the rows around it are filled (a piece a pass: letterClear()); the letter
// is drawn again at each new one (what the two inked, no more). The band is
// owed whole from then on (force_), so nothing is pushed in place under
// the letter (a cover that arrives is painted into its row's sprite and
// waits there), and no row is drawn while the finger is on the rail: the
// thumb alone follows it (listframes::choose(), Pass::letter). The rows of
// where the finger leaves the rail come back together at its lift
// (letterLoad()). The rules are lib/core ScrubLetter's.
//
// The scrub's event only takes the band (letterTake()). Everything the
// letter puts on the glass is a pass's, when a frame may be drawn
// (update()'s frameDue: the frame clock's word, and the scroll governor's
// for the audio's sake: fewer frames, or none, when the decoder's buffer
// runs low), as every frame of the list's.

// The letter can take this list's band: it is on (uirl0: off), and there is
// a panel to draw it in and room for it over the rows.
bool ListView::letterFits() const {
  return (letter_ & sl::kOn) && overlayPanel() && src_ && slots_ && !gfx::dark() && vs_->active() &&
         vs_->map().valid() && sl::fits(height_);
}

void ListView::letterTake() {
  if (!letterFits() || railKeyShown_ <= 0) return;  // (no panel, or no room for it: the scrub by its rows)
  const sl::Take t = sl::take(letter_);
  if (t.took) {
    band_.active = false;
    dropStaging();
    force_ = true;
  }
  if (t.spinnerGoes) {
    // (On the rail again before the rows were shown: a box of 26 px.)
    const sl::Rect r = sl::spinner(railX(), height_);
    gfx::fill(r.x, kTop + r.y, r.w, r.h, col::BG);
  }
  letter_ = t.bits;
}

// The card on the glass with the letter the finger is at: put there (the
// first time: the whole card), or its letter changed. True: something was
// pushed. (A pass's frame may be drawn: the caller's word.)
bool ListView::letterDraw() {
  M5Canvas* const panel = overlayPanel();
  if (!panel || gfx::dark() || railKeyShown_ <= 0) return false;
  const auto* px = static_cast<const uint16_t*>(panel->getBuffer());
  const bool card = !sl::carded(letter_) || panelOwner() != &kLetterOwner || !px;
  const char key = static_cast<char>(railKeyShown_);
  // (The card that is up shows this letter: the panel says which.)
  if (!card && px[static_cast<int32_t>(kStashY) * panel->width() + kStashX] == static_cast<uint16_t>(key)) return false;
  const pixelzoom::Box changed = drawLetter(*panel, key, src_->accent(), card);
  setPanelOwner(&kLetterOwner);  // (a sheet's or the grid's picture is gone: it renders its own again)
  // (One picture to the eye: begun where the panel's scan won't show it half
  // written, as every picture that changes in place.)
  gfx::pushRectWhole(*panel, changed.x0, changed.y0, changed.x1 - changed.x0, changed.y1 - changed.y0,
                     sl::cardLeft(railX()) + changed.x0, kTop + sl::cardTop(height_) + changed.y0);
  letter_ = sl::cardDrawn(letter_);
  return true;
}

// The rows around the card, filled a piece a pass once the card is up: the
// thumb and the next letter go between two pieces. True: a piece was
// filled.
bool ListView::letterClear() {
  const int n = sl::nextPiece(letter_);
  if (n < 0) return false;
  const sl::Rect r = sl::piece(n, railX(), height_);
  gfx::fill(r.x, kTop + r.y, r.w, r.h, col::BG);
  letter_ = sl::pieceFilled(letter_);
  return true;
}

// The finger rests on the rail under the letter (it has asked for no other
// place for scrubletter::kRestMs): the rows of that place are rendered into
// their sprites, one a pass, not pushed. A finger that lifts from its rest
// finds them there (and their covers, which the card worker may load a
// little into the rest: letterWaits()); one that moves on left a few ms of
// work.
void ListView::letterPrepare(uint32_t nowMs) {
  if (!pacer_.rested(nowMs, sl::kRestMs)) return;
  const uint32_t n = layout_.itemCount();
  const rowslots::Keep k = rowslots::shown(offset(), height_, n);
  setKeep(k);
  pacer_.settled();  // (the rows kept are this rest's: a lift's smear goes back to them, letterLoad())
  cost_ = FrameCost{};
  for (uint32_t item = k.first; item <= k.last && item < n; ++item) {
    renderedSlot(item);
    if (cost_.renders) return;  // (one a pass: the finger is read between two)
  }
}

// The rows under a letter may be loaded now (their covers: the card worker
// is not held, Ui::listHoldsCard()): the finger has lifted and the letter
// waits for them, or it rests on the rail.
bool ListView::letterWaits() const {
  return src_ && sl::waits(letter_, scroll_.moving(), touch_.on == listframes::Touch::Rail,
                           pacer_.rested(millis(), sl::kCoverRestMs));
}

// A pass after the lift, the letter still over the band (scrubletter::
// lift() says what it does). First the place: a lift that follows a rest
// by a move or two was the fingertip rolling as it left (a lift's smear),
// and the list goes back to where it rested. The rows of that place that
// aren't in their sprites yet are rendered, not pushed (their covers are
// asked for by their render, and painted into the sprites as they come).
// Rows that wait for nothing are shown at once: the letter gives the band
// back and it is drawn whole in that pass, its rows together from their
// sprites (a finger that rested before its lift has them a frame's push
// after it). Else the letter waits for their load a little
// (Rail::rowsLoading()), a spinner under the card after a moment, and then
// gives the band back. `frameDue`: a frame may be drawn in this pass.
// True: something was drawn.
bool ListView::letterLoad(uint32_t nowMs, bool frameDue) {
  if (!(letter_ & sl::kLoading) && sl::carded(letter_)) {
    if (pacer_.smeared(nowMs, sl::kSmearMoves, sl::kSmearMs)) {
      const int32_t maxOff = layout_.maxOffset(height_);
      const int32_t rested = sl::restedOffset(keepFirst_, maxOff, kPitch);
      if (sl::smearBack(offset(), rested, sl::smearReach(maxOff, height_ - kThumbH, kPitch))) {
        scroll_.jumpTo(static_cast<float>(rested));
        railKeyShown_ = railKey(listband::railRow(layout_, rested));
      }
    }
    const uint32_t n = layout_.itemCount();
    const rowslots::Keep k = rowslots::shown(offset(), height_, n);
    setKeep(k);
    cost_ = FrameCost{};
    for (uint32_t item = k.first; item <= k.last && item < n; ++item) renderedSlot(item);
  }
  Rail* const rail = src_->rail();
  sl::LiftIn in;
  in.bits = letter_;
  in.loading = rail && rail->rowsLoading();
  in.frameDue = frameDue;
  in.phase = (millis() / sl::kSpinMs) & 1;
  const sl::LiftOut out = sl::lift(in);
  switch (out.act) {
    case sl::Lift::Hold: return false;
    case sl::Lift::Drop:
    case sl::Lift::Step:
      letter_ = out.bits;
      return false;
    case sl::Lift::Reveal:
      letter_ = out.bits;
      drawFrame(offset());  // (the band is owed whole since the letter took it)
      return true;
    case sl::Lift::Begin:
      while (letterClear()) {
      }
      letter_ = out.bits;
      return false;
    case sl::Lift::Spin: {
      letter_ = out.bits;
      M5Canvas* const panel = overlayPanel();
      if (!panel || gfx::dark()) return false;
      cost_ = FrameCost{};
      cost_.kind = FrameCost::Kind::Piece;  // (no frame of the list's: the motion's report counts none)
      drawSpinner(*panel, out.spin, src_->accent());
      setPanelOwner(&kLetterOwner);
      const sl::Rect r = sl::spinner(railX(), height_);
      gfx::pushRect(*panel, kLineX, kSpinY, r.w, r.h, r.x, kTop + r.y);
      return true;
    }
  }
  return false;
}

// ---- frames ----

bool ListView::moving() const { return listframes::moving(scroll_.phase(), touch_.dragged); }

bool ListView::animating() const {
  // (A recount's stale items owed too: the passes come at the frame
  // cadence until they are pushed, one a frame.)
  return src_ && (scroll_.moving() || force_ || band_.active || offset() != drawnOffset_ || staged());
}

bool ListView::stagingOnly() const {
  return src_ && staged() && !(scroll_.moving() || force_ || band_.active || offset() != drawnOffset_);
}

// ---- a scrub's band, a row a pass ----
//
// Every position a scrub asks for is a jump: the band's 168 lines drawn
// again in place, 35-47 ms with nothing playing and 80-100 ms with an MP3
// (MEASURED). Drawn in one go, that was the loop standing still: no touch
// read, the thumb at 10-19 frames a second, the next band 60 ms after (so
// the loop could breathe): 5-7 bands a second. So under a finger on the
// rail the band is drawn a row a loop pass instead: the row's render and
// its push (8-15 ms), then the loop's pass (the finger read, the thumb
// drawn where it is now), then the next row. The band takes as long as it
// did; the thumb never waits for it, and the next band starts when this
// one is done (ScrubPacer's cadence, 0 here).

// (Whether a jump is drawn so, under a finger on the rail or for a recount,
// is listframes::bandInRows().)
void ListView::startBand(int32_t off) {
  // (Every line on screen is drawn again: a recount's stale items with it.)
  dropStaging();
  band_ = listband::Band{};
  const int spans = vs_->planInPlace(off, band_.span);
  if (!listband::begin(band_, spans, drawnOffset_, off, micros())) return;
  drawnOffset_ = off;  // (what the band is becoming)
  jumped_ = false;
  lastDir_ = 0;
  if (!railUp_ && railWanted_) showRail(off);
}

// The band's next row (and first the thumb, if the finger moved on:
// listband::thumbFirst()). True: something was drawn (lastFrame() says
// what).
bool ListView::bandStep() {
  cost_ = FrameCost{};
  cost_.kind = FrameCost::Kind::Piece;
  cost_.from = band_.from;
  cost_.to = band_.off;
  const int32_t finger = offset();
  if (listband::thumbFirst(touch(), rail_ != nullptr, railWanted_, railOffset_, finger)) {
    pushRail(finger);
    cost_.rail = true;
  }
  // The rows of the band keep their slots while it is drawn.
  const uint32_t n = layout_.itemCount();
  setKeep(rowslots::shown(band_.off, height_, n));
  // Up to the end of its line's item (a row), or of the span
  // (listband::piece()).
  const VScrollMap::Span piece = listband::piece(band_);
  push(piece, false);
  band_.renders += cost_.renders;
  band_.renderUs += cost_.renderUs;
  if (listband::drawn(band_, piece)) {
    // Done: a band frame, its time from its first row to its last.
    cost_.kind = FrameCost::Kind::Band;
    cost_.renders = band_.renders;
    cost_.renderUs = band_.renderUs;
    cost_.bandUs = micros() - band_.startUs;
    if (n == 0 || emptyUnderLead()) drawEmpty();
    pacer_.bandDrawn(millis());
    ++frames_;
    if (!moving() && ref_) saveRef();
  }
  return true;
}

// The offset to draw now: where the scroll is, or a step towards it
// (listframes::frameOffset()).
int32_t ListView::frameOffset(bool rows) const {
  return listframes::frameOffset(drawnOffset_, offset(), !force_ && !jumped_ && drawnOffset_ >= 0, rows);
}

// A frame at `off`, drawn now.
void ListView::drawFrame(int32_t off) {
  cost_ = FrameCost{};
  cost_.from = drawnOffset_;
  cost_.to = off;
  if (drawnOffset_ >= 0 && off != drawnOffset_) {
    lastDir_ = off > drawnOffset_ ? 1 : -1;
    lastStep_ = off > drawnOffset_ ? off - drawnOffset_ : drawnOffset_ - off;
  }
  // A move: where the scan was when its address went out (the report's).
  const bool move = !force_ && !jumped_ && drawnOffset_ >= 0 && off != drawnOffset_;
  const int line = move && scan_ && scan_->ready() ? scan_->line() : -1;
  const int64_t readUs = esp_timer_get_time();
  ListScroller::Gate gate;
  render(off, line >= 0 ? &gate : nullptr);
  if (line >= 0 && gate.sentUs) {
    noteAddress(line, readUs, gate.sentUs);
    ++scanStats_.unsynced;
  }
  if (touch_.on == listframes::Touch::Rail) pacer_.bandDrawn(millis());
  drawnOffset_ = off;
  force_ = false;
  jumped_ = false;
  stageBand_ = false;  // (the jump it was for is drawn)
  ++frames_;
  if (!moving() && ref_) saveRef();
}

bool ListView::onScan() const {
  return scan_ && scanOn_ && scan_->ready() && !railWanted_ && vs_->active() && vs_->map().valid() && !gfx::dark();
}

uint32_t ListView::holdFor(int d) const { return listframes::holdFor(d, lineUs_); }

// A row took `us` to render: what the next one is taken to cost (a render
// the decoder cut into counts for less: it would only scare the look-ahead
// off).
void ListView::noteRowTime(uint32_t us) { rowUs_ = rowslots::rowTime(rowUs_, us); }

// Where the scan was when a move's address went out: `line` read at
// `readUs`, the address at `sentUs`. Counted from the band's last row: up
// to the porches and the fixed rows above the band it is outside the band
// (the frame is whole); past that the scan was inside it (a tear).
void ListView::noteAddress(int line, int64_t readUs, int64_t sentUs) {
  const ScanSync& sync = scan_->sync();
  const ScanSync::Panel& p = sync.panel();
  const int64_t lines = (sentUs - readUs) * p.lines / p.frameUs;
  int phase = static_cast<int>((line + lines - (kTop + height_ + p.firstRow)) % p.lines);
  if (phase < 0) phase += p.lines;
  if (phase < scanStats_.phaseMin) scanStats_.phaseMin = static_cast<int16_t>(phase);
  if (phase > scanStats_.phaseMax) scanStats_.phaseMax = static_cast<int16_t>(phase);
  if (phase >= p.lines - height_) ++scanStats_.inBand;
}

// The rows a move from the drawn offset to `off` brings on, rendered now:
// before the bus, and before the move's window.
void ListView::prerender(int32_t off) {
  const uint32_t items = layout_.itemCount();
  const rowslots::Items on = rowslots::broughtOn(drawnOffset_, off, height_, static_cast<int32_t>(items));
  // The rows on screen after the move keep their slots.
  setKeep(rowslots::shown(off, height_, items));
  for (int32_t i = on.first; i <= on.last; ++i) renderedSlot(static_cast<uint32_t>(i));
}

// A move drawn where the panel's scan doesn't see it half done (lib/core
// ScanSync): its rows rendered first, its hold started inside the window of
// the refresh under way. False: its window opens later (the loop comes
// back: nothing is owed to this pass), or nothing moved.
//
// A window the loop comes too late for (the audio decoder runs above it,
// some 10 ms at a time while an MP3 plays) is never waited out to the next
// refresh: the frame is drawn at once, late. Its address then goes out
// with the scan back in the band, and the rows the scan had passed show it
// a refresh later (a tear, for that one refresh, as every frame had before
// the scan was read), but the list keeps its pace. Nor does a frame wait
// for its window when the refresh before had none: it is drawn at once
// too. (MEASURED with an MP3, whose decoder's passes are 10 ms and now and
// then 21: waiting out the next window lost a refresh in three, with 37-46
// ms between two frames at the worst.)
bool ListView::scanFrame(bool rows) {
  namespace lf = listframes;
  const ScanSync& sync = scan_->sync();
  cost_ = FrameCost{};
  cost_.from = drawnOffset_;
  const int line = scan_->line();
  const int64_t readUs = esp_timer_get_time();
  if (line < 0) {  // not readable just now: a frame as without it
    scan_->lower();  // (below the decoder: a boost kept from the last hold was for a move on the scan)
    drawFrame(frameOffset(rows));
    return true;
  }
  int32_t off = frameOffset(rows);
  int d = off - drawnOffset_;
  // (The pass is above the decoder for a finger on the rows: update().)
  const bool finger = scan_->keeps() && touch_.on == listframes::Touch::List;
  if (d == 0) {
    if (finger) restStill();
    return false;
  }
  const int32_t refreshUs = static_cast<int32_t>(sync.panel().frameUs);
  // The window of the refresh under way, ahead, open or just over (never
  // the next one's: see above). But one frame a refresh: once this one has
  // its frame, the next one's window.
  ScanSync::Window w = lf::window(sync, line, readUs, lastShowUs_, d, lineUs_);
  // A refresh went by without a frame (the loop was held: a decoder pass
  // of 20 ms, a row rendered in the frame's way; or the list stood still):
  // this frame doesn't wait for its window on top of that, it is drawn
  // now (as a late one: the list moves again a few ms sooner).
  const bool behind = lf::behind(readUs, w.showsUs, lastShowUs_, refreshUs);
  const KineticScroll::Phase phase = scroll_.phase();
  const bool coasting = phase == KineticScroll::Phase::Flinging || phase == KineticScroll::Phase::Snapping;
  if (coasting) {
    // A list moving by itself is drawn where it will be when the frame
    // shows: frames a refresh apart then move it a refresh's worth,
    // whenever in the refresh the loop got to them. (One drawn now shows
    // as its address goes out.)
    const int32_t showsUs = lf::shownInUs(w, behind, holdFor(d));
    scroll_.update(millis() + static_cast<uint32_t>((showsUs + 500) / 1000));
    off = frameOffset(rows);
    d = off - drawnOffset_;
    if (d == 0) return false;
    w = lf::window(sync, line, readUs, lastShowUs_, d, lineUs_);  // (the hold is as long as the step)
  }
  prerender(off);
  const int64_t now = esp_timer_get_time();
  // Now, at its window, or not in this pass: under a finger the loop comes
  // back for the window (its passes read the finger meanwhile: the frame
  // is drawn where it is then).
  const lf::Start s = lf::start(w, behind, readUs, now, coasting);
  if (s.comeBack) {
    // (Above the decoder for a finger: the wait is the decoder's, to shortly
    // before the window; lib/core ListFrames, "a finger that rests".)
    if (finger) sleepUntil(lf::comeBackAt(now, s.earliestUs));
    return false;
  }
  ListScroller::Gate gate;
  gate.earliestUs = s.earliestUs;
  gate.addressUs = s.addressUs;
  cost_.to = off;
  // From here to the address nothing below the speaker's pump runs on this
  // core: asleep to just before the window (the timer wakes this task over
  // the decoder), then the hold. A list that moves by itself, or under a
  // finger, stays above the decoder past it (below; lib/core ListFrames,
  // "between two holds" and "the whole of a finger's gesture").
  const bool keep = finger || (coasting && scan_->keeps());
  scan_->raise();
  sleepUntil(s.earliestUs - kSpinUs);
  render(off, &gate);
  if (!keep) scan_->lower();
  const int64_t began = gate.sentUs - gate.linesUs;  // (about: its lines' time back from the address)
  // (The frame's cost is its work: not the wait for its window.)
  if (began > now) cost_.waitUs = static_cast<uint32_t>(began - now);
  if (lf::late(w, s.atOnce, readUs, began)) {
    ++scanStats_.late;
  } else {
    ++scanStats_.frames;
    if (!w.clean) ++scanStats_.early;
  }
  noteAddress(line, readUs, gate.sentUs);
  lastHoldUs_ = began;
  // The refresh this frame was for (one drawn at once is whole on the
  // glass by then too: the frame after it is the next refresh's, in its
  // window again).
  lastShowUs_ = readUs + w.showsUs;
  // What a line costs on the bus, from the hold itself (one a higher task
  // cut into doesn't count).
  const int n = d < 0 ? -d : d;
  lineUs_ = lf::lineTime(lineUs_, n, gate.linesUs);
  lastDir_ = d > 0 ? 1 : -1;
  lastStep_ = n;
  drawnOffset_ = off;
  stageBand_ = false;
  ++frames_;
  if (!moving() && ref_) saveRef();
  if (keep) {
    const KineticScroll::Phase after = scroll_.phase();
    const bool coasts = after == KineticScroll::Phase::Flinging || after == KineticScroll::Phase::Snapping;
    if (!coasts && !finger) {
      scan_->lower();  // (this frame was its last: the list rests)
      return true;
    }
    // The row the next frame brings on, before the decoder's turn (nothing
    // cuts into it here: what it takes is what a row costs); then away to
    // shortly before the next window opens, the decoder's turn; and the
    // boost kept for the pass that plans that window's hold (the Ui gives
    // it back after a pass that drew no such frame:
    // PanelScan::passEnded()).
    const int64_t t0 = esp_timer_get_time();
    renderAhead(0);
    // (A finger that has caught the list and not moved it yet is read
    // every pass: its first move is the turn.)
    if (lf::awayAfter(coasts, finger, touch_.grabbed)) sleepUntil(lf::backAt(lastShowUs_, sync.opensUs(d, holdFor(d))));
    // (The frame's cost is its own work: not the next one's row, nor the
    // time away.)
    cost_.waitUs += static_cast<uint32_t>(esp_timer_get_time() - t0);
    scan_->keep();
  }
  return true;
}

// A pass above the decoder for a finger at rest on the rows: the decoder's
// turn before it ends, the boost kept (lib/core ListFrames, "a finger that
// rests": not a list just caught, whose first move is the turn).
void ListView::restStill() {
  const int64_t now = esp_timer_get_time();
  if (listframes::stillAway(touch_.grabbed, lastHoldUs_ ? now - lastHoldUs_ : -1)) {
    sleepUntil(listframes::stillUntil(now));
  }
}

// What a pass finds, for listframes::choose().
listframes::Pass ListView::pass(uint32_t nowMs, bool frameDue, bool wholeRows) const {
  listframes::Pass p;
  p.at = offset();
  p.drawn = drawnOffset_;
  p.phase = scroll_.phase();
  p.dragged = touch_.dragged;
  p.force = force_;
  p.jumped = jumped_;
  p.bandActive = band_.active;
  p.staged = staged();
  p.stageBand = stageBand_;
  p.frameDue = frameDue;
  p.wholeRows = wholeRows;
  p.edge = edge_ != Edge::None;
  p.touch = touch();
  p.pacing = pacing_;
  p.pacerOwed = pacer_.owed();
  p.pacerDue = pacer_.bandDue(nowMs);
  p.railSprite = rail_ != nullptr;
  p.railUp = railUp_;
  p.railOffset = railOffset_;
  p.letter = letter_ & sl::kUp;
  p.dark = gfx::dark();
  p.hwScroll = vs_->active() && vs_->map().valid();
  p.scan = scan_ && scanOn_ && scan_->ready() && p.hwScroll && !p.dark;
  p.mapOffset = p.hwScroll ? vs_->map().offset() : 0;
  p.maxStep = p.hwScroll ? vs_->map().maxStep() : 0;
  return p;
}

// What the pass does is lib/core's (listframes::choose(): the rail off the
// glass while the list moves, a band's next row, a frame owed and due as
// the rail alone, a move on the panel's scan, a band or a frame drawn now,
// a recount's stale item at a still pass); the list carries it out.
bool ListView::update(uint32_t nowMs, bool frameDue, bool wholeRows) {
  if (!src_ || !slots_) return false;
  scroll_.update(nowMs);
  const listframes::Pass p = pass(nowMs, frameDue, wholeRows);
  const listframes::Choice c = listframes::choose(p);
  bool held = false;  // the pass is above the decoder for a finger
  if (scan_) {
    // The loop above the decoder for the whole of a finger's gesture on the
    // list's rows, a frame in the pass or none; but a band, a frame drawn
    // whole, a recount's item are drawn below it, whoever holds the boost;
    // and a boost kept from a coasting list's hold is given back by a pass
    // that draws nothing (lib/core ListFrames).
    const bool finger = listframes::fingerHolds(p.scan, p.touch, scan_->keeps());
    if (listframes::longDraw(c.frame) || (!finger && c.frame == listframes::Frame::None)) {
      if (scan_->raised()) scan_->lower();
    } else if (finger) {
      scan_->raise();
      scan_->keep();
      held = true;
    }
  }
  railWanted_ = c.railWanted;
  if (c.hideRail) hideRail();
  switch (c.frame) {
    case listframes::Frame::BandRow: return bandStep();
    case listframes::Frame::Rail:
      // A scrub's position waits for the pacer's cadence, or the finger to
      // rest: until then the rail alone follows the finger (ScrubPacer).
      cost_ = FrameCost{};
      cost_.kind = FrameCost::Kind::Rail;
      cost_.from = cost_.to = c.off;
      pushRail(c.off);
      if (letter_ & sl::kUp) {
        letterDraw();   // (the letter with the thumb, if it is another now)
        letterClear();  // (the rows around the card: a piece after them)
      }
      ++frames_;
      return true;
    case listframes::Frame::OnScan: return scanFrame(c.rows);
    case listframes::Frame::Band:
      // A scrub's jump (or a recount's): the band a row a pass, the thumb
      // between them.
      startBand(c.off);
      if (band_.active) return bandStep();
      drawFrame(c.off);
      return true;
    case listframes::Frame::Whole:
      drawFrame(c.off);
      return true;
    case listframes::Frame::Stage:
      // A recount's stale items (recountStaged()): one a frame, at a still
      // pass (no finger on the list or the rail, the list not moving; no
      // modal, or this wouldn't run). 7.2 item 4: never the whole band in
      // one pass. No bar is tested: one opened or folded meanwhile drew the
      // band whole (setExpanded(): nothing is owed), and one up at the
      // recount is its caller's (ListView.h, `expanded`): held here, the
      // old pictures would stay over the new rows a tap acts on, and
      // animating() true with them.
      if (stageStep()) return true;
      break;
    case listframes::Frame::None: break;
  }
  // A scrub's letter over the band.
  if (letter_ & sl::kUp) {
    // The finger gone: the rows' render, their load, the spinner, the band
    // (letterLoad()).
    if (touch_.on != listframes::Touch::Rail) return letterLoad(nowMs, frameDue);
    // The finger on the rail, the thumb where it is. When a frame may be
    // drawn: the card, or its letter if it is another now, and of the rows
    // around the card a piece a pass. Then, where the finger rests, its
    // rows are made ready.
    if (frameDue) {
      const bool letter = letterDraw();
      const bool piece = letterClear();
      if (letter || piece) {
        cost_ = FrameCost{};
        cost_.kind = FrameCost::Kind::Piece;  // (no frame of the clock's: the next pass may draw the next)
        return true;
      }
    }
    letterPrepare(nowMs);
    return false;
  }
  // The edge at rest, or drawn again for a recount once its items are
  // (railOffset_ -1 with it up: 7.10, "the scrollbar at rest"). Under a
  // finger resting on the A-Z rail it comes up at once, the thumb in the
  // accent, whatever is owed (the items wait for the finger to go).
  if (listframes::showRail(c.owed, touch(), staged(), railWanted_, railUp_, railOffset_)) showRail(drawnOffset_);
  // Nothing drawn with a finger on the rows (a move on the scan has its own
  // way out, scanFrame()): the finger rests.
  if (held) restStill();
  return false;
}

// `untilDueMs`: how long the frame clock gives until the next frame (the
// Ui's; on the panel's scan the list knows better: its last hold's start,
// a refresh before the next).
bool ListView::renderAhead(uint32_t untilDueMs) {
  if (!src_ || !slots_) return false;
  const auto n = static_cast<int32_t>(layout_.itemCount());
  // What the time before the next frame is for (listframes::look()): the
  // row a caught list's fling took from the screen, or the row past the edge
  // a moving list goes toward, when there is time for one (on the panel's
  // scan: a refresh after the last hold began; as a fling slows, later: its
  // window follows the step; else the frame clock's deadline).
  listframes::LookIn in;
  in.at = offset();
  in.drawn = drawnOffset_;
  in.force = force_;
  in.jumped = jumped_;
  in.moving = moving();
  in.grabbed = touch_.grabbed;
  in.lastDir = lastDir_;
  in.items = n;
  in.onScan = onScan();
  in.sinceHoldUs = lastHoldUs_ ? esp_timer_get_time() - lastHoldUs_ : -1;
  in.frameUs = scan_ ? scan_->sync().panel().frameUs : 0;
  in.untilDueMs = untilDueMs;
  in.rowUs = rowUs_;
  rowslots::Next next;
  switch (listframes::look(in)) {
    case listframes::Look::None: return false;
    case listframes::Look::Unheld:
      // A list a finger caught (onEvent()'s Down), standing still under it:
      // a row on screen whose sprite the fling's look-ahead took is rendered
      // now (rowslots::unheld()): a turn back brings its lines on in its
      // first frame, and rendered there a decoder pass stretched that frame.
      next = rowslots::unheld(held(), drawnOffset_, height_, n);
      break;
    case listframes::Look::Ahead:
      // The row past the edge the list moves toward, and from a fast step
      // the one after it (the frame that brings two rows on would render
      // one): which, and whose slots are kept for it, is rowslots::ahead()'s.
      next = rowslots::ahead(held(), drawnOffset_, height_, n, lastDir_, lastStep_);
      break;
  }
  if (next.item < 0) return false;
  setKeep(next.keep);
  Slot* s = slotFor(static_cast<uint32_t>(next.item));
  const uint32_t t0 = micros();
  renderItem(s->sprite, static_cast<uint32_t>(next.item));
  noteRowTime(micros() - t0);
  s->item = next.item;
  ++aheadRenders_;
  return true;
}

// While the list rests (listframes::rests()): the row just above the band
// and the row just below it, one a call, into the two slots a list at rest
// has spare (it rests on a row boundary: four rows show, of six slots).
bool ListView::renderNeighbours() {
  if (!src_ || !slots_) return false;
  listframes::RestIn in;
  in.at = offset();
  in.drawn = drawnOffset_;
  in.force = force_;
  in.jumped = jumped_;
  in.bandActive = band_.active;
  in.dark = gfx::dark();
  in.phase = scroll_.phase();
  in.touch = touch();
  in.items = static_cast<int32_t>(layout_.itemCount());
  if (!listframes::rests(in)) return false;
  // (The rows on screen and one either side are kept from here, a row to
  // render or not: rowslots::neighbour().)
  const rowslots::Next next = rowslots::neighbour(held(), drawnOffset_, height_, in.items);
  setKeep(next.keep);
  if (next.item < 0) return false;
  Slot* s = slotFor(static_cast<uint32_t>(next.item));
  renderItem(s->sprite, static_cast<uint32_t>(next.item));
  s->item = next.item;
  ++aheadRenders_;
  return true;
}

void ListView::forgetHidden() {
  if (!src_ || !slots_ || drawnOffset_ < 0) return;
  // (Under a scrub's letter no row is on the glass, and drawnOffset_ is of
  // before the scrub: every sprite goes, and is rendered again.)
  const rowslots::Items band = (letter_ & sl::kUp) ? rowslots::Items{} : rowslots::inBand(drawnOffset_, height_);
  for (int i = 0; i < kSlots; ++i) {
    if (slots_[i].item < band.first || slots_[i].item > band.last) slots_[i].item = -1;
  }
}

// Console uiB: what the list's frames are made of, timed on the list shown
// (the numbers docs/UI-SPIKE.md's "Frames on the panel's scan" has; run it
// with nothing playing, and again with a track, to see what the decoder
// takes). The band is drawn again when it is done.
void ListView::bench() {
  if (!src_ || !slots_ || !vs_->active() || layout_.itemCount() == 0 || gfx::dark() || band_.active) {
    Serial.println("[ui] bench: no list on a lit screen");
    return;
  }
  const int32_t off = std::max<int32_t>(0, offset());
  const uint32_t n = layout_.itemCount();
  const uint32_t first = static_cast<uint32_t>(off / kPitch);
  uint32_t t0;
  Serial.printf("[ui] bench: row sprites at %p .. %p (PSRAM from 0x3FA00000 up shares core 1's cache with the code)\n",
                slots_[0].sprite.getBuffer(), slots_[kSlots - 1].sprite.getBuffer());
  // A row sprite's memory (26,880 B): filled cold (each sprite in turn) and
  // warm (the same one again).
  t0 = micros();
  for (int k = 0; k < 12; ++k) slots_[k % kSlots].sprite.fillSprite(col::BG);
  const uint32_t fillUs = (micros() - t0) / 12;
  t0 = micros();
  for (int k = 0; k < 12; ++k) slots_[0].sprite.fillSprite(col::BG);
  const uint32_t fillSameUs = (micros() - t0) / 12;
  // Rows: each item on screen once (cold), then the first one 8 times (warm).
  uint32_t coldUs = 0;
  int rows = 0;
  for (uint32_t i = first; i < n && rows < 5; ++i, ++rows) {
    t0 = micros();
    renderItem(slots_[rows].sprite, i);
    coldUs += micros() - t0;
  }
  t0 = micros();
  for (int k = 0; k < 8; ++k) renderItem(slots_[0].sprite, first);
  const uint32_t warmUs = (micros() - t0) / 8;
  Serial.printf("[ui] bench: a row sprite filled in %lu us (the same one again %lu); a row rendered in %lu us (%d "
                "rows, each once), %lu us (the first, again and again); text %s\n",
                (unsigned long)fillUs, (unsigned long)fillSameUs, rows ? (unsigned long)(coldUs / rows) : 0UL, rows,
                (unsigned long)warmUs, Fonts::fast() ? "straight into the sprites" : "by M5GFX (uiBf0)");
  // The band: rendered and pushed in place; then pushed alone.
  invalidate();
  cost_ = FrameCost{};
  t0 = micros();
  render(off);
  const uint32_t drawUs = micros() - t0;
  const uint32_t renders = cost_.renders, renderUs = cost_.renderUs;
  force_ = false;
  jumped_ = false;
  drawnOffset_ = off;
  redraw();
  t0 = micros();
  render(off);
  const uint32_t pushUs = micros() - t0;
  force_ = false;
  Serial.printf("[ui] bench: the band in place (%d lines, %d px wide): %lu us (%lu rows rendered in %lu us); pushed "
                "alone %lu us\n",
                height_, pushWidth(), (unsigned long)drawUs, (unsigned long)renders, (unsigned long)renderUs,
                (unsigned long)pushUs);
  // A move of one row and back, and of 7 lines (the hardware scroll's
  // path), the rows rendered first.
  if (off + kPitch <= layout_.maxOffset(height_)) {
    keepFirst_ = first;
    keepLast_ = std::min<uint32_t>(n - 1, static_cast<uint32_t>((off + kPitch + height_ - 1) / kPitch));
    for (uint32_t i = keepFirst_; i <= keepLast_; ++i) renderedSlot(i);
    uint32_t us[4];
    const int32_t to[4] = {off + kPitch, off, off + 7, off};
    for (int k = 0; k < 4; ++k) {
      t0 = micros();
      vs_->scrollTo(to[k], *this);
      us[k] = micros() - t0;
    }
    Serial.printf("[ui] bench: a move of 42 lines %lu us, back %lu us; of 7 lines %lu us, back %lu us%s\n",
                  (unsigned long)us[0], (unsigned long)us[1], (unsigned long)us[2], (unsigned long)us[3],
                  railWanted_ ? " (the rail put back after each)" : "");
  }
  invalidate();
  jumped_ = true;
}

// ---- touch ----

// The list for its touch's rules (lib/core ListTouch): what they ask of it
// and have it do, each as onEvent() did it itself before they moved.
struct ListView::TouchHost final : listtouch::Host {
  ListView& v;
  explicit TouchHost(ListView& view) : v(view) {}

  bool emptyButton(const InputEvent& e, int& button) override {
    EmptyState es;
    if (!v.src_->emptyState(es)) return false;
    button = emptyStateButtonAt(es, kTop, v.height_, e);
    return true;
  }
  bool onRail(const InputEvent& e) override { return v.edge_ == Edge::Rail && e.inRightEdgeZone(kEdgeHitX); }
  int32_t itemUnder(const InputEvent& e) override {
    return v.drawnOffset_ == v.offset() ? v.layout_.itemAt(v.offset() + e.y - kTop) : -1;
  }
  int rowsWidth() override { return v.layoutWidth(); }
  bool topBarIsRow() override { return v.topBarIsRow(); }
  int actions(int32_t row) override {
    const char* labels[3] = {"", "", ""};
    return v.src_->actions(row, labels);
  }
  bool pressable(uint32_t row) override { return v.src_->pressable(row); }
  bool inert(uint32_t row) override { return v.src_->inert(row); }
  bool holds(uint32_t row) override { return v.src_->holds(row); }
  bool selecting() override {
    Selection* const s = v.src_->selection();
    return s && s->selecting();
  }
  bool railTaps() override { return v.railHost_ != nullptr; }
  bool hasSprites() override { return v.slots_ != nullptr; }
  bool rendered(int32_t item) override {
    // (The tap drew it again, or left its push owed to a recount.)
    bool drawn = v.stageLead_;
    for (int i = 0; i < kSlots; ++i) drawn = drawn || v.slots_[i].item == item;
    return drawn;
  }

  void drawEmpty() override { v.drawEmpty(); }
  void tapTick() override { v.input_->tapTick(); }
  void holdTick() override { v.input_->holdTick(); }
  void grab() override { v.input_->grab(); }
  void railDown(uint32_t ms) override {
    // The rail comes up at once (railWanted_), the thumb in the accent.
    v.railKeyShown_ = -1;
    v.railUp_ = false;
    v.pacer_.begin(ms);
    // Where the scrub's letter shows, the touch is a slider's:
    // a drag after a moment's small move, or by resting, with no 12 px to
    // cross first (the letter follows the finger and nothing moves until
    // the lift). Else as it was: a drag past the slop, never a long press.
    if (v.letterFits()) {
      v.input_->slide();
    } else {
      v.input_->noHold();
    }
  }
  void railLifted() override { v.railUp_ = false; }  // redrawn in the resting colours
  void scrub(uint32_t ms, int y) override { v.scrub(ms, y); }
  void forgetItem(int32_t item) override {
    for (int i = 0; i < kSlots; ++i) {
      if (v.slots_[i].item == item) v.slots_[i].item = -1;
    }
  }
  void pushItem(int32_t item) override { v.pushItemInPlace(static_cast<uint32_t>(item)); }
  void refreshRow(uint32_t row) override { v.refreshRow(row); }
  void setExpanded(int32_t row) override { v.setExpanded(row); }

  void emptyAction(int button) override { v.src_->onEmptyAction(button); }
  void railTap() override { v.railHost_->onRailTap(); }
  void leadRowTap(int x, bool rightEdge) override {
    if (HeadRows* const h = v.src_->headRows()) h->onLeadRowTap(x, rightEdge);
  }
  void topRowTap(int x, bool rightEdge) override {
    if (HeadRows* const h = v.src_->headRows()) h->onTopRowTap(x, rightEdge);
  }
  void action(int32_t row, int button) override { v.src_->onAction(row, button); }
  void tap(uint32_t row) override { v.src_->onTap(row); }
  bool tapAt(uint32_t row, int x, bool rightEdge) override { return v.src_->onTapAt(row, x, rightEdge) == Tap::Expand; }
  void inertTap(uint32_t row) override { v.src_->onInertTap(row); }
  void hold(uint32_t row) override { v.src_->onHold(row); }
};

// What the event does is lib/core's (listtouch::onEvent(): a Down on the
// rail, on a moving list, on a still one; a drag; a tap on what was pressed;
// a hold; the empty state's buttons); the list carries it out.
void ListView::onEvent(const InputEvent& e) {
  if (!src_) return;
  TouchHost host(*this);
  // A scrub's letter has the band: the rows under it aren't on the
  // glass, so a finger that lands on them presses nothing, its whole touch
  // long. (On the rail: the scrub is on again.)
  using T = InputEvent::Type;
  // (A touch's first event: its Down, or the DragStart of a swipe up from
  // the button strip, which has none and is never the rail's.)
  const bool strip = e.type == T::DragStart && e.fromStrip;
  if (e.type == T::Down || strip) letter_ = sl::touchBegins(letter_, host.onRail(e), strip);
  if (letter_ & sl::kSwallow) {
    if (e.type == T::Tap || e.type == T::Release || e.type == T::DragEnd || e.type == T::Cancel) {
      letter_ = sl::touchEnds(letter_);
    }
    return;
  }
  listtouch::onEvent(touch_, e, layout_, scroll_, host);
}

// ---- the standard row pieces ----

int ListView::number(Row& r, uint32_t n, uint16_t colour) {
  char t[8];
  snprintf(t, sizeof(t), "%02lu", static_cast<unsigned long>(n));
  Fonts::instance().draw(r.c, Font::Small, t, r.x + 30, 21, 30, colour, r.bg, Fonts::Align::Right);
  return r.x + 40;
}

int ListView::playing(Row& r, uint16_t colour) {
  // A still EQ glyph (it doesn't animate in lists: that would cost frames).
  const int h[4] = {8, 14, 10, 16};
  for (int i = 0; i < 4; ++i) r.c.fillRect(r.x + 10 + i * 5, 29 - h[i], 3, h[i], colour);
  return r.x + 40;
}

int ListView::disc(Row& r, char initial, uint16_t colour) {
  r.c.fillCircle(r.x + 25, 21, 15, colour);
  const char t[2] = {initial, 0};
  Fonts::instance().draw(r.c, Font::Bold, t, r.x + 25, 21, 28, col::DARK, colour, Fonts::Align::Centre);
  return r.x + 50;
}

int ListView::thumb(Row& r, const uint16_t* pixels) {
  if (pixels) {
    r.c.pushImage(r.x + kThumbX, kThumbY, kThumbPx, kThumbPx, reinterpret_cast<const lgfx::swap565_t*>(pixels));
  } else {
    r.c.fillRoundRect(r.x + kThumbX, kThumbY, kThumbPx, kThumbPx, 4, col::BTN);
    icons::drawCentred(r.c, icons::kNote, r.x + 26, 21, col::FAINT);
  }
  return r.x + 54;
}

void ListView::paintThumb(M5Canvas& sprite, void* pixels) {
  sprite.pushImage(kThumbX, kThumbY, kThumbPx, kThumbPx, static_cast<const lgfx::swap565_t*>(pixels));
}

int ListView::icon(Row& r, const icons::Icon& icon, uint16_t colour) {
  icons::drawCentred(r.c, icon, r.x + 22, 21, colour);
  return r.x + 44;
}

int ListView::badge(Row& r, const char* text) {
  Fonts& f = Fonts::instance();
  const int w = f.width(Font::Small, text) + 10;
  const int x = r.right - 8 - w;
  r.c.drawRoundRect(x, 12, w, 18, 5, col::FAINT);
  f.draw(r.c, Font::Small, text, x + w / 2, 21, w - 4, col::DIM, r.bg, Fonts::Align::Centre);
  return x - 8;
}

int ListView::chevron(Row& r) {
  icons::drawCentred(r.c, icons::kChevronRight, r.right - 14, 21, col::FAINT);
  return r.right - 26;
}

void ListView::lines(Row& r, int x, int right, const char* title, size_t titleLen, const char* sub, size_t subLen,
                     uint16_t titleColour, Font titleFont) {
  Fonts& f = Fonts::instance();
  const int w = right - x;
  if (!sub || subLen == 0) {
    f.draw(r.c, titleFont, title, titleLen, x, 21, w, titleColour, r.bg);
    return;
  }
  f.draw(r.c, titleFont, title, titleLen, x, 13, w, titleColour, r.bg);
  f.draw(r.c, Font::Small, sub, subLen, x, 31, w, col::DIM, r.bg);
}

}  // namespace ui
