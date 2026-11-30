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

#include "ListRail.h"
#include "UiText.h"
#include "app/Psram.h"
#include "ui/Gfx.h"
#include "ui/HotMem.h"
#include "ui/Icons.h"
#include "ui/PanelScan.h"
#include "ui/Theme.h"

namespace ui {

namespace {
constexpr int kPitch = ListLayout::kPitch;
constexpr int kRailW = listrail::kColumnW;  // the rail's column, x 284-319 (its touch zone starts at kEdgeHitX)
// The letters' button reads "A - Z" a letter a line (its plate is 30 px
// wide) where the plate is this tall; in a shorter band, "A-Z" on one.
constexpr int kLettersTall = 46;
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

}  // namespace

// ui::Ui holds one (Ui.h): S3b's staging state sits in its padding, so the
// UI's object keeps main's carve (LISTENING-STATS.md 7.2, "Where S3b's UI
// bytes live"; call 2). (432 B until the A-Z rail's thumb went, 2026-11-30:
// its scrub's pacer, letter and thumb gave 24 B back.)
static_assert(sizeof(ListView) == 408, "ListView's size changed: ui::Ui's carve moves with it");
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
}

void ListView::redraw() {
  force_ = true;
  band_.active = false;
  railUp_ = false;
  railOffset_ = -1;
  dropStaging();  // (a stale item's slot was dropped at the recount: rendered again)
}

void ListView::dropStaging() {
  stageLead_ = false;
  stageEmpty_ = false;
  stageLeft_ = 0;
  stageBand_ = false;
  pageOwed_ = false;  // (a page with it: whoever drops these draws the band whole, or begins one)
}

bool ListView::inPlace() const {
  return vs_ && vs_->active() && vs_->map().valid() && drawnOffset_ >= 0 && !force_ && !gfx::dark();
}

// The source's parts, asked of a source that may have none (Source::
// headRows()): no such row.
bool ListView::topBarIsRow() const {
  HeadRows* const h = src_->headRows();
  return h && h->topBarIsRow();
}

bool ListView::leadRow() const {
  HeadRows* const h = src_->headRows();
  return h && h->leadRow();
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
  // (A finger on the rail: its button let go with the recount, and the rail
  // is drawn again without the press.)
  if (touch_.on == listframes::Touch::Rail && railUp_) railOffset_ = -1;
  const int32_t want = ListLayout::clamp(target >= 0 ? target : offset(), layout_.maxOffset(height_));
  // Nothing on screen to keep (the first frame owed, the screen dark, a
  // band half drawn: a recount's own, Way::Band below): the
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
  if (s.rail && railUp_) railOffset_ = -1;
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
      // pushes no edge, and startBand() shows it only when it isn't up (a
      // move's frame puts it back itself: prepareFixed(), pushFixed()).
      dropStaging();
      stageBand_ = true;
      jumped_ = true;
      if (railUp_) railOffset_ = -1;
      break;
  }
}

int32_t ListView::offset() const { return static_cast<int32_t>(std::lround(scroll_.offset())); }

void ListView::scrollTo(int32_t off) {
  scroll_.jumpTo(static_cast<float>(ListLayout::clamp(off, layout_.maxOffset(height_))));
  jumped_ = true;
  pageOwed_ = false;  // (another jump than a page of the rail's: drawn as jumps are)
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
  drawRailSprite(off);
  railOffset_ = off;  // (pushFixed() follows in the same frame)
}

// Where the edge stays up through a move (a recount's, one hold of new
// lines): it goes back to its place after it, in the move's bus hold (~2 ms).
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

