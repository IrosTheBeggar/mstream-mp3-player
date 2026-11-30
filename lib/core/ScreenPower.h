// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstdint>

// The screen's power (docs/ENERGY.md item 2): lit, then dim, then off, and a
// wake that never acts. The screen at 127 cost ~15 USB mA of the ~116 while
// streaming (measured), and nobody looks at it most of the time.
//
//   Bright  the chosen brightness (Low 60, Medium 100, High 160, Max 255;
//           Medium by default: 127 cost 3 mA more, 255 26 mA more)
//   Dim     backlight 30, for the last 10 s before Off (from 7 s with the
//           15 s choice): the screen is about to go
//   Off     backlight off (DCDC3) and the panel's sleep-in; nothing drawn
//   Glance  the "Touch when off" choice Track: a touch on an Off screen
//           shows the playing track on a screen with no controls, at the
//           Bright level, for 10 s (kGlanceMs), then Off again
//
// The countdown runs from the last input (a touch that acts, a finger still
// on the glass or the strip), the same whether playing or not:
// "Screen off after" 15 s / 30 s (default) / 1 / 2 / 5 min / Never.
//
// The PWR key's short press (powerKey()) turns a lit screen, Bright or Dim,
// Off at once, and wakes an Off one (or a glance: it opens the whole
// screen). With Never it is how the listener turns the screen off. What
// keeps it lit (`keepLit`, below) wins: it stays on, and the press only
// counts as input.
//
// What wakes it: a PWR short press on an Off screen (wake()), the events
// that need the listener (Why::Event: the headphones lost, "Couldn't reach",
// a track that failed, USB in or out), and a touch on the glass or the strip
// only if "Touch when off" says so (touch(), added later at the user's
// request; saved as OffTouch's index):
//   Nothing  (the default) a touch on an Off screen does nothing at all: it
//            isn't a wake, nor input (the idle power-off's countdown and its
//            warning go on; the sleep timer's fade shows no toast). Only the
//            PWR key turns the screen on.
//   Wake     it wakes the screen, as every touch did before the setting.
//   Track    (OffTouch::Glance) it shows the glance (Level::Glance): the
//            playing track, with nothing to tap. Not input either. A touch
//            on the glance shows it 10 s more (a finger resting on it
//            doesn't); the PWR key opens the whole screen from it, as from
//            Off (the pocket guard and the pocket rule below).
// A touch on a screen that isn't Bright does nothing else, whatever the
// choice: the input layer swallows it through its lift (WakeLatch, below).
// On a Dim screen it brightens it, in every choice (Dim isn't off: the
// listener was just using it). That is a hearing-safety rule, from Dim as
// from Off and on the glance: a pocket press of B can't start music.
//
// The pocket guard: a wake from Off (or the glance) by a touch or the key
// that no input follows goes back to Off 10 s later, without the dim step.
// An event's wake gets the whole countdown (the listener has to get the
// device out).
//
// Unattended (the pocket rule): after any wake from Off or the glance (a
// touch, the key, an event, or keepLit) nobody may be looking: the device
// may be in a
// pocket, where contacts come in clusters. Until a touch on the glass lands
// (attend(); the listener is looking at it), the PWR key on a screen kept
// lit, or the console, unattended() is true, and a B click that would start
// playing on the speaker is refused (ButtonPolicy::Transport::startRefused():
// the inert buzz). Everything else acts: a pause, the volume, a B hold (a
// move to the speaker pauses first), a play on the headphones. Going Off ends
// it (the next wake decides again).
//
// The touch that ends it (glassLanded()) is remembered for the rest of
// that touch (landedUnattended()): the sleep timer's fade toast doesn't
// take it for +10 min or Turn off, which bring the music back up. In a
// pocket the first contact wakes the screen (swallowed; with Wake, or the
// PWR key) and the next one lands on a lit toast: it attends, but acts on
// nothing that raises the level; a listener's next tap does.
//
// An event's wake from Off lights the screen for the dialog, but a touch
// still only answers it (touchActs() false until then): the first contact
// after it is swallowed like a wake, as from Off, so a pocket's contact
// can't tap the dialog's "Use speaker". It keeps the event's countdown.
//
// It stays Bright while `keepLit` (step()): the start-up screen shows, a
// screen of its own owns the display (the touch calibration, a spike tool),
// a play waits for the headphones, a pairing is under way, a computer drives
// the dancer or has the board identify itself. Coming on while Off or on the
// glance, that wakes it (as an event's wake: the whole screen).
//
// Held lit (`holdLit`, step()): a toast with a countdown is up, which the
// listener may be reading (the idle power-off's "Turning off in 30 s"
// [Keep on], the sleep timer's fade [+10 min] [Turn off]), or the Pair
// screen's search runs (2 min at most), which the listener watches for
// the headphones, tapping the list. A lit screen
// (Bright or Dim) goes Bright and stays so until it ends, the countdown
// running from then; an Off one stays off (it may be night: nobody is
// reading it), and one woken during it is held from the wake. A screen
// under the pocket guard isn't held: it still goes off 10 s after the
// wake unless input follows (the input then ends the guard, and it is
// held from there). Nor is the glance: its 10 s run as ever (the toast
// isn't on it; the PWR key shows it). For the idle warning any input ends
// the warning too.
// Held, a touch acts (touchActs()) unless an event or keepLit lit the
// screen from Off and no touch has answered that yet (above: the hold
// leaves that as it is): the hold itself never swallows one. What turns a
// screen off still does (the PWR key, the sleep timer's pause, the console).
//
// The settings are indices into the tables below (saved as such in NVS).
// Portable: fed with timestamps, no clock of its own; wraparound-safe.
class ScreenPower {
public:
  // (Glance last: the others keep their values.)
  enum class Level : uint8_t { Bright, Dim, Off, Glance };
  // Why the level last changed (the log).
  enum class Why : uint8_t {
    Boot, Timeout, PocketGuard, Console, Touch, PowerKey, Event, KeepLit, HoldLit, Setting, SleepTimer, Glance
  };
  // "Touch when off" (saved as its index): what a touch on an Off screen
  // does (above). Labels: Nothing, Wake, Track.
  enum class OffTouch : uint8_t { Nothing, Wake, Glance };
  // What touch() did with a swallowed touch (ScreenControl logs it; only
  // Woke and Answered are input).
  enum class Touched : uint8_t {
    Ignored,      // Off, Nothing: nothing at all
    Woke,         // Off with Wake, or Dim: Bright now
    Answered,     // Bright, lit by an event (or keepLit) from Off: this touch answered it
    Glance,       // Off, Track: the glance now
    GlanceAgain,  // on the glance: its 10 s again
  };

