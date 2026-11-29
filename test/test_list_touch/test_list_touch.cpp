// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// Host tests for what a finger does to a list (lib/core ListTouch: the rules
// ui/ListView::onEvent() had, which the list now carries out through a
// Host). A list of the test's own stands for ListView: the real layout and
// the real scroll, a source that says what each row is, and a record of
// what the rules had it do. Each rule by itself, then every one of them
// against the code as it was in ListView, on random lists and touches.
// Run: pio test -e native -f test_list_touch
#include <unity.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "InputEvent.h"
#include "KineticScroll.h"
#include "ListLayout.h"
#include "ListTouch.h"

void setUp() {}
void tearDown() {}

namespace {

using listtouch::State;
using listtouch::Touch;
using Kind = ListLayout::Kind;
using T = InputEvent::Type;

constexpr int kTop = 72;       // the band's first row on the glass (ui/ListView::kTop)
constexpr int kBand = 168;     // ... and its height: four rows
constexpr int kRailHitX = 280; // the rail's zone (ui::kEdgeHitX)

// A list for the rules: what ui/ListView says and does for them, with no
// glass. What its source says of a row is a rule of the row's number, so a
// list of any size has every kind of row; what the rules have it do is
// written down, in order.
struct Fake : listtouch::Host {
  ListLayout layout;
  KineticScroll scroll;
  std::vector<std::string> did;
  // The list.
  bool rail = false;       // its edge is the A-Z rail
  int width = 320;         // its rows' width beside the edge
  bool behind = false;     // the frame is behind the scroll
  bool sprites = true;
  bool leadRendered = false;  // the lead row's sprite has its picture again (or a recount owes its push)
  // The source.
  bool hasEmpty = false;
  bool barIsRow = false;
  bool select = false;
  bool jumpGrid = true;
  int barButtons = 2;        // the top bar's
  // What a tap does besides (a page's own doing, in the middle of the rules).
  bool tapDetaches = false;  // ... takes the list off its page
  bool tapRedraws = false;   // ... draws the lead row again

  Fake(uint32_t rows, bool topBar, bool topRow) {
    layout.set(rows, topBar, topRow);
    scroll.setExtent(static_cast<float>(layout.contentPx()), static_cast<float>(kBand));
  }

  int32_t offset() const { return static_cast<int32_t>(std::lround(scroll.offset())); }
  void say(const char* what) { did.emplace_back(what); }
  void say(const char* what, long a) {
    char t[48];
    snprintf(t, sizeof(t), "%s %ld", what, a);
    did.emplace_back(t);
  }
  void say(const char* what, long a, long b) {
    char t[64];
    snprintf(t, sizeof(t), "%s %ld %ld", what, a, b);
    did.emplace_back(t);
  }
  void say(const char* what, long a, long b, long c) {
    char t[80];
    snprintf(t, sizeof(t), "%s %ld %ld %ld", what, a, b, c);
    did.emplace_back(t);
  }

  // ---- what the list and its source say ----
  bool emptyButton(const InputEvent& e, int& button) override {
    if (!hasEmpty) return false;
    // Two buttons side by side under y 150.
    button = e.y >= 150 && e.y < 190 ? (e.x < 160 ? 0 : 1) : -1;
    return true;
  }
  bool onRail(const InputEvent& e) override { return rail && e.inRightEdgeZone(kRailHitX); }
  int32_t itemUnder(const InputEvent& e) override { return behind ? -1 : layout.itemAt(offset() + e.y - kTop); }
  int rowsWidth() override { return width; }
  bool topBarIsRow() override { return barIsRow; }
  int actions(int32_t row) override { return row < 0 ? barButtons : 1 + row % 3; }
  bool pressable(uint32_t row) override { return row % 5 != 4; }  // every fifth row is a divider
  bool inert(uint32_t row) override { return row % 7 == 6; }      // every seventh is inert
  bool holds(uint32_t row) override { return row % 2 == 0; }      // the even rows have a hold
  bool selecting() override { return select; }
  bool railTaps() override { return jumpGrid; }
  bool hasSprites() override { return sprites; }
  bool rendered(int32_t item) override { return item == 0 && leadRendered; }

  // ---- what the list does ----
  void drawEmpty() override { say("drawEmpty"); }
  void tapTick() override { say("tick"); }
  void holdTick() override { say("holdTick"); }
  void grab() override { say("grab"); }
  void railDown(uint32_t) override { say("railDown"); }
  void railLifted() override { say("railLifted"); }
  void scrub(uint32_t, int y) override { say("scrub", y); }
  void forgetItem(int32_t item) override {
    say("forget", item);
    if (item == 0) leadRendered = false;
  }
  void pushItem(int32_t item) override { say("push", item); }
  void refreshRow(uint32_t row) override { say("refreshRow", row); }
  void setExpanded(int32_t row) override {
    say("expand", row);
    scroll.jumpTo(static_cast<float>(layout.setExpanded(row, offset(), kBand)));
    scroll.setExtent(static_cast<float>(layout.contentPx()), static_cast<float>(kBand));
  }

