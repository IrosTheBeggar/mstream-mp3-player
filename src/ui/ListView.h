// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <M5GFX.h>

#include <cstdint>

#include "InputEvent.h"
#include "KineticScroll.h"
#include "ListBand.h"
#include "ListFrames.h"
#include "ListStage.h"
#include "ListTouch.h"
#include "ListLayout.h"
#include "NavModel.h"
#include "RowSlots.h"
#include "ScrubLetter.h"
#include "ScrubPacer.h"
#include "UiStrings.h"
#include "ui/EmptyState.h"
#include "ui/Fonts.h"
#include "ui/Icons.h"
#include "ui/Input.h"
#include "ui/ListScroller.h"

namespace ui {
class PanelScan;
}

// The list every list screen is (the tab bar spec §6.3): virtualised rows
// in the band y 72-239, scrolled by the LCD's hardware vertical scroll
// (ListScroller: the user found it "much smoother"), with inertia
// (KineticScroll, flings capped at 2,000 px/s) and a frame every refresh
// of the panel, timed to its scan (PanelScan, lib/core ScanSync: 71.5 a
// second on the Core2, each put where the scan doesn't see it half drawn;
// on the Ui's frame clock, 60 a second, where the scan can't be read). Only
// the rows on screen exist, as six PSRAM row sprites (320 x 42, 27 KB
// each, in the block reserved at boot in the PSRAM's fast half:
// ui/HotMem); a move pushes only the newly exposed lines. Which sprite a
// row takes, which rows keep theirs and which is rendered ahead of a move or
// beside a resting list are lib/core's rules (RowSlots, host-tested): the
// list hands in its table and carries out what comes back.
//
// A list is a Source: a row count and a row renderer (drawRow() paints row
// i into a 320 x 42 sprite; the standard pieces below make the 1- and
// 2-line rows, the number column, the initial disc, the 40 x 40 thumbnail
// slot and the chevron), plus what its rows do:
//
//   - tap: the source acts (opens something), or asks for the row's inline
//     action bar: a 42 px bar of up to three buttons (Play / Play next /
//     + Queue) opens under the row; tapping the row again, or another row,
//     closes it (ListLayout keeps what's on screen steady);
//   - a top bar: the same buttons as the list's first item (a container's
//     own Play / Play next / + Queue), or a row of the source's own in its
//     place (topBarIsRow(): the Albums list's mood filters);
//   - a top row: a row of the source's own ahead of the top bar (leadRow():
//     Most played's tray, LISTENING-STATS.md 7.2 item 1);
//   - inert rows: no control, but a tap says why (the stats hub's disabled
//     rows, 7.2 item 2);
//   - long press: the source's (a sheet, or selection mode), on rows it
//     holds(); a long press on anything else ends as a tap when it lifts;
//   - selection mode: a checkbox on every row, taps toggle;
//   - the right edge: an A-Z rail on long alphabetical lists (over ~30
//     rows), a thin scrollbar on other lists longer than the band. Both sit
//     inside the scrolled band, which moved them with every frame (the
//     user's "the scroll bar on the right jitters when swiping"): they are
//     hidden while the list moves (their column cleared once, the rows then
//     pushed full width over it), and drawn again when it settles, or at
//     once when a finger lands on the rail (x 280 to the edge). A drag on it
//     scrubs (a tick per new letter); a tap opens the jump grid (the
//     RailHost's: the Ui's overlay). Every position a scrub asks for is a
//     jump, the band drawn whole (35-50 ms on the device, 80-100 with an
//     MP3 playing: a 695-artist list moves five rows a pixel of finger), so
//     rows drawn under the finger trail it. Where there is room for it, a
//     scrub's letter takes the band instead (lib/core ScrubLetter;
//     letterTake() .. letterLoad()): the rows are off the glass, the letter
//     the finger is at stands on a card in their middle, the thumb follows
//     the finger at the frame clock's word, and the rows of where the
//     finger leaves the rail come back together at its lift, made ready
//     under the letter if it paused there. The touch is a slider's then
//     (TouchRecognizer::slide()): a drag after a moment's small move or a
//     moment's rest, no 12 px to cross first. Without the letter (a band
//     too short for it, console uirl0) the band is drawn under the finger,
//     a row a loop pass (bandStep(): 8-15 ms a row), and between two rows
//     the loop reads the finger and draws the thumb and its letter where it
//     is now (the rows of the rail the thumb left and takes: under a
//     millisecond), in every pass where the finger moved on
//     (listband::thumbFirst()); the next band starts when this one is done.
//     (Until 0.14.0 a band was one 47-100 ms stand of the loop and the next
//     waited 60 ms: 5-7 bands and 10-19 thumbs a second.) While a finger is
//     on the rail (railTouch()) the card worker is held as for a moving
//     list (Ui::listMoving()): no cover, no slice of the walk or the scan
//     reads the card under the scrub; but under a letter whose finger rests
//     it loads the covers of the rows made ready (letterWaits()).
//
// A move is drawn in steps of at most kMaxStep lines a frame, the hardware
// scroll's one-hold step: a finger faster than that (over ~6,000 px/s at a
// frame a refresh; only flings are capped, at 2,000 px/s: 28 lines a
// frame) would make a frame of a full redraw (35-50 ms on the device);
// instead the list trails the finger by a frame or two and catches up when
// it slows. Jumps (a scroll to a row, the rail, a page's first frame)
// still draw at once.
//
// The band is y 72-239 (kHeight), or shorter (setHeight(): the Queue's
// selection mode keeps y 198-239 for its bar; the LCD's scroll band ends
// above it, so the bar stays put while the list scrolls).
//
// An empty list shows its source's empty state (ui/EmptyState: "Your
// queue is empty" with its buttons), or a line of text (under lead items
// that are rows, always the line, below them: listlayout::emptyLine()), or
// a body the source draws itself (drawBody(): Last 7 days, 7.2 item 6).
//
// Rows that change under an open page without the whole band drawn again
// in one pass (a stats shelf's rows arriving from its ask, a tray tap: 7.2
// item 4) go through recountStaged(): one stale item a frame at a still
// pass.
//
// Each page's scroll position and expanded row are kept in its nav entry
// (NavModel::PageRef): attach() restores them, detach() saves them (not
// while the source's rows are pending: 7.2, its place kept for them).
// Presses highlight at once (the Down), act on the Tap (with the tap tick);
// a drag never taps, nor does a press that stops a moving list: that one
// takes hold of it, and drags it as soon as the finger moves (no slop first,
// no long press: Input::grab()), the rail and the scroll bar still hidden.
// Loop task only.
namespace ui {

class ListView : private ListScroller::Painter {
public:
  static constexpr int kTop = 72;
  static constexpr int kHeight = 168;
  static constexpr int kSlots = rowslots::kSlots;
  // Moves of up to this many lines are one bus hold of new lines (2 rows,
  // the scroll lab's setting); more is a full redraw in place.
  static constexpr int kMaxStep = 2 * 42;
  // (A long alphabetical list gets the A-Z rail: listlayout::edgeOf(), over
  // listlayout::kRailMinRows rows.)