  static constexpr uint8_t kDimBacklight = 30;
  static constexpr uint32_t kDimForMs = 10000;     // Dim for the last 10 s ...
  static constexpr uint32_t kShortDimAtMs = 7000;  // ... from 7 s for a timeout of 20 s or less
  static constexpr uint32_t kPocketMs = 10000;
  static constexpr uint32_t kGlanceMs = 10000;  // the glance, from its last touch (with Never too)
  static constexpr int kTimeouts = 6;
  static constexpr int kDefaultTimeout = 1;  // 30 s
  static constexpr int kNever = kTimeouts - 1;
  static constexpr int kBrightnesses = 4;
  static constexpr int kDefaultBrightness = 1;  // Medium, 100
  static constexpr int kOffTouches = 3;
  static constexpr int kDefaultOffTouch = 0;  // Nothing

  // "Screen off after": its ms (0: never) and label ("15 s" ... "Never").
  static uint32_t timeoutMs(int choice);
  static const char* timeoutLabel(int choice);
  // "Brightness": the backlight level (M5GFX's 0-255) and label.
  static uint8_t brightnessLevel(int choice);
  static const char* brightnessLabel(int choice);
  // "Touch when off": the choice's label (Nothing, Wake, Track).
  static const char* offTouchLabel(int choice);
  // When a countdown of `offAfterMs` dims (0: never).
  static uint32_t dimAtMs(uint32_t offAfterMs);
  static int clampTimeout(int choice) { return choice < 0 || choice >= kTimeouts ? kDefaultTimeout : choice; }
  static int clampBrightness(int choice) {
    return choice < 0 || choice >= kBrightnesses ? kDefaultBrightness : choice;
  }
  static int clampOffTouch(int choice) { return choice < 0 || choice >= kOffTouches ? kDefaultOffTouch : choice; }

  // Bright from now (the boot); the countdown starts.
  void begin(uint32_t nowMs);