// The edge's sprite for the list at `off`: the A-Z rail's three buttons
// (lib/core ListRail: where each is, which do something there), the one
// under a finger pressed; or the scrollbar.
void ListView::drawRailSprite(int32_t off) {
  M5Canvas& s = *rail_;
  s.fillSprite(col::BG);
  const int32_t maxOff = layout_.maxOffset(height_);
  if (edge_ == Edge::Bar) {
    // A thin scrollbar, its thumb as long as the share of the list on screen.
    const int track = height_ - 8;
    const int th = std::max(16, static_cast<int>(static_cast<int64_t>(track) * height_ / layout_.contentPx()));
    const int y = 4 + ListLayout::thumbTop(off, maxOff, track, th);
    s.fillRoundRect(2, y, 3, th, 1, col::FAINT);
    return;
  }
  // A button's plate as the jump grid's cells are: the accent under a
  // finger; one with nothing to do now (an arrow at the list's end) darker,
  // its mark faint.
  const int pressed = touch_.on == listframes::Touch::Rail ? touch_.pressedButton : -1;
  Fonts& f = Fonts::instance();
  for (int b = 0; b < listrail::kButtons; ++b) {
    const listrail::Rect r = listrail::plate(b, height_);
    if (r.h <= 0) continue;
    const bool live = listrail::acts(b, off, maxOff, railHost_ != nullptr);
    const bool down = live && pressed == b;
    const uint16_t plate = down ? src_->accent() : live ? col::BTN : col::CARD;
    const uint16_t ink = down ? col::DARK : live ? col::TXT : col::FAINT;
    s.fillRoundRect(r.x, r.y, r.w, r.h, listrail::kPlateR, plate);
    const int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    if (b != listrail::kLetters) {
      icons::drawCentred(s, b == listrail::kUp ? icons::kChevronUp : icons::kChevronDown, cx, cy, ink);
    } else if (r.h >= kLettersTall) {
      f.draw(s, Font::Bold, "A", cx, cy - 15, r.w, ink, plate, Fonts::Align::Centre);
      s.fillRect(cx - 4, cy - 1, 8, 2, ink);
      f.draw(s, Font::Bold, "Z", cx, cy + 15, r.w, ink, plate, Fonts::Align::Centre);
    } else {
      f.draw(s, Font::Small, "A-Z", cx, cy, r.w, ink, plate, Fonts::Align::Centre);
    }
  }
}

void ListView::hideRail() {
  gfx::fill(railX(), kTop, kW - railX(), height_, col::BG);
  railUp_ = false;
  railOffset_ = -1;
}

void ListView::showRail(int32_t off) {
  if (!rail_ || !vs_->active()) return;
  drawRailSprite(off);
  gfx::push(*rail_, railX(), kTop, kW - railX(), height_);
  railUp_ = true;
  railOffset_ = off;
}

// A button of the rail drawn again where it shows, as it is now (pressed
// under the finger, or let go): its plate's rows alone, as one picture
// (ui/PanelScan's Whole: begun where the panel's scan won't show it half
// written). With the rail off the glass, or the band owed whole, nothing
// here: the frame that is owed draws the rail with it, and the next still
// pass puts it up, as the touch has it by then.
void ListView::pushRailButton(int button) {
  if (!rail_ || edge_ != Edge::Rail || !railUp_ || !inPlace()) return;
  const listrail::Rect r = listrail::plate(button, height_);
  if (r.h <= 0) return;
  drawRailSprite(offset());
  Whole whole(scan_, kTop + r.y, r.h, kRailW);
  vs_->pushRectAtScreen(*rail_, 0, r.y, kRailW, r.h, railX(), kTop + r.y, &gfx::holds());
}

// An arrow's page (lib/core ListRail): the list a page up (-1) or down (1),
// on a row, within the list. A jump, drawn as a page is (listframes::
// pageInPlace(), pageStep()). True: there is more of the list that way.
bool ListView::page(int dir) {
  const int32_t maxOff = layout_.maxOffset(height_);
  const int32_t from = offset();
  const int32_t to = listrail::page(from, dir, maxOff, height_, kPitch);
  railPagedMs_ = millis();
  if (to != from) {
    scroll_.jumpTo(static_cast<float>(to));
    jumped_ = true;
    pageOwed_ = true;
  }
  return listrail::acts(listrail::arrowOf(dir), to, maxOff, true);
}

