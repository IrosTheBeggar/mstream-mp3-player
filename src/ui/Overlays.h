// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <M5GFX.h>

#include <cstdint>

#include "DialogLayout.h"
#include "DialogTouch.h"
#include "HoldButton.h"
#include "InputEvent.h"
#include "JumpIndex.h"
#include "QueueView.h"
#include "SheetLayout.h"
#include "ui/Icons.h"

// What comes over a page (spec §6, with the usability fixes). All opaque
// (reading the LCD back over the shared bus is too slow for blending);
// when one goes, the Ui has the page draw what it covered again.
//
//   Toast   feedback ("Added 14 tracks") with an optional Undo and, after an
//           add, "View" (the Queue at the added tracks), at the TOP of the
//           content area (y 36-71, over the page header): the usability
//           walk found the spec's bottom toast right above BtnC, where a
//           press meant as "next" hit Undo. 1.8 s, 4 s with Undo. A tap on
//           it (not on a button) dismisses it. "Plays next: <name>" whose
//           name doesn't fit beside the buttons takes two lines: "Plays
//           next" small over the name, and the buttons as icons (Undo's
//           arrow, View as the Queue tab's icon), so the name has 216 px
//           (on one line View and Undo left it ~50 px: "Plays next: Aer…";
//           two lines beside the word buttons, 168). The icons too when a
//           button's label doesn't fit its pill (German's "Rückgängig":
//           uitext::toastIcons()). The two lines go by the rows they ink
//           (uitext::toastLines()), never into each other or over the
//           card's edge: Chinese and Japanese are 16 px in the Small role
//           too. It stays 36 px, out
//           of the list's hardware-scrolled band (from y 72), which would
//           carry a taller toast's lower rows away with the list. The
//           header's ‹ (x < 56), and its pill when the toast has no
//           buttons, still work under it (Ui::route). A playlist's toast
//           (Ui::playlistToast(), its look byte) is "what: name" on two
//           lines whenever its text has ": " ("Added 3 tracks to" over
//           "Road trip"; a Remove's "Removed 3 tracks" stays on one), and
//           its View, the playlist glyph, opens the playlist; its Undo
//           takes back the playlist's last change (an add, the picker's
//           New, a rename, a remove, a delete: a bit of its look byte says
//           the Undo is the playlist's, not the queue's).
//   Hud     over the tab bar (y 0-35) for 1.5 s after the last step: the
//           volume as 20 blocks and a value (A/C holds, the headphones'
//           volume keys), or where a B hold moved the output. The content
//           below keeps going (the dancer dances); a tap on the bar hides it
//           and still switches the tab.
//   Sheet   from the bottom: a title with a ✕ pill (its hit area x 250 to
//           the edge) and up to 4 rows of 40 px (SheetLayout.h: up to 3
//           in the list's band from y 72; a 4th would rise to y 40, over
//           the header row like the dialog), each with an optional dim
//           detail on the right ("Go to artist   Daft Punk"); optionally
//           one row the primary (Bold, the accent: the Library's Play) and
//           one red (Forget), and the last row split in two halves, each
//           its own answer (the Library's long-press sheets' "+ Queue |
//           + Playlist…": the right half answers n, one past the last
//           row); a tap outside closes it. A touch that starts within
//           kSettleMs of its opening goes nowhere (Ui::route(): a double
//           tap on what opened it never picks a row). A row can
//           stay (Ui::sheetStays(): Now Playing's Shuffle and Repeat change
//           in place, the sheet up, the row's detail the new state), or
//           leave the page (Ui::sheetLeaves(): Now Playing's Go to rows
//           and its Auto DJ row open another page, drawn over the sheet
//           with no frame of the page under between them). A detail may
//           have its own ink (Now Playing's Auto DJ row: the mood filter
//           in the accent, waiting for a track that fits it in amber).
//   VolumeSheet  the active output's volume (spec §6.1, mockup 04): − and +,
//           a slider to tap or drag (5 % steps), the value; from y 124,
//           closes 3 s after the last change or on a tap above it. Nothing
//           changes on touch-down (a quick second tap on the control that
//           opened it lands on the slider), and a touch that starts in its
//           first 300 ms is ignored.
//   JumpGrid  the A-Z rail's letters (spec §6.3, mockup 08): the content area
//           as a 7 x 4 grid of '#', A-Z (letters with no rows faint and
//           inert), and for a letter with many rows a second level of its
//           two-letter starts ("Ka", "Ke"...).
//   Dialog  a modal card in the content area with up to 2 buttons; the tab
//           bar still works (a tab tap closes it, as "cancel"). Optionally
//           an icon before its title, a live status line under its body
//           (the headphones-lost dialog's "Reconnecting... try 2 of 3"),
//           and a red primary button for what can't be taken back (the
//           right-hand one, or the left: the format's second question puts
//           it where the first one's Cancel was). Its hold mode (that
//           second question): the red button acts only when held 2 s,
//           filling meanwhile, and a hint under the body says so; a tap
//           turns the hint amber (DialogTouch, HoldButton).
//   Coach   the first-boot tips (once, remembered in NVS; About shows them
//           again): the three red touch buttons and what their clicks and
//           holds do, then "tap the tab you're on again to go back to its
//           start". Over the content area; the buttons and the tabs work.
//
// Each draws into a PSRAM sprite and pushes through ui/Gfx (over the lists'
// hardware scroll, and "over" the cover). Loop task only.
namespace ui {

// The sprite sheets and dialogs are drawn in (320 x 204, PSRAM: the
// content area, room for a 4-row sheet; the others use its top 168 rows).
bool overlaysBegin();
// That sprite, for an overlay drawn in a file of its own (ui/FilterSheet,
// the mood filters' editor: docs/MOOD-FILTERS.md 7.6; ui/NamePad, the
// playlists' name pad, the same way over the content area); nullptr before
// overlaysBegin(). panelOwner(): whose picture it holds (its last whole
// render: a press look draws one control again over it, after rendering
// it all if another's is there), which setPanelOwner() claims.
M5Canvas* overlayPanel();
const void* panelOwner();
void setPanelOwner(const void* owner);

// A key of the letter grids (the jump grid's, the search page's:
// lib/core/SearchLayout's 40 x 37, radius 8) into `s` with its top-left at
// (x, y), its background first: live, a BTN plate and a TXT label (pressed,
// `down`: the accent and DARK); dead, no plate and a FAINT label; `outlined`
// (the jump grid's letter the list is at; live only) two TXT rings. Its
// label is `icon` when there is one, else `label` (one character in Title,
// two in Bold); neither: the background alone. Stateless: both grids draw
// every key with it, so they look the same.
void paintKey(M5Canvas& s, int x, int y, const char* label, const icons::Icon* icon, bool live, bool down,
              bool outlined, uint16_t accent);

class Toast {
public:
  static constexpr int kY = 36;
  static constexpr int kH = 36;  // the header row only: never in the list's scrolled band
  // hit()'s answers for the sleep timer's toast, and the idle warning's.
  static constexpr int kHitExtend = 4, kHitTurnOff = 5, kHitKeepOn = 6;
  // show()'s `look` (the playlists' toasts, Ui::playlistToast()): View
  // opens a playlist (its icon the playlist glyph, not the Queue tab's), and
  // "what: name" on two lines whatever its width, when its text has ": ".
  // 0: the queue's toast.
  // kLookPlaylistUndo: its Undo puts a playlist back as it was before its
  // last change (an add, the picker's New, a rename, a remove, a delete:
  // Ui::undoPlaylistAdd()), not the queue's.
  static constexpr uint8_t kLookPlaylist = 1, kLookTwoLines = 2, kLookPlaylistUndo = 4;
  // `holdMs`: how long it stays (0: 1.8 s, 4 s with Undo).
  void show(const char* text, bool undo, bool view, uint16_t accent, uint32_t nowMs, uint32_t holdMs = 0,
            uint8_t look = 0);
  // The sleep timer's fade (ENERGY.md section 3): "Sleep timer: fading"
  // with +10 min and Turn off (Turn off to the screen's edge). Up until
  // hidden (the fade ends) or replaced by another toast.
  void showSleep(uint16_t accent, uint32_t nowMs);
  bool sleep() const { return up_ && sleep_; }
  // The idle power-off's warning (IdlePolicy, its last 30 s): "Turning off
  // in 30 s" with Keep on (to the screen's edge). Up until hidden (it
  // counts down: setIdleSeconds()), or replaced by another toast.
  void showIdle(uint32_t seconds, uint16_t accent, uint32_t nowMs);
  bool idle() const { return up_ && idle_; }
  uint32_t idleSeconds() const { return idleSeconds_; }
  // The count changed: the new text, drawn.
  void setIdleSeconds(uint32_t seconds);
  void hide() { up_ = false; }
  bool up() const { return up_; }
  // The screen row under it (0 when it isn't up).
  int bottom() const { return up_ ? kY + kH : 0; }
  // A touch here goes to the page under it (and hides it): the header's
  // ‹ zone, and its pill's zone when the toast has no buttons there.
  bool passesThrough(const InputEvent& e) const;
  // Its Undo is the queue's (QueueModel's one level): the sites that drop or watch the queue's
  // undo read this one. False for a playlist's Undo (kLookPlaylistUndo).
  bool undo() const { return queueview::toastUndo(undo_, look_, kLookPlaylistUndo).queue; }
  // Any Undo on it, the queue's or a playlist's (Auto DJ's news waits for either: Ui::djUp()).
  bool offersUndo() const { return queueview::toastUndo(undo_, look_, kLookPlaylistUndo).any; }
  // Its Undo is a playlist's (Ui::undoPlaylistAdd()).
  bool undoesPlaylist() const { return queueview::toastUndo(undo_, look_, kLookPlaylistUndo).playlist; }
  bool view() const { return view_; }
  // Its View opens a playlist (Ui::viewPlaylist()), not the Queue.
  bool viewsPlaylist() const { return view_ && (look_ & kLookPlaylist); }
  bool expired(uint32_t nowMs) const { return up_ && static_cast<int32_t>(nowMs - untilMs_) >= 0; }
  // `pressed`: the button under a finger (hit()'s 2 or 3), 0 none.
  void draw(int pressed = 0);
  // A tap: 2 on Undo, 3 on View, kHitExtend / kHitTurnOff on the sleep
  // timer's buttons (SleepTimer::toastTap(): never a clamped reading),
  // kHitKeepOn on the idle warning's, 1 elsewhere on the toast, 0 not on
  // it. `slop`: the sleep and idle toasts' buttons also take a tap up to
  // uitext::kToastButtonSlop below it (no modal up).
  int hit(const InputEvent& e, bool slop = false) const;
  // The fade toast's buttons are under `e` (the toast's own 36 px): a
  // touch that goes to them even over a sheet (they are drawn on top).
  bool onSleepButton(const InputEvent& e) const {
    const int h = hit(e);
    return sleep_ && (h == kHitExtend || h == kHitTurnOff);
  }
  const char* text() const { return text_; }

private:
  // Two lines: where they go (uitext::toastLines()); false: they don't fit
  // without touching (one line, cut, instead).
  bool placeLines();
  char text_[128] = "";
  bool undo_ = false;
  bool view_ = false;
  bool up_ = false;
  bool compact_ = false;  // two lines ("what" over the rest), the buttons as icons
  bool icons_ = false;    // the buttons as icons (two lines, or a label too wide for its pill)
  bool sleep_ = false;    // the sleep timer's (showSleep())
  bool idle_ = false;     // the idle warning (showIdle())
  // show()'s look (kLookPlaylist, kLookTwoLines, kLookPlaylistUndo), in
  // the padding after idle_ (ui::Ui keeps its size).
  uint8_t look_ = 0;
  uint32_t idleSeconds_ = 0;
  uint16_t accent_ = 0;
  uint32_t untilMs_ = 0;
  // Two lines (placeLines()): the rest in Small (too wide in Body, or too
  // tall under the what), the card's rows (uitext::kToastBoxTop or
  // kToastTallBoxTop) and outline (none for two lines of 17-row CJK), the
  // lines' centres.
  bool nameSmall_ = false;
  int8_t boxTop_ = 2, boxH_ = 32;
  bool border_ = true;
  int8_t y1_ = 0, y2_ = 0;
};

class Hud {
public:
  static constexpr uint32_t kShowMs = 1500;
  enum class Kind : uint8_t { Volume, Output };
  void showVolume(int percent, bool bluetooth, uint32_t nowMs);
  // `line`: what happened ("Speaker, paused: B plays").
  void showOutput(bool bluetooth, const char* line, uint32_t nowMs);
  void hide() { up_ = false; }
  bool up() const { return up_; }
  bool expired(uint32_t nowMs) const { return up_ && static_cast<int32_t>(nowMs - untilMs_) >= 0; }
  bool showsVolume() const { return kind_ == Kind::Volume; }
  int volume() const { return volume_; }
  bool bluetooth() const { return bluetooth_; }
  uint32_t until() const { return untilMs_; }
  void draw();

private:
  Kind kind_ = Kind::Volume;
  int volume_ = 0;
  bool bluetooth_ = false;
  char line_[96] = "";
  bool up_ = false;
  uint32_t untilMs_ = 0;
};

class Sheet {
public:
  // Up to 4 rows, each 40 px (the touch minimum): a 4th would rise into
  // the header row (SheetLayout.h).
  static constexpr int kMaxRows = sheet::kMaxRows;
  static constexpr int kRowH = sheet::kRowH;
  static constexpr int kTitleH = sheet::kTitleH;
  // onEvent()'s answers: a row, or a split row's right half (n).
  static constexpr int kAnswers = sheet::kAnswers;
  // A touch that starts this soon after the sheet opened goes nowhere (as
  // the volume sheet's): the finger that opened it, coming back.
  static constexpr uint32_t kSettleMs = 300;
  // `details`: nullptr, or a dim text per row (nullptr or "" for none).
  // `primary`: the row drawn as the main choice (-1 none); `danger`: the
  // row in red (-1 none). `inks`: nullptr, or each detail's colour (DIM
  // for a plain one). `split`: the last row is two halves, its label the
  // left's and `details[n - 1]` the right's (a split row has no detail;
  // never the primary or the red one: both TXT, Body else Small, centred).
  void open(const char* title, const char* const* rows, int n, uint16_t accent, const char* const* details = nullptr,
            int primary = -1, int danger = -1, const uint16_t* inks = nullptr, bool split = false);
  void close() { up_ = false; }
  bool up() const { return up_; }
  int top() const { return y0_; }
  void draw();
  // A glass event: the row index on a Tap on a row (a split row's right
  // half: n, sheet::answer(); `skewed`: no touch correction saved, the
  // split is filtergrid::skew() further right), -2 on a Tap outside or on
  // ✕ (close), -1 otherwise. Presses highlight what's under the finger (a
  // split row's half alone).
  int onEvent(const InputEvent& e, bool skewed = false);
  // Row `i`'s detail is now `text`, in `ink` (the playback menu's rows
  // follow the timer, shuffle, repeat and Auto DJ): drawn again only if
  // either changed. True: it was drawn. Never a split row's (its detail is
  // the right half's label).
  bool setDetail(int i, const char* text, uint16_t ink);
  bool setDetail(int i, const char* text);  // (dim)
  // Row `i` drawn again as it is (a staying row's highlight gone after its
  // tap: onEvent() clears it on a Tap without drawing).
  void drawRow(int i);

private:
  static constexpr int kCross = -3;  // pressed_: the ✕ pill
  // The whole panel; the title row's text and pill alone; row i alone
  // (over the card as rendered: a press look costs one row, not a render
  // of every row, which was 34 ms on the device).
  void render();
  void renderTitle();
  void renderRow(int i);
  void pushRow(int i);
  void pushTitle();
  char title_[96] = "";
  char rows_[kMaxRows][64] = {};
  char details_[kMaxRows][96] = {};
  uint16_t inks_[kMaxRows] = {};  // each detail's colour
  int n_ = 0;
  int y0_ = 240;
  int pressed_ = -1;
  int primary_ = -1;
  int danger_ = -1;
  bool up_ = false;
  bool split_ = false;  // the last row in two halves (the byte after up_: ui::Ui keeps its size)
  uint16_t accent_ = 0;
};

// The sleep timer's choices (ENERGY.md section 3; Now Playing's "..." >
// Sleep timer): the sheet panel (320 x 168 from y 72), the title with a
// close pill, then three rows of pills: "15", "30", "45", "60", "90 min";
// "End of track", "End of album", "End of queue"; and while a timer runs,
// "+10 min" and "Turn off" (red), else a line on what it does. The
// running choice is outlined in the accent. Texts and rooms: UiText.h.
class SleepSheet {
public:
  static constexpr int kY = 72;
  // onEvent()'s answers: 0-4 the minutes, then these.
  static constexpr int kTrack = 5, kAlbum = 6, kQueue = 7, kExtend = 8, kTurnOff = 9;
  // `current`: the pill outlined (0-7, -1 none); `running`: +10 min and
  // Turn off are offered; `extend`: +10 min acts (else drawn dim and inert:
  // End of album / queue before its last track, SleepTimer::canExtend());
  // `state`: the title ("Sleep timer: 23 min left").
  void open(int current, bool running, bool extend, const char* state, uint16_t accent);
  // Drawn again if any of it changed (the minutes pass, the timer ends).
  void refresh(int current, bool running, bool extend, const char* state);
  void close() { up_ = false; }
  bool up() const { return up_; }
  void draw();
  // A Tap: a choice (above), -2 on the close pill or above the sheet
  // (close), -1 otherwise. Presses highlight what's under the finger.
  int onEvent(const InputEvent& e);

private:
  static constexpr int kCross = -3;
  int pillAt(const InputEvent& e) const;
  // Pill `id`'s place in the panel (false: none, or not shown now).
  bool pillRect(int id, int& x, int& y, int& w) const;
  void render();
  void renderTitle();
  void renderPill(int id);
  // Pill `id` (or the close pill) drawn again alone: its press look.
  void drawPill(int id);
  int current_ = -1;
  bool running_ = false;
  bool extend_ = false;
  char state_[96] = "";
  int pressed_ = -1;
  bool up_ = false;
  uint16_t accent_ = 0;
};

class VolumeSheet {
public:
  static constexpr int kY = 124;
  static constexpr uint32_t kCloseMs = 3000;
  static constexpr uint32_t kSettleMs = 300;  // touches that start sooner are ignored
  static constexpr int kStep = 5;
  void open(bool bluetooth, const char* name, int volume, uint16_t accent, uint32_t nowMs);
  void close() { up_ = false; }
  bool up() const { return up_; }
  bool expired(uint32_t nowMs) const { return up_ && static_cast<int32_t>(nowMs - untilMs_) >= 0; }
  // The volume changed elsewhere (A/C, the headphones' keys, or ours
  // landing): shown, unless a finger is setting it.
  void setVolume(int volume, bool bluetooth, uint32_t nowMs);
  void draw();
  struct Result {
    bool close = false;  // a tap above the sheet
    bool tapped = false; // a tap on a control (its tick, even at 0 % or 100 %)
    int target = -1;     // set the volume to this (0-100)
  };
  Result onEvent(const InputEvent& e, uint32_t nowMs);

private:
  enum Part : int8_t { None = -1, Minus, Slider, Plus };
  Part partAt(const InputEvent& e) const;
  static int valueAt(int x);
  // The whole panel; its top row (the output, the value) and its controls'
  // row (− + and the slider) alone, over the card as rendered.
  void render();
  void renderTop();
  void renderControls();
  // The controls' row rendered and pushed again (the top row too when
  // `value`): a press look, a step, the knob following a finger.
  void drawPart(bool value);
  bool bluetooth_ = false;
  char name_[32] = "";
  int volume_ = 0;
  Part pressed_ = None;
  bool touching_ = false;
  bool ignoring_ = false;    // the touch began within kSettleMs of opening
  uint32_t openedMs_ = 0;
  uint32_t ownUntilMs_ = 0;  // our own change is on its way: the state lags
  bool up_ = false;
  uint16_t accent_ = 0;
  uint32_t untilMs_ = 0;
};

class JumpGrid {
public:
  static constexpr int kCellW = 44, kCellH = 41;
  static constexpr int kGridX = 6, kGridY = 74;
  // The last cell: back to the letters at the second level ('<'), the
  // Library's search at the first (kSearchMark: the magnifier).
  static constexpr int kBack = jump::kGridCells - 1;
  static constexpr char kSearchMark = '\x01';
  // `labels`: kGridCells texts ("" for none); `enabled`: which do something;
  // `current`: the cell outlined (the list's letter now), -1 none.
  void open(const char* title, const char (*labels)[4], const bool* enabled, int current, uint16_t accent);
  void close() { up_ = false; }
  bool up() const { return up_; }
  void draw();
  // A Tap: the cell (0..kGridCells-1) if it's enabled, -2 on ✕ (close);
  // -1 otherwise.
  int onEvent(const InputEvent& e);

private:
  int cellAt(const InputEvent& e) const;
  void renderGrid();
  void renderCell(int i);
  // Cell i drawn again alone: its press look.
  void drawCell(int i);
  void drawHeader();
  char title_[64] = "";
  char labels_[jump::kGridCells][4] = {};
  bool enabled_[jump::kGridCells] = {};
  int current_ = -1;
  int pressed_ = -1;  // a cell, or -2 the ✕
  bool up_ = false;
  uint16_t accent_ = 0;
};

class Dialog {
public:
  static constexpr int kX = dialog::kX, kY = dialog::kY, kW = dialog::kW, kH = dialog::kH;
  // `buttons`: 1 or 2 labels; `primary` is the primary's index (-1: the
  // last), red when `danger`. `accent`: its outline and primary button.
  // `holdHint`: the hold mode (the format's second question): the primary
  // acts only when held HoldButton::kHoldMs. It is drawn empty, outlined in
  // red, and fills with red from the left while a finger stays on it
  // (tick()). `holdHint` says so from the start, a line under the body's
  // three in the body's colour; a tap on it, or a hold cut short (lifted,
  // slid off), does nothing but turn the hint amber. The other button is a
  // dialog's button as ever. (Which touch answers what: DialogTouch.)
  void open(const char* title, const char* body, const char* const* buttons, int n, uint16_t accent,
            bool danger = false, int primary = -1, const char* holdHint = nullptr);
  // An icon before the title (`slashed`: a red slash across it).
  void setIcon(const icons::Icon* icon, uint16_t colour, bool slashed);
  // A status line under the body (""): redrawn only when it changes.
  void setStatus(const char* text, uint16_t colour);
  // The room its title has (Bold 16), with an icon before it or not.
  static int titleRoom(bool icon);
  void close() {
    up_ = false;
    touch_.close();
  }
  bool up() const { return up_; }
  void draw();
  // The button index on a Tap on a button, -1 otherwise (it is modal:
  // taps elsewhere do nothing). In the hold mode a tap on the hold button
  // is -1 too: what the touch did to the hold is holdNews().
  int onEvent(const InputEvent& e);

