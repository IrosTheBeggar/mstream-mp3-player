// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstdint>

#include "FormatAsk.h"
#include "FrameClock.h"
#include "HostStatus.h"
#include "IdView.h"
#include "InputEvent.h"
#include "NavModel.h"
#include "PlaylistText.h"
#include "QueueModel.h"
#include "QueueView.h"
#include "ScrollGovernor.h"
#include "TabBarModel.h"
#include "UiStrings.h"
#include "app/DanceMode.h"
#include "app/Library.h"
#include "app/Waves.h"
#include "ui/FilterSheet.h"
#include "ui/LibraryTiles.h"
#include "ui/Input.h"
#include "ui/ListScroller.h"
#include "ui/ListView.h"
#include "ui/NamePad.h"
#include "ui/PanelScan.h"
#include "ui/Overlays.h"
#include "ui/Page.h"
#include "ui/Pages.h"
#include "ui/PlaylistEditor.h"
#include "ui/TabBar.h"
#include "ui/Thumbs.h"
#include "ui/UiHost.h"

// The UI: the tab bar design's framework (docs/ARCHITECTURE.md, "UI").
// It alone draws to the display (while no other screen has taken it: the
// touch calibration, a spike tool), from the Arduino loop task:
//
//   - Why the loop task and not a task of its own: the player, the queue,
//     the library index and the input layer all live on the loop task and
//     aren't thread-safe, so a UI task would need a lock around every one
//     of them, and a stack of its own in internal RAM (6-8 KB of the
//     ~48 KB left while playing). The loop already runs on core 1 below the
//     decoder (priority 1 vs 2), so the audio always goes first, and it
//     sleeps a little every pass. Frames are what needs care: the UI draws
//     an animation frame only when its frame clock says (FrameClock; a
//     moving list's on the panel's scan, ui/PanelScan), and
//     otherwise only what changed, in small pieces each under its own bus
//     hold (ui/Gfx).
//
//   - Navigation (NavModel): five tabs, a stack of pages each; a tab tap
//     switches (the tab keeps its stack), a tap on the current tab takes
//     it to its root, "‹" pops. Each page's scroll position and expanded
//     row are kept in its stack entry.
//   - The tab bar (ui/TabBar) with its status: playing/progress, the up-next
//     badge, the output and its VOLUME, the battery. The Output tab's hit
//     area reaches the screen's edge.
//   - Overlays (ui/Overlays): the toast with Undo at the top of the content,
//     the volume HUD over the tab bar, a bottom sheet, the volume sheet (per
//     output), the A-Z jump grid, a dialog, the first-boot coach cards; and
//     over the whole content area the mood filters' editor (ui/FilterSheet)
//     and the playlists' name pad (ui/NamePad).
//   - The language (docs/I18N.md, phase 3): every text is uistr's, in the
//     language app/UiLang read at boot. Output > Language changes it at
//     once (chooseLanguage()): everything is drawn again, and what held a
//     text in the old one (a sheet, a dialog, the toast, the HUD) goes. A
//     fresh unit (no language saved, the tips never seen) starts on that
//     page as its picker, before the touch check and the tips.
//   - States: a track that can't be played is a note (an amber toast) and
//     a "!" on its Queue row; the headphones lost while playing are a
//     dialog that follows their reconnecting; the pages have their empty
//     and no-card states (ui/EmptyState).
//   - The glance ("Touch when off": Track; setGlance()): over the dark UI
//     for its 10 s, Now Playing in its Glance mode (no controls) under the
//     Output tab's status, nothing on it acting; the power button opens the
//     whole screen as it was.
//   - Album covers (ui/Thumbs): thumbnails made by the card worker below
//     the loop (app/CardWorker, handed by app/CardTasks), never started
//     while a list moves; a page redraws the row (or the cover) that shows
//     one when it arrives.
//   - The playing track's waveform (app/Waves): read by the same worker in
//     the same lane; Now Playing sees it by its version() in update().
//   - The Library's status line (docs/METADATA.md 3.3.6): while the card
//     worker checks the card, reads tags or the library updates, a Small
//     line across the list's width at the bottom of a Library page (y
//     220-239; the list's band ends above it), redrawn at most twice a
//     second when its text changes.
//   - The lists (ui/ListView) on the LCD's hardware scroll: the scroller is
//     started when a list page comes up and stopped (its band cleared) when
//     a page without one does.
//
// Touches: a finger that lands on the tab bar is the bar's; on a dialog,
// sheet or the toast, theirs; else the page's. A swipe up from the button
// strip (InputEvent::fromStrip: a DragStart with no Down) is the page's, to
// scroll its list, unless a modal is up (then nobody's). A sheet or dialog that opens
// while a finger is on the page ends that touch for the page (a Cancel), so
// the rest of it can't act under the overlay. A long press on something
// with no hold (only list rows have holds) ends as a tap when it lifts where
// it pressed: a slow tap still works, and gets no hold tick. Whatever acts
// on a tap plays the tap tick (tick()). The touch buttons never reach the
// UI (ButtonPolicy handles them the same everywhere); the UI only shows
// their HUD.
//
// It lives in PSRAM (main.cpp makes it with psramNew), with its sprites:
// ~0 internal RAM.
namespace ui {

class Ui : private OverlayOwner, private ListView::RailHost {
public:
  Ui(UiHost& host, Input& input, PlaybackController& player, QueueModel& queue, Library& library,
     DanceMode& dance);

  // Fonts, sprites (PSRAM), and whether this is a fresh unit's first boot
  // (NVS: no language saved, the tips not seen). False: can't run (no
  // memory).
  bool begin();
  // The boot screen is done: draws the tab bar and the first page (the
  // tips over it if they haven't been seen); on a fresh unit, the language
  // picker first.
  void start(uint32_t nowMs);
  // A fresh unit's language picker is due or up: main.cpp's first-boot
  // touch check waits for it (then speaks the language picked), and the
  // tips follow both.
  bool languageFirst() const { return pickerDue_; }
  bool started() const { return started_; }
  // Every loop pass (after the input and the player).
  void loop(uint32_t nowMs);
  // A glass event from the input layer.
  void onEvent(const InputEvent& e);
  // Another screen takes the display (it clears it itself): the UI stops
  // drawing and lets go of the hardware scroll. resume() draws it all again.
  void suspend();
  void resume();
  bool suspended() const { return suspended_; }
  // How long the loop may sleep (1-5 ms): less while a frame is due soon;
  // 20 ms while the UI is dark (the screen off, or the glance: nothing on it
  // moves faster than its seconds, and its touches act on nothing).
  uint32_t idleMs(uint32_t nowMs) const;
  // The screen went off (ScreenPower): nothing is drawn (gfx drops every
  // push), but the logic goes on: the snapshot, dialogs, toasts, their
  // timers. Any fling stops, no cover job starts, the dancer stops, the
  // page stops what costs power (the Pair scan). setDark(false), on the
  // wake, before the panel's sleep-out: everything drawn again (the tab
  // bar, the page, what is over it), the list's hardware scroll sent again.
  void setDark(bool on);
  bool dark() const { return dark_; }
  // The glance ("Touch when off": Track; ScreenPower's Level::Glance): the
  // screen lit for 10 s with the playing track and nothing to tap. The UI
  // stays dark under it (its logic, toasts and dialogs go on, drawn
  // nowhere); only the glance reaches the panel: the status row
  // (TabBar::updateGlance()) and glance_, Now Playing in its Glance mode,
  // drawn with the gfx gate lifted around those draws alone (as identify()'s
  // banner). ScreenControl::apply() calls setGlance(true) once the panel is
  // awake, before the backlight: it is drawn whole, and loop() then redraws
  // what changed (the second, the track, the cover, the battery). True:
  // drawn. Refused, and logged (false: the backlight stays off), unless the
  // UI is up, not suspended, and dark. setGlance(false) draws nothing: the
  // sleep-in follows, or setDark(false) draws the whole UI again (which
  // then paints a list page's band whole at once: the panel's memory holds
  // the glance, not the page).
  bool setGlance(bool on);
  bool glancing() const { return glancing_; }
  // The Pair screen's search runs (its 2 minutes at most; PairPage):
  // main.cpp holds a lit screen lit for it (ScreenControl::Hold), so the
  // listener's taps on the list act instead of only waking a dim screen,
  // and the screen doesn't go off and stop the search.
  bool pairSearching() const { return started_ && !suspended_ && pairPage_.searching(); }
  // Now Playing is the page (a sheet or a dialog over it or not): its own
  // play button is on the screen right above B, with the volume's - and +
  // on both sides, so B's click does nothing there (main.cpp's
  // ButtonTransport::clickOff(); the owner's call, 2026-11-30). (A button's
  // events only come from a lit screen: the wake latch has the others.)
  bool onNowPlaying() const { return started_ && !suspended_ && page_ == &nowPlaying_; }