  // ---- what the source does ----
  void acted() {
    if (tapDetaches) sprites = false;
    if (tapRedraws) leadRendered = true;
  }
  void emptyAction(int button) override { say("emptyAction", button); }
  void railTap() override { say("railTap"); }
  void leadRowTap(int x, bool rightEdge) override {
    say("leadRowTap", x, rightEdge);
    acted();
  }
  void topRowTap(int x, bool rightEdge) override {
    say("topRowTap", x, rightEdge);
    acted();
  }
  void action(int32_t row, int button) override {
    say("action", row, button);
    acted();
  }
  void tap(uint32_t row) override { say("tap", row); }
  bool tapAt(uint32_t row, int x, bool rightEdge) override {
    say("tapAt", row, x, rightEdge);
    acted();
    return row % 3 == 1;  // every third row's bar opens or folds
  }
  void inertTap(uint32_t row) override { say("inertTap", row); }
  void hold(uint32_t row) override { say("hold", row); }
};

InputEvent ev(T type, int x, int y, uint32_t ms) {
  InputEvent e;
  e.type = type;
  e.x = static_cast<int16_t>(x);
  e.y = static_cast<int16_t>(y);
  e.ms = ms;
  return e;
}

InputEvent atEdge(InputEvent e) {
  e.x = 319;
  e.edges = InputEvent::kEdgeRight;
  return e;
}

// The glass's row `n` of the band (0: the first on screen), its middle.
int rowY(int n) { return kTop + n * ListLayout::kPitch + ListLayout::kPitch / 2; }

// What the rules had the list do, since the last look.
void expect(Fake& f, std::initializer_list<const char*> want, int line) {
  std::string got, wanted;
  for (const std::string& s : f.did) got += s + "; ";
  for (const char* s : want) wanted += std::string(s) + "; ";
  UNITY_TEST_ASSERT_EQUAL_STRING(wanted.c_str(), got.c_str(), line, nullptr);
  f.did.clear();
}
#define EXPECT(f, ...) expect(f, {__VA_ARGS__}, __LINE__)
#define EXPECT_NOTHING(f) expect(f, {}, __LINE__)

void on(Fake& f, State& s, const InputEvent& e) { listtouch::onEvent(s, e, f.layout, f.scroll, f); }

}  // namespace

// A Down on a row of a list standing still shows it pressed; its tap lifts
// the press, ticks and acts, and the touch is over.
void test_a_tap_on_a_row() {
  Fake f(40, false, false);
  State s;
  on(f, s, ev(T::Down, 100, rowY(2), 10));
  TEST_ASSERT_TRUE(s.on == Touch::List);
  TEST_ASSERT_FALSE(s.dragged);
  TEST_ASSERT_FALSE(s.grabbed);
  TEST_ASSERT_EQUAL_INT32(2, s.downItem);
  TEST_ASSERT_EQUAL_INT32(2, s.pressedItem);
  TEST_ASSERT_EQUAL_INT(-1, s.pressedButton);
  TEST_ASSERT_EQUAL_INT(100, s.pressedX);
  EXPECT(f, "forget 2", "push 2");
  TEST_ASSERT_TRUE(f.scroll.phase() == KineticScroll::Phase::Dragging);
  on(f, s, ev(T::Tap, 100, rowY(2), 60));
  TEST_ASSERT_EQUAL_INT32(-1, s.pressedItem);
  TEST_ASSERT_TRUE(s.on == Touch::None);
  EXPECT(f, "forget 2", "push 2", "tick", "tapAt 2 100 0");
  TEST_ASSERT_FALSE(f.scroll.moving());
  // The finger at the screen's edge: its last column.
  on(f, s, atEdge(ev(T::Down, 0, rowY(0), 100)));
  TEST_ASSERT_EQUAL_INT(319, s.pressedX);
  EXPECT(f, "forget 0", "push 0");
  on(f, s, atEdge(ev(T::Tap, 0, rowY(0), 150)));
  EXPECT(f, "forget 0", "push 0", "tick", "tapAt 0 319 1");
}

// A row whose tap opens its bar, and folds it again.
void test_a_tap_that_opens_a_rows_bar() {
  Fake f(40, false, false);
  State s;
  on(f, s, ev(T::Down, 50, rowY(1), 10));
  on(f, s, ev(T::Tap, 50, rowY(1), 50));
  EXPECT(f, "forget 1", "push 1", "forget 1", "push 1", "tick", "tapAt 1 50 0", "expand 1");
  TEST_ASSERT_EQUAL_INT32(1, f.layout.expanded());
  // Its bar is the item under it now: a tap on its second button of two.
  on(f, s, ev(T::Down, 200, rowY(2), 100));
  TEST_ASSERT_EQUAL_INT32(2, s.pressedItem);
  TEST_ASSERT_EQUAL_INT(1, s.pressedButton);
  EXPECT(f, "forget 2", "push 2");
  on(f, s, ev(T::Tap, 200, rowY(2), 150));
  EXPECT(f, "forget 2", "push 2", "tick", "action 1 1");
  // The row again: its bar folds.
  on(f, s, ev(T::Down, 50, rowY(1), 200));
  on(f, s, ev(T::Tap, 50, rowY(1), 250));
  EXPECT(f, "forget 1", "push 1", "forget 1", "push 1", "tick", "tapAt 1 50 0", "expand -1");
  TEST_ASSERT_EQUAL_INT32(-1, f.layout.expanded());
}

// A divider takes no press and no tap; an inert row no press and no tick,
// but its tap says why, if the list wasn't dragged since the Down.
void test_dividers_and_inert_rows() {
  Fake f(40, false, false);
  State s;
  f.scroll.jumpTo(4.0f * ListLayout::kPitch);  // rows 4 (a divider), 5, 6 (inert), 7 on screen
  on(f, s, ev(T::Down, 100, rowY(0), 10));
  TEST_ASSERT_EQUAL_INT32(4, s.downItem);
  TEST_ASSERT_EQUAL_INT32(-1, s.pressedItem);
  EXPECT_NOTHING(f);
  on(f, s, ev(T::Tap, 100, rowY(0), 50));
  EXPECT_NOTHING(f);
  on(f, s, ev(T::Down, 100, rowY(2), 100));
  TEST_ASSERT_EQUAL_INT32(6, s.downItem);
  TEST_ASSERT_EQUAL_INT32(-1, s.pressedItem);
  EXPECT_NOTHING(f);
  on(f, s, ev(T::Tap, 100, rowY(2), 150));
  EXPECT(f, "inertTap 6");
  // Dragged since: the tap (a drag that came back within the slop can't be
  // one, but the rule is the list's own) says nothing.
  on(f, s, ev(T::Down, 100, rowY(2), 200));
  on(f, s, ev(T::DragStart, 100, rowY(2) - 20, 230));
  on(f, s, ev(T::Tap, 100, rowY(2), 260));
  EXPECT_NOTHING(f);
}