  // ---- the hold mode ----
  bool holdMode() const { return touch_.holdMode(); }
  int holdButton() const { return touch_.primary(); }
  bool holding() const { return touch_.holding(); }
  uint32_t holdLastMs() const { return touch_.hold().lastHeldMs(); }  // (the log's)
  uint32_t holdGapMs() const { return touch_.hold().lastGapMs(); }    // (the log's: Stalled)
  // What the last onEvent() did to the hold (HoldButton::News): Began (the
  // caller turns the recogniser's hold off for the touch: Input::noHold()),
  // Short, Slid or Stalled (the hint amber), Dropped (a Cancel). Never
  // Confirmed: no event answers the hold button, only tick().
  HoldButton::News holdNews() const { return news_; }
  // Every loop pass while it is up, with what the pass read of the panel
  // (Input::finger()): the fill drawn as it grows (its button only, about
  // 25 times a second), and Confirmed once a hand's finger has been seen
  // on it kHoldMs (the caller closes the dialog with the hold button's
  // answer, as a tap's). Stalled, Slid, Scripted: the hold ended in this
  // pass with nothing done, the button drawn empty and the hint amber.
  HoldButton::News tick(uint32_t nowMs, const HoldButton::Finger& finger);
  // The touch left the dialog's hands (the screen went dark, a banner took
  // it): the fill empties, nothing happens. Dropped if a hold was under way.
  HoldButton::News dropHold();

private:
  void render();
  // Over the panel as rendered (a press look costs its button, not a render
  // of the card): button i, the hold button with fillDrawn_ px of it filled;
  // the hold mode's hint, in its colour now.
  void renderButton(int i);
  void renderHint();
  // Button i drawn again alone: its press look, the hold's fill.
  void drawButton(int i);
  // The hint's row drawn again alone (its alert came on).
  void drawHint();
  // The hold button alone, `fillPx` of it filled.
  void drawHoldButton(int fillPx);
  char title_[96] = "";
  char body_[256] = "";
  char status_[96] = "";
  uint16_t statusColour_ = 0;
  char buttons_[2][48] = {};
  // Its buttons as the glass answers them (the press, the hold, the
  // hint's alert): what it draws.
  DialogTouch touch_;
  bool up_ = false;
  bool danger_ = false;
  uint16_t accent_ = 0;
  const icons::Icon* icon_ = nullptr;
  uint16_t iconColour_ = 0;
  bool slashed_ = false;
  // The hold mode: its hint, the fill as last drawn and when, the last
  // onEvent()'s news.
  char hint_[96] = "";
  int fillDrawn_ = 0;
  uint32_t fillDrawnMs_ = 0;
  HoldButton::News news_ = HoldButton::News::None;
};

class Coach {
public:
  static constexpr int kCards = 2;
  enum class Result : uint8_t { None, Next, Done };
  void open(int card, uint16_t accent);
  void close() { up_ = false; }
  bool up() const { return up_; }
  int card() const { return card_; }
  void draw();
  // A glass event (the content area): a Tap moves on (Next) or closes it
  // (Done, on the last card).
  Result onEvent(const InputEvent& e);

private:
  void render();
  void drawHeader();
  int card_ = 0;
  bool up_ = false;
  bool pressed_ = false;
  uint16_t accent_ = 0;
};

}  // namespace ui
