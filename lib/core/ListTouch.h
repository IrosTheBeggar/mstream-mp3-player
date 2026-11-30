// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// What a finger does to a list (ui/ListView::onEvent()): the touch's state
// from its Down to its lift, and what each of its events comes to. The third
// part of making the list's decisions testable (after RowSlots and
// ListFrames): the rules as they were in ListView, which now holds a State
// and carries out what they ask through a Host; a host test drives them with
// a list of its own.
//
// A Down on the A-Z rail scrubs (a tap there opens the jump grid); one that
// stops a moving list takes hold of it and is on nothing; one on a list
// standing still presses what is under it (a row whole, a bar's button, the
// source's own row), unless that is a divider or an inert row. A drag lifts
// the press and moves the list. A tap acts on what was pressed; a hold on a
// row that has one. A list with nothing in it has its empty state's buttons.
#pragma once
#include <cstdint>

#include "InputEvent.h"
#include "KineticScroll.h"
#include "ListFrames.h"
#include "ListLayout.h"

namespace listtouch {

using listframes::Touch;
using Kind = ListLayout::Kind;

// A touch on a list. (In ui/ListView, which is ui::Ui's and whose size is
// pinned: 24 bytes, where its fields took as many.)
struct State {
  int32_t pressedItem = -1;  // the item drawn pressed (-1: none)
  int pressedButton = -1;    // ... its button under the finger, a bar's (-1: the item whole)
  int pressedX = -1;         // the finger on the pressed row
  int emptyPressed = -1;     // the empty state's button under a finger
  int32_t downItem = -1;     // the item under a Down on a still list (-1: none): an inert row's tap
  Touch on = Touch::None;    // where the finger is
  bool dragged = false;      // this touch moved the list, or took hold of it while it moved
  bool grabbed = false;      // ... caught it moving, and hasn't moved it yet
};
static_assert(sizeof(State) == 24, "ui/ListView's size is pinned: a touch's state is 24 B");

// The screen's last column: a reading clamped at the right edge is taken for
// it (InputEvent::atRightEdge()).
constexpr int kLastX = listlayout::widthOf(listlayout::Edge::None) - 1;

// The button of a bar of `n` under `x`, the rows `width` wide (-1: no
// buttons). The bar's ends reach the row's.
constexpr int buttonAt(int x, int n, int width) {
  if (n <= 0) return -1;
  const int b = x * n / width;
  return b < 0 ? 0 : b >= n ? n - 1 : b;
}

// The list, as its touch needs it: what it and its source say, what it
// draws, what the source does. (ui/ListView::onEvent() has one.)
class Host {
public:
  // ---- what the list and its source say ----
  // The source has an empty state (a page with nothing in it): its button
  // under `e` (-1: none). False: it has none.
  virtual bool emptyButton(const InputEvent& e, int& button) = 0;
  // The list's edge is the A-Z rail, and `e` is in its zone.
  virtual bool onRail(const InputEvent& e) = 0;
  // The item under `e`, the band drawn where the scroll is (-1: none there,
  // or the frame is behind the scroll).
  virtual int32_t itemUnder(const InputEvent& e) = 0;
  // The rows' width beside the edge.
  virtual int rowsWidth() = 0;
  // The top bar is a row the source draws itself (no buttons).
  virtual bool topBarIsRow() = 0;
  // A bar's buttons: a row's inline bar, the top bar (its row: -1).
  virtual int actions(int32_t row) = 0;
  virtual bool pressable(uint32_t row) = 0;  // not a divider
  virtual bool inert(uint32_t row) = 0;      // no press, no tick; its tap says why
  virtual bool holds(uint32_t row) = 0;      // a long press acts on it
  virtual bool selecting() = 0;              // taps tick rows off
  // A tap on the rail has somewhere to go (the jump grid's host).
  virtual bool railTaps() = 0;
  // The list has its sprites (a tap's action may have taken it off its page).
  virtual bool hasSprites() = 0;
  // `item`'s sprite has its picture again, or its push is a recount's.
  virtual bool rendered(int32_t item) = 0;