// A bar's button under the finger: the top bar's, the last one from the
// screen's edge; a bar with no buttons presses whole and acts on nothing.
void test_a_bars_buttons() {
  TEST_ASSERT_EQUAL_INT(-1, listtouch::buttonAt(100, 0, 320));
  TEST_ASSERT_EQUAL_INT(0, listtouch::buttonAt(0, 3, 320));
  TEST_ASSERT_EQUAL_INT(0, listtouch::buttonAt(106, 3, 320));
  TEST_ASSERT_EQUAL_INT(1, listtouch::buttonAt(107, 3, 320));
  TEST_ASSERT_EQUAL_INT(2, listtouch::buttonAt(319, 3, 320));
  TEST_ASSERT_EQUAL_INT(2, listtouch::buttonAt(300, 3, 284));  // (past the rows, beside the rail: the last)
  TEST_ASSERT_EQUAL_INT(0, listtouch::buttonAt(-5, 3, 320));
  TEST_ASSERT_EQUAL_INT(1, listtouch::buttonAt(142, 2, 284));
  Fake f(40, true, false);
  State s;
  on(f, s, ev(T::Down, 40, rowY(0), 10));
  TEST_ASSERT_EQUAL_INT32(0, s.pressedItem);
  TEST_ASSERT_EQUAL_INT(0, s.pressedButton);
  EXPECT(f, "forget 0", "push 0");
  on(f, s, ev(T::Tap, 40, rowY(0), 50));
  EXPECT(f, "forget 0", "push 0", "tick", "action -1 0");
  on(f, s, atEdge(ev(T::Down, 0, rowY(0), 100)));
  TEST_ASSERT_EQUAL_INT(1, s.pressedButton);
  on(f, s, atEdge(ev(T::Tap, 0, rowY(0), 150)));
  EXPECT(f, "forget 0", "push 0", "forget 0", "push 0", "tick", "action -1 1");
  f.barButtons = 0;
  on(f, s, ev(T::Down, 40, rowY(0), 200));
  TEST_ASSERT_EQUAL_INT32(0, s.pressedItem);
  TEST_ASSERT_EQUAL_INT(-1, s.pressedButton);
  on(f, s, ev(T::Tap, 40, rowY(0), 250));
  EXPECT(f, "forget 0", "push 0", "forget 0", "push 0");
}

// The source's own rows at the list's head are pressed whole, and their taps
// are the source's: the top bar as a row, and the lead row, whose press is
// lifted unpushed (its tap draws it again).
void test_the_sources_own_rows() {
  {
    Fake f(40, true, false);
    f.barIsRow = true;
    State s;
    on(f, s, ev(T::Down, 250, rowY(0), 10));
    TEST_ASSERT_EQUAL_INT(-1, s.pressedButton);
    EXPECT(f, "forget 0", "push 0");
    on(f, s, ev(T::Tap, 250, rowY(0), 50));
    EXPECT(f, "forget 0", "push 0", "tick", "topRowTap 250 0");
  }
  {
    // The lead row over a top bar: items 0 and 1.
    Fake f(40, true, true);
    State s;
    on(f, s, ev(T::Down, 30, rowY(0), 10));
    TEST_ASSERT_EQUAL_INT32(0, s.pressedItem);
    TEST_ASSERT_EQUAL_INT(-1, s.pressedButton);
    EXPECT(f, "forget 0", "push 0");
    // Its tap didn't draw it: the list pushes it, once.
    on(f, s, ev(T::Tap, 30, rowY(0), 50));
    TEST_ASSERT_EQUAL_INT32(-1, s.pressedItem);
    EXPECT(f, "forget 0", "tick", "leadRowTap 30 0", "push 0");
    // Its tap drew it again (another window picked): nothing more pushed.
    f.tapRedraws = true;
    on(f, s, ev(T::Down, 30, rowY(0), 100));
    on(f, s, ev(T::Tap, 30, rowY(0), 150));
    EXPECT(f, "forget 0", "push 0", "forget 0", "tick", "leadRowTap 30 0");
    // Its tap took the list off its page: nothing of it is on screen.
    f.tapRedraws = false;
    f.tapDetaches = true;
    on(f, s, ev(T::Down, 30, rowY(0), 200));
    on(f, s, ev(T::Tap, 30, rowY(0), 250));
    EXPECT(f, "forget 0", "push 0", "forget 0", "tick", "leadRowTap 30 0");
    TEST_ASSERT_TRUE(s.on == Touch::None);
    // With no sprites (off its page) the lead row's press is lifted as any.
    on(f, s, ev(T::Down, 30, rowY(0), 300));
    on(f, s, ev(T::Tap, 30, rowY(0), 350));
    EXPECT(f, "forget 0", "push 0", "forget 0", "push 0", "tick", "leadRowTap 30 0");
    // The bar under it has its buttons.
    f.tapDetaches = false;
    f.sprites = true;
    on(f, s, ev(T::Down, 200, rowY(1), 400));
    TEST_ASSERT_EQUAL_INT32(1, s.pressedItem);
    TEST_ASSERT_EQUAL_INT(1, s.pressedButton);
  }
}

// A Down that stops a moving list takes hold of it and is on nothing: no
// press, no tap; the list counts as dragged from there.
void test_a_finger_that_catches_a_moving_list() {
  Fake f(200, false, false);
  State s;
  f.scroll.jumpTo(100.0f * ListLayout::kPitch);  // (in the middle: a fling either way has room)
  f.scroll.fling(0, 1500.0f);
  f.scroll.update(100);
  TEST_ASSERT_TRUE(f.scroll.moving());
  on(f, s, ev(T::Down, 100, rowY(1), 100));
  TEST_ASSERT_TRUE(s.on == Touch::List);
  TEST_ASSERT_TRUE(s.dragged);
  TEST_ASSERT_TRUE(s.grabbed);
  TEST_ASSERT_EQUAL_INT32(-1, s.downItem);
  TEST_ASSERT_EQUAL_INT32(-1, s.pressedItem);
  EXPECT(f, "grab");
  // Lifted where it landed: a tap, which is the stop it was.
  on(f, s, ev(T::Tap, 100, rowY(1), 160));
  TEST_ASSERT_TRUE(s.on == Touch::None);
  TEST_ASSERT_FALSE(s.grabbed);
  EXPECT_NOTHING(f);
  // Or moved: the list's, from its first move.
  f.scroll.fling(200, -1500.0f);
  f.scroll.update(300);
  TEST_ASSERT_TRUE(f.scroll.moving());
  on(f, s, ev(T::Down, 100, rowY(1), 300));
  EXPECT(f, "grab");
  on(f, s, ev(T::DragMove, 100, rowY(1) + 3, 320));
  TEST_ASSERT_TRUE(s.dragged);
  TEST_ASSERT_FALSE(s.grabbed);
  EXPECT_NOTHING(f);
  // A list standing still, its frame behind the scroll: on nothing either.
  Fake g(40, false, false);
  g.behind = true;
  State t;
  on(g, t, ev(T::Down, 100, rowY(1), 10));
  TEST_ASSERT_FALSE(t.dragged);
  TEST_ASSERT_EQUAL_INT32(-1, t.downItem);
  EXPECT_NOTHING(g);
}