  // ---- events from the rest of the firmware ----
  void libraryChanged();       // the index was rebuilt (g0): the Library's ids are stale
  // The library update's fence went up (docs/METADATA.md 3.4.2, N12): the
  // Library back to its root, the sheets and the jump grid that name its
  // ids closed, the list on screen read again (the "Updating" line). Down,
  // libraryChanged() follows.
  void libraryUpdating();
  // ---- for the card worker (app/CardTasks, ScanScheduler's inputs) ----
  // A list moves (the page's animating(): a drag, a fling, a snap, a finger
  // down on it, a page of its A-Z rail's arrows on its way to the glass). A
  // page with no list counts by its animating() too, and holds what a
  // moving list holds: Now Playing while a finger scrubs its seek bar, the
  // Library's search's keys while their work runs or keys wait for it
  // (SearchPage::animating()).
  // None while its page draws no frame: the screen dark, identify()'s
  // banner, a modal over it (loop() draws the page under none of them). The page
  // then owes its list's frame to the wake, or to the modal's end (a
  // reload in the dark leaves the list "animating" until then, and so does
  // a fling a dialog that opened by itself caught: the headphones lost, a
  // play that failed), and on 2026-10-14 that held the library update's
  // save 260 s with the screen off. (ScanScheduler::listHolds() holds
  // nothing for one in the dark either.) A still list pushing a recount's
  // stale items alone (ListView::stagingOnly(): the stats pages' rows staged
  // in place, one a pass) isn't moving: those are in-place pushes, as
  // refreshRow()'s, which hold nothing. (Held, the hub's restage at a
  // visit's take, Waiting's line to Working's, gave the Rank lane a list
  // wait and the take put back its block: S9's review.)
  bool listMoving() const {
    return started_ && !suspended_ && !dark_ && !identifying_ && !modalUp() && page_ &&
           page_->animating() && !list_.stagingOnly();
  }
  // A cover may be made now: the UI is up and lit, the whole UI or the
  // glance (which shows the cover and the waveform: app/CardTasks gates
  // both lanes on this, and its scan takes its lit slices for the glance's
  // 10 s at most, its draws sharing the SPI bus with the card).
  bool coversAllowed() const { return started_ && !suspended_ && (!dark_ || glancing_) && !identifying_; }
  // The Library tab's open album, artist or folder: its tracks (the scan's
  // "shown" source, 3.3.3); none when another page is up.
  LibraryIndex::Span shownTracks() const;
  void volumeKeys();           // the headphones' volume keys: the HUD
  void headphonesLost();       // dropped while playing on them: a dialog (and a long buzz)
  // The headphones the listener asked for are connected and the audio
  // moved to them (seconds after the tap), or a play that waited for them
  // started on them: a toast says where, two ticks.
  void headphonesConnected();
  void toggleDance();          // console d
  // The USB visualizer started (app/UsbViz): the Dance tab, whatever was
  // over the page closed (a sheet, a dialog, a toast, the HUD, the first-boot
  // tips: shown again at the next boot). False: the UI isn't up (not started,
  // or another screen has the display).
  bool showDance();
  // A computer asked which board this is (@identify, docs/HOST-STATUS.md):
  // "This one" over its label (its name for the port: COM5) on the whole
  // screen, in a frame of the Output tab's blue, for kIdentifyMs or until
  // a touch on the glass (which does nothing else), with one buzz
  // (Input::identifyBuzz(): not with haptics off). Nothing else changes:
  // the player plays on, the page and whatever is over it carry on under
  // it with nothing drawn (as while the screen is dark: gfx's pushes go
  // nowhere, the list's frames wait, the dancer stops), and all of it is
  // drawn again when it goes (redrawAll(), as on a wake). Again while it is
  // up: the new label, kIdentifyMs from now. False: the UI isn't up and lit
  // (not started, suspended, dark: main.cpp wakes the screen first).
  static constexpr uint32_t kIdentifyMs = 5000;
  bool identify(const char* label, uint32_t nowMs);
  bool identifying() const { return identifying_; }
  // The sleep timer's fade runs and the listener touched the device (or
  // the fade just began): the toast "Sleep timer: fading" with +10 min and
  // Turn off, the only controls that act on the timer. It goes when the
  // fade does.
  void sleepFading();
  // The Library browses `index` instead of the card's (console uil<n>: a
  // synthetic library, to see the lists at scale; nullptr: the card's). Its
  // pages start over; its actions are refused (its ids aren't the player's).
  void browse(LibraryIndex* index);

  // ---- console ----
  // uiBv: the sprites' fast text (Fonts::drawFast()) against M5GFX's, the
  // library's names drawn both ways and the sprites' memory compared.
  void verifyText(int step);
  // The frame clock's period while a list page is up (Ui.cpp): short of a
  // refresh when its frames go by the panel's scan, else 60 a second.
  uint32_t listFrameMs() const;
  void printState() const;     // ui
  // ui<n>: tab n; uib back; uic the coach cards; uiL<tag> the language
  // (uiL the list, uiL- forget it and the tips); uiP the first boot's picker;
  // uiS the stats pages' state (a dark screen left dark), uiSh their hub,
  // uiS<shelf>[w] a shelf, uiSw Last 7 days, uiSx<n> a made-up view; uiQ
  // the Library's search (searchCommand()).
  void command(const char* a);

  // ---- the language ----
  // The UI's language from now on (the Language page's tap, the console's
  // uiL<tag>): saved (app/UiLang), and everything drawn again in it; a
  // sheet, dialog or toast up (their texts are the old language's) goes.
  // On the first boot's picker it goes on: Now Playing, then the touch
  // check (main.cpp) and the tips. A language whose catalogue says so
  // shows its machine translation's note (language.machine_note).
  void chooseLanguage(uistr::Lang l);