  // What a row renderer gets: the sprite (cleared to `bg`), and the
  // columns: content from x to right (a checkbox before x in selection
  // mode, the rail's column after right). `pressX`: where the finger is
  // on a pressed row (a row with buttons of its own highlights the one
  // under it), -1 otherwise.
  struct Row {
    M5Canvas& c;
    uint32_t row;
    int x;
    int right;
    uint16_t bg;
    bool pressed;
    bool expanded;
    bool selected;
    int pressX;
  };
  enum class Tap : uint8_t { Handled, Expand };

  // Rows of the source's own above its data rows (Source::headRows()): the
  // top bar as a row, a lead row.
  class HeadRows {
  public:
    // The top bar is a row instead (docs/MOOD-FILTERS.md 7.6: the Albums
    // list's filters): drawTopRow() paints it and a tap on it goes to
    // onTopRowTap(); actions(-1) is never asked. It scrolls with the list
    // and presses like a row (no buttons, no hold, no checkbox), and with
    // no data rows under it, emptyText() shows below it (the line only).
    virtual bool topBarIsRow() { return false; }
    // As drawRow(): the row's own look over `bg`, the divider drawn after
    // (r.row is 0 and means nothing; r.pressX is the finger).
    virtual void drawTopRow(Row& r) { (void)r; }
    // A tap on it at x (`rightEdge`: a reading clamped at the screen's
    // edge), after the tap tick. Where on it says what it does.
    virtual void onTopRowTap(int x, bool rightEdge) {
      (void)x;
      (void)rightEdge;
    }
    // A row of the source's own ahead of the top bar (ListLayout's
    // Kind::TopRow, LISTENING-STATS.md 7.2 item 1: Most played's tray, over
    // its top bar), beside the top bar as a row above (which stays: the
    // Albums list's filters). It is item 0 when there is one. drawLeadRow()
    // paints it as drawTopRow() does that one (over a row's press look, the
    // divider drawn after; a cell of its own lit instead is the source's,
    // as the filters' cross is), and a tap on it goes to onLeadRowTap(),
    // after the tap tick. Its lift pushes nothing first: a tap that moves
    // its picture draws it again (refreshTopRow()), else the list pushes
    // it unpressed after the tap (one push a tap, 7.10). It scrolls with
    // the list and presses whole (no buttons, no hold, no checkbox); with
    // no data rows under it, the empty line shows below it (the line only).
    virtual bool leadRow() { return false; }
    virtual void drawLeadRow(Row& r) { (void)r; }
    virtual void onLeadRowTap(int x, bool rightEdge) {
      (void)x;
      (void)rightEdge;
    }

  protected:
    ~HeadRows() = default;
  };