// A drag lifts the press and moves the list; its end lets the list go at
// the finger's speed.
void test_a_drag() {
  Fake f(200, false, false);
  State s;
  on(f, s, ev(T::Down, 100, rowY(2), 10));
  EXPECT(f, "forget 2", "push 2");
  on(f, s, ev(T::DragStart, 100, rowY(2) - 14, 40));
  TEST_ASSERT_TRUE(s.dragged);
  TEST_ASSERT_EQUAL_INT32(-1, s.pressedItem);
  EXPECT(f, "forget 2", "push 2");
  on(f, s, ev(T::DragMove, 100, rowY(2) - 40, 60));
  EXPECT_NOTHING(f);
  TEST_ASSERT_EQUAL_INT32(40, f.offset());
  InputEvent end = ev(T::DragEnd, 100, rowY(2) - 60, 80);
  end.vy = -900.0f;
  on(f, s, end);
  TEST_ASSERT_TRUE(s.on == Touch::None);
  TEST_ASSERT_TRUE(f.scroll.phase() == KineticScroll::Phase::Flinging);
  TEST_ASSERT_TRUE(f.scroll.velocity() > 0.0f);  // (the list goes on down)
  EXPECT_NOTHING(f);
  // The Fling that follows a DragEnd is not the list's; nor an event with no
  // touch on it.
  on(f, s, ev(T::Fling, 100, rowY(2) - 60, 80));
  on(f, s, ev(T::DragMove, 100, rowY(2), 90));
  TEST_ASSERT_TRUE(s.on == Touch::None);
  EXPECT_NOTHING(f);
}

// A hold: on a row that has one, the press is lifted, then the double tick
// and its action; on anything else the press stays, and the lift after it
// is no tap.
void test_a_long_press() {
  Fake f(40, true, false);
  State s;
  on(f, s, ev(T::Down, 100, rowY(1), 10));  // row 0 (the top bar is item 0): it holds
  on(f, s, ev(T::LongPress, 100, rowY(1), 520));
  TEST_ASSERT_EQUAL_INT32(-1, s.pressedItem);
  TEST_ASSERT_TRUE(s.on == Touch::List);
  EXPECT(f, "forget 1", "push 1", "forget 1", "push 1", "holdTick", "hold 0");
  on(f, s, ev(T::Release, 100, rowY(1), 700));
  TEST_ASSERT_TRUE(s.on == Touch::None);
  EXPECT_NOTHING(f);
  on(f, s, ev(T::Down, 100, rowY(2), 800));  // row 1: no hold
  on(f, s, ev(T::LongPress, 100, rowY(2), 1320));
  TEST_ASSERT_EQUAL_INT32(2, s.pressedItem);
  EXPECT(f, "forget 2", "push 2");
  on(f, s, ev(T::Release, 100, rowY(2), 1500));
  TEST_ASSERT_EQUAL_INT32(-1, s.pressedItem);
  EXPECT(f, "forget 2", "push 2");
  // A bar has none.
  on(f, s, ev(T::Down, 100, rowY(0), 1600));
  on(f, s, ev(T::LongPress, 100, rowY(0), 2120));
  TEST_ASSERT_EQUAL_INT32(0, s.pressedItem);
  // The touch dropped (a screen changed under the finger): the press goes.
  on(f, s, ev(T::Cancel, 100, rowY(0), 2200));
  TEST_ASSERT_EQUAL_INT32(-1, s.pressedItem);
  TEST_ASSERT_TRUE(s.on == Touch::None);
  TEST_ASSERT_FALSE(f.scroll.moving());
}

// The A-Z rail: a Down in its zone is the rail's (it stops a moving list on
// a row), a drag scrubs, a tap opens the jump grid; where the edge is not a
// rail the same Down is a row's.
void test_the_rail() {
  Fake f(200, false, false);
  f.rail = true;
  f.width = 284;
  State s;
  on(f, s, ev(T::Down, 300, rowY(1), 10));
  TEST_ASSERT_TRUE(s.on == Touch::Rail);
  TEST_ASSERT_EQUAL_INT32(-1, s.pressedItem);
  EXPECT(f, "railDown");
  on(f, s, ev(T::DragStart, 300, rowY(2), 40));
  on(f, s, ev(T::DragMove, 300, rowY(3), 60));
  EXPECT(f, "scrub 177", "scrub 219");
  on(f, s, ev(T::DragEnd, 300, rowY(3), 80));
  TEST_ASSERT_TRUE(s.on == Touch::None);
  EXPECT(f, "railLifted");
  // A tap: the tick, the rail at rest, the grid.
  on(f, s, ev(T::Down, 300, rowY(1), 100));
  on(f, s, ev(T::Tap, 300, rowY(1), 150));
  TEST_ASSERT_TRUE(s.on == Touch::None);
  EXPECT(f, "railDown", "tick", "railLifted", "railTap");
  // ... with nowhere to go: the rail at rest, no tick.
  f.jumpGrid = false;
  on(f, s, ev(T::Down, 300, rowY(1), 200));
  on(f, s, ev(T::Tap, 300, rowY(1), 250));
  EXPECT(f, "railDown", "railLifted");
  // It stops a moving list where it is, and the list settles on a row.
  f.scroll.fling(300, 1500.0f);
  f.scroll.update(400);
  on(f, s, ev(T::Down, 300, rowY(1), 400));
  TEST_ASSERT_TRUE(f.scroll.phase() != KineticScroll::Phase::Flinging);
  EXPECT(f, "railDown");
  on(f, s, ev(T::Cancel, 300, rowY(1), 450));
  EXPECT(f, "railLifted");
  f.scroll.jumpTo(0.0f);  // (at rest again, at the list's head)
  TEST_ASSERT_FALSE(f.scroll.moving());
  // A reading clamped at the screen's edge is in the zone.
  on(f, s, atEdge(ev(T::Down, 0, rowY(1), 500)));
  TEST_ASSERT_TRUE(s.on == Touch::Rail);
  on(f, s, ev(T::Release, 300, rowY(1), 550));
  f.did.clear();
  // Left of it: a row.
  on(f, s, ev(T::Down, 279, rowY(1), 600));
  TEST_ASSERT_TRUE(s.on == Touch::List);
  on(f, s, ev(T::Cancel, 279, rowY(1), 650));
  f.did.clear();
  // No rail (a scroll bar, or nothing): the same place is a row's.
  f.rail = false;
  on(f, s, ev(T::Down, 300, rowY(1), 700));
  TEST_ASSERT_TRUE(s.on == Touch::List);
  EXPECT(f, "forget 1", "push 1");
}