  // ---- for the pages ----
  const AppState& state() const { return state_; }
  UiHost& host() { return host_; }
  PlaybackController& player() { return player_; }
  QueueModel& queue() { return queue_; }
  Library& library() { return library_; }
  DanceMode& dance() { return dance_; }
  Input& input() { return input_; }
  ListView& list() { return list_; }
  NavModel& nav() { return nav_; }
  const NavModel& nav() const { return nav_; }
  uint16_t accent() const;
  // A tap did something: the tap tick (if haptics are on).
  void tick() { input_.tapTick(); }
  void push(const NavModel::PageRef& p);
  void back();
  // The current tab back to its root page (the Library's root crumb).
  void toRoot();
  // Shows tab t (as a tab tap does, but never pops it).
  void showTab(NavModel::Tab t);
  // The view the Library's root is on (its PageRef id: the nav's, not the
  // page object's, which the tab's other lists share).
  LibrarySegment libraryRootView() const {
    const uint32_t v = nav_.at(NavModel::Tab::Library, 0).id;
    return static_cast<LibrarySegment>(v < kLibrarySegments ? v : 0);
  }
  // The Library tab showing `pages` above its root on segment `seg` (Now
  // Playing's navigation menu: Go to artist / album / folder); the stack
  // it had is replaced.
  void showLibrary(LibrarySegment seg, const NavModel::PageRef* pages, int n);
  // What the Library shows (the card's index, or a synthetic one).
  LibraryIndex* browseIndex() { return browse_ ? browse_ : library_.index(); }
  bool browsingSynthetic() const { return browse_ != nullptr; }
  // ---- the Library's search (SearchPage: its keys; its results a
  // LibraryPage list) ----
  // Its engine (the query, what it found, its block: SearchPage's).
  librarysearch::Search& search() { return searchPage_.engine(); }
  // There is an index to search: browseIndex() ready, not behind the
  // library update's fence (the jump grid's search key live).
  bool searchAvailable();
  // The keys (the Library root's button, the jump grid's key, the console):
  // back to the Search page in the Library tab's stack, its query kept (the
  // pages over it left undrawn), or the engine opened over browseIndex()
  // and the page pushed (shown over the Library's root from another tab).
  // Refused, a toast: no index (searchAvailable()), no memory for its
  // block. True: the keys show.
  bool openSearch();
  // The count pill's tap: the work left (and the keys waiting) done now,
  // the results ranked and pushed, their ref keeping the engine's
  // generation. `open`: a row opened as they come up (a song's bar: the
  // keys page's preview of it tapped), -1 none.
  void openSearchResults(int32_t open = -1);
  // The library update's memory check (main.cpp's give-back, inside the
  // card tasks' pass): the search's block given back at once, as the fence
  // would a moment later, nothing drawn; its bytes (0: none held). Its
  // pages go at that pass's end: dropSearchPages().
  size_t giveSearchBack();
  // A Search or results page left in the Library tab over a closed engine
  // (giveSearchBack(), when no fence followed): the tab at its root again,
  // drawn if it shows. Nothing left (the fence's own reset), or the engine
  // open: nothing. main.cpp asks each pass, after the card tasks' (and the
  // console's Yg after its give-back). First the playlists' hooks of the
  // same pass: dropPlaylistPick(), then playlistsNewsPass().
  void dropSearchPages();
  // The keys the search types with (Output > Search keys: searchboards'
  // number, 0 Letters until main.cpp's boot read sets the saved one).
  uint8_t searchKeys() const;
  // Another board (clamped): an open search closes, as a language picked
  // closes it (the Library tab at its root, drawn if it shows); `save`:
  // saved too (UiHost::saveSearchKeys(), written once the taps rest). The
  // same board: nothing.
  void setSearchKeys(uint8_t board, bool save);
  Thumbs& thumbs() { return thumbs_; }
  Waves& waves() { return waves_; }
  // A list page's repaint() after an overlay went: the band from the rows
  // as rendered (ListView::redraw()), unless a cover arrived under the
  // overlay (its row is rendered again: ListView::invalidate()).
  void repaintList();
  // `viewKey`: the queue entry (its key) of the first track an add put in
  // the queue: the toast also offers "View" (the Queue, scrolled to it),
  // and the next visit to the Queue shows and highlights what was added.
  // `atMs`: the clock its time counts from (0: the pass's, nowMs_; millis()
  // for one shown after card work in the same pass).
  void toast(const char* text, bool undo, uint32_t viewKey = QueueModel::kNone, uint32_t atMs = 0);
  // An add the full queue refused (no played track in it to push out:
  // docs/QUEUE-MODES.md 15.8): its note, keeping the queue's Undo and View
  // of the toast it covers (nothing changed: the queue's last edit's undo
  // stays, and its button with it: queueview::keptByRefusal()); over a
  // playlist's toast it keeps neither (its View would open the Queue with a
  // playlist's id; its Undo isn't the queue's).
  void refuse(const char* text);
  // A note in amber (a track skipped, no card yet). `atMs`: as toast()'s.
  void warn(const char* text, uint32_t atMs = 0);
  // A plain toast that stays `ms` (the next boot's "Turned off after 20
  // minutes idle").
  void note(const char* text, uint32_t ms);
  // `primary`: the row that is the main choice (-1 none); `danger`: the
  // row in red (-1 none); `inks`: each detail's colour (nullptr: all dim);
  // `split`: the last row is two halves, its label and `details[n - 1]`
  // (Sheet::open()); its right half answers n. A touch that starts within
  // Sheet::kSettleMs of its opening goes nowhere.
  void openSheet(OverlayOwner* owner, const char* title, const char* const* rows, int n,
                 const char* const* details = nullptr, int primary = -1, int danger = -1,
                 const uint16_t* inks = nullptr, bool split = false);
  // What a row of the sheet just opened shows as its detail, and follows
  // while it is up: the sleep timer's state ("23 min", "Fading", "Off"),
  // shuffle ("On", "Off"), repeat ("Off", "All", "One") or Auto DJ ("On",
  // "Off", "Waiting", "Paused"; autoDjDetail()), from the snapshot each
  // pass (a change from the console shows too).
  // The playback menu's Auto DJ detail (autodjview::sheetDetail(), frames
  // dj-menu, dj-menu-wait): with a mood filter on, "On · Relaxed ·
  // Instrumental" in the accent, cut with "…" to the room beside the row's
  // label (the sheet never cuts a detail itself); waiting for a track that
  // fits it, "Waiting" in amber; else the state, dim. Returns the ink.
  uint16_t autoDjDetail(char* buf, size_t size) const;
  enum class SheetFollow : uint8_t { None, Sleep, Shuffle, Repeat, AutoDj };
  void sheetFollows(int row, SheetFollow what);
  // A tap on row `row` of the sheet just opened doesn't close it: the
  // owner's onSheet(row) acts, the row's highlight goes and its followed
  // detail shows the new state (Now Playing's Shuffle and Repeat). `row`
  // is an answer: a row, or a split row's right half (n).
  void sheetStays(int row);
  // A tap on answer `row` (a row, or a split row's right half: n) of the
  // sheet just opened leaves the page: its owner's onSheet(row) shows
  // another (push(), showLibrary(), the playlist picker pushed once the
  // answer is done), whose first frame covers the sheet, so the page under
  // isn't drawn again first.
  // Drawn whole and covered at once, it flashed between the sheet and the
  // next page (Now Playing's "..." > Auto DJ: the tap's event 90 ms with
  // that draw, 47 without; its Go to rows 92 and 49, MEASURED). An owner
  // that stays after all (a refusal's toast) has the page drawn then.
  void sheetLeaves(int row);
  // An output's volume, as a sheet: -1 the active one (Now Playing's
  // volume button's, until the volume design's E1), 0 the speaker's, 1 the
  // headphones' (the Output cards).
  void openVolume(int output = -1);
  // The sleep timer's choices (Now Playing's "..." > Sleep timer).
  void openSleepSheet();
  // The mood filters' editor for `owner` (docs/MOOD-FILTERS.md 4.3, 7.6):
  // over the content area, in the Library's accent (the Albums list's), or
  // the Output tab's when the owner counts tracks (Auto DJ's). A toast up
  // goes, its Undo with it (its title row is under the toast's rows); a
  // touch that starts within Sheet::kSettleMs goes nowhere, as a sheet's.
  void openFilters(FilterOwner* owner);
  // The Library's view tiles (the root header's view pill: LibraryTiles
  // over the list's band, an overlay as the jump grid is; the playlists
  // design's B). A touch that starts within Sheet::kSettleMs goes nowhere,
  // a tap on the header (the pill again) closes them.
  void openTiles();
  bool tilesUp() const { return tiles_.up(); }
  // The name pad (ui/NamePad; the playlists design's Name frame): over any
  // tab, the tab bar live. New: the Playlists view's New playlist row (and
  // uiYn): Save makes an empty playlist and shows its page. FromPicker: the
  // playlist picker's New playlist row: Save makes the playlist of the
  // picker's item (its stash: UiHost::playlistStash(), the picker's, never
  // dropped by the pad), the picker goes, "Added N tracks to" over its
  // name, View and Undo (it deletes the new playlist if it is as made); ‹
  // goes back to the picker. Rename (openRenamePad()): prefilled, no hint,
  // Save renames. The default name's number from the store's list, held for
  // the pad's life (made now when none is held: its close gives it back).
  // Refused (a toast): the fence, no store, no memory for it. A touch within
  // Sheet::kSettleMs goes nowhere. True: up.
  bool openNamePad(NamePad::For what);
  // ---- the playlist picker (PageKind::PlaylistPick; ui/UiPlaylistPick.cpp) ----
  // "+ Playlist…" (a hold sheet's right half: LibraryTabPage::act()) and
  // Now Playing's "Add to playlist…": `ids` (their first 5,000) stashed for
  // the picker with their whole count and the picker's line under its
  // title, "label, N tracks" made for its room (`label`: a container's
  // name, or one track's title: "…, 1 track"), then the picker pushed on
  // the current tab. Its callers: a sheet's answer under route() (pushed
  // once that answer is done: its frames gone first), or a console form
  // that calls openPlaylistPick() itself once it returns (uiYt): outside
  // route(), nothing else takes pickDue_ until the next touch. Refused:
  // the fence or no store, a toast and nothing stashed; no memory, a toast,
  // the stash held before given back by the store and a picker shown
  // closed (dropPlaylistPick()); the UI not up or no ids, false and no
  // toast.
  bool pickPlaylist(const IdView& ids, const char* label);
  // The same for an item the caller stashed itself (the Queue's ticked
  // rows: UiHost::playlistStash(), filled): the picker pushed once the
  // sheet's answer is done.
  void pickStashed() { pickDue_ = true; }
  // ---- a playlist page's edit mode (ui/UiPlaylistEdit.cpp,
  // ui/UiPlaylistEditMore.cpp; ui/PlaylistEditor) ----
  // The editor while edit mode is on (null: off): the page shown is its
  // playlist's (every navigation ends it).
  PlaylistEditor* playlistEditor() const { return plEditor_; }
  // The Edit pill (and uiYe): edit mode on the shown playlist page: its
  // editor (PSRAM), the ticks over the doc's rows (none), the band 126 px
  // with the bar under it, the list without its top bar (the same rows kept
  // on screen), the header and the bar drawn. Refused: the fence (a toast),
  // no store (amber), the playlist not read (the miss buzz), no memory (a
  // toast).
  void beginPlaylistEdit();
  // Its ✕ (and uiYe): edit mode off: the editor given back, the band whole,
  // the top bar back, the header drawn. (`why`: its line.)
  void endPlaylistEdit(const char* why);
  // The page's enter() (the store's news re-reads it: the editor outlives
  // that): no doc, edit mode ends; the doc changed under it (another seq,
  // line or row count, or its rows in another order), its ticks cleared;
  // the band kept at 126.
  void playlistEditEntered();
  // The bar as the editor and the doc say (LibraryPage::repaint(), a
  // toggle, the wake).
  void drawEditBar();
  // Every event of a touch that went down on the bar
  // (LibraryPage::onEvent()): a Down presses Remove (some ticked), ▲ or ▼
  // (a move that way changes something) or … (always); the Tap acts where
  // it went down (tick, then Remove, the move, or the More sheet), drawn
  // unpressed first; a drag, a release or a cancel unpresses.
  void editBarEvent(const InputEvent& e);
  // A row ticked or unticked (ListView's tap in selection mode): the bar
  // and the header's count.
  void editToggled();
  // The header's All / None.
  void editAll();
  // The More sheet's answer (LibraryPage::onSheet() while its editor asks):
  // Rename… opens the rename pad, Delete playlist… the dialog; -1 nothing.
  // (ui/UiPlaylistEditMore.cpp)
  void editSheetAnswer(int choice);
  // The delete dialog's answer (LibraryPage::onDialog()): Delete (1)
  // deletes it. (ui/UiPlaylistEditMore.cpp)
  void editDialogAnswer(int button);
  // The name pad in rename mode for playlist `id` (its page's doc held):
  // prefilled with its name, no hint; Save renames it
  // (UiHost::playlistRename()). Refused: openNamePad()'s, or the doc not
  // that playlist's (a toast). True: up. (ui/UiPlaylists.cpp)
  bool openRenamePad(uint32_t id);
  // A stats page comes up (StatsPage::enter()): what every page of the Library
  // tab does on its way in, the albums' filter on a card it can't filter
  // goes (docs/MOOD-FILTERS.md 4.2).
  void libraryEntering() { libraryPage_.dropUnfilterable(); }
  // `danger`: the primary button is red (Clear queue).
  void openDialog(OverlayOwner* owner, const char* title, const char* body, const char* const* buttons, int n,
                  bool danger = false);
  // The first-boot tips (again, from About).
  void showCoach();
  // The list band's height (the Queue's selection mode keeps y 198-239 for
  // its bar): the LCD's scroll band follows.
  void setListBand(int height);
  // What Library adds put in the queue since the Queue was last shown
  // (it scrolls to them and highlights them), and the entries whose track
  // failed (their "!").
  queueview::AddedMark& added() { return added_; }
  const queueview::FailedKeys& failedKeys() const { return failedKeys_; }
  // Shuffle all: the whole library, shuffled, playing (the empty states).
  void shuffleAll();
  // The empty states' Auto DJ button (D4; in Shuffle all's place while the
  // card has a usable index): a random track the index knows plays as a
  // new queue, Auto DJ on (UiHost::autoDjStart()), and the toast says
  // which (with Undo, as Shuffle all's: autoDjToast()); none found, or
  // the index gone since the button was drawn, a note.
  void autoDjStart();
  // The toast after a Play that also switched Auto DJ on (the button,
  // "Auto DJ from here"), with Undo: the queue as it was and, when this
  // tap switched Auto DJ on (`switchedOn`), Auto DJ off again: the tap
  // undone whole.
  void autoDjToast(const char* text, bool switchedOn);
  // What Auto DJ's loop step had to say (autodjview::News bits, main.cpp
  // after its step): one toast (autodjview::newsToast(): a note for the
  // failure pause and for few tracks fitting its mood filter, `few` of
  // them now: autodjview::fewCount()). While a toast with Undo is up (the
  // queue's or a playlist change's), it waits until that goes (the failure
  // pause doesn't); the queue's Undo tapped drops it (but Few:
  // NewsWait::undone()), a playlist change's Undo keeps it all, shown once
  // its answer goes (NewsWait::afterToast()). While the mood filters' editor
  // is up, all of it waits until the editor goes, the failure pause too
  // (MOOD-FILTERS.md 4.5); Auto DJ's editor closed on a change drops the
  // filter's own news that waited (the change says its own, from its
  // count). A Few or Jump that the toast made of what waited outranks
  // shows once it goes (autodjview::NewsWait).
  void autoDjNews(uint8_t news, uint32_t few);
  // The Queue's entries that are Auto DJ's (its DJ marks): never marked as
  // a Library add, nor scrolled to (queueview::AddedMark).
  queueview::QuietKeys djKeys() const;
  // The console's qu undid the queue's last edit: the queue's Undo toast
  // still up goes at the next pass (a playlist change's stays), and its line
  // says so (UndoWatch).
  void queueUndone() { undoWatch_.undone(); }
  // Auto DJ's pick dropped the queue's undo (QueueModel::appendQuiet()):
  // the same, its line saying so.
  void queueUndoDropped() { undoWatch_.dropped(); }
  // Try again on a no-card page: a card that mounts restarts the player
  // (a toast first); else the note, the kind's (uitext::cardMessage(kind)
  // .still: "Still no card: ...", "Still exFAT: ...", "Still GPT: ..."),
  // and the page drawn again if that changed.
  void retryCard();
  // The format's question (docs/HOST-STATUS.md, "@format"): from a no-card
  // page's Format… (a card that is in but isn't FAT32 or can't be read),
  // or a computer's @format (`fromComputer`), which can do no more than
  // this, over any card (one the player reads too). Two dialogs, each with
  // Cancel: first what it does ("Format this card?": the whole card
  // erased, even what the player can't read; a card the player reads, its
  // music named; a transfer that didn't finish on it, said; a damaged
  // card's "Check it on a computer first"), answered by a tap on
  // Format...; then "Erase the whole card?" with "Hold to erase", red,
  // where the first one's Cancel was, in the Dialog's hold mode: it acts
  // only when held 2 s (HoldButton::kHoldMs), filling meanwhile, and the
  // hint under the body says so from the start (format.hold_hint); a tap
  // on it, a hold let go or slid off, does nothing but turn the hint
  // amber, and a touch in that dialog's first 0.6 s (from the tap that
  // opened it) goes nowhere (formatask: the double tap's second touch).
  // The 2 s are the time the loop saw the finger on it, pass by pass
  // (HoldButton): no lift answers it, however late it is read; a loop
  // that loses sight of the finger for over half a second ends the hold;
  // and only a hand holds it (the console's scripted finger, uit/uid,
  // taps the first question and Cancel, and its hold presses nothing).
  // Which touch answers what: DialogTouch, formatask (the step's answer,
  // a loop pass's order). No tap, double tap or run of taps
  // answers both. Cancel is the default: anything but a hold kept to its
  // end closes it as Cancel (Cancel, a tab, another dialog, another
  // screen taking the display, the language changed, a minute without an
  // answer: formatask::kAskMs, which wins over a hold under way). The
  // touch buttons A, B and C keep their own work under it (ButtonPolicy:
  // they never answer a dialog), the PWR key too. Format:
  // UiHost::formatCard(), the "Restarting to format" note. Taps tick, as
  // every dialog's; the hold's end the double tick, a hold that fell short
  // the inert buzz. The screen wakes for it. Asked again while it is up:
  // it stays (a computer's ask is then the answer's too). False: the UI
  // isn't up (not started, or another screen has the display).
  bool askFormat(bool fromComputer);
  bool formatAsking() const {
    return dialog_.up() && (ownDialog_ == OwnDialog::FormatAsk || ownDialog_ == OwnDialog::FormatSure);
  }
  bool toastUp() const { return toast_.up(); }
  void drawHeader(const Header& h);