  // Rows sorted by name (Source::rail()): the A-Z rail on a long list, with
  // each row's letter, and the jump grid.
  class Rail {
  public:
    // The rail's rows: the first railRows() rows are sorted by name (the
    // rest, a folder's files after its folders, aren't in the jump grid).
    // 0: no rail now.
    virtual uint32_t railRows() = 0;
    // A rail row's letter.
    virtual char railKey(uint32_t row) = 0;
    // The sorted name of a rail row (the jump grid's keys).
    virtual const char* railName(uint32_t row) = 0;
    // What the jump grid says it jumps in ("Artists").
    virtual const char* jumpTitle() = 0;
    // The rows on screen still wait for something of theirs (an album's
    // cover on its way from the card): a scrub's letter stays over them
    // a little longer for it (scrubletter::lift()).
    virtual bool rowsLoading() { return false; }

  protected:
    ~Rail() = default;
  };

  // Selection mode (Source::selection()): every row with a checkbox, and a
  // tap toggles it.
  class Selection {
  public:
    virtual bool selecting() = 0;
    virtual bool selected(uint32_t row) = 0;

  protected:
    ~Selection() = default;
  };

  // What a list shows, and what a touch on it does. The parts only some
  // lists have are interfaces of their own, handed out here (nullptr: the
  // list has none): headRows(), rail(), selection().
  class Source {
  public:
    virtual uint32_t rows() = 0;
    virtual void drawRow(Row& r) = 0;
    virtual uint16_t accent() = 0;
    // A top bar (item 0) with actions(-1, ...).
    virtual bool topBar() { return false; }
    virtual HeadRows* headRows() { return nullptr; }
    virtual Rail* rail() { return nullptr; }
    virtual Selection* selection() { return nullptr; }
    // The buttons of the top bar (row -1) or of row's inline bar: up to 3
    // labels, the first is the primary. Returns how many.
    virtual int actions(int32_t row, const char* labels[3]) {
      (void)row;
      (void)labels;
      return 0;
    }
    virtual void onAction(int32_t row, int action) {
      (void)row;
      (void)action;
    }
    // A tap on a row: act (Handled) or open its inline bar (Expand). In
    // selection mode: toggle it (the list redraws the row).
    virtual Tap onTap(uint32_t row) {
      (void)row;
      return Tap::Handled;
    }
    // The same, with where on the row it was tapped (a row with buttons of
    // its own: the Output card's). `rightEdge`: a reading clamped at the
    // screen's edge. Default: onTap().
    virtual Tap onTapAt(uint32_t row, int x, bool rightEdge) {
      (void)x;
      (void)rightEdge;
      return onTap(row);
    }
    // The empty list's state (the disc, the title, the buttons); false:
    // just emptyText().
    virtual bool emptyState(EmptyState& e) {
      (void)e;
      return false;
    }
    // A tap on its button `i`.
    virtual void onEmptyAction(int i) { (void)i; }
    // Whether a long press on the row does something (onHold): only then
    // is it a hold (the double tick); else it ends as a tap.
    virtual bool holds(uint32_t row) {
      (void)row;
      return false;
    }
    // Whether the row is a control at all: false (a "Disc 2" divider) and a
    // touch on it neither highlights it nor ticks, and a tap or a hold
    // there does nothing (the list still scrolls from it).
    virtual bool pressable(uint32_t row) {
      (void)row;
      return true;
    }
    // A row that is no control but says why when tapped (7.2 item 2: the
    // stats hub's disabled rows). A touch on it neither highlights it nor
    // ticks, and a tap there with the list still at the touch (not one that
    // stopped a moving list, nor a drag) calls onInertTap() with no tick:
    // its buzz and toast are the source's. The list still scrolls from it.
    virtual bool inert(uint32_t row) {
      (void)row;
      return false;
    }
    virtual void onInertTap(uint32_t row) { (void)row; }
    virtual void onHold(uint32_t row) { (void)row; }
    // Shown in the band when there are no rows.
    virtual const char* emptyText() { return uistr::tr(uistr::S::library_empty_nothing); }
    // The rows aren't here yet (a stats shelf before its visit's ask lands:
    // 7.2). The list shows none, and the page's place stays in its ref as it
    // was (no saveRef(): a 0-row scroll written over it would lose it), for
    // the rows' arrival to put back (listlayout::arrival(), recountStaged()).
    virtual bool pending() { return false; }
    // A page with no items drawing a body of its own where the empty state
    // draws (7.2 item 6: Last 7 days): into `c` (the shared strip, 320 x 56)
    // and pushed (gfx::push()), strip by strip, every line of the band from
    // screen line y0, h lines. True: drawn. The band isn't filled under it
    // first (its push pays for its own strips alone), so it must cover the
    // band whole. False: none (the empty state, or the line).
    virtual bool drawBody(M5Canvas& c, int y0, int h) {
      (void)c;
      (void)y0;
      (void)h;
      return false;
    }
    // The row holds what plays now (opened from Now Playing): tinted.
    virtual bool tinted(uint32_t row) {
      (void)row;
      return false;
    }

  protected:
    ~Source() = default;
  };