// A pass of a page owed: the next of its rows that isn't in a sprite is
// rendered there, not pushed (one a pass: the loop reads the finger between
// two, and the glass stays as it was; the rows it shows give up their
// sprites to the page's). With all of them there, the band is drawn in
// place from them, in one go: no move of the band, however near the page
// goes, so the rail's column is never taken along; the rail is pushed again
// after the rows, as it is for where the list stands now (an arrow that
// reached the list's end, or left it, changes its look). True: the band was
// drawn.
bool ListView::pageStep(int32_t off) {
  const uint32_t n = layout_.itemCount();
  const rowslots::Keep k = rowslots::shown(off, height_, n);
  setKeep(k);
  cost_ = FrameCost{};
  for (uint32_t item = k.first; item <= k.last && item < n; ++item) {
    renderedSlot(item);
    if (cost_.renders) return false;
  }
  force_ = true;  // (in place: render() keeps the band's start address)
  const uint32_t t0 = micros();
  drawFrame(off);
  // (For the console: how long a page takes to turn, and to come.)
  Serial.printf("[ui] page: offset %ld to %ld, its rows on the glass in %lu ms, %lu ms after it was asked\n",
                (long)cost_.from, (long)cost_.to, (unsigned long)((micros() - t0 + 500) / 1000),
                (unsigned long)(millis() - railPagedMs_));
  return true;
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

// ---- a band in place, a row a pass ----
//
// A jump further than a move is the band's 168 lines drawn again in place,
// 35-47 ms with nothing playing and 80-100 ms with an MP3 (MEASURED). Drawn
// in one go, that is the loop standing still: no touch read. So a recount
// that has to move the list is drawn a row a loop pass instead: the row's
// render and its push (8-15 ms), then the loop's pass (the finger read),
// then the next row. The band takes as long as it did. (A page of the
// rail's arrows has its rows rendered a pass each too, and pushed together:
// pageStep().)

// (Whether a jump is drawn so is listframes::bandInRows().)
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

// The band's next row. True: something was drawn (lastFrame() says what).
bool ListView::bandStep() {
  cost_ = FrameCost{};
  cost_.kind = FrameCost::Kind::Piece;
  cost_.from = band_.from;
  cost_.to = band_.off;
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
  drawnOffset_ = off;
  force_ = false;
  jumped_ = false;
  stageBand_ = false;  // (the jump it was for is drawn)
  pageOwed_ = false;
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
  pageOwed_ = false;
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
listframes::Pass ListView::pass(bool frameDue, bool wholeRows) const {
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
  p.page = pageOwed_;
  p.frameDue = frameDue;
  p.wholeRows = wholeRows;
  p.edge = edge_ != Edge::None;
  p.touch = touch();
  p.railUp = railUp_;
  p.dark = gfx::dark();
  p.hwScroll = vs_->active() && vs_->map().valid();
  p.scan = scan_ && scanOn_ && scan_->ready() && p.hwScroll && !p.dark;
  p.mapOffset = p.hwScroll ? vs_->map().offset() : 0;
  p.maxStep = p.hwScroll ? vs_->map().maxStep() : 0;
  return p;
}

// What the pass does is lib/core's (listframes::choose(): the rail off the
// glass while the list moves, a band's next row, a move on the panel's
// scan, a page of the rail's arrows, a band or a frame drawn now, a
// recount's stale item at a still pass); the list carries it out.
bool ListView::update(uint32_t nowMs, bool frameDue, bool wholeRows) {
  if (!src_ || !slots_) return false;
  scroll_.update(nowMs);
  pageHeld(nowMs);  // (an arrow of the rail held: its next page, when it is due)
  const listframes::Pass p = pass(frameDue, wholeRows);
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
    case listframes::Frame::OnScan: return scanFrame(c.rows);
    case listframes::Frame::Page: return pageStep(c.off);
    case listframes::Frame::Band:
      // A recount's jump: the band a row a pass.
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
    case listframes::Frame::Rail:  // (a paced scrub's, the thumb alone: the list asks for none)
    case listframes::Frame::None: break;
  }
  // The edge at rest, or drawn again for a recount once its items are
  // (railOffset_ -1 with it up: 7.10, "the scrollbar at rest"). Under a
  // finger on the A-Z rail it comes up at once, its button pressed,
  // whatever is owed (the items wait for the finger to go).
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
  const rowslots::Items band = rowslots::inBand(drawnOffset_, height_);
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
  int railButton(const InputEvent& e) override {
    const int b = listrail::buttonAt(e.y - kTop, v.height_);
    return listrail::acts(b, v.offset(), v.layout_.maxOffset(v.height_), v.railHost_ != nullptr) ? b : -1;
  }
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
  void railLook(int button) override { v.pushRailButton(button); }
  bool railPage(int dir) override { return v.page(dir); }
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

// What the event does is lib/core's (listtouch::onEvent(): a Down on a
// moving list, on a still one, on the rail's buttons; a drag; a tap on what
// was pressed; a hold; the empty state's buttons); the list carries it out.
void ListView::onEvent(const InputEvent& e) {
  if (!src_) return;
  TouchHost host(*this);
  listtouch::onEvent(touch_, e, layout_, scroll_, host);
}

// An arrow of the rail held: its next page when it is due (lib/core
// ListRail's pace, ListTouch's rule: a tick and the page, and at the list's
// end the arrow lets go).
void ListView::pageHeld(uint32_t nowMs) {
  if (touch_.on != listframes::Touch::Rail || !touch_.paging || !listrail::repeatDue(nowMs, railPagedMs_)) return;
  TouchHost host(*this);
  listtouch::repeat(touch_, host);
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