  // ---- the listening stats' pages (docs/LISTENING-STATS.md 7.1, 7.11, 9.7) ----
  // What the pages read, each through one accessor (a made-up view's
  // lifetime and phase stand in for the host's here while one is on:
  // statsview::madeUpState(), S12): RAM, us.
  void statsLifetime(statsview::Lifetime& out);
  void statsPhase(statsview::PhaseInfo& out);
  // The visit's snapshot once landed (UiHost::statsSnapshot()), only over
  // the index it was made of (D6: its key, buildStamp and trackCount,
  // the live index's), and only a made-up view's own while one is on, only
  // a real one while none is (statsview::viewServes()); else null. Read at
  // each draw and act, never kept.
  const statsvisit::Snapshot* statsSnapshot() const;
  // A page's ask (a Try again, an ask due: D9 as replaced): none under a
  // made-up view (look only, D16: only a Try again's tap comes here then,
  // every automatic ask being off under its lifetime; refused with the
  // look-only toast). True: queued.
  bool statsAsk(statsview::UiAsk a);
  // A listener's act on a stats page under a made-up view (uiSx<n>, look
  // only, as uil<n>'s library: statsview::actRefused()): refused, a [ui]
  // line naming `what` and the look-only toast (stats.made_up). False: no
  // view on (or the tray's window): the act goes on.
  bool statsLookOnly(statsview::Act a, const char* what);
  // Most played's window into the held snapshot's header byte (UiHost::
  // statsSetWindow(): the UI's one write to it, D7), only while the pages
  // are served one (statsSnapshot(): under a made-up view the view's own,
  // never a real one held under it; with none, a real one over the live
  // index). Else nothing: a look-only tray tap never reaches the card's
  // (S3b's review, finding 5). The tap's window stays the shelf's, so a
  // Most played shown over the card's after the view's end writes it then
  // (D7, statsEntering()'s or shelfFollow()'s windowOwed()).
  void statsSetWindow(uint8_t window) {
    if (statsSnapshot()) host_.statsSetWindow(window);
  }
  // The held condition as last evaluated (statsview::onStatsPages()): the
  // snapshot is held exactly while it is true.
  bool statsHeld() const { return statsHeld_; }
  // The page's own pixels reach the panel now: lit, no modal over it, no
  // banner (a stats page's header drawn again outside enter(); else the
  // modal's end, repaintUnder(), or the wake's redrawAll() draws it whole).
  bool pageShowing() const { return started_ && !suspended_ && !dark_ && !identifying_ && !modalUp(); }

private:
  enum class TouchOn : uint8_t {
    None, Bar, Toast, Sheet, Volume, Jump, Dialog, Coach, Page, Sleep, Filters, Tiles,
    Name,  // the name pad (names_)
  };