// A swipe up from the button strip: a drag of the list from where it came
// onto the glass, nothing pressed, not even at the rail.
void test_a_swipe_from_the_strip() {
  Fake f(200, false, false);
  f.rail = true;
  State s;
  InputEvent e = ev(T::DragStart, 300, 235, 10);
  e.fromStrip = true;
  on(f, s, e);
  TEST_ASSERT_TRUE(s.on == Touch::List);
  TEST_ASSERT_TRUE(s.dragged);
  TEST_ASSERT_FALSE(s.grabbed);
  TEST_ASSERT_EQUAL_INT32(-1, s.downItem);
  EXPECT_NOTHING(f);
  on(f, s, ev(T::DragMove, 300, 195, 40));
  TEST_ASSERT_EQUAL_INT32(40, f.offset());
  // (A press left standing by a touch that never ended is lifted by it.)
  State t;
  t.pressedItem = 3;
  on(f, t, e);
  TEST_ASSERT_EQUAL_INT32(-1, t.pressedItem);
  EXPECT(f, "forget 3", "push 3");
}

// A list with nothing in it: its empty state's buttons, if it has one.
void test_the_empty_states_buttons() {
  Fake f(0, false, false);
  State s;
  on(f, s, ev(T::Down, 100, 160, 10));
  on(f, s, ev(T::Tap, 100, 160, 50));
  TEST_ASSERT_TRUE(s.on == Touch::None);
  EXPECT_NOTHING(f);  // (no empty state: nothing to press)
  f.hasEmpty = true;
  on(f, s, ev(T::Down, 100, 160, 100));
  TEST_ASSERT_EQUAL_INT(0, s.emptyPressed);
  EXPECT(f, "drawEmpty");
  on(f, s, ev(T::Tap, 100, 160, 150));
  TEST_ASSERT_EQUAL_INT(-1, s.emptyPressed);
  EXPECT(f, "drawEmpty", "tick", "emptyAction 0");
  // Beside the buttons: nothing; a press dragged away, or dropped, is lifted.
  on(f, s, ev(T::Down, 100, 100, 200));
  on(f, s, ev(T::Tap, 100, 100, 250));
  EXPECT_NOTHING(f);
  on(f, s, ev(T::Down, 200, 160, 300));
  TEST_ASSERT_EQUAL_INT(1, s.emptyPressed);
  on(f, s, ev(T::DragStart, 200, 140, 330));
  TEST_ASSERT_EQUAL_INT(-1, s.emptyPressed);
  EXPECT(f, "drawEmpty", "drawEmpty");
  on(f, s, ev(T::DragEnd, 200, 100, 360));
  EXPECT_NOTHING(f);
  on(f, s, ev(T::Down, 200, 160, 400));
  on(f, s, ev(T::Cancel, 200, 160, 430));
  EXPECT(f, "drawEmpty", "drawEmpty");
  // A lead item makes it a list again (the empty line goes under it): the
  // buttons can't be pressed there.
  Fake g(0, true, false);
  g.hasEmpty = true;
  State t;
  on(g, t, ev(T::Down, 100, 160, 10));
  TEST_ASSERT_EQUAL_INT(-1, t.emptyPressed);
  TEST_ASSERT_TRUE(t.on == Touch::List);
}

// A list in its selecting mode: a tap ticks the row off and draws it again.
void test_a_tap_while_selecting() {
  Fake f(40, false, false);
  f.select = true;
  State s;
  on(f, s, ev(T::Down, 100, rowY(1), 10));
  on(f, s, ev(T::Tap, 100, rowY(1), 50));
  EXPECT(f, "forget 1", "push 1", "forget 1", "push 1", "tick", "tap 1", "refreshRow 1");
  TEST_ASSERT_EQUAL_INT32(-1, f.layout.expanded());
}

// The pressed look moves from one item to another, each drawn again once.
void test_the_pressed_look() {
  Fake f(40, false, false);
  State s;
  listtouch::press(s, 3, -1, f);
  EXPECT(f, "forget 3", "push 3");
  listtouch::press(s, 3, -1, f);
  EXPECT_NOTHING(f);
  listtouch::press(s, 5, -1, f);
  EXPECT(f, "forget 3", "push 3", "forget 5", "push 5");
  listtouch::press(s, 5, 1, f);  // (another button of the same bar: the bar once)
  EXPECT(f, "forget 5", "push 5");
  listtouch::press(s, -1, -1, f);
  EXPECT(f, "forget 5", "push 5");
  listtouch::press(s, -1, -1, f);
  EXPECT_NOTHING(f);
}