  // ---- settings ----
  // A new timeout (clamped): the countdown starts again, Bright.
  void setTimeout(int choice, uint32_t nowMs);
  int timeout() const { return timeout_; }
  void setBrightness(int choice) { brightness_ = clampBrightness(choice); }
  int brightness() const { return brightness_; }
  // Bright at `level` instead of the choice's (the console's Pb, not saved;
  // 0: the choice's again).
  void overrideBacklight(uint8_t level) { override_ = level; }
  uint8_t backlightOverride() const { return override_; }
  // "Touch when off" (clamped): from the next touch on an Off screen; it
  // changes nothing now (the row is tapped on a lit screen).
  void setOffTouch(int choice) { offTouch_ = static_cast<OffTouch>(clampOffTouch(choice)); }
  OffTouch offTouch() const { return offTouch_; }

  // ---- input ----
  // Input that acts (a touch while Bright, the scripted finger, the PWR key
  // on a screen kept lit) or a finger that moves or has only just landed
  // (FingerActivity): the countdown starts again and the pocket guard
  // ends. It never lights a screen that isn't Bright: only wake() does.
  void activity(uint32_t nowMs);
  // A deliberate input: a touch on the glass that lands and acts, the PWR
  // key on a screen kept lit. Ends unattended().
  void attend() { unattended_ = false; }
  // A touch landing on the glass: attend(), and whether this touch is the
  // one that ended unattended() (landedUnattended(), until the next landing).
  void glassLanded() {
    landedUnattended_ = unattended_;
    unattended_ = false;
  }
  // The last touch to land on the glass landed while unattended() (it
  // woke nothing, but nobody had looked yet): it may be a pocket's second
  // contact. The fade toast's buttons don't act on it.
  bool landedUnattended() const { return landedUnattended_; }
  // A touch the input layer swallowed (a finger landing where a touch
  // doesn't act: touchActs() false; WakeLatch's `woke`), by "Touch when
  // off" on an Off screen (above): Off with Nothing, Ignored (nothing
  // changes); with Wake, wake(Touch); with Track, the glance from now. On
  // the glance: its 10 s again (a choice changed during it, by the console:
  // the new one's, as from Off). Dim: wake(Touch), it brightens. Bright (lit
  // by an event or keepLit from Off, or the panel not awake yet): wake(Touch),
  // which answers it.
  Touched touch(uint32_t nowMs);
  // A touch's wake (the Wake choice, Dim, an event's answer: touch()), the
  // PWR key where powerKey() says so, or an event that needs the listener
  // (Why::Event, at any level: the countdown starts again), or the console
  // (Ps1). True if it wasn't Bright: a wake. From Off or the glance by Touch
  // or PowerKey (with a timeout set): the pocket guard; any other wake ends
  // one. From Off or the glance by Touch, PowerKey or Event: unattended(); by
  // Event also !touchActs() until a Touch or PowerKey wake answers it. The
  // console ends both.
  bool wake(uint32_t nowMs, Why why);
  // Off now (the PWR key, the console's Ps0, the sleep timer's end). A
  // touch's or the key's wake from it has the pocket guard.
  void turnOff(Why why);
  // The PWR key's short press, by what the listener sees (`panelAsleep`: the
  // panel hasn't left its sleep-in yet, so a screen that is on still looks
  // off). Looks off, or the glance: a wake (true if it was one: wake()). Lit,
  // Bright or Dim: Off now. Lit and `keepLit` (what keeps it lit, as step()
  // is told): it stays, and the press is input: it answers an event's wake
  // or keepLit's from Off (touchActs()), else activity() and attend().
  bool powerKey(uint32_t nowMs, bool keepLit, bool panelAsleep = false);

  // Every loop pass: the countdown, `keepLit` and `holdLit` (above; what
  // holds it is the caller's: ScreenControl::Hold). True
  // if the level changed since the last call (in here, or by wake() or
  // turnOff()).
  bool step(uint32_t nowMs, bool keepLit, bool holdLit = false);

  Level level() const { return level_; }
  bool bright() const { return level_ == Level::Bright; }
  // (The glance is lit: not off.)
  bool off() const { return level_ == Level::Off; }
  bool glance() const { return level_ == Level::Glance; }
  // What the backlight should be: 0 Off, kDimBacklight, or the Bright level
  // (Bright and the glance).
  uint8_t backlight() const;
  // The level before the last change, and why it changed.
  Level previous() const { return previous_; }
  Why why() const { return why_; }
  bool pocketGuard() const { return pocket_; }
  // A touch now acts: Bright, and not lit by an event from Off that no
  // touch has answered yet (else it is swallowed and goes to touch():
  // Input::setLit). Never on the glance.
  bool touchActs() const { return level_ == Level::Bright && !eventLit_; }
  // Woken from Off (or the glance) and nobody has touched the glass since
  // (the pocket rule, above).
  bool unattended() const { return unattended_; }
  // Ms until the next change by the countdown (0: none due; for the log).
  uint32_t msUntilNext(uint32_t nowMs) const;