  Page* pageFor(uint8_t kind);
  // A place for push() (its entry: the kind, and the id it shows).
  static NavModel::PageRef ref(PageKind kind, uint32_t id = NavModel::kNone);
  void showTop();
  void clearContent();
  // The list band's hardware scroll: begun for a page that scrolls, kept
  // on (the map invalidated) under one that doesn't; ended, the band
  // cleared first, when a screen of its own takes the display.
  void ensureScroller(bool wanted);
  void endScroller();
  void tapTab(NavModel::Tab t);
  // A glass event to whatever its touch landed on.
  void route(const InputEvent& e);
  // A modal opens: the page's touch in progress ends (a Cancel).
  void endPageTouch();
  // The toast's "View": the Queue, at that entry.
  void viewInQueue(uint32_t key);
  // What is up for Auto DJ's news to wait on (djNews_): the editor, a
  // toast with Undo, any toast.
  autodjview::NewsWait::Up djUp() const;
  // Closes a sheet or dialog (telling its owner, if `notify`); true if one was up.
  bool closeModal(bool notify);
  // A modal went: what it covered drawn again (the coach cards if they're
  // up, else the page), and the toast over it.
  void repaintUnder();
  // The toast went (it was down to `oldBottom`; another in its place is
  // nothing to do): what it covered drawn again.
  void uncover(int oldBottom);
  void applyCover();
  void updateHud(uint32_t nowMs);
  tabbar::State tabState(uint32_t nowMs) const;
  // Where each tab's label goes in the UI's language (tabbar::labelFit()),
  // measured once a language (not every pass).
  tabbar::LabelFit tabLabelFit(int tab) const;
  void onDialog(int button) override;
  void trackMotion(uint32_t nowMs);
  // Now Playing is the page, showing its volume keys, and no overlay is
  // over them (a sheet rises over their row): a volume step shows there.
  bool volumeOnPage() const { return page_ == &nowPlaying_ && nowPlaying_.showsVolume() && !modalUp(); }
  bool modalUp() const {
    return sheet_.up() || dialog_.up() || volumeSheet_.up() || jumpGrid_.up() || coach_.up() || sleepSheet_.up() ||
           filters_.up() || tiles_.up() || names_ != nullptr;
  }
  // The sleep timer's sheet: its state as the snapshot has it.
  void refreshSleepSheet();
  // The sheet's followed rows, each from the snapshot (`pressed`: a
  // staying row just tapped, drawn again if its detail didn't change).
  void followSheet(int pressed = -1);
  SheetFollow sheetFollow_[Sheet::kMaxRows] = {};
  uint8_t sheetStays_ = 0;      // a bit per answer (a row, or a split row's right half)
  uint8_t sheetLeaves_ = 0;     // a bit per answer (a row, or a split row's right half: sheetLeaves())
  // A leaving row tapped, its owner answering: the page under the sheet
  // isn't drawn again yet. showTop() draws the next page instead; a page
  // that stayed is drawn once its owner has answered (route()).
  bool underOwed_ = false;
  // A picker push due once the sheet's answer is done (pickPlaylist(),
  // pickStashed(): route()), in the byte before sheetOpenedMs_ (no growth).
  bool pickDue_ = false;
  // (The settle: Sheet::kSettleMs; the sleep sheet's, the editor's, the
  // jump grid's, the name pad's, the playlist picker's, a playlist's delete
  // dialog's.)
  uint32_t sheetOpenedMs_ = 0;
  // The shuffle mode the last pass saw, and a qu since: when the queue's
  // undo goes (a toggle drops it, qu uses it), the queue's Undo toast up
  // goes too.
  queueview::UndoWatch undoWatch_;
  void sleepTitle(char* buf, size_t size) const;
  // The Library's status line: the band shortened under it while it shows.
  void updateStatus(uint32_t nowMs);
  // It belongs on `p`, the page shown (or showTop()'s next: nav_.top() is
  // its entry either way): the Library's (not the synthetic library's) on
  // any of its lists, the stats hub and shelves among them, never Last 7
  // days, a page of its own (statsview::statusLineOn(): 4.4, 7.7). The one
  // rule for showTop(), updateStatus() and redrawAll(), so the band is
  // never shortened by one and given back by another (no flash on a push
  // or a Back between Week and the hub). Never on a playlist's page either
  // (its edit mode's band is its own there), nor on the picker; the
  // Playlists root keeps it.
  bool statusLineFor(const Page* p) const {
    return (p == &libraryPage_ || p == &statsPage_) && !browse_ && statsview::statusLineOn(nav_.top().kind) &&
           nav_.top().kind != static_cast<uint8_t>(PageKind::Playlist) &&
           nav_.top().kind != static_cast<uint8_t>(PageKind::PlaylistPick);
  }
  // The line itself, `text` in it (empty: the line's background alone).
  void drawStatusLine(const char* text);
  static constexpr int kStatusH = 20;
  bool statusBand_ = false;   // the list's band ends above the line
  uint32_t statusHash_ = 0;   // the text drawn (0: none, or to be drawn again)
  uint32_t statusAtMs_ = 0;   // when it was drawn
  void coachDone();
  // The Output tab at its Language page as the first boot's picker (the
  // nav only: showTop() draws it).
  void pickerNav();
  bool pickerOnTop() const;
  // Every text drawn again in the language just set (chooseLanguage(), the
  // console's uiL-).
  void languageChanged();
  // A language change, or the search keys': the search closed, its pages
  // with it (the Library at its root: the stack alone, page_ left by the
  // caller). `why` is the log's ("the language changed").
  void dropSearch(const char* why);
  void languageCommand(const char* a);
  void updateLostDialog();
  // A play that waited for the headphones failed (PlayGate): "Couldn't
  // reach SPYDRONE" with Play on speaker and Try again; it closes itself
  // when they connect after all, or the speaker becomes the output.
  void playFailed();
  void updatePlayFailed();
  void noteFailures();
  // A play held for the card (PlaybackController's card hold): "Still no card: is it all the
  // way in?", once a hold, not at each try.
  void noteCardHolds();
  // The A-Z rail's tap (ListView::RailHost): the jump grid, and its taps.
  void onRailTap() override;
  void openJumpLetters();
  void onJumpCell(int cell);
  // A view tile tapped (LibraryTiles' slot): its view, Stats' hub, or a dead
  // tile's double buzz.
  void onTile(int slot);
  void resetLibraryTab();
  // The Library tab's stack at its root (its segment kept): the nav only.
  void setLibraryRoot();
  // uiM: the Albums filter; uiMa<hex> / uiMa0 sets or clears it; uiMe the
  // editor (docs/MOOD-FILTERS.md 9.3).
  void filtersCommand(const char* a);
  // ---- the listening stats' pages ----
  // The held condition (statsview::onStatsPages(): the Library tab shown, a
  // stats page in its stack, lit, not suspended, not uil's synthetic
  // library) after a navigation, a tab, the dark or a suspend. Its rising
  // edge asks the visit (D1: before the page's first draw; D3: none for the
  // stats off, the card out, nothing played), or with a made-up view on
  // writes the view's snapshot again (D16: never an ask; statsview::
  // riseOf()), the shelves' bars folded first (7.2: statsview::
  // foldShelfBars()); its falling edge releases the snapshot (D1: after the
  // stats page's leave(), so its place is saved first; `why`, its [listen]
  // words).
  void statsEdge(const char* why);
  // Closes what reads the snapshot (D4): the Library's sheet and the jump
  // grid over its list; never a dialog or another's sheet. True: one went.
  bool statsCloseReaders();
  // A stats page shown attached again at 0 rows around a release (7.2, D4):
  // what reads the snapshot closed, leave() (its place saved), the held
  // condition's edge (`why`: the dark; nullptr: S3a released it already),
  // enter(). Under a modal that stays (a dialog) nothing is drawn: the page
  // is drawn whole when it goes.
  void statsReattach(const char* why);
  // Its two halves: the stats page shown left (what reads the snapshot
  // closed, its place saved), true if one shows; then entered again. (The
  // view tiles' Stats reads the stats as they open: nothing to leave.)
  bool statsLeave();
  void statsEnter();
  // The stats' news (UiHost::statsNews(), consumed here once a pass): the
  // stats page shown follows it. Also at the wake (`why` "the wake"),
  // before redrawAll(): a look that moved in the dark with no news (a play
  // counted on the empty hub, the card back, the wake's own ask) is the
  // layout the wake's whole draw uses (7.10: "as the free left it").
  // `wake`: that one; the page takes its counting days again then, as at an
  // enter() (7.10's "A new UTC day": a new visit, drawn whole).
  void statsNewsPass(const char* why, bool wake = false);
  // A served snapshot asked with no clock while the clock is set now
  // (statsview::undatedStale(): its week and dated lists aren't the pages'
  // figures): released. Once a pass while the held condition is up, before
  // the news, which then takes it to the page shown. True: released.
  bool statsUndated();
  // uiS (no wake: the dark's state can be read), uiSh (the hub, as the
  // view tiles' Stats; its push's ms) and uiS<shelf>[w] (a shelf over the
  // hub: statsview::shelfArg(); its push's ms).
  void statsPrint();
  void statsCommand(const char* a);
  // The console's uiO<p|e|l|a|d>: a page of the Output tab pushed over its
  // root. (uiJ, Auto DJ's page over Now Playing, is command()'s own.)
  void outputCommand(char which);
  // ---- the Library's search ----
  // Its block given back when no Search page (nor a results page) is left
  // in the Library tab's stack (showTop(), after the navigation: never in a
  // page's leave(), which tapTab() calls after the pop).
  void searchEdge();
  // uiQ (the state, no wake), uiQk<keys> (pressed as taps press them, each
  // key's work done at once), uiQr (the results), uiQ- (the query cleared),
  // uiQb<query> (a bench of each prefix's work, nothing drawn), uiQm<n>
  // (the search keys; uiQm: which).
  void searchCommand(const char* a);
  void searchBench(const char* query);
  // The keys page shown for the console (openSearch()); false: refused.
  bool searchKeysUp();
  // uiSx<n> (9.3, look only: S12): made-up view n on (1-9) or off (0).
  // Refused for the synthetic library (uil0 first) and, for a view that
  // writes a snapshot (1, 3, 4), with the Dance tab up (its block can't be
  // lent). While the held condition is up, the view written now (UiHost::
  // statsMadeUp(): whatever was held released first; 0 a made-up snapshot
  // released) with the shelves' bars folded (7.2: foldShelfBars()), else at
  // its next rise; the page that reads the stats (a stats page) entered
  // again in it. Ending one while held: the page's
  // one ask (D9 as replaced) or the rise's card mark, as a rise would.
  void statsMadeUpCommand(uint8_t n);
  // ---- the playlists (ui/UiPlaylists.cpp; docs/ARCHITECTURE.md "Playlists") ----
  // The name pad goes (`why`: its [ui] line): the list given back when its
  // open made it; nothing drawn under it (the caller does: repaintUnder(),
  // or the next page).
  void closeNamePad(const char* why);
  // Its Save: the name typed (trimmed) or the default, made now
  // (UiHost::playlistCreate()); the outcome said by playlistSaved(). Only
  // the name in its frame: it is on the deepest new chain (route, the
  // create, FatFs's rename).
  void savePlaylistName();
  // The Save's answer: Taken, the amber "Name in use" (the pad stays, its
  // text kept); Ok, the pad closed and, for New, the playlist's page with
  // "Made" over its name, for FromPicker, the picker gone (the page under
  // it entered anew) with "Added N tracks to" (or "Added n of m to", of
  // `offered`: the stash's whole count, read before the create) over the
  // name, View and Undo (the store's Made record: Undo deletes it if it is
  // as made); Full, the fence's refusals, no memory and the rest, the pad
  // closed and its toast. A frame of its own (its text buffer never under
  // the create). (A rename's Save is renameFromPad()'s.)
  __attribute__((noinline)) void playlistSaved(const playlist::Made& m, const char* name, bool fromPicker,
                                               uint32_t offered);
  // `text` on two lines when it has ": " ("what: name",
  // Toast::kLookTwoLines), else on one (a Remove's "Removed 3 tracks");
  // `view`: View opens playlist `id` (its glyph, 4 s). `undo`: its Undo is
  // the store's last change's (Toast::kLookPlaylistUndo; viewKey_ the
  // playlist), its 4 s from millis() (the change's card work and the page
  // under's re-entry ran since nowMs_ was read). `atMs`, without Undo: as
  // toast()'s. Not an add to the queue (AddedMark untouched).
  void playlistToast(const char* text, uint32_t id, bool view, bool undo = false, uint32_t atMs = 0);
  // The toast's View (and uiY<8 hex>): playlist `id`'s page over the
  // Playlists root (the view not saved: a jump, as Now Playing's Go to).
  void viewPlaylist(uint32_t id);
  // The picker is the page shown (the current tab's top: no tab keeps one).
  bool playlistPickShown() const { return nav_.top().kind == static_cast<uint8_t>(PageKind::PlaylistPick); }
  // The picker pushed for the stash held (pickPlaylist(), pickStashed(),
  // the console's uiYq and uiYt): refused with no stash (its own refusal
  // said why), the UI not up or behind the fence (the stash dropped).
  // Clears pickDue_. True: it shows, sheetOpenedMs_ stamped once its
  // listing is done (route()'s settle: the finger that opened it, coming
  // back, never picks).
  bool openPlaylistPick();
  // showTop()'s edge (after the navigation): a picker on any tab but the
  // current one popped there (NavModel::popTopsOf()), and with no picker on
  // top, the stash dropped (no tab keeps a picker).
  void playlistPickEdge();
  // A picker's row (route(), after the page's event; the console's
  // uiYp<8 hex>): the item added to playlist `id` (UiHost::playlistAdd():
  // synchronous), the news taken (the page under enters anew), the picker
  // popped whatever the add said, then playlistAdded(). A frame of its own.
  __attribute__((noinline)) void playlistPicked(uint32_t id);
  // An add's toast (its text never under the add's write): "Added N tracks
  // to" / "Added n of m to" over the name with View and Undo; amber
  // "Already in: X", "Playlist full: 5000 tracks at most"; the refusals'
  // and failures' notes.
  __attribute__((noinline)) void playlistAdded(const playlist::Added& a);
  // The toast's Undo of a playlist's last change (an add, the picker's New,
  // a rename, a remove, a delete: route(), its hit 2 with
  // Toast::undoesPlaylist(); the console's uiYu): UiHost::playlistUndo(the
  // toast's playlist). Refused before any card call (the fence, the card
  // held, no memory): the toast stays, its Undo still offered (a miss
  // buzz). Else the store's news taken now (the shown page reads anew; but
  // an Ok Undo of the picker's New closes that playlist's page, as a delete
  // does: shown, by back(), the Playlists view under it listing anew;
  // elsewhere on the Library tab, taken off its stack), then its answer
  // ("Undone", "Nothing to undo", amber "not saved"), timed from millis()
  // (the card work not counted), and Auto DJ's news that waited shown after
  // it (NewsWait::afterToast()). Not the queue's: no player_.undo(), no
  // djNews_.undone(). `was`: the toast's bottom before (uncover()). (Its
  // name is from when an add was all it undid.)
  __attribute__((noinline)) void undoPlaylistAdd(int was);
  // The picker's stash gone under it (UiHost::playlistStashed() 0 with a
  // picker shown: the library update's memory check took it back, or a new
  // stash failed after the store dropped the old one): the picker popped
  // (a pad over it closed), the news taken, `why` logged. First in
  // dropSearchPages(), before the news pass (else it would read the folder
  // for a picker that goes).
  void dropPlaylistPick(const char* why);
  // The console's uiYp, uiYp<8 hex>, uiYpn, uiYx, uiYu, uiYt
  // (ui/UiPlaylistPick.cpp; Ui::command() asks it before
  // playlistsCommand()). True: one of them.
  bool playlistPickCommand(const char* a);
  // The store's news (UiHost::playlistsTakeNews(): a block the UI showed
  // was taken back, or the folder changed under it), once a pass before
  // the dark's return and the modal's check, in the memory check's own
  // pass (dropSearchPages(): before the next pass's input), on the wake,
  // at a playlist change's Undo (undoPlaylistAdd(); but a new playlist's
  // Undo with its page shown takes the news, then back()), and after an
  // edit, a rename or a delete that found the file changed or whose write
  // failed (their callers, before the answer's text): a shown Playlists root,
  // playlist's page or picker left and entered again (statsEnter()'s way:
  // nothing drawn under a modal), so it reads anew and its list is laid out
  // afresh (the stats' news pass's answer to a block that goes while its
  // page shows). A playlist's page re-entered keeps its edit mode while
  // its playlist reads (playlistEditEntered(): its ticks cleared if its
  // rows changed; ended when no doc is read, as after a console Yd/Yu or a
  // failed re-read, or with no memory for its ticks).
  void playlistsNewsPass(const char* why);
  // uiY: the playlists' state (no wake; the picker, edit mode, the toast's
  // Undo owner and the store's last change among it), uiYv the Playlists
  // view, uiY<8 hex> a playlist's page, uiYn the name pad for a new
  // playlist, uiYq the playlist picker for the whole queue, uiYk<keys> the
  // pad's keys (uiYk! empties it, as delete's hold), uiYs its Save, uiYc its
  // ‹ (edit mode's forms, uiYe…: playlistEditCommand(), asked first; then
  // the picker's own: playlistPickCommand()).
  void playlistsCommand(const char* a);
  // ---- a playlist page's edit mode (ui/UiPlaylistEdit.cpp,
  // ui/UiPlaylistEditMore.cpp) ----
  // The editor given back (no drawing; `why`: its line).
  void closePlaylistEditor(const char* why);
  // showTop()'s edge, after the picker's, and suspend()'s (after the page's
  // leave()): no edit mode outlives a navigation or another screen (the
  // next page's band is showTop()'s); the page's entry, if still on the
  // Library tab's stack, gets back the top bar's row in the scroll its
  // leave() saved.
  void playlistEditEdge(const char* why);
  // The bar's Remove: the ticked rows out of the file now
  // (UiHost::playlistRemove()); a file found changed or a write that
  // failed: the page read again here (playlistsNewsPass()), then the
  // answer, editAnswered(). A frame of its own (the Edited on the card
  // chain; no text).
  __attribute__((noinline)) void editRemove();
  // The bar's ▲ / ▼: the ticked rows one place (UiHost::playlistMove(): the
  // ticks follow); as editRemove().
  __attribute__((noinline)) void editMove(bool up);
  // The bar's …: the More sheet over the page (its owner the page), titled
  // with the name: Rename…, Delete playlist… (red).
  void openEditMore();
  // An edit's answer, after its write and any re-read (no card work here:
  // its text never over the card): Ok, the news taken, the ticks (a Remove:
  // all clear over the new rows), seq, lines and digest from the new doc,
  // the list, the bar and the header, a Remove's toast "Removed N tracks"
  // with Undo (4 s from millis()), a move's block on screen (else the
  // nearest: playlistedit::revealAfterMove()) kept in view and a
  // playlist Undo toast hidden (its record went with the write); the
  // refusals' and failures' notes (a file read again: the buzz when it
  // reads, "Can't read" when it doesn't).
  __attribute__((noinline)) void editAnswered(const playlist::Edited& r, bool remove, bool up);
  // (ui/UiPlaylistEditMore.cpp:) the delete dialog ("Delete <name>?", its
  // body, Cancel / Delete), a frame of its own for its 352 B of text; the
  // settle stamped (a touch within Sheet::kSettleMs goes nowhere: route()).
  __attribute__((noinline)) void askDeletePlaylist();
  // The dialog's Delete: UiHost::playlistDelete(), the news taken, back()
  // to the Playlists view (the edge ends edit mode; the view lists, purging
  // the other trash), then playlistDeletedToast().
  __attribute__((noinline)) void deletePlaylist(uint32_t id, const char* name);
  // "Deleted: <name>" with Undo (4 s from millis()). A frame of its own
  // (its text).
  __attribute__((noinline)) void playlistDeletedToast(const char* name, uint32_t id);
  // (ui/UiPlaylists.cpp:) the rename pad's Save: an unchanged name closes
  // it quietly; else UiHost::playlistRename(); a file found changed or a
  // write that failed: the page read again here (under the pad); then
  // playlistRenamed(). A frame of its own (off savePlaylistName()'s: the
  // create's chain keeps its size).
  __attribute__((noinline)) void renameFromPad();
  // The rename's answer (no card work here): Taken, the amber "Name in
  // use" (the pad stays); Same, the pad closed quietly; Ok, the pad closed,
  // the news taken, the page drawn again (edit mode kept), "Renamed to:
  // <name>" with Undo; a file read again that reads: the pad stays, the
  // buzz (Save again); the refusals' and failures' notes, the pad closed.
  __attribute__((noinline)) void playlistRenamed(const playlist::Edited& r, const char* name);
  // The console's uiYe forms (ui/UiPlaylistEditMore.cpp; Ui::command() asks
  // it first). True: one of them.
  bool playlistEditCommand(const char* a);