// On a page: no finger, nothing pressed.
void test_a_list_goes_onto_a_page() {
  State s;
  s.on = Touch::Rail;
  s.grabbed = true;
  s.dragged = true;
  s.pressedItem = 4;
  s.pressedButton = 1;
  s.pressedX = 200;
  s.downItem = 4;
  s.emptyPressed = 1;
  listtouch::attached(s);
  TEST_ASSERT_TRUE(s.on == Touch::None);
  TEST_ASSERT_FALSE(s.grabbed);
  TEST_ASSERT_EQUAL_INT32(-1, s.pressedItem);
  TEST_ASSERT_EQUAL_INT(-1, s.pressedButton);
  TEST_ASSERT_EQUAL_INT(-1, s.pressedX);
  TEST_ASSERT_EQUAL_INT32(-1, s.downItem);
  TEST_ASSERT_EQUAL_INT(-1, s.emptyPressed);
  TEST_ASSERT_TRUE(s.dragged);  // (the next Down's to say: a list at rest is not moving by it)
}

// A recount under a finger: a press stands only on an item that is still
// the one it was, and not on a data row from the first changed one on.
void test_a_recount_under_a_finger() {
  ListLayout from, to;
  from.set(10, true, false);  // item 0 the top bar, items 1.. rows 0..
  to.set(12, true, false);
  // Rows before the first changed one keep their press; from it on, not.
  TEST_ASSERT_TRUE(listtouch::pressKept(from, to, 3, 5, false));   // row 2
  TEST_ASSERT_TRUE(listtouch::pressKept(from, to, 5, 5, false));   // row 4
  TEST_ASSERT_FALSE(listtouch::pressKept(from, to, 6, 5, false));  // row 5
  TEST_ASSERT_TRUE(listtouch::pressKept(from, to, 6, 5, true));    // (the caller: each row is still the one it was)
  // The top bar is not a data row.
  TEST_ASSERT_TRUE(listtouch::pressKept(from, to, 0, 0, false));
  TEST_ASSERT_FALSE(listtouch::pressKept(from, to, -1, 0, true));
  // An item that became another (a lead row came on: every item moved one).
  ListLayout led;
  led.set(10, true, true);
  TEST_ASSERT_FALSE(listtouch::pressKept(from, led, 0, 100, true));  // the bar's place is the lead row's
  TEST_ASSERT_FALSE(listtouch::pressKept(from, led, 3, 100, true));  // row 2's place is row 1's
  // An item past the new list's end.
  ListLayout fewer;
  fewer.set(2, true, false);
  TEST_ASSERT_FALSE(listtouch::pressKept(from, fewer, 6, 100, true));
  // A row's open bar: a data row's too.
  ListLayout open = from;
  open.setExpanded(2, 0, kBand);
  ListLayout openTo = to;
  openTo.setExpanded(2, 0, kBand);
  TEST_ASSERT_TRUE(open.item(4).kind == Kind::InlineBar);
  TEST_ASSERT_TRUE(listtouch::pressKept(open, openTo, 4, 5, false));
  TEST_ASSERT_FALSE(listtouch::pressKept(open, openTo, 4, 2, false));
  // The touch after it.
  State s;
  s.pressedItem = 6;
  s.pressedButton = 0;
  s.downItem = 3;
  s.emptyPressed = 1;
  listtouch::recounted(s, from, to, 5, false);
  TEST_ASSERT_EQUAL_INT32(-1, s.pressedItem);
  TEST_ASSERT_EQUAL_INT(-1, s.pressedButton);
  TEST_ASSERT_EQUAL_INT32(3, s.downItem);
  TEST_ASSERT_EQUAL_INT(-1, s.emptyPressed);
  s.pressedItem = 3;
  s.pressedButton = 1;
  s.downItem = 8;
  listtouch::recounted(s, from, to, 5, false);
  TEST_ASSERT_EQUAL_INT32(3, s.pressedItem);
  TEST_ASSERT_EQUAL_INT(1, s.pressedButton);
  TEST_ASSERT_EQUAL_INT32(-1, s.downItem);
}

namespace {

// ---- as it was ----
//
// ui/ListView's setPressed(), tapItem(), buttonAt() and onEvent() as they
// stood before the rules moved to lib/core (main at 2b70f4d), line for line,
// over the same list: its members under their old names, and where the code
// reached for the glass, the scroll's map, the input layer or the source,
// the same call on the Fake. To hold the move to what it was.
struct Old {
  enum class TouchOn : uint8_t { None, List, Rail };
  Fake& f;
  TouchOn touchOn_ = TouchOn::None;
  int32_t pressedItem_ = -1;
  int pressedButton_ = -1;
  int pressedX_ = -1;
  int emptyPressed_ = -1;
  int32_t downItem_ = -1;
  bool dragged_ = false;
  bool grabbed_ = false;

  explicit Old(Fake& fake) : f(fake) {}

  int buttonAt(int x, int n) const {
    if (n <= 0) return -1;
    const int w = f.width;
    const int b = x * n / w;
    return b < 0 ? 0 : b >= n ? n - 1 : b;
  }

  void setPressed(int32_t item, int button) {
    const int32_t old = pressedItem_;
    const int oldButton = pressedButton_;
    pressedItem_ = item;
    pressedButton_ = button;
    auto redraw = [&](int32_t it) {
      if (it < 0) return;
      f.forgetItem(it);
      f.pushItem(it);
    };
    if (old != item || oldButton != button) {
      redraw(old);
      if (item != old) redraw(item);
    }
  }

  bool topRow(const ListLayout::Item& it) const { return it.kind == Kind::TopBar && f.topBarIsRow(); }
  bool sourceRow(const ListLayout::Item& it) const { return it.kind == Kind::TopRow || topRow(it); }