  // A tap on the A-Z rail: the jump grid (the Ui opens it).
  class RailHost {
  public:
    virtual void onRailTap() = 0;

  protected:
    ~RailHost() = default;
  };

  // The row sprites and the rail's (PSRAM). False: no memory.
  bool begin(ListScroller& scroller, Input& input);
  // The band's height (kHeight, or less: y 72 to 72 + h). The Ui sets the
  // LCD's scroll band to match first.
  void setHeight(int h);
  int height() const { return height_; }
  void setRailHost(RailHost* host) { railHost_ = host; }
  Source* source() const { return src_; }

  // Shows `src`, where its page was (ref's scrollPx, or `defaultOffset` the
  // first time; its expanded row). The band is redrawn at the next frame.
  void attach(Source* src, NavModel::PageRef* ref, int32_t defaultOffset = 0);
  // Saves the place into the page's ref; the list shows nothing after.
  void detach();
  bool attached() const { return src_ != nullptr; }

  // The rows changed (count, content): the band is redrawn in place.
  void reload();
  // Every row is drawn again (the playing track moved, selection mode).
  void refreshAll();
  // One row's look changed: drawn again in place.
  void refreshRow(uint32_t row);
  // Item 0's look changed, a lead item (the tray's picked cell, the entry
  // row's line: 7.2 item 3): drawn again in place, as refreshRow() draws a
  // data row.
  void refreshTopRow();
  // The rows changed under the page, drawn again without the whole band in
  // one pass (35-50 ms idle, 80-100 with an MP3), as reload() draws it
  // (7.2 item 4 as decided: a shelf's rows arriving from its ask, a tray
  // tap's window, the hub's Try again row). The layout is set again from
  // the source (its lead items with it), the edge by listlayout::edgeOf()
  // (the scrollbar's 312 px and the A-Z rail's 284 included), and what that
  // leaves stale on screen (listlayout::staging()) is pushed one item a
  // frame at a still pass: no finger on the list or the rail, the list not
  // moving (and no modal: update() doesn't run under one). The list is
  // animating() until then, so the passes come at the frame cadence. A bar
  // opened or closed meanwhile, an overlay gone, a jump: the band is drawn
  // whole by them, and nothing is owed after. A recount before the last
  // one's items are all pushed keeps them owed too. (7.2's "no bar or sheet
  // open": a bar the listener opens or folds ends the staging, as above,
  // and a bar up when the recount comes is the caller's: see `expanded`.)
  //   `target`: where the list stands after: arrival()'s offset at a
  //   landing, kShowPlaying resolved by the caller (playingRow()); below 0,
  //   where it stands now. Clamped to the new items, and ignored while the
  //   list moves (a finger, a fling: it stays with them). How it gets there
  //   is listlayout::wayOf()'s: in place, one move of up to kMaxStep, or
  //   further the band in place there a row a pass (as a scrub's jump).
  //   `expanded`: the row whose bar is open after (-1: none; arrival()
  //   keeps it only within a visit, where the landing found 0 rows drawn,
  //   so no bar up: the one it puts back is staged with the rows). A
  //   caller doesn't keep a bar that is up over rows it changes (a tray
  //   tap: -1, the bar folds and its lines are staged with the rest), or
  //   it recounts once the bar is closed: the pushes aren't held for a bar
  //   (they would leave old pictures over the new rows a tap acts on, and
  //   animating() true, the passes at the frame cadence, for as long as the
  //   bar stays open; Ui::listMoving() counts staged pushes alone as no
  //   motion: stagingOnly()).
  //   `changedRow`: the first row whose picture may differ (0: all, at an
  //   arrival or a tray tap; the old row count: only the new ones).
  //   `leadChanged`: item 0, a lead item, looks different (the tray's
  //   30-day cell reading "16 days" at a landing); else it stays as drawn.
  //   `keepPresses`: every row is still the row it was, only its texts
  //   moved (the stats hub's lines at a phase or a landing, its rows' kinds
  //   the same): a finger on an item of the same kind and row keeps its
  //   press, whatever `changedRow` restages.
  // A finger on an item that changed no longer presses it (its tap would
  // act on a row the listener didn't pick). With nothing on screen to keep
  // (the first frame owed, the screen dark, a band under way: a scrub's, or
  // a recount's own a row a pass) it is a reload(): the next frame draws
  // the band whole anyway. So a second recount inside a recount's band
  // (4-5 passes, the band at a kept scroll) costs one whole-band draw; no
  // planned caller makes one (at a landing at 420 the tray is off screen).
  void recountStaged(int32_t target = -1, int32_t expanded = -1, uint32_t changedRow = 0, bool leadChanged = false,
                     bool keepPresses = false);
  // Jumps (no animation).
  void scrollTo(int32_t offset);
  void scrollToRow(uint32_t row);  // that row at the top (as far as the list goes)
  void revealRow(uint32_t row);    // that row on screen, moving as little as possible
  void collapse();
  // Something else drew over the band: all of it is drawn again.
  void invalidate();
  // The same, from the rows as they were rendered (an overlay went: no
  // row changed, so no row is rendered again, only pushed; the render of
  // 4-5 rows is ~25-30 ms, the push alone ~23).
  void redraw();
  // Pushes the (w x h) rectangle of `c` at (sx, sy) onto data row `row`
  // at (x, y) of the row's sprite, where the row shows now: a small live
  // piece (a spinner) without the whole row rendered and pushed again
  // (~11 ms). False, nothing pushed: the row isn't on screen, or the band
  // isn't drawn (the next frame draws the row whole).
  bool pushOnRow(uint32_t row, M5Canvas& c, int sx, int sy, int w, int h, int x, int y);
  // The data row a finger presses (-1: none): a piece pushed onto it
  // would show the row's resting look.
  int32_t pressedRow() const;
  // The data rows the row sprites hold now, on screen or kept beside the
  // band (rendered ahead, a resting list's neighbours): up to kSlots of
  // them into `rows`. Returns how many.
  int heldRows(uint32_t rows[kSlots]) const;
  // A small picture on a data row changed (its cover arrived): `paint`
  // draws it into the row's sprite if one holds the row, and what shows of
  // its rectangle (w x h at x, y of the row) is pushed alone, as
  // pushOnRow(). A row held off screen is painted and not pushed: it comes
  // on with the picture. False: no sprite holds the row (it is rendered
  // whole, with the picture, when it next comes on). (MEASURED on the
  // Albums list: the loop's covers step took 9.3 ms at most with the row
  // rendered and pushed whole for a cover, 1.7 ms so.)
  bool patchRow(uint32_t row, int x, int y, int w, int h, void (*paint)(M5Canvas& sprite, void* ctx), void* ctx);
  // The empty state changed (its buttons, a press): drawn again.
  void redrawEmpty() { if (src_ && layout_.rows() == 0) drawEmpty(); }