  static const char* name(Level l);
  static const char* name(Why w);

private:
  void set(Level l, Why why);
  // Off or the glance: what a wake from "off" means (the pocket guard, the
  // pocket rule, an event's answer).
  bool dark() const { return level_ == Level::Off || level_ == Level::Glance; }

  OffTouch offTouch_ = static_cast<OffTouch>(kDefaultOffTouch);
  Level level_ = Level::Bright;
  Level previous_ = Level::Bright;
  Why why_ = Why::Boot;
  bool changed_ = false;
  bool pocket_ = false;
  bool unattended_ = false;
  bool landedUnattended_ = false;
  bool eventLit_ = false;
  uint32_t sinceMs_ = 0;  // the last input (or the wake, for the pocket guard)
  int timeout_ = kDefaultTimeout;
  int brightness_ = kDefaultBrightness;
  uint8_t override_ = 0;
};

// A touch on a screen where a touch doesn't act does nothing else, its
// lift included (a button clicks on its lift, a swipe ends with a fling
// there): the one that wakes the screen, one "Touch when off" ignores, one
// on the glance. The input layer drops every event while it holds (ui/Input,
// the path its setSuspended() uses; the recognisers keep following the
// finger, so nothing fires afterwards).
//
// It arms when a finger is on the panel while a touch doesn't act
// (ScreenPower::touchActs() false: dim, off, the glance, or lit by an
// event), and holds
// until no finger has been on the panel for kQuietMs. The panel loses a
// finger and finds it again (StripButtons: the captured one came back
// within ~145 ms, a swipe's later): a pass-count window rode out only ~10
// ms at the lit screen's 1-5 ms loop, and the finger found again was a
// fresh press of B. kQuietMs is StripButtons' swipe bounce window, the
// slowest find it allows for. Any finger counts, a second one too: while
// one is on, it holds. A touch that lands again within kQuietMs is still
// held (and holds it longer): a tap meant to act waits until then.
//
// A wake (`woke`: ScreenPower::touch() decides what it does) is a finger
// that LANDS while a touch doesn't act (none on the panel for kQuietMs
// before). A finger already on when the screen dimmed
// (one resting still: FingerActivity stopped counting it) or when the PWR
// key turned it off is taken by the latch too, so it does nothing more, but
// it isn't a wake (`took`: the input layer ends its touch with a Cancel):
// else a resting finger would wake the screen as soon as it dimmed, and it
// could never go off.
//
// The scripted finger (the console's uit/uis/uip) isn't a finger here, so
// it bypasses the latch.
//
// Portable: one update per loop pass, before the touch becomes events;
// wraparound-safe.
class WakeLatch {
public:
  static constexpr uint32_t kQuietMs = 400;
  struct Result {
    bool hold = false;  // drop this pass's events
    bool woke = false;  // a touch just landed: for ScreenPower::touch() (its first pass)
    bool took = false;  // a finger already on was just taken (not a wake)
  };
  // `touched`: a real finger on the panel (any); `acts`: a touch acts now
  // (ScreenPower::touchActs()).
  Result update(uint32_t nowMs, bool touched, bool acts);
  bool holding() const { return holding_; }

private:
  bool holding_ = false;
  bool seen_ = false;  // a finger was ever on (lastMs_ is valid)
  uint32_t lastMs_ = 0;  // the last pass a finger was on
};

// Whether a finger on the panel is input for the screen's countdown
// (ScreenPower::activity()): its landing and its moves are; a finger that
// has stayed within kMovePx of one spot for kStillCapMs no longer is. A
// pocket's pressure or a thigh resting on the glass would otherwise keep
// the screen lit for hours: now it dims and goes off under it (and the
// wake latch takes that finger, without a wake). A finger that acts, a
// drag, an arrow of the A-Z rail held all move or end well within the cap.
//
// Portable: one update per loop pass; wraparound-safe.
class FingerActivity {
public:
  static constexpr uint32_t kStillCapMs = 15000;
  static constexpr int kMovePx = 8;
  // `on`: a finger that acts is on the panel, at (x, y) (any consistent
  // pixels). True: it counts as input this pass.
  bool update(uint32_t nowMs, bool on, int x, int y);

private:
  bool on_ = false;
  uint32_t sinceMs_ = 0;  // it landed or last moved
  int16_t x_ = 0, y_ = 0;
};