  void tapItem(int32_t item, const InputEvent& e) {
    if (item < 0) return;
    const ListLayout::Item it = f.layout.item(static_cast<uint32_t>(item));
    switch (it.kind) {
      case Kind::TopRow:
        f.tapTick();
        f.leadRowTap(e.x, e.atRightEdge());
        break;
      case Kind::TopBar:
        if (topRow(it)) {
          f.tapTick();
          f.topRowTap(e.x, e.atRightEdge());
          break;
        }
        [[fallthrough]];
      case Kind::InlineBar: {
        const int n = f.actions(it.row);
        int b = buttonAt(e.x, n);
        if (e.atRightEdge()) b = n - 1;
        if (b >= 0) {
          f.tapTick();
          f.action(it.row, b);
        }
        break;
      }
      case Kind::Row: {
        const auto row = static_cast<uint32_t>(it.row);
        if (!f.pressable(row)) break;
        f.tapTick();
        if (f.selecting()) {
          f.tap(row);
          f.refreshRow(row);
          break;
        }
        if (f.tapAt(row, e.x, e.atRightEdge())) {
          f.setExpanded(f.layout.expanded() == it.row ? -1 : it.row);
        }
        break;
      }
      default:
        break;
    }
  }

  void onEvent(const InputEvent& e) {
    if (f.layout.rows() == 0 && f.layout.itemCount() == 0) {
      int b = -1;
      if (!f.emptyButton(e, b)) return;
      if (e.type == T::Down) {
        emptyPressed_ = b;
        if (b >= 0) f.drawEmpty();
      } else if (e.type == T::Tap) {
        const int was = emptyPressed_;
        emptyPressed_ = -1;
        if (was >= 0) {
          f.drawEmpty();
          f.tapTick();
          f.emptyAction(was);
        }
      } else if (e.type == T::DragStart || e.type == T::Release || e.type == T::Cancel) {
        if (emptyPressed_ >= 0) {
          emptyPressed_ = -1;
          f.drawEmpty();
        }
      }
      return;
    }
    if (e.type == T::DragStart && e.fromStrip) {
      touchOn_ = TouchOn::List;
      dragged_ = true;
      grabbed_ = false;
      downItem_ = -1;
      if (pressedItem_ >= 0) setPressed(-1, -1);
      f.scroll.press(e.ms, e.y);
      return;
    }
    if (e.type == T::Down) {
      if (f.onRail(e)) {
        touchOn_ = TouchOn::Rail;
        f.railDown(e.ms);
        if (f.scroll.moving()) {
          f.scroll.press(e.ms, e.y);
          f.scroll.release(e.ms, 0.0f);
        }
        return;
      }
      const bool wasMoving = f.scroll.moving();
      touchOn_ = TouchOn::List;
      dragged_ = wasMoving;
      grabbed_ = wasMoving;
      if (wasMoving) f.grab();
      f.scroll.press(e.ms, e.y);
      downItem_ = !wasMoving ? f.itemUnder(e) : -1;
      pressedX_ = e.atRightEdge() ? 320 - 1 : e.x;
      if (downItem_ >= 0) {
        const ListLayout::Item it = f.layout.item(static_cast<uint32_t>(downItem_));
        if (it.kind == Kind::Row &&
            (!f.pressable(static_cast<uint32_t>(it.row)) || f.inert(static_cast<uint32_t>(it.row)))) {
          return;
        }
        int button = -1;
        if (it.kind != Kind::Row && !sourceRow(it)) {
          button = e.atRightEdge() ? f.actions(it.row) - 1 : buttonAt(e.x, f.actions(it.row));
        }
        setPressed(downItem_, button);
      }
      return;
    }
    const bool ends = e.type == T::Tap || e.type == T::Release || e.type == T::DragEnd || e.type == T::Cancel;
    if (touchOn_ == TouchOn::Rail) {
      if (e.type == T::DragStart || e.type == T::DragMove) f.scrub(e.ms, e.y);
      if (e.type == T::Tap && f.railTaps()) {
        f.tapTick();
        touchOn_ = TouchOn::None;
        f.railLifted();
        f.railTap();
        return;
      }
      if (ends) {
        touchOn_ = TouchOn::None;
        f.railLifted();
      }
      return;
    }
    if (touchOn_ != TouchOn::List) return;
    switch (e.type) {
      case T::DragStart:
      case T::DragMove:
        dragged_ = true;
        grabbed_ = false;
        if (pressedItem_ >= 0) setPressed(-1, -1);
        f.scroll.drag(e.ms, e.y);
        break;
      case T::DragEnd:
        f.scroll.release(e.ms, -e.vy);
        break;
      case T::Tap: {
        f.scroll.release(e.ms, 0.0f);
        const int32_t item = pressedItem_;
        if (item >= 0 && f.hasSprites() && f.layout.item(static_cast<uint32_t>(item)).kind == Kind::TopRow) {
          pressedItem_ = -1;
          pressedButton_ = -1;
          f.forgetItem(item);
          tapItem(item, e);
          if (!f.hasSprites()) break;
          bool drawn = f.rendered(item);
          if (!drawn) f.pushItem(item);
          break;
        }
        setPressed(-1, -1);
        if (item >= 0) {
          tapItem(item, e);
        } else if (downItem_ >= 0 && !dragged_) {
          const ListLayout::Item it = f.layout.item(static_cast<uint32_t>(downItem_));
          if (it.kind == Kind::Row && f.inert(static_cast<uint32_t>(it.row))) {
            f.inertTap(static_cast<uint32_t>(it.row));
          }
        }
        break;
      }
      case T::LongPress: {
        const int32_t item = pressedItem_;
        if (item < 0) break;
        const ListLayout::Item it = f.layout.item(static_cast<uint32_t>(item));
        if (it.kind != Kind::Row || !f.holds(static_cast<uint32_t>(it.row))) break;
        setPressed(-1, -1);
        f.holdTick();
        f.hold(static_cast<uint32_t>(it.row));
        break;
      }
      case T::Release:
      case T::Cancel:
        setPressed(-1, -1);
        f.scroll.release(e.ms, 0.0f);
        break;
      default:
        break;
    }
    if (ends) {
      touchOn_ = TouchOn::None;
      grabbed_ = false;
    }
  }
};

// A small generator of its own (the same numbers on every machine).
struct Rng {
  uint32_t s;
  uint32_t next() {
    s = s * 1664525u + 1013904223u;
    return s >> 8;
  }
  int below(int n) { return static_cast<int>(next() % static_cast<uint32_t>(n)); }
  bool one(int in) { return below(in) == 0; }
};

}  // namespace