  UiHost& host_;
  Input& input_;
  PlaybackController& player_;
  QueueModel& queue_;
  Library& library_;
  DanceMode& dance_;

  NavModel nav_;
  ListScroller vscroll_;
  // The panel's scan, measured when the UI starts: a moving list's frames
  // go by it (ui/PanelScan, lib/core ScanSync).
  PanelScan scan_;
  ListView list_;
  TabBar tabBar_;
  mutable tabbar::LabelFit tabFits_[tabbar::kTabs] = {};
  mutable int tabFitsLang_ = -1;  // the language tabFits_ were measured in (-1: none yet)
  Toast toast_;
  Hud hud_;
  Sheet sheet_;
  SleepSheet sleepSheet_;
  FilterSheet filters_;
  VolumeSheet volumeSheet_;
  JumpGrid jumpGrid_;
  Dialog dialog_;
  Coach coach_;
  Thumbs thumbs_;
  Waves waves_;
  LibraryIndex* browse_ = nullptr;  // uil<n>: a synthetic library in the Library tab
  int volumeAsked_ = -1;            // the volume sheet's last target (steps are relative)
  bool volumeSheetBt_ = false;      // the volume sheet's output
  LibraryTiles tiles_;              // the Library's view tiles (3 B: the padding before jumpRail_)
  // The jump grid: its list, level (1 letters, 2 a letter's two-letter
  // starts) and each cell's first row.
  ListView::Rail* jumpRail_ = nullptr;
  int jumpLevel_ = 1;
  int32_t jumpFirst_[jump::kCells] = {};
  int32_t jumpEnd_[jump::kCells] = {};
  int32_t jumpSecond_[jump::kCells] = {};
  OverlayOwner* sheetOwner_ = nullptr;
  OverlayOwner* dialogOwner_ = nullptr;
  bool lostDialog_ = false;  // the dialog up is headphonesLost()'s
  bool playFailedDialog_ = false;  // ... is playFailed()'s
  // Which of the Ui's own dialogs onDialog() answers (the flags above are
  // cleared as a dialog closes, before its owner hears the button).
  enum class OwnDialog : uint8_t { None, Lost, PlayFailed, FormatAsk, FormatSure } ownDialog_ = OwnDialog::None;
  // The format's question: a computer's @format asked it, its steps'
  // clock (each one's minute, the second's settle), and why it goes when
  // that isn't a button (the log's: set before it is closed).
  bool formatFromComputer_ = false;
  formatask::Question formatQuestion_;
  const char* formatGone_ = nullptr;
  void openFormatSure();
  // The step up answered with `button` (formatask::Question::answered(),
  // at dialogAnsweredMs_), -1 closed.
  void formatAnswered(int button);
  // A dialog's button answered (a tap, or the hold kept to its end:
  // `held`) at `ms` (the tap's own time, or the loop pass's that saw the
  // hold's end): its feedback, the dialog closed, its owner told.
  void answerDialog(int button, bool held, uint32_t ms);
  uint32_t dialogAnsweredMs_ = 0;  // (answerDialog()'s `ms`: the second question's clock starts there)
  // What a touch did to the dialog's hold (Dialog::holdNews()).
  void holdNews(HoldButton::News n);
  uint32_t gateFailuresSeen_ = 0;
  // The first boot: the tips seen (NVS "ui"/"coach"); a fresh unit's
  // language picker due or up; the tips (and the language's note) to show
  // once it is done, after the touch check main.cpp opens then.
  bool coachSeen_ = false;
  bool pickerDue_ = false;
  bool tipsAfterPicker_ = false;
  bool noteAfterPicker_ = false;
  queueview::AddedMark added_;
  queueview::FailedKeys failedKeys_;
  uint32_t failuresSeen_ = 0;
  uint32_t cardHoldsSeen_ = 0;