  // ---- what the list does ----
  virtual void drawEmpty() = 0;
  virtual void tapTick() = 0;
  virtual void holdTick() = 0;
  // The touch has nothing to tap or hold under it: a drag past a smear, no
  // long press (TouchRecognizer::grab()).
  virtual void grab() = 0;
  // A finger on the rail: the rail comes up at once, its thumb in the accent;
  // no hold for it, a scrub's pace begun.
  virtual void railDown(uint32_t ms) = 0;
  // ... and off it: the rail is drawn again in its resting colours.
  virtual void railLifted() = 0;
  virtual void scrub(uint32_t ms, int y) = 0;
  // `item`'s sprite no longer shows it as it is.
  virtual void forgetItem(int32_t item) = 0;
  // `item` rendered (if it must be) and pushed where it shows.
  virtual void pushItem(int32_t item) = 0;
  virtual void refreshRow(uint32_t row) = 0;
  virtual void setExpanded(int32_t row) = 0;

  // ---- what the source does ----
  virtual void emptyAction(int button) = 0;
  virtual void railTap() = 0;
  virtual void leadRowTap(int x, bool rightEdge) = 0;
  virtual void topRowTap(int x, bool rightEdge) = 0;
  virtual void action(int32_t row, int button) = 0;
  virtual void tap(uint32_t row) = 0;  // while selecting
  // True: the row's bar opens, or folds.
  virtual bool tapAt(uint32_t row, int x, bool rightEdge) = 0;
  virtual void inertTap(uint32_t row) = 0;
  virtual void hold(uint32_t row) = 0;

protected:
  ~Host() = default;
};

// `it` is a row the source draws itself at the list's head: the lead top row,
// or the top bar as a row. Pressed whole, no buttons.
inline bool sourceRow(const ListLayout::Item& it, Host& h) {
  return it.kind == Kind::TopRow || (it.kind == Kind::TopBar && h.topBarIsRow());
}

// The pressed look moves to `item` (its `button`; -1, -1: lifted): the item
// that had it and the one that takes it are drawn again where they show.
inline void press(State& s, int32_t item, int button, Host& h) {
  const int32_t old = s.pressedItem;
  const int oldButton = s.pressedButton;
  s.pressedItem = item;
  s.pressedButton = button;
  if (old == item && oldButton == button) return;
  if (old >= 0) {
    h.forgetItem(old);
    h.pushItem(old);
  }
  if (item != old && item >= 0) {
    h.forgetItem(item);
    h.pushItem(item);
  }
}

// A tap on `item`.
inline void tapItem(int32_t item, const InputEvent& e, const ListLayout& layout, Host& h) {
  if (item < 0) return;
  const ListLayout::Item it = layout.item(static_cast<uint32_t>(item));
  switch (it.kind) {
    case Kind::TopRow:
      // The source's row ahead of the top bar (LISTENING-STATS.md 7.2 item
      // 1): its own zones (the tray's cells).
      h.tapTick();
      h.leadRowTap(e.x, e.atRightEdge());
      break;
    case Kind::TopBar:
      if (h.topBarIsRow()) {
        // The source's row (7.6): its own zones (the cross, the editor).
        h.tapTick();
        h.topRowTap(e.x, e.atRightEdge());
        break;
      }
      [[fallthrough]];
    case Kind::InlineBar: {
      const int n = h.actions(it.row);
      // The last button's hit area reaches the screen's edge.
      int b = buttonAt(e.x, n, h.rowsWidth());
      if (e.atRightEdge()) b = n - 1;
      if (b >= 0) {
        h.tapTick();
        h.action(it.row, b);
      }
      break;
    }
    case Kind::Row: {
      const auto row = static_cast<uint32_t>(it.row);
      if (!h.pressable(row)) break;  // a divider: no control, no tick
      h.tapTick();
      if (h.selecting()) {
        h.tap(row);
        h.refreshRow(row);
        break;
      }
      if (h.tapAt(row, e.x, e.atRightEdge())) h.setExpanded(layout.expanded() == it.row ? -1 : it.row);
      break;
    }
    default:
      break;
  }
}

// An event of the glass for the list.
inline void onEvent(State& s, const InputEvent& e, const ListLayout& layout, KineticScroll& scroll, Host& h) {
  using T = InputEvent::Type;
  if (layout.rows() == 0 && layout.itemCount() == 0) {
    // The empty state's buttons.
    int b = -1;
    if (!h.emptyButton(e, b)) return;
    if (e.type == T::Down) {
      s.emptyPressed = b;
      if (b >= 0) h.drawEmpty();
    } else if (e.type == T::Tap) {
      const int was = s.emptyPressed;
      s.emptyPressed = -1;
      if (was >= 0) {
        h.drawEmpty();
        h.tapTick();
        h.emptyAction(was);
      }
    } else if (e.type == T::DragStart || e.type == T::Release || e.type == T::Cancel) {
      if (s.emptyPressed >= 0) {
        s.emptyPressed = -1;
        h.drawEmpty();
      }
    }
    return;
  }
  if (e.type == T::DragStart && e.fromStrip) {
    // A swipe up from the button strip (no Down): a drag of the list from
    // here, as if it had landed at this point, so the list moves with the
    // finger from now on (no jump). Nothing pressed, not even at the rail;
    // it stops a moving list like a finger landing.
    s.on = Touch::List;
    s.dragged = true;
    s.grabbed = false;  // (it moves it already)
    s.downItem = -1;
    if (s.pressedItem >= 0) press(s, -1, -1, h);
    scroll.press(e.ms, e.y);
    return;
  }
  if (e.type == T::Down) {
    if (h.onRail(e)) {
      // The rail comes up at once, the thumb in the accent. A drag scrubs; a
      // tap opens the jump grid (the list doesn't move under it). A finger
      // resting on it to read the letter is no hold: it still scrubs when
      // it slides.
      s.on = Touch::Rail;
      h.railDown(e.ms);
      if (scroll.moving()) {  // it stops the list, on a row
        scroll.press(e.ms, e.y);
        scroll.release(e.ms, 0.0f);
      }
      return;
    }
    // A press that stops a moving list is not a tap on a row. (The offset
    // can't tell: in the pass after a frame it equals the drawn one while
    // the fling goes on.) It takes hold of the list instead: a drag as soon
    // as the finger moves past a smear, with no slop to cross while the list
    // stands still under it and no long press (Host::grab()). And the list
    // counts as moving from here, as under a swipe from the strip: the rail
    // and the scroll bar stay down until it rests. (They came up under the
    // finger and went again as it moved off: a column pushed and filled in
    // the turn of an up-then-down swipe.)
    const bool wasMoving = scroll.moving();
    s.on = Touch::List;
    s.dragged = wasMoving;
    // (Caught: until the finger moves it or lifts, which way it goes next
    // is the finger's. No row is rendered ahead on the fling's word; what
    // is rendered then is a row on screen the fling left without its
    // sprite: listframes::look().)
    s.grabbed = wasMoving;
    if (wasMoving) h.grab();
    scroll.press(e.ms, e.y);
    // Highlight what's under the finger (only once the list is still). A
    // Down that stopped the list, or with the frame behind the scroll, is
    // on nothing: nor is its tap an inert row's (7.2 item 2).
    s.downItem = !wasMoving ? h.itemUnder(e) : -1;
    s.pressedX = e.atRightEdge() ? kLastX : e.x;
    if (s.downItem >= 0) {
      const ListLayout::Item it = layout.item(static_cast<uint32_t>(s.downItem));
      // A divider, or an inert row: no press look, no tick.
      if (it.kind == Kind::Row) {
        const auto row = static_cast<uint32_t>(it.row);
        if (!h.pressable(row) || h.inert(row)) return;
      }
      int button = -1;  // a row, or the source's own row at the head: pressed whole
      if (it.kind != Kind::Row && !sourceRow(it, h)) {
        button = e.atRightEdge() ? h.actions(it.row) - 1 : buttonAt(e.x, h.actions(it.row), h.rowsWidth());
      }
      press(s, s.downItem, button, h);
    }
    return;
  }
  const bool ends = e.type == T::Tap || e.type == T::Release || e.type == T::DragEnd || e.type == T::Cancel;
  if (s.on == Touch::Rail) {
    if (e.type == T::DragStart || e.type == T::DragMove) h.scrub(e.ms, e.y);
    if (e.type == T::Tap && h.railTaps()) {
      h.tapTick();
      s.on = Touch::None;
      h.railLifted();
      h.railTap();  // the jump grid, over the band
      return;
    }
    if (ends) {
      s.on = Touch::None;
      h.railLifted();
    }
    return;
  }
  if (s.on != Touch::List) return;
  switch (e.type) {
    case T::DragStart:
    case T::DragMove:
      s.dragged = true;
      s.grabbed = false;
      if (s.pressedItem >= 0) press(s, -1, -1, h);
      scroll.drag(e.ms, e.y);
      break;
    case T::DragEnd:
      scroll.release(e.ms, -e.vy);  // the input layer's velocity, capped at 2,000 px/s
      break;
    case T::Tap: {
      scroll.release(e.ms, 0.0f);
      const int32_t item = s.pressedItem;
      if (item >= 0 && h.hasSprites() && layout.item(static_cast<uint32_t>(item)).kind == Kind::TopRow) {
        // The source's lead row (Most played's tray, LISTENING-STATS.md
        // 7.6): a cell's tap draws it again with another window picked, so
        // the lift's own push of the old picture would be thrown away in
        // the same pass (7.10: one tray refresh a tap). The press is lifted
        // unpushed; the row is pushed here only when the tap didn't, nor
        // left it owed to a recount.
        s.pressedItem = -1;
        s.pressedButton = -1;
        h.forgetItem(item);
        tapItem(item, e, layout, h);
        if (!h.hasSprites()) break;  // (detached by the tap: nothing of it on screen)
        if (!h.rendered(item)) h.pushItem(item);
        break;
      }
      press(s, -1, -1, h);
      if (item >= 0) {
        tapItem(item, e, layout, h);
      } else if (s.downItem >= 0 && !s.dragged) {
        // An inert row (7.2 item 2: a disabled hub row), the list still at
        // the Down and not dragged since: no press, no tick, but the source
        // says why (its buzz and toast).
        const ListLayout::Item it = layout.item(static_cast<uint32_t>(s.downItem));
        if (it.kind == Kind::Row && h.inert(static_cast<uint32_t>(it.row))) h.inertTap(static_cast<uint32_t>(it.row));
      }
      break;
    }
    case T::LongPress: {
      // A row with a hold: the double tick, then its action. Anything else
      // stays pressed: the Ui makes the lift a tap (a slow one).
      const int32_t item = s.pressedItem;
      if (item < 0) break;
      const ListLayout::Item it = layout.item(static_cast<uint32_t>(item));
      if (it.kind != Kind::Row || !h.holds(static_cast<uint32_t>(it.row))) break;
      press(s, -1, -1, h);  // before the action: it may open a sheet over the band
      h.holdTick();
      h.hold(static_cast<uint32_t>(it.row));
      break;
    }
    case T::Release:
    case T::Cancel:
      press(s, -1, -1, h);
      scroll.release(e.ms, 0.0f);
      break;
    default:
      break;
  }
  if (ends) {
    s.on = Touch::None;
    s.grabbed = false;
  }
}

// The list goes onto a page: no finger on it, nothing pressed. (Whether its
// last touch dragged it is the next Down's to say.)
inline void attached(State& s) {
  s.on = Touch::None;
  s.grabbed = false;
  s.pressedItem = s.downItem = -1;
  s.pressedButton = -1;
  s.pressedX = -1;
  s.emptyPressed = -1;
}

// A recount changed the list under a finger (ui/ListView::recountStaged()):
// a press, or a Down, on the item at `at` stands only if that item is still
// the one it was (its kind and row), and is not a data row from `changedRow`
// on, whose tap would act on a row the listener didn't pick, as a bar
// reopened across a new ask would (7.2). (`keepPresses`: the caller says
// each row is still the one it was, its texts alone moved.)
inline bool pressKept(const ListLayout& from, const ListLayout& to, int32_t at, uint32_t changedRow, bool keepPresses) {
  if (at < 0) return false;
  const ListLayout::Item was = from.item(static_cast<uint32_t>(at));
  const ListLayout::Item is = to.item(static_cast<uint32_t>(at));
  if (was.kind != is.kind || was.row != is.row) return false;
  return keepPresses || (is.kind != Kind::Row && is.kind != Kind::InlineBar) ||
         static_cast<uint32_t>(is.row) < changedRow;
}

// ... and the touch after it. (No sprite is pushed here: the recount stages
// what changed.)
inline void recounted(State& s, const ListLayout& from, const ListLayout& to, uint32_t changedRow, bool keepPresses) {
  s.emptyPressed = -1;
  if (!pressKept(from, to, s.pressedItem, changedRow, keepPresses)) {
    s.pressedItem = -1;
    s.pressedButton = -1;
  }
  if (!pressKept(from, to, s.downItem, changedRow, keepPresses)) s.downItem = -1;
}

}  // namespace listtouch