  // Every loop pass while the page is up. `frameDue`: a frame may be drawn
  // (the UI's frame clock); `wholeRows`: the audio is short of time, move
  // in whole rows (ScrollGovernor). True if a frame was drawn (or a row of
  // a scrub's band: lastFrame().kind).
  bool update(uint32_t nowMs, bool frameDue, bool wholeRows);
  // The panel's scan (ui/PanelScan; nullptr: none): a moving list's
  // frames then go by it (lib/core ScanSync): each move's rows rendered
  // first, its bus hold started where the scan doesn't see it half done,
  // a frame every refresh (71.5 a second on the Core2), a fling drawn
  // where it will be when the frame shows; a frame the loop comes too
  // late for is drawn at once (a tear, the pace kept). Without it, or
  // when it can't be read: on the Ui's frame clock, as before. A scrub's
  // frames (the rail up) and full redraws never wait for it. A row drawn
  // again where it shows (a press, a cover that landed, a recount's row,
  // pushOnRow()'s piece) goes by it too, as one picture (PanelScan's
  // Whole): begun where the scan won't show it half written, in one bus
  // hold above the decoder; under a list that moves, held so but begun at
  // once (the next frame's own window comes first).
  void setScan(PanelScan* scan);
  // Console uiv0 / uiv1: the scan ignored / followed (to compare by eye).
  void setScanSync(bool on) { scanOn_ = on; }
  bool scanSync() const { return scanOn_; }
  // What became of the moves since the last take (the Ui's motion report).
  struct ScanStats {
    uint32_t frames = 0;    // drawn in their window
    uint32_t late = 0;      // drawn after it closed (the loop came late: a tear, the pace kept)
    uint32_t unsynced = 0;  // moves drawn without the scan (the rail up, uiv0, no panel answer)
    uint32_t early = 0;     // steps too big for their strip to stay behind the scan
    uint32_t inBand = 0;    // the address went out with the scan inside the band (a tear)
    // The scan when the address went out, in lines past the band's last
    // row: up to (lines - height) it is outside the band.
    int16_t phaseMin = INT16_MAX, phaseMax = -1;
  };
  ScanStats takeScanStats() {
    const ScanStats s = scanStats_;
    scanStats_ = ScanStats{};
    return s;
  }
  // What a pushed line and a rendered row cost now (us), learnt from the
  // frames themselves; for 'ui'.
  uint32_t lineUs() const { return lineUs_; }
  uint32_t rowUs() const { return rowUs_; }
  // The memory begin() takes from the block reserved at boot (ui/HotMem).
  static size_t hotBytes();
  // Moving, or owing a frame (or a recount's stale items: recountStaged()):
  // the UI keeps its frame cadence.
  bool animating() const;
  // Animating for a recount's stale items alone, the list itself still: no
  // motion of the list's (Ui::trackMotion() logs no "[ui] scroll" line for
  // pushes in place, and Ui::listMoving() holds no card work for them).
  bool stagingOnly() const;
  // A scrub's letter stands over the band and its rows may load: after the
  // lift, waiting for them, or under a finger that rests on the rail. The
  // card worker isn't held: it is what loads them.
  bool letterWaits() const;
  // A scrub's letter has the band: the loop comes back at once
  // (Ui::idleMs()), for the thumb, the next letter, the rows after the lift.
  bool letterUp() const { return src_ && (letter_ & scrubletter::kUp); }
  // A finger is on the A-Z rail: scrubbing, or resting on it to read the
  // letter (it still scrubs when it slides). The card worker is held
  // meanwhile, as for a moving list.
  bool railTouch() const { return src_ && touch_.on == listframes::Touch::Rail; }
  // The scrub's pacing (ScrubPacer) off: every position a band draw at
  // once, as before 0.12.0 (console uir0, to compare by hand).
  void setScrubPacing(bool on) { pacing_ = on; }
  bool scrubPacing() const { return pacing_; }
  // A scrub's letter over the band, off: the rows drawn under the finger,
  // a band at a time, as before it (console uirl0, to compare by hand; RAM
  // only, on at every start).
  void setScrubLetter(bool on) { letter_ = on ? scrubletter::kOn : 0; }
  bool scrubLetter() const { return letter_ & scrubletter::kOn; }
  // Between frames while the list moves: the item just past the edge it
  // moves toward, rendered into a spare slot now, so the frame that
  // brings it on screen only pushes it. On the device a row's render
  // (~5 ms) took 20-39 ms when the audio decoder (above the loop) ran in
  // the middle of it, and that frame then took 35-90 ms; here, that time
  // falls between frames: only with a row's time (as the last ones took)
  // left before the next frame, by the Ui's frame clock (`untilDueMs`) or,
  // on the panel's scan, a refresh after the last hold began. From a fast
  // step the row after it too (in the slot of the row leaving at the
  // other edge, when none is spare). And while a finger holds still a list
  // it caught moving: the row on screen that so lost its sprite, before a
  // turn back needs it. True if it rendered one.
  bool renderAhead(uint32_t untilDueMs);
  // While the list rests: the row just above the band and the row just
  // below it rendered into the spare slots, one a call, so the first
  // frame of the next motion only pushes its row. (A fast swipe's first
  // frame rendered one or two rows itself: 10-15 ms, and 30-57 ms when
  // the MP3 decoder ran in the middle, MEASURED: the hitch a swipe began
  // with.) True if it rendered one. The Ui calls it only while no cover
  // is asked for or being made: a row asks for its cover as it renders,
  // and the newest asked for is made first.
  bool renderNeighbours();
  // The rows kept that aren't on screen are rendered again when next
  // needed: the playing track changed, and a row rendered before holds
  // the old mark (only the rows on screen are compared). (A cover that
  // arrives is painted into the rows that hold its album instead:
  // patchRow().)
  void forgetHidden();
  // A glass event of a touch that landed in the band.
  void onEvent(const InputEvent& e);