// The rules against the code as it was: 400 lists of every shape, 300 events
// each, the glass's events in orders a finger gives and orders it never
// does, the list flung, its frame behind, its page changing under a tap.
// After every event: the same things done in the same order, the same touch,
// the same scroll.
void test_as_it_was_in_the_list() {
  long events = 0, acts = 0;
  for (uint32_t seed = 1; seed <= 400; ++seed) {
    Rng r{seed * 2654435761u};
    const uint32_t rows = r.one(8) ? 0u : static_cast<uint32_t>(1 + r.below(r.one(2) ? 6 : 60));
    const bool topBar = r.one(3), topRow = r.one(4);
    Fake a(rows, topBar, topRow), b(rows, topBar, topRow);
    auto both = [&](void (*set)(Fake&, int), int v) {
      set(a, v);
      set(b, v);
    };
    both([](Fake& f, int v) { f.rail = v != 0; f.width = v ? 284 : 320; }, r.one(2));
    both([](Fake& f, int v) { f.hasEmpty = v != 0; }, r.one(2));
    both([](Fake& f, int v) { f.barIsRow = v != 0; }, r.one(3));
    both([](Fake& f, int v) { f.barButtons = v; }, r.below(4));
    Old old(a);
    State s;
    uint32_t ms = 0;
    for (int n = 0; n < 300; ++n) {
      ms += static_cast<uint32_t>(1 + r.below(40));
      // What the page and the list do between two events.
      if (r.one(6)) both([](Fake& f, int v) { f.behind = v != 0; }, r.one(3));
      if (r.one(9)) both([](Fake& f, int v) { f.select = v != 0; }, r.one(2));
      if (r.one(9)) both([](Fake& f, int v) { f.jumpGrid = v != 0; }, r.one(2));
      if (r.one(9)) both([](Fake& f, int v) { f.tapDetaches = v != 0; }, r.one(4));
      if (r.one(9)) both([](Fake& f, int v) { f.tapRedraws = v != 0; }, r.one(2));
      if (r.one(12)) both([](Fake& f, int v) { f.sprites = v != 0; }, !r.one(4));
      if (r.one(10)) {
        const int v = r.below(3000) - 1500;
        a.scroll.fling(ms, static_cast<float>(v));
        b.scroll.fling(ms, static_cast<float>(v));
      }
      a.scroll.update(ms);
      b.scroll.update(ms);
      static const T kinds[] = {T::Down, T::Down, T::Tap, T::Tap, T::LongPress, T::Release, T::DragStart,
                                T::DragMove, T::DragMove, T::DragEnd, T::Fling, T::Cancel, T::None};
      InputEvent e = ev(kinds[r.below(13)], r.below(320), kTop + r.below(kBand), ms);
      if (r.one(7)) e = atEdge(e);
      if (e.type == T::DragStart && r.one(4)) e.fromStrip = true;
      e.vy = static_cast<float>(r.below(4000) - 2000);
      old.onEvent(e);
      on(b, s, e);
      ++events;
      acts += static_cast<long>(b.did.size());
      // The same things done, in the same order.
      std::string was, is;
      for (const std::string& t : a.did) was += t + "; ";
      for (const std::string& t : b.did) is += t + "; ";
      if (was != is) {
        char where[80];
        snprintf(where, sizeof(where), "seed %lu, event %d (%s)", static_cast<unsigned long>(seed), n,
                 InputEvent::name(e.type));
        TEST_MESSAGE(where);
      }
      TEST_ASSERT_EQUAL_STRING(was.c_str(), is.c_str());
      a.did.clear();
      b.did.clear();
      // The same touch.
      TEST_ASSERT_EQUAL_INT(static_cast<int>(old.touchOn_), static_cast<int>(s.on));
      TEST_ASSERT_EQUAL_INT32(old.pressedItem_, s.pressedItem);
      TEST_ASSERT_EQUAL_INT(old.pressedButton_, s.pressedButton);
      TEST_ASSERT_EQUAL_INT(old.pressedX_, s.pressedX);
      TEST_ASSERT_EQUAL_INT(old.emptyPressed_, s.emptyPressed);
      TEST_ASSERT_EQUAL_INT32(old.downItem_, s.downItem);
      TEST_ASSERT_EQUAL(old.dragged_, s.dragged);
      TEST_ASSERT_EQUAL(old.grabbed_, s.grabbed);
      // The same scroll, the same list.
      TEST_ASSERT_TRUE(a.scroll.phase() == b.scroll.phase());
      TEST_ASSERT_EQUAL_FLOAT(a.scroll.offset(), b.scroll.offset());
      TEST_ASSERT_EQUAL_INT32(a.layout.expanded(), b.layout.expanded());
      TEST_ASSERT_EQUAL(a.sprites, b.sprites);
    }
  }
  char line[120];
  snprintf(line, sizeof(line), "%ld events on 400 lists, %ld things done: the same, in the same order", events, acts);
  TEST_MESSAGE(line);
  // (The lists were touched: the test is not of two idle lists.)
  TEST_ASSERT_TRUE(acts > 20000);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_a_tap_on_a_row);
  RUN_TEST(test_a_tap_that_opens_a_rows_bar);
  RUN_TEST(test_dividers_and_inert_rows);
  RUN_TEST(test_a_bars_buttons);
  RUN_TEST(test_the_sources_own_rows);
  RUN_TEST(test_a_finger_that_catches_a_moving_list);
  RUN_TEST(test_a_drag);
  RUN_TEST(test_a_long_press);
  RUN_TEST(test_the_rail);
  RUN_TEST(test_a_swipe_from_the_strip);
  RUN_TEST(test_the_empty_states_buttons);
  RUN_TEST(test_a_tap_while_selecting);
  RUN_TEST(test_the_pressed_look);
  RUN_TEST(test_a_list_goes_onto_a_page);
  RUN_TEST(test_a_recount_under_a_finger);
  RUN_TEST(test_as_it_was_in_the_list);
  return UNITY_END();
}
