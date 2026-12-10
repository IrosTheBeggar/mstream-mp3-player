// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstddef>
#include <cstdint>

#include "AutoDjDriver.h"   // Pass
#include "AutoDjEngine.h"   // Mode
#include "AutoDjTrigger.h"  // Hold
#include "UiStrings.h"

// Auto DJ on the screen (the engine design's 5 and 2.14; its milestone
// M5): what the UI shows of it and says about it, portable and host-tested
// (test_ui_autodj). app/AutoDj fills a State for the UI's snapshot each
// pass (AppState::autoDj); ui/ draws from it:
//   - Now Playing's "..." sheet: a 4th row, "Auto DJ", its state the
//     detail (rowState(): On, Off, Waiting, Paused); a tap opens Auto DJ's
//     page. With a mood filter on, its detail says what is set, in the
//     accent; waiting for want of a track that fits, amber (sheetDetail()).
//     Now Playing's "DJ" (the transport's first zone) switches it in place,
//     its look by rowState().
//   - Auto DJ's page, over Now Playing (until 0.16.0 Output > Auto DJ, with
//     a row on the Output tab's root): the switch, Anchor (a tap swaps),
//     Match strictness (a tap takes the next step: nextFloor()), Smart
//     filters (the mood filter's editor: filterValue()), BPM continuity,
//     Harmonic mixing, and a status row (statusLines(), statusAmber());
//     Anchor, Match strictness and the two switches dim with "needs an Auto
//     DJ index" while the card has none it can use, Smart filters with "No
//     mood data" while it has no mood scores (rowLive(); docs/MOOD-FILTERS.md
//     4.4).
//   - The empty states (Now Playing, the Queue): [Open Library] [Auto DJ]
//     in Shuffle all's place while the card has a usable index (D4), and
//     not while Auto DJ's mood filter fits no track (emptyNoFit());
//     "Auto DJ from here" in the Library's long-press sheet on a track the
//     index knows.
//   - The Queue: the DJ mark on what Auto DJ added; no badge flash for its
//     appends (queueview::badgeFlashes()).
//   - Toasts (newsToast()): a seed with no neighbours, a finished queue's
//     cued pick, picks at random for want of an index, the failure pause;
//     under a mood filter, 1 to 50 tracks that fit, a queued pick outside a
//     new filter, a pick with no close match (MOOD-FILTERS.md 4.5).
// Nothing here starts playback or changes the output or the volume: the
// only taps that play are the empty states' button and "Auto DJ from here"
// (the listener's own), and switching Auto DJ on never does (B stays inert
// on an empty queue).
namespace autodjview {

// The index, as the page's status row tells it.
enum class Index : uint8_t {
  None,      // no index on the card (or one of a major this build doesn't read)
  Bad,       // it failed its checks, or a slot's list broke a rule under a good CRC
  Unreadable,  // a read failed (the file the root names isn't on the card, the card failed every try at it or every read of the root, joins or look-ups in a row, or kept going silent; no memory to read the root)
  TooBig,    // a library over autodj::kMaxTracks tracks: it can't be joined
  NoMemory,  // the join found no memory: until the next library build (or off and on)
  Found,     // open and checked, Auto DJ off: joined when it is switched on (or on, with no library to join)
  Reading,   // Auto DJ on: the join runs (or waits a moment: a retry, the update step); on or off: a try at opening the file is due
  Ready,     // joined: the coverage known
};
const char* indexName(Index i);

// What the UI knows of Auto DJ this pass (app/AutoDj::view()).
struct State {
  bool on = false;
  autodj::Mode mode = autodj::Mode::Rolling;
  uint8_t floorPct = autodj::kFloorMin;    // the setting: 55-75 by 5
  uint8_t floorShown = autodj::kFloorMin;  // ... as it acts (shownFloor(): an index's own floor above it)
  bool matchTempo = false, matchKey = false;
  // AutoDj::usable(): an index open and checked for a library it can join, with no
  // run of failed reads behind it (the empty states' button, "Auto DJ from here", the
  // page's live rows).
  bool usable = false;
  Index index = Index::None;
  autodj::Hold hold = autodj::Hold::None;  // while on (the trigger's last pass)
  uint32_t rows = 0;                       // Found: the index's tracks
  uint32_t mapped = 0, tracks = 0;         // Ready: the library's tracks with neighbours, of all
  uint8_t bpmPct = 0, keyPct = 0;          // Ready: ... of those, with a BPM, with a key
  // The mood filter (docs/MOOD-FILTERS.md 4.4, 6.5): app/AutoDj::stepMood()'s
  // count, kept as it was behind the library update's fence (the row's last
  // value, the status row's last lines).
  uint16_t moods = 0;       // the filter set (Settings::moods: MoodFilter.h's q; 0 none), saved with or without data
  bool moodData = false;    // the library's tracks have mood words (LibraryIndex::hasMoods())
  bool moodOn = false;      // ... and a group of `moods` is set: the picks stay inside it (MoodView::on())
  uint32_t fit = 0;         // moodOn: the library's tracks inside the filter (else all of them)
  uint32_t fitOf = 0;       // ... of all
  uint8_t moodPct = 0;      // moodData: the library's tracks with a mood word, %
  // Auto DJ's appends since the boot (Ui: the Queue badge doesn't flash
  // for them).
  uint32_t adds = 0;
};

// ---- the "..." row ----
enum class RowState : uint8_t { Off, On, Waiting, Paused };
// Off; on and held by Repeat One, the sleep timer's End of queue or a
// mood filter no track fits (MOOD-FILTERS.md 6.5): Waiting; on and paused
// by failures: Paused; else On.
RowState rowState(const State& s);
uistr::S rowText(RowState r);  // now_playing.autodj_*
// The ink of the "..." sheet's Auto DJ detail (dim, as every other row's).
enum class Ink : uint8_t { Dim, Accent, Amber };
// The "..." sheet's Auto DJ detail (MOOD-FILTERS.md 4.4): on with a mood
// filter on, the state and what is set, "On · Relaxed · Instrumental"
// (output.autodj_sub_on with filtergrid::summary(): whole words, as many
// as `size` holds), in the accent; waiting for want of a track that fits,
// "Waiting" in amber; else rowText(), dim. Returns the ink.
Ink sheetDetail(const State& s, char* buf, size_t size);

// ---- the page ----
enum PageRow : uint8_t { OnRow, AnchorRow, StrictRow, FilterRow, BpmRow, KeyRow, StatusRow, kPageRows };
// Anchor's value: autodj.anchor_rolling ("Follow the vibe") or _locked
// ("Stay on seed"), the mobile app's words.
uistr::S modeText(autodj::Mode m);
// Live (else drawn dim, a tap a note): the switch and the status always;
// Smart filters exactly while the card has mood data, whatever the index
// (with none, the picks are random inside the filter; with no mood data,
// "No mood data", and its picks are unfiltered: D4); the rest with a usable
// index ("needs an Auto DJ index").
bool rowLive(PageRow r, const State& s);
// Smart filters' value: "No mood data" (mood.no_data) without mood data;
// "Any" (mood.any) with no group set (a level alone filters nothing); else
// what is set, "Relaxed · Instrumental" (filtergrid::summary(): whole
// words, as many as `size` holds; the page cuts it to its room).
char* filterValue(const State& s, char* buf, size_t size);
// The strictness's next step: 55, 60, 65, 70, 75, then 55 again (a
// value off the steps: the next step above it, else 55).
uint8_t nextFloor(uint8_t pct);
// A tap on Match strictness: the step after the value the row shows (an
// index's own floor may show above the setting: from the setting, a tap
// under that floor would change nothing on the screen).
uint8_t tapFloor(const State& s);
// The strictness as it acts: the gate is max((255p + 99) div 100,
// selFloor) (autodj::floorLevel()), so below an index's own floor the
// setting is that floor: the smallest percent whose level reaches
// selFloor, when that is above `pct` (selFloor 140, the writers' default,
// is 55 %: no change).
uint8_t shownFloor(uint8_t pct, uint32_t selFloor);
// "55% or closer".
char* strictnessText(uint8_t pct, char* buf, size_t size);
// The hint under Anchor (the mode's).
uistr::S anchorHint(autodj::Mode m);
// The status row's two lines (MOOD-FILTERS.md 4.4):
//   - held (on, Waiting or Paused), why over the index's first line; a
//     filter nothing fits: "Waiting: no track fits the filters", over the
//     coverage once the index is read;
//   - with a mood filter on and the index read, or none Auto DJ can use
//     (None, Bad, Unreadable, TooBig, NoMemory: its picks random inside the
//     filter): how many tracks fit, "1,204 of 19,412 tracks fit", or 1 to 50
//     (autodj::kTrackCooldown: they repeat) "Only 37 tracks fit"; over the
//     coverage ("BPM 95% · key 97% · mood 92%", or "They will repeat · BPM
//     95% · key 97%") once read, else over the index's first line (the held
//     form: no coverage without a join);
//   - else the index's (Ready: "19,000 of 19,410 tracks have neighbours"
//     over "BPM 92% · key 88%", with " · mood 92%" when the card has mood
//     data; Found: "Auto DJ index: 19,410 tracks" over "read when Auto DJ is
//     switched on"; Reading: one line; None, Bad, Unreadable, TooBig,
//     NoMemory: why over "picks are random").
void statusLines(const State& s, char* line1, size_t size1, char* line2, size_t size2);
// The first line in amber: the failure pause, a filter nothing fits
// (waiting, or 0 tracks fit while off), or 1 to 50 that fit; else it is
// soft (AutoDjPage). The second line is always dim.
bool statusAmber(const State& s);

// ---- the empty states' second button (D4) ----
// Auto DJ's mood filter fits no track on the card (MOOD-FILTERS.md 4.4):
// the empty states say so ("No track on this card fits these filters",
// empty.no_track_fits) and show no second button, [Open Library] alone.
bool emptyNoFit(const State& s);
// Auto DJ in Shuffle all's place: a usable index and a library, and a
// track inside the mood filter (none: !emptyNoFit()).
bool emptyButton(const State& s, uint32_t libraryTracks);
// What the button did (app/AutoDj::start()).
enum class Started : uint8_t {
  Played,   // a track the index knows plays, Auto DJ on
  NoTrack,  // no track with neighbours in the draws: nothing played (another tap draws again)
  NoIndex,  // no usable index any more (gone since the button was drawn): nothing played
  CardFailed,  // this tap's look-ups were the second run in a row the card failed: nothing played, the button goes
  Refused,  // the Play was refused (the library updating, no memory)
};

// ---- what Auto DJ's loop step has to say (the toasts) ----
// Bits (app/AutoDj::takeNews(), since its last call). The byte is full.
enum News : uint8_t {
  kNewsCued = 1,          // a finished queue: a pick cued, paused at 0:00 (toast.autodj_cued)
  kNewsPaused = 2,        // 3 picks in a row failed to play: paused (a note: toast.autodj_paused)
  kNewsNoNeighbours = 4,  // a session's first pick was random: its track has no row (Follow the vibe)
  kNewsSeedMoved = 8,     // ... in Stay on seed: that pick becomes the seed
  kNewsRandom = 16,       // picks at random for want of a usable index (once a switch on, or a boot)
  // A mood filter's (MOOD-FILTERS.md 4.5), below all of those:
  kNewsFew = 32,    // 1 to 50 tracks fit: they repeat (a note: toast.autodj_few, its count)
  kNewsJump = 64,   // a pick with no close match inside the filter: any track that fits (toast.autodj_no_close)
  kNewsOnce = 128,  // a filter changed with Auto DJ's pick up next outside it: it plays once (toast.autodj_plays_once)
};
struct Toast {
  uistr::S text = uistr::S::toast_autodj_random;
  bool warn = false;   // an amber note (Ui::warn), else a toast
  uint32_t count = 0;  // the text's {0} and its plural form (toast.autodj_few's tracks); 0: a text with none
};
// The tracks inside Auto DJ's mood filter while it is on and 1 to 50 fit
// (fewer than the track cooldown: they repeat), else 0: the Few toast's
// count, as the status row's amber "Only 37 tracks fit" (statusLines()).
uint32_t fewCount(const State& s);
// The one toast for `news` (one a pass: the most pressing, in this order:
// the failure pause, the cued pick, the seed, no index; then a mood
// filter's: few that fit, a pick that plays once, no close match). Few
// says `few` (fewCount() now), and with `few` 0 it is moot: the next one
// down. With no filter's bits, as before the mood filter. False: none.
bool newsToast(uint8_t news, Toast* out, uint32_t few = 0);

// What app/AutoDj has to say, from the Driver's passes (the engine
// design's 2.1, 2.3.1, 2.3.2, 2.5): a finished queue's cued pick; the
// failure pause (while on); a session's first pick random because its
// track has no row (no anchor had a list), Follow the vibe's or Stay on
// seed's (that pick becomes the seed); picks by track id for want of a
// usable index, once a switch on or a boot (said at the switch on when it
// has none), not once a session: every Play is a session, and a card with
// no index would say it at every album's last track. Only picks that
// were appended speak (one the queue refused is tried again). A mood
// filter's jumps, repeats and re-pins say neither, and its picks by id
// with the index joined (Pick::byIdJoined) aren't for want of one. And
// Auto DJ's appends, counted (State::adds: no Queue badge flash).
//
// A mood filter's own (MOOD-FILTERS.md 4.5), while Auto DJ is on:
//   - Few, 1 to 50 tracks fit (they repeat): at a settled change (the
//     editor closed on it, a Dq), at a switch on, and at an appended pick
//     while not said (the first after a boot, or after a Play that
//     switched Auto DJ on). Said once: again after a change, a switch off,
//     or the count going above 50 (or to none) and back; not at a session.
//   - Jump, a pick with no close match (Pick::jump): once a session, and
//     again after a settled change.
//   - Once, a settled change that Auto DJ's pick up next fails: it plays
//     once (D5).
// They come below the old five, and newsToast() answers one toast a take:
// one is raised only while no bit above it waits in this take, and one
// that a later bit above it outranks goes again. Few and Jump unraised
// stay unsaid, so the next appended pick tries again (Jump: the next pick
// that jumps); Once unraised goes, its moment passed. So with no index,
// Random comes at the first pick and Few at the next.
class NewsWatch {
public:
  // A session began (every one: the switch on, a Play, the button, "Auto
  // DJ from here", a boot, an index changed): its first pick next.
  void sessionBegan() {
    picks_ = 0;
    jumpSaid_ = false;
  }
  // Switched on (after its session began): with no usable index its picks
  // are random, said now (and not again until the next switch on); with
  // one, said if it goes (a remount without it). Few, if it holds.
  uint8_t switchedOn(bool usable);
  // Switched off: Few is said again at the next switch on.
  void switchedOff() { fewSaid_ = false; }
  // app/AutoDj::stepMood()'s count: `few`, a filter on with 1 to 50
  // tracks inside it. Not few: said again once it is.
  void counted(bool few) {
    few_ = few;
    if (!few) fewSaid_ = false;
  }
  // The filter changed, its change settled (the editor closed on it, a
  // Dq): Few and Jump are said again. With the count known (`known`;
  // behind the library update's fence it is old and nothing is said now:
  // Few comes at a pick after it) and Auto DJ on: Few, else Once when
  // `outside`, Auto DJ's pick up next failing the new filter.
  uint8_t settled(bool on, bool known, bool outside);
  // One pass of the Driver's (or the console's Dp), Auto DJ's settings
  // then: its news bits.
  uint8_t pass(const autodj::Pass& p, autodj::Mode mode, bool on);
  // The news since the last take (app/AutoDj::takeNews(): the UI's toast).
  uint8_t take() {
    const uint8_t n = news_;
    news_ = 0;
    return n;
  }
  uint32_t adds() const { return adds_; }

private:
  // `bits` into this take's news; a mood filter's bit outranked there by
  // one above it is not raised (Few and Jump unsaid). This call's bits
  // that stand.
  uint8_t add(uint8_t bits);
  uint8_t news_ = 0;         // since the last take()
  uint32_t picks_ = 0;       // this session's picks appended
  bool randomSaid_ = false;  // since the last switch on (or the boot)
  bool few_ = false;         // counted(): 1 to 50 fit
  bool fewSaid_ = false;     // Few raised since the boot, the last change, switch off, or count from few
  bool jumpSaid_ = false;    // Jump raised this session, since the last change
  uint32_t adds_ = 0;
};

// The Ui's side of those toasts (Ui::autoDjNews(), MOOD-FILTERS.md 4.5):
// what waits. A take's news waits while a toast with Undo is up (the
// queue's or a playlist's last change's: its Undo stays offered for its
// 4 s; the failure pause doesn't wait), and while the mood filters'
// editor is up (all of it, the failure pause too). Once due, the toast is
// the one for all that waited and the new take merged:
// a Few or Jump it outranks waits for that toast to go, then shows (it
// was raised in its own take, and NewsWatch doesn't raise it again).
// The other bits it outranks go, as before the mood filter.
class NewsWait {
public:
  // What is up on the screen now.
  struct Up {
    bool editor = false;  // the mood filters' editor (either owner)
    bool undo = false;    // a toast with Undo
    bool toast = false;   // any toast
  };
  // A take's news (app/AutoDj::takeNews()), or 0 at the loop's pass once
  // due(): true with `out` the toast to show now (`few`: fewCount() now).
  bool take(uint8_t news, const Up& up, uint32_t few, Toast* out);
  // The loop's pass: true when what waits shows now (take(0, ...)). Auto
  // DJ off (`on` false): what waits goes.
  bool due(const Up& up, bool on);
  // Auto DJ's editor closed on a change, its owner told: the filter's own
  // that waited (Few, Jump, Once) were an older filter's; the change says
  // the new one's (NewsWatch::settled()).
  void filterChanged();
  // The queue's Undo tapped: what waited about that queue goes. Few stays,
  // the filter's and not the queue's: after the Undo's own toast, while on.
  void undone();
  // A toast's Undo answered that wasn't the queue's (a playlist's last change's:
  // Ui::undoPlaylistAdd()): nothing about the queue changed, so what waited for that toast keeps
  // all its news, and shows once the answer's toast goes (not over it).
  void afterToast();
  uint8_t held() const { return held_; }
  uint8_t later() const { return later_; }

private:
  uint8_t held_ = 0;   // waiting for an Undo toast (the queue's or a playlist change's) or the editor to go
  // A Few or Jump the toast shown outranked, or what waited for a playlist change's Undo
  // (afterToast(): a Once among it, which a filter's change drops here too): waiting for the
  // toast up to go.
  uint8_t later_ = 0;
};

}  // namespace autodjview