  int32_t offset() const;
  // Data rows on screen now (drawn or about to be): [first, last]; false
  // if none.
  bool visibleRows(uint32_t* first, uint32_t* last) const;
  int32_t expanded() const { return layout_.expanded(); }
  const ListLayout& layout() const { return layout_; }
  const KineticScroll& scroll() const { return scroll_; }
  uint32_t framesDrawn() const { return frames_; }
  // The last frame's items rendered, the time that took, and its move; or
  // a scrub's frame of the rail alone (Kind::Rail: no items, no move).
  // Or a row of a scrub's band (Kind::Piece: the band is drawn a row a
  // loop pass under a finger on the rail; its last row's pass is the
  // Kind::Band frame, with the whole band's rows, and its time from its
  // first row to its last in bandUs). Or a recount's stale item pushed in
  // place (Kind::Stage: recountStaged(), one a frame; from and to the drawn
  // offset). `rail`: the thumb was drawn too.
  struct FrameCost {
    enum class Kind : uint8_t { Band, Rail, Piece, Stage };
    static constexpr uint16_t kNoItem = 0xFFFF, kEmptyLine = 0xFFFE;
    Kind kind = Kind::Band;
    bool rail = false;
    // A Stage frame's item pushed (kEmptyLine: the empty line), for the
    // stats pages' log line (D17); kNoItem otherwise. (In the padding after
    // `rail`: ListView stays 432 B.)
    uint16_t item = kNoItem;
    uint32_t renders = 0, renderUs = 0;
    uint32_t bandUs = 0;
    uint32_t waitUs = 0;  // of the pass's time, waiting for the frame's window on the panel's scan
    int32_t from = 0, to = 0;
  };
  // A scrub's band is being drawn: the loop comes back at once for its
  // next row (Ui::idleMs()).
  bool bandUnderWay() const { return src_ && band_.active; }
  const FrameCost& lastFrame() const { return cost_; }
  uint32_t aheadRenders() const { return aheadRenders_; }
  // Console uiB: what a frame is made of, timed on the list shown (a row
  // sprite's fill, a row's render, the band in place, a move).
  void bench();