  NowPlayingPage nowPlaying_;
  // The Library tab's two list pages (its own lists, the search's results
  // among them; the listening stats'), and the header texts they share (its
  // third page, the search's keys, is searchPage_, below).
  LibraryTexts libraryTexts_;
  LibraryPage libraryPage_;
  StatsPage statsPage_;
  QueuePage queuePage_;
  DancePage dancePage_;
  // The Output tab's seven pages: its root, and what its rows open.
  OutputPage outputPage_;
  PairPage pairPage_;
  EqPage eqPage_;
  AutoDjPage autoDjPage_;
  LanguagePage languagePage_;
  AboutPage aboutPage_;
  DeviceInfoPage deviceInfoPage_;
  // The Library's search, its keys (its results are libraryPage_'s).
  SearchPage searchPage_;
  NowPlayingPage glance_;  // the glance's (Mode::Glance): never page_, never given an event
  Page* page_ = nullptr;

  AppState state_;
  // A page's animation frames on the clock's deadlines: 30 a second (Now
  // Playing's scrub); a list's, 60 a second, or on the panel's scan short
  // of a refresh (the scan times the frames, the clock only keeps two out
  // of one refresh); uif<ms>: a list's, forced.
  static constexpr uint32_t kPageFrameMs = 33;
  static constexpr uint32_t kListFrameMs = 16;
  static constexpr uint32_t kScanFrameMs = 10;
  uint32_t forcedFrameMs_ = 0;
  FrameClock clock_{kPageFrameMs};
  ScrollGovernor governor_;
  ScrollGovernor::Budget budget_;
  bool started_ = false;
  bool suspended_ = false;
  bool dark_ = false;         // the screen is off: nothing drawn
  // identify()'s banner is up, until identifyUntilMs_.
  bool identifying_ = false;
  uint32_t identifyUntilMs_ = 0;
  char identifyLabel_[hoststatus::kMaxLabel + 1] = "";
  void drawIdentify();
  void endIdentify();
  // The glance (setGlance()): drawn now; wanted by the screen (set when it
  // is drawn, cleared by setGlance(false) and setDark(false): a suspend()
  // clears glancing_ alone, and resume() draws the glance again while it is
  // wanted and the UI dark); drawn since the last redrawAll() (the panel's
  // memory holds it, not the page: the next redrawAll() paints a list
  // page's band whole at once); the hardware scroll's mapping it was drawn
  // through (scrollSig(): a change in the dark, by a writer the gfx gate
  // doesn't stop, draws it whole again); since when (for the log).
  bool glancing_ = false;
  bool glanceWanted_ = false;
  bool gramStale_ = false;
  uint32_t glanceScroll_ = 0;
  uint32_t glanceSinceMs_ = 0;
  NavModel::PageRef glanceRef_;  // (glance_.enter()'s: it names nothing)
  // Every glance draw: the gate and the toast's cover lifted around the
  // status row and glance_ (all of it, or what changed and a cover that
  // `arrived`), then both put back. Through the list band's mapping, as
  // identify()'s banner (the scroll stays as the page left it).
  void drawGlance(bool all, uint32_t arrived = Thumbs::kNone);
  // What maps the panel's rows now (ListScroller: on or off, its band's
  // top and height, the start address sent).
  uint32_t scrollSig() const;
  bool danceWasOn_ = false;   // the dancer was up when it went dark
  // The screen woke: draw everything again.
  void redrawAll();
  TouchOn touch_ = TouchOn::None;
  // The touch's long press did nothing (no hold there): its lift, where it
  // pressed, is a tap at hold_.
  bool holdUnused_ = false;
  InputEvent hold_;
  uint32_t viewKey_ = QueueModel::kNone;  // the toast's "View"
  NavModel::Tab beforeDance_ = NavModel::Tab::NowPlaying;
  uint32_t hudSeq_ = 0;
  bool volumeHudDue_ = false;
  bool hudFollows_ = false;  // the HUD tracks the Bluetooth volume (the headphones' keys)
  uint32_t lastContent_ = 0;
  uint32_t lastUpNext_ = 0;
  uint32_t lastDjAdds_ = 0;  // Auto DJ's appends the last pass saw (no badge flash for them)
  autodjview::NewsWait djNews_;  // Auto DJ's news waiting: for an Undo toast, the editor, one that outranked it
  bool undoSwitchesDjOff_ = false;  // the toast's Undo also switches Auto DJ off (autoDjToast())
  uint32_t badgeUntilMs_ = 0;
  uint32_t nowMs_ = 0;
  // Frames, for 'ui'.
  uint32_t frames_ = 0;
  uint32_t framesWindowStart_ = 0;
  uint32_t framesInWindow_ = 0;
  float fps_ = 0;
  // A playlist page's edit mode (PSRAM, made at its Edit pill:
  // beginPlaylistEdit()), in the 4 B after fps_ (no growth).
  PlaylistEditor* plEditor_ = nullptr;
  // What a loop pass costs (console ui, then counted again): the longest
  // pass and event, each part's longest, the mean pass; a pass or an
  // event over kSlowPassUs is logged as it happens ("[ui] slow pass").
  struct PassCost {
    uint32_t passes = 0;
    uint64_t passSumUs = 0;
    uint32_t passMaxUs = 0;
    uint32_t snapshotMaxUs = 0;
    uint32_t tabMaxUs = 0;
    uint32_t pageMaxUs = 0;    // the page's update(), a frame or not
    uint32_t statusMaxUs = 0;
    uint32_t thumbsMaxUs = 0;
    uint32_t eventMaxUs = 0;   // onEvent(), the glass
    InputEvent::Type eventMaxType = InputEvent::Type::None;
  };
  mutable PassCost cost_;  // (printState() is const: it prints and counts again)
  bool thumbsStale_ = false;  // a cover arrived under a modal: repaintList() renders the rows again
  // The stats pages' held condition as last evaluated (statsEdge()), in the
  // padding after thumbsStale_ (S3b's call 2: no growth).
  bool statsHeld_ = false;
  // Its rise came with the card out, nothing asked since (statsview::
  // risesCardOut(): statsPhase() reads Idle as No card, phaseSeen()), until
  // a page's ask or the fall. In the same hole.
  bool statsCardOut_ = false;
  // The made-up view on (console uiSx<n>: 1-9; 0 none), RAM only (no NVS),
  // in the same hole (S3b's S12: not a byte of internal .bss, G5's): the
  // pages' lifetime and phase are its, their snapshot only its own, nothing
  // asks, every act is refused (look only), and each rise writes its
  // snapshot again (statsEdge()). The usual releases free it as any other.
  uint8_t statsView_ = 0;
  // The name pad while it is up (PSRAM, made at its open: openNamePad()),
  // in the 4 B before motion_ (no growth).
  NamePad* names_ = nullptr;
  // The list's current motion, for its "[ui] scroll:" line (a page without
  // a list, Now Playing's seek bar: "[ui] scrub:").
  struct Motion {
    bool on = false;
    bool list = false;  // a list moved (else a page's own animation: a scrub)
    // The rows a list's frames rendered themselves (ListView::FrameCost):
    // a move's rows are rendered between frames while there is time, so the
    // frame that brings them on only pushes; these weren't (255: or more).
    // In the padding here: ui::Ui keeps its size.
    uint8_t rowsOwn = 0;
    uint32_t startMs = 0;
    uint32_t frames = 0;    // its frames
    uint64_t sumUs = 0;
    uint32_t maxUs = 0;
    uint32_t slow = 0;      // frames over kSlowFrameUs
    uint32_t heldMaxUs = 0;   // the longest the page held the loop in one pass
    // A fling's frames: the time from one to the next (the longest, and
    // how many came later than a frame and a half).
    uint32_t lastFrameUs = 0;
    uint32_t gapMaxUs = 0;
    uint32_t gapsLate = 0;
    uint32_t gaps = 0;
    uint32_t ringMin = 0;
    uint32_t underruns = 0;
  } motion_;
};

}  // namespace ui