  // ---- the standard row pieces (each returns the x after it) ----
  // A number, right-aligned in a 30 px column ("06"); or the playing
  // track's EQ glyph in its place.
  static int number(Row& r, uint32_t n, uint16_t colour);
  static int playing(Row& r, uint16_t colour);
  // A 30 px disc with an initial.
  static int disc(Row& r, char initial, uint16_t colour);
  // The 40 x 40 thumbnail: `pixels` (big-endian RGB565, ui/Thumbs), or
  // the placeholder (nullptr: none yet, or no cover).
  static int thumb(Row& r, const uint16_t* pixels = nullptr);
  // Where it is on a row with no checkbox, and the same pixels painted
  // there alone: patchRow()'s `paint` for a cover that arrived (`pixels`
  // as thumb()'s, never nullptr).
  static constexpr int kThumbX = 6, kThumbY = 1, kThumbPx = 40;
  static void paintThumb(M5Canvas& sprite, void* pixels);
  // A 1-bit icon in a 40 px column (a folder, a file).
  static int icon(Row& r, const icons::Icon& icon, uint16_t colour);
  // A small outlined badge at the right ("MP3"); returns the new right edge.
  static int badge(Row& r, const char* text);
  // A chevron at the right; returns the new right edge.
  static int chevron(Row& r);
  // One line (centred) or two (title over subtitle), fitted with "…".
  static void lines(Row& r, int x, int right, const char* title, size_t titleLen, const char* sub, size_t subLen,
                    uint16_t titleColour, Font titleFont = Font::Body);

private:
  using Edge = listlayout::Edge;  // (lib/core: its rule host-tested, LISTENING-STATS.md 7.2)
  struct TouchHost;  // the list for lib/core's touch rules (ListView.cpp)
  struct Slot {
    M5Canvas sprite;
    int32_t item = -1;
  };

  // The list moves on screen: flinging, snapping, or a finger dragging it
  // (a finger that is only down, for a tap, doesn't hide the rail; one that
  // stopped the moving list holds it, and it still counts as moving).
  bool moving() const;
  int layoutWidth() const { return listlayout::widthOf(edge_); }
  int pushWidth() const { return railUp_ || railWanted_ ? layoutWidth() : 320; }
  int railX() const { return layoutWidth(); }
  // `it` is the source's top row (topBarIsRow()), not a bar of buttons.
  bool topRow(const ListLayout::Item& it) const { return it.kind == ListLayout::Kind::TopBar && topBarIsRow(); }
  // `it` is a row the source draws itself at item 0: the lead top row
  // (leadRow()), or the top bar as a row. Pressed whole, no buttons.
  bool sourceRow(const ListLayout::Item& it) const { return it.kind == ListLayout::Kind::TopRow || topRow(it); }
  // No data rows under lead items that are rows: the empty line goes below
  // them (listlayout::emptyLine()).
  // The source's parts, asked of a source that may have none.
  bool topBarIsRow() const;
  bool leadRow() const;
  char railKey(uint32_t row) const;
  bool emptyUnderLead() const;
  // The band on the glass is the scroll map's as drawn (none owed whole):
  // a piece can go where it shows.
  bool inPlace() const;
  // A recount's stale items are owed (recountStaged()).
  bool staged() const { return liststage::staged(owed()); }
  // What a recount owes, for lib/core's rules (ListStage), and back: its
  // bytes are where ListView had room for them (below).
  liststage::Owed owed() const {
    liststage::Owed o;
    o.lead = stageLead_;
    o.next = stageNext_;
    o.left = stageLeft_;
    o.empty = stageEmpty_;
    o.band = stageBand_;
    return o;
  }
  void setOwed(const liststage::Owed& o) {
    stageLead_ = o.lead;
    stageNext_ = o.next;
    stageLeft_ = o.left;
    stageEmpty_ = o.empty;
    stageBand_ = o.band;
  }
  void dropStaging();
  bool stageStep();
  void setEdge();
  void dropSlots();
  // The row sprites' table and its kept range, for lib/core's rules (RowSlots).
  rowslots::Held held() const;
  rowslots::Keep keep() const { return rowslots::Keep{keepFirst_, keepLast_}; }
  void setKeep(rowslots::Keep k);
  Slot* slotFor(uint32_t item);
  Slot* renderedSlot(uint32_t item);
  void renderItem(M5Canvas& c, uint32_t item);
  void renderBar(M5Canvas& c, int32_t row, bool inline_);
  int render(int32_t off, ListScroller::Gate* gate = nullptr);
  int32_t frameOffset(bool rows) const;
  void drawFrame(int32_t off);
  bool onScan() const;
  bool scanFrame(bool rows);
  void restStill();
  void prerender(int32_t off);
  uint32_t holdFor(int d) const;
  void noteRowTime(uint32_t us);
  void noteAddress(int line, int64_t readUs, int64_t sentUs);
  bool pushItemInPlace(uint32_t item);
  void setExpanded(int32_t row);
  int drawRailSprite(int32_t off);
  // What a pass finds, and where the finger is, for lib/core's ListFrames.
  listframes::Pass pass(uint32_t nowMs, bool frameDue, bool wholeRows) const;
  listframes::Touch touch() const { return touch_.on; }
  void startBand(int32_t off);
  bool bandStep();
  // A scrub's letter (lib/core ScrubLetter). It can take this list's band;
  // it takes it (scrub(): no row is drawn from then on). In a pass whose
  // frame may be drawn: its card put on the glass, or the letter on it
  // changed (true: something was pushed); the rows around it filled, a
  // piece a pass (true: one was). The rows of where the finger rests made
  // ready under it. And what a pass does after the lift (true: something
  // was drawn).
  bool letterFits() const;
  void letterTake();
  bool letterDraw();
  bool letterClear();
  void letterPrepare(uint32_t nowMs);
  bool letterLoad(uint32_t nowMs, bool frameDue);
  void hideRail();
  void showRail(int32_t off);
  // The rail alone, for `off` (a scrub's frame between band draws).
  void pushRail(int32_t off);
  void scrub(uint32_t ms, int y);
  void drawEmpty();
  void saveRef();
  // ListScroller::Painter
  void prepare(const VScrollMap::Span* spans, int n) override;
  void push(const VScrollMap::Span& span, bool committing) override;
  void prepareFixed(int32_t offset) override;
  void pushFixed() override;

  ListScroller* vs_ = nullptr;
  Input* input_ = nullptr;
  RailHost* railHost_ = nullptr;
  Slot* slots_ = nullptr;     // PSRAM, kSlots
  M5Canvas* rail_ = nullptr;  // PSRAM, 36 x 168
  Source* src_ = nullptr;
  NavModel::PageRef* ref_ = nullptr;
  int height_ = kHeight;
  ListLayout layout_;
  KineticScroll scroll_;
  Edge edge_ = Edge::None;
  int32_t drawnOffset_ = -1;
  bool force_ = true;
  bool jumped_ = true;  // the next frame goes straight to the offset (not a step at a time)
  bool railWanted_ = false;  // the rail should be on screen this pass
  bool railUp_ = false;      // it is
  bool railDue_ = false;     // prepareFixed() rendered it: pushFixed() pushes it
  // A recount's stale items (recountStaged()), in the padding here: the
  // lead item, then stageLeft_ positions from stageNext_ (below), then the
  // empty line. (ui::Ui keeps main's carve: 7.2, "Where S3b's UI bytes live".)
  bool stageLead_ = false;
  bool stageEmpty_ = false;
  uint8_t stageLeft_ = 0;
  int32_t railOffset_ = -1;  // the offset the rail on screen was drawn for (-1: not up, or drawn again at rest)
  int railY_ = -1;           // the A-Z thumb's top row in the rail on screen (-1: none, or the scrollbar)
  // A scrub's band drawn a row a pass (bandStep()): what is left of it
  // (lib/core ListBand).
  listband::Band band_;
  int railKeyShown_ = -1;    // the scrub's last letter (a tick at each new one)
  ScrubPacer pacer_;         // a scrub: when the band follows the finger
  // The finger on the list, from its Down to its lift (lib/core ListTouch:
  // what is pressed, where the finger is, whether it moved the list or
  // caught it moving and hasn't moved it yet). 24 bytes, and with the three
  // bools and the letter's byte after it the 28 its fields and theirs took:
  // ListView stays 432 B.
  listtouch::State touch_;
  bool pacing_ = true;       // a scrub's band at ScrubPacer's pace, or at every position (uir0)
  bool stageBand_ = false;  // the jump owed is a recount's: drawn as a band a row a pass (listlayout::Way::Band)
  bool bodyUp_ = false;     // render(): the source drew its body, push() fills nothing under it
  // A scrub's letter: its state (scrubletter's bits), in the byte beside
  // the bools.
  uint8_t letter_ = scrubletter::kOn;
  uint32_t keepFirst_ = 0, keepLast_ = 0;
  uint32_t frames_ = 0;
  FrameCost cost_;
  int8_t lastDir_ = 0;          // the last frame's move: +1 down the list, -1 up (renderAhead)
  int32_t lastStep_ = 0;        // ... and its lines
  uint32_t aheadRenders_ = 0;   // renderAhead()'s, for 'ui'
  bool slotsHot_ = false;       // slots_ / rail_ are the reserved block's (never freed)
  bool railHot_ = false;
  PanelScan* scan_ = nullptr;   // the panel's scan (the Ui's), or none
  bool scanOn_ = true;          // ... followed (uiv0: not)
  ScanStats scanStats_;
  uint32_t lineUs_ = 140;       // a pushed line on the bus (320 px at 40 MHz, and its share of the hold)
  uint32_t rowUs_ = 4000;       // a row's render
  uint32_t stageNext_ = 0;      // a recount's next stale position (an item index; the padding before lastHoldUs_)
  int64_t lastHoldUs_ = 0;      // when the last hold on the scan began (the next: a refresh later)
  int64_t lastShowUs_ = 0;      // the refresh its frame was for (its band's first row): one frame a refresh
};

}  // namespace ui
