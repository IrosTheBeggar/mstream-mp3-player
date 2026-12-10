// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstdint>

#include "BitSet.h"
#include "FilteredAlbums.h"
#include "LibraryIndex.h"
#include "LibrarySearch.h"
#include "LibraryText.h"
#include "MoodFilter.h"
#include "OutputModel.h"
#include "PlaybackController.h"
#include "PlaylistText.h"
#include "SearchBoards.h"
#include "SearchLayout.h"
#include "SeekBar.h"
#include "UiText.h"
#include "WaveBar.h"
#include "ui/FilterSheet.h"
#include "ui/LibraryTiles.h"
#include "ui/ListView.h"
#include "ui/Theme.h"
#include "ui/UiHost.h"
#include "ui/Page.h"

// The pages the tab bar leads to: Now Playing and the Library as the tab
// bar spec (§6.1, §6.2) has them, with the design review's grafts; the
// queue, the dancer and the output as the framework's first pages.
namespace ui {

// A playlist page's edit mode (ui/PlaylistEditor.h, which Ui.h includes
// after this file): the Library page returns the Ui's.
class PlaylistEditor;

// A page header (y 36-71): "‹" (back, x 0-55), a title and a dim summary,
// and an optional pill button at the right (its hit area x 240 to the
// screen's edge, or from its round end and chevron when it starts further
// left: uitext::headerPillZoneX()). A 2 px rule in the section's colour
// under it. With a `path`, two lines: the title over the path (left, cut
// from the left: "…/Kavinsky") and `counts` (right): the Folders
// explorer's one thin line. The `sub` beside the title has what the title
// and the pill leave it (uitext::headerSub()): a name is cut with "…"
// there; `subWhole`, a phrase or a count, is drawn whole or not at all;
// `subBelow` goes on a second line under the title when it doesn't fit
// beside it.
struct Header {
  const char* title = "";
  const char* sub = "";
  bool subWhole = false;
  bool subBelow = false;
  bool back = false;
  bool cross = false;           // "✕" instead of "‹" (leave a mode)
  const char* right = nullptr;  // the pill's label
  int rightMaxW = 0;            // its label in Bold within this, else Small (0: Bold)
  bool rightDanger = false;     // red (Remove)
  bool rightBack = false;       // a "‹" before the pill's label (the Library root crumb)
  bool pressed = false;         // the pill is under a finger
  const char* path = nullptr;   // the second line (left)
  const char* counts = nullptr; // the second line (right)
  // What a touch in the header row hits: 1 back (or ✕), 2 the pill, 3 the
  // rest of the row (the title), 0 not the header.
  int hit(const InputEvent& e) const;
  // The pill's label font (Bold within `maxW`, else Small; 0: Bold) and the
  // pill's width (the label, uitext::kHeaderPillPad, and the crumb's
  // chevron): as Ui::drawHeader() draws it, for a page that measures what
  // its header leaves.
  static Font pillFont(const char* label, int maxW);
  static int pillW(const char* label, int maxW, bool chevron);
};

// ---- Now Playing (spec §6.1, mockups 01-04; docs/QUEUE-MODES.md) ----
//
//   36-37    background
//   39-136   the cover's 1 px frame; the cover 96 x 96 at (12, 40) (its
//            thumbnail, ui/Thumbs; a note until it's made)
//   38-89    the title, x 120-310 (190 px): DejaVu Bold 22 on up to 2
//            lines, else Bold 16 on up to 3
//   90-112   the artist (Body, soft), x 120-310   } plain rows of 23 px:
//   113-135  the album (Body, dim), x 120-310     } no "›", no taps of their own
//   136      background
//   110-136  the seek bar's readout while a finger scrubs, the full width
//            (over the album row, the artist row's last 3 and the cover's
//            lowest rows)
//   137-157  the seek bar's strip: the track's waveform (99 bars of 2 px,
//            mirrored about y 147, x 12-307, and the playhead) when the card
//            has one for it (app/Waves), else the plain line about the same
//            row, in the same place
//   138-167  the seek bar's touch, the full width, waiting or not
//   158-173  elapsed / "4 of 16 · SPYDRONE" / length (Small, centred on y
//            165; where it plays, when it fits: mockup 01's output line; the
//            headphones not connected, "SPYDRONE (not connected)" even
//            when the rest doesn't fit, so a play that waits for them
//            is no surprise)
//   168-217  [DJ] [prev] [play/pause] [next] [...]   64 x 50 zones,
//            drawn as 44 rows at y 174-217 (the play disc r 21; under the
//            dots the shuffle and repeat indicator). "DJ" switches Auto DJ:
//            the accent on the active tab's plate while it is on, amber on
//            it while it waits or is paused, soft with none while off
//   218-239  the volume keys (the volume design's E1, 2026-11-29): half
//            discs rising from the bottom edge right over the A and C
//            buttons (x 53 and 266), - and +, ringed in the accent, and the
//            level between them (x 76-243). A and C step the volume
//            (ButtonPolicy), and so does a touch landing on these rows
//            over A or C (kVolumeKeysY); over B nothing. While a finger is
//            on A or C its key is lit, and after a step the level shows its
//            value for 1.5 s (the HUD over the tab bar doesn't, here)
//
// Two menus, one job each (the user's split). A tap anywhere on the
// navigation area (everything above the seek bar's touch: the cover, the
// title, the artist, the album, their margins) opens the navigation menu,
// a 4-row sheet titled with the track (from y 40): Add to playlist… (the
// playlist picker), then Go to artist, Go to album, Go to folder where a
// 3-row sheet had them, each Go to row with its name dim on the right (the
// folder cut from the left: "…/Daft Punk/Discovery"). It acts on the track
// it was opened for.
// A built-in track, a Library not ready or a synthetic browse: a toast
// instead. A Down lights the area (ROW_SEL around the cover, which stays as
// it is). "..." opens the playback menu, "Playback": Shuffle (On/Off) and
// Repeat (Off/All/One), which change in place with the sheet staying up,
// then Sleep timer (its state; a tap opens the Sleep timer sheet), then
// Auto DJ (On/Off/Waiting/Paused: autodjview::rowState(); a tap opens
// Auto DJ's page over this one, AutoDjPage, its Back coming here); the
// 4-row sheet rises into the header row. Every sheet ignores a touch that
// starts within 300 ms of its opening, so a double tap never picks a row.
//
// The progress line is a seek bar (docs/SEEK-BAR.md; lib/core/SeekBar): a
// knob, or on a waveform a playhead, at where it plays. A tap goes to the
// second under the finger (not a tap on the knob); a sideways drag scrubs
// (from the knob without a jump, from anywhere else the knob comes to the
// finger): the line thickens, or the waveform dims with a knob on it, a marker
// shows where it plays, the readout ("2:31 +1:21") takes the row above on
// the side away from the knob, and the music plays on until the lift, which
// seeks once (PlaybackController::seek()). Lifting with the knob back on the
// marker (it snaps there with a tick), or slid off the bar (above y 103, onto
// the artist row, or onto the strip: "Release to cancel"), seeks nothing, and
// so does a touch a sheet or a dialog takes. Seeks are whole seconds, from
// 0:00 to the length less 6 s (the edge readings reach both). Inert (no knob,
// never a waveform) while the length isn't known, the track failed, or it is
// under 10 s. A track or a card with no waveform, or one whose length doesn't
// agree with the player's, works the same with the plain line.
//
// While play waits for the headphones (PlayState::Waiting, PlayGate): the
// play button is a spinner (a tap, or B, cancels the wait: paused), the
// title strip has the title on one line over "Waiting for SPYDRONE..." and
// "try 2 of 3", and the artist and album rows give way to [Play on
// speaker] (the explicit choice) and [Cancel], drawn at y 94-129 and taking
// y 90-137. Only the cover opens the navigation menu then.
//
// While a sleep timer runs, the
// progress line has a moon and "23 min" ("track", "fading"; seconds in the
// last minute) after "4 of 16 · SPYDRONE", or in its place when both don't
// fit. Only what changed is redrawn: the cover when the album changes or
// its thumbnail arrives, the text when the track does (the title strip also
// when the wait's status does), the text row once a second, and with it the
// part of the seek bar's strip a moved playhead needs (all of it on a look, a
// shape, a track or a play state), the transport on a change (the play state,
// Auto DJ's state, shuffle, repeat), the volume keys on a change (the volume,
// a finger on A or C, the value's time), and the seek bar's frames on the 30
// fps deadlines while a finger scrubs.
// Nothing queued: "Nothing playing" with Open Library and Shuffle all, or
// Auto DJ in Shuffle all's place while the card has a usable Auto DJ index
// (the user's D4: a random track it knows plays, Auto DJ on), or Open
// Library alone under "No track on this card fits these filters" while
// Auto DJ's mood filter fits none (MOOD-FILTERS.md 4.4, frame dj-empty);
// with no card and no music, "No microSD card" and Try again.
//
// Glance mode (Mode::Glance): the glance ("Touch when off": Track, added
// later at the user's request; Ui::setGlance()) is a second instance of
// this page, Ui's glance_, drawn over the dark UI for its 10 s with the
// Output tab's status above it (TabBar::updateGlance()). It is never the
// page on top and never gets an event (the input layer swallows every
// touch on the glance; Ui::onEvent() drops the console's scripted one):
// the same layout, the same texts, the same redraws, minus what can be
// pressed, so it shows exactly what the page would and nothing on it looks
// like a control:
//   - the transport's strip (y 174-217): one line, Small, dim, centred on
//     y 196 (uitext::kGlanceHintW): "Power button for controls"; while the
//     idle power-off counts down its last 30 s, that countdown instead, in
//     amber (its toast is drawn nowhere in the dark, and a touch on the
//     glance isn't input: only the power button keeps the player on). No
//     zones, no play disc, no spinner, no shuffle or repeat glyphs; the
//     volume keys' row blank (A and C only wake the glance);
//   - the plain line: no rest knob (it can't be moved; the waveform has
//     none at rest anyway);
//   - a play that waits for the headphones: the artist and album rows,
//     not [Play on speaker] and [Cancel] (the title strip says it waits);
//   - nothing queued, no card: the empty states without their buttons, in
//     y 36-173, the line under them.
// The real page (Mode::Full, Ui's nowPlaying_) is unchanged by it: every
// branch tests readOnly_, false there. Anything that can be pressed checks
// readOnly_ (a control added to this page without it shows on the glance).
// The glance's own cover sprite (98 x 98, 19,208 B of PSRAM) is made at
// its first enter(), so never on a unit whose setting is never Track.
class NowPlayingPage : public Page {
public:
  enum class Mode : uint8_t { Full, Glance };
  explicit NowPlayingPage(Ui& ui, Mode mode = Mode::Full) : Page(ui), readOnly_(mode == Mode::Glance) {}
  const char* name() const override { return "Now Playing"; }
  bool hasHeader() const override { return false; }
  void enter(NavModel::PageRef& ref) override;
  void leave() override;
  void repaint() override;
  // The header row alone (y 36-71, a toast's): the top fills, the title
  // strip's and the cover's rows that reach it, not the whole page (~40
  // ms at every toast's end until 0.12.0).
  void repaintHeader() override;
  bool update(uint32_t nowMs, bool frameDue, bool wholeRows) override;
  // The volume keys are on the screen (the page as a player, not its empty
  // state, nor the glance): the volume's HUD isn't needed over the tab bar.
  bool showsVolume() const { return !readOnly_ && drawn_.valid && !drawn_.empty; }
  // The volume keys' first row (they reach the strip): while they show, a
  // touch landing on their rows over A or C is that button's
  // (Input::setKeyRows(), each pass from Ui::loop()).
  static constexpr int kVolumeKeysY = 218;
  // A finger scrubs the seek bar: the frame cadence (and the motion log).
  bool animating() const override { return bar_.scrubbing(); }
  void onEvent(const InputEvent& e) override;
  void onSheet(int choice) override;
  void thumbReady(uint32_t album) override;
  bool showsCover(uint32_t album) const override;
  void describe(char* buf, size_t size) const override;

private:
  // (The transport's zones last, from AutoDj: `AutoDj + z`. Bar: the seek
  // bar, not "Seek", which PlaybackController has. Nav: the navigation
  // area, the cover and the text.)
  enum Zone : int8_t { None = -1, Nav, WaitSpeaker, WaitCancel, Bar, AutoDj, Prev, PlayPause, Next, More };
  // The navigation menu's Go to rows, in order: its rows 1-3, after Add to
  // playlist… at row 0 (onSheet() passes choice - 1).
  enum class Go : uint8_t { Artist, Album, Folders };
  // Which menu the sheet up is (onSheet()).
  enum class Ask : uint8_t { None, Nav, Playback };
  Zone zoneAt(const InputEvent& e) const;
  // The playing track's album in the library index (kNone: none, or a
  // built-in track).
  uint32_t playingAlbum() const;
  // A piece of the page on the glass. Once the page is up, as one picture
  // to the eye (gfx::pushWhole(): begun where the panel's scan won't show
  // it half written, in one bus hold above the decoder): the seek bar's
  // strip as it plays or under a finger, the cover when it lands, a
  // pressed zone. While the page itself is being drawn (drawn_ not valid
  // yet: its first draw, a repaint), as it comes: a page takes 40 ms and
  // more to draw, so nothing of it is whole to the eye, and each piece
  // would wait for its own place in the scan.
  void put(M5Canvas& c, int x, int y, int w, int h);
  void putRows(M5Canvas& c, int x, int y, int w, int sy0, int sy1);
  void drawCover();
  // The title strip (while a play waits: the title on one line and the
  // wait's status).
  // `rows`: only the strip's top rows pushed (0: all of it).
  void drawTitle(int rows = 0);
  void drawArtistAlbum();
  // The artist and album rows, or (waiting) the waiting panel's buttons in
  // their place.
  void drawMiddle();
  void drawWaiting();
  // The navigation area's background: ROW_SEL while a finger is down on it
  // (not while a play waits), else BG.
  uint16_t navBg() const;
  // What the navigation area's pieces don't cover, in navBg().
  void fillNav();
  // The navigation area in its look (the press look on or off): the gaps,
  // the title strip and the rows; the cover as it is.
  void drawNav();
  // The track for the waveform index (app/Waves): on a track change, and a
  // repaint.
  void wantWave();
  // What a pass draws of the seek bar (docs/SEEK-BAR.md section 4.5): the strip,
  // all of it or a part, and what `text` says of its text row (blank while a
  // finger scrubs: the readout above says it all). As one push when it can be.
  void drawSeekBar(const wave::Strip& now, int rx, int rw, wave::TextDraw text);
  // The strip into `c`, in its look (section 4.1): all of it or the part a moved
  // playhead needs (x rx..rx + rw - 1), the waveform or the plain line (drawLine():
  // `rx` as drawBar()'s), the knob drawn last. The text row into `c`, the Small
  // line's first row, the strip's last, on its row `top`.
  void drawBar(M5Canvas& c, const wave::Strip& now, int rx, int rw);
  void drawLine(M5Canvas& c, const wave::Strip& now, int rx);
  void drawProgressText(M5Canvas& c, int top);
  // The seek bar: seekable now (a track that hasn't failed, 10 s or more,
  // and one the backend can start part of the way in: every format today,
  // an Opus track since docs/OPUS.md section 9); what its strip shows now
  // (its look, the bars or the line, the playhead); the readout row above
  // the strip (over the album row, the artist row's last rows and the cover's
  // lowest rows; while a play waits, the artist row cleared too, the first
  // time); the end of a scrub (the rows, the cover's rows from its sprite;
  // the strip and the text row follow); a touch's seek, its tick and its log
  // line.
  bool seekable() const;
  // (`shapeComing`: Waves::coming(), asked once a pass.)
  wave::Strip stripNow(bool shapeComing) const;
  void drawReadout();
  void endScrub();
  void seekTo(const SeekBar::Out& o, uint32_t nowMs);
  void drawTransport();
  // One of its five zones into `c`, centred at (cx, cy), `down` in its
  // press look; and one zone alone (its press look on or off, the spinner's
  // next step), pushed by itself.
  void drawZoneInto(M5Canvas& c, int z, int cx, int cy, bool down);
  void drawZone(int z);
  // Auto DJ's zone into `c`, centred at (cx, cy): "DJ", its plate and ink by
  // its state (autodjview::rowState()).
  void drawAutoDj(M5Canvas& c, int cx, int cy, bool down);
  // The volume keys' row (y 218-239): `held` the key a finger is on (0 A,
  // 2 C, -1 none), `value` the level's value shown. Blank on the glance.
  void drawLegend(int held, bool value);
  // The shuffle and repeat indicator into `c`, centred at (cx, cy): the
  // glyphs that apply, nothing when neither does.
  void drawModes(M5Canvas& c, int cx, int cy);
  // The play button (a spinner while waiting) into `c`, centred at (cx, cy).
  void drawPlayButton(M5Canvas& c, int cx, int cy, bool down);
  uint32_t waitSig() const;
  // The progress line's middle: at most this wide (between the times).
  static constexpr int kMidW = uitext::kNowPlayingMidW;
  // "SPYDRONE", "Speaker", "SPYDRONE (not connected)" (into buf).
  const char* outputName(char* buf, size_t size) const;
  uint32_t outputSig() const;
  // The two menus: the navigation menu for the playing track (or a toast
  // when nothing in it could act), and the playback menu.
  void openNavMenu();
  void openPlaybackMenu();
  // The Library at `track`'s artist, album or folders (the checks again:
  // the index may have gone while the menu was up).
  void goToLibrary(Go where, uint32_t track);
  // Nothing queued: the empty (or no-card) state instead of the player.
  // (No result: update()'s no-card test is its own, the one drawn_ keeps.)
  void emptyState(EmptyState& e) const;
  void onEmptyEvent(const InputEvent& e);

  struct Drawn {
    bool valid = false;
    uint32_t track = 0xFFFFFFFFu;
    uint32_t names = 0;  // TrackCatalog::namesVersion()
    PlayState play = PlayState::Stopped;
    bool failed = false;
    uint32_t second = 0xFFFFFFFFu;
    uint32_t durationS = 0;
    int32_t current = -2;
    uint32_t size = 0;
    uint8_t volume = 255;           // the volume keys': the level (0-100)
    int8_t legendHeld = -2;         // ... the key lit (0 A, 2 C, -1 none)
    bool legendValue = false;       // ... the value shown
    uint8_t autoDj = 0xFF;          // Auto DJ's zone (autodjview::RowState)
    uint32_t output = 0xFFFFFFFFu;  // outputSig()
    uint32_t coverAlbum = 0xFFFFFFFEu;
    bool coverShown = false;  // the thumbnail, not the placeholder
    bool empty = false;       // the empty state is what's drawn
    bool noCard = false;
    cardformat::Kind cardKind = cardformat::Kind::Unreadable;  // the no-card message drawn
    bool autoDjButton = false;  // ... with Auto DJ in Shuffle all's place
    bool noFit = false;         // ... saying Auto DJ's mood filter fits no track (no second button)
    bool waiting = false;     // the waiting panel is what's drawn
    uint32_t waitSig = 0;     // waitSig()
    uint32_t sleep = 0;       // the sleep timer's text on the progress line (a hash)
    // The seek bar: what its strip shows (its look, the bars or the line, the
    // wave's version, the playhead's and the marker's x), the text row, what
    // the readout shows (its fields, not a hash: a readout that moved must
    // never pass for the one drawn), and whether the readout row is up (the
    // scrub's look).
    wave::Strip strip;
    wave::TextRow textRow = wave::TextRow::Unknown;
    SeekBar::Readout readout;
    bool scrubUp = false;
    // The indicator as drawn (repeat 0xFF: none yet).
    bool shuffle = false;
    uint8_t repeat = 0xFF;
    // The glance: the idle power-off's second in the transport's place (0:
    // the power button's line).
    uint8_t idleWarnS = 0;
  } drawn_;
  SeekBar bar_;
  Zone pressed_ = None;
  uint8_t spin_ = 0;          // the waiting spinner's step (8 a turn)
  uint32_t nextSpinMs_ = 0;
  uint32_t valueUntilMs_ = 0;  // the volume keys show the level's value until then
  int emptyPressed_ = -1;
  M5Canvas* cover_ = nullptr;  // PSRAM, 98 x 98 (the cover and its frame)
  Ask ask_ = Ask::None;
  uint32_t navTrack_ = 0xFFFFFFFFu;  // the navigation menu's track (its TrackCatalog id)
  char navFolder_[96] = "";          // its Go to folder detail, cut from the left
  char navNames_[2][96] = {};        // Go to artist's and Go to album's names, cut to their rooms
  const bool readOnly_;              // Mode::Glance: the glance's (nothing on it can be pressed)
};

// ---- Library (spec §6.2, mockups 07-15, with the review's grafts) ----
//
// The root: the view pill in the header (the view, its row count and a
// caret; a tap opens the view tiles, Ui's LibraryTiles overlay: Artists,
// Albums, Playlists, Folders and Stats; the playlists design's B). The
// view is the root's PageRef::id, each keeps its own scroll, and a tile's
// pick is saved (NVS "ui"/"lib_view": the next boot opens on it). Then:
//   Artists   > an artist (Play / Play next / + Queue, "All tracks", its
//               albums) > an album, or all its tracks
//   Albums    > an album (every album A-Z, with its cover)
//   Playlists > a playlist (this player's: below)
//   Folders   > a folder > ... (its folders, then its audio files; the
//               rest hidden but counted: "14 audio files, 1 other"; the
//               root's bar is "Play all N" and + Queue, not a Play that
//               replaces the queue with the whole card unannounced)
// A container's list starts with its Play / Play next / + Queue bar; a
// tapped track or file opens the same bar under it (Play: its album or
// folder from it, so the rest follows; the other two: it alone); a long
// press on any row offers the three in a sheet, its last row split
// "+ Queue | + Playlist…" (+ Playlist…: the playlist picker, given the
// row's tracks; and on a track the Auto DJ index knows, a 4th: "Auto DJ
// from here", the track as a new queue and Auto DJ on from it: the engine
// design's 2.4; the sheet's first row, so the three stay where they are).
// Two levels down, the header's pill is "‹ Library", the root crumb. Long
// alphabetical lists (over 30) have the A-Z rail and its jump grid. The
// row that holds what plays now (the artist, the album, the track, the
// folders on its path) is tinted, and a page opened from Now Playing opens
// scrolled to it.
//
// Mood filters (docs/MOOD-FILTERS.md 4.2, 7.2; the frames in-rest, inA-on,
// inA-scrolled, A-empty-line, A-few): on the card's library with mood
// words, the Albums list's first row is the filters' (ListView's top row,
// scrolling with the list):
//   at rest   [funnel]  Filters                                   >
//                       1,741 albums
//   on        [funnel]  Relaxed · Instrumental                   (✕)
//                       312 of 1,741 albums
// The funnel DIM at rest, in the accent on a 40 x 40 plate when on; what
// is set in the accent (Body, else Small, then cut); the cross's disc at
// 232, 284 or 292 as the list is 284 (the rail), 312 (the scroll bar) or
// 320 wide (filtergrid::crossX()). A tap opens the editor
// (ui/FilterSheet), the cross clears the filter (no Undo) and the list
// reloads at its top. The list then holds only the albums that fit
// (FilteredAlbums: rowAt(), rows(), railRows(), so the rail, the jump
// grid, the covers and the tint follow), "No albums match these filters"
// under the row when none does. Scrolled past the row (42 px), a dot after
// the pill's "Albums"; the Albums tile, picked again, goes back to the top. No row on a card
// without mood data, behind the fence or on a synthetic library.
//
// The filter is the page's, in RAM: kept through leave(), enter() and
// resetLibraryTab(), forgotten by a boot (D6). The editor and the
// console's uiMa set it; each change works out the albums that fit (their
// block in PSRAM) and logs the pass's time, and a change closed over the
// Albums list reloads it at its top once (7.5; elsewhere, when it next
// shows). The library update's fence and a rebuild drop those albums
// (their ids are stale), the filter kept: worked out again when Albums
// shows. A card with no mood data, or a synthetic library, drops it at
// enter(); no memory for its albums: the filter reverts, and a toast says
// so (none, when the old one's albums can't be held either).
//
// Playlists (the playlists design's step 2a; the files, the store and its
// refusals: lib/core/PlaylistText, PlaylistFiles, app/PlaylistStore):
//   [+]  New playlist                                   >   (the top bar as a row)
//        Name it, then add from any list
//   On this player                                  4       (a heading, no control)
//   [≡♪] Road trip                                      >   (A-Z, textfold)
//        24 tracks · 92 min
// The New playlist row asks the Ui for the name pad (takeNewPlaylistAsk():
// the pad is the Ui's); with no playlists, the line "No playlists yet"
// under it; a row opens the playlist's page, its hold the sheet's Play,
// Play next and + Queue | + Playlist… (the file read at the act, then
// given back); the rail past 30 rows, its heading's key the first name's.
// The list is the host's (UiHost::playlistsList(): read synchronously at
// enter() and at the view's switch, given back at leave() and when another
// view shows), read anew at each draw, never kept: a block taken back
// under the page is the Ui's news pass's to read again (it re-attaches the
// page). Nothing
// behind the fence (its line), with no card FatFs (no New playlist row,
// "Nothing here") or on uil's synthetic library.
// A playlist's page (PageKind::Playlist, id the playlist's): ‹, its name,
// "24 tracks · 92 min" (the tracks the library lists: a line it doesn't is
// hidden, and kept in the file), the Edit pill; the top bar Play / Shuffle
// / + Queue; its tracks numbered by their place, "Artist · Album" under
// each, with the bar and the hold sheet every list has (Play plays the
// playlist from it). Empty: its empty state, Go to Albums. The playlist
// is the host's too (UiHost::playlistOpen() at enter(), playlistClose()
// at leave()): its ids are the index's of its stamp, so a rebuilt index
// shows none (index()). No crumb (the Edit pill is the header's one pill),
// no rail, no status line (Ui::statusLineFor()).
// The Edit pill (the Queue's, queue.edit) is on every playlist of this
// player read on the card's library, an empty one too (it can be renamed
// or deleted); not behind the fence, on uil's library or with no store. It
// takes the line under the name 62-87 px (about 219 px left in English:
// the time gives way sooner). Its tap: edit mode (the playlists design's
// PlEdit; its state the Ui's PlaylistEditor, in PSRAM, ui/UiPlaylistEdit):
//   36-71    [✕]  "Road trip" and beside it, or under it when it doesn't
//            fit, "3 selected" (none ticked: "Tap tracks to pick
//            them")                                                 [All]
//   72-197   its tracks, three rows, checkboxes; no top bar (the same
//            rows stay on screen as it goes, and as it comes back)
//   198-239  [Remove 3]            [▲]  [▼]  […]
// A tap (or a long press: no sheet) ticks a row or unticks it; All, or
// None once all are ticked. Remove takes the ticked rows out of the file
// at the tap ("Removed 3 tracks" with Undo) and edit mode stays, nothing
// ticked; ▲ / ▼ move them one place, written at the tap, their ticks
// following (faint where nothing moves that way); … opens the More sheet
// titled with the name: Rename… (the name pad, prefilled) and Delete
// playlist… (red: a dialog, then the Playlists view, "Deleted" with Undo).
// The ✕ ends it, and so does every way off the page (a tab, a push, back,
// the fence, a language change, another screen: Ui::playlistEditEdge());
// the dark, a modal and the store's news keep it (the rows changed under
// it: its ticks cleared; its playlist no longer read, as after a console
// Yd/Yu or a failed re-read: it ends). The sheet and the dialog are the
// page's (onSheet(), onDialog() hand them to the Ui while its editor asks).
// The playlist picker (PageKind::PlaylistPick, the playlists design's
// step 2b): pushed on whichever tab asked (a hold sheet's "+ Playlist…",
// Now Playing's "Add to playlist…", the Queue's Save as a playlist…) and
// never kept there (Ui::playlistPickEdge()), violet on every tab
// (Ui::accent()). Its header: ✕ at the left, "Add to playlist", the
// item's line its caller made ("Discovery, 14 tracks"; the host's stash
// label). Its rows: the New playlist row (its Save adds the item to the
// new playlist), then this player's playlists, the last added to first,
// then A-Z (the list's `recent`), no chevron, no rail. The list is the
// store's, as the view's, whatever the Library browses. A row's tap asks
// the Ui for the add (takePick(): the row's place in the list, said once
// the page's event is done); the Ui pops the picker whatever the add said.
//
// The listening stats' way in (docs/LISTENING-STATS.md 7.3): the view
// tiles' Stats (until the view pill, the Artists root's first row). It
// opens the hub, FAINT and refused (the double buzz) while the hub can't
// show (the stats off, the update's fence, uil's library): the stats'
// pages are StatsPage's, below.
//
// The search (SearchPage: its keys, the board Output > Search keys picks):
// the root's header has its button, a magnifier at the plate's left
// (lib/core/SearchLayout: the view pill beside it, from one set of numbers
// with their hits and the dot), and the jump grid its last key; a tap opens the keys (Ui::openSearch()). What it
// found is LibraryPage's SearchResults: its ranked rows (500 at most) as
// the Library's own Artist, Album and Track rows (an album's
// "Artist · 2001", a song's note and "Artist · Album", the part of a title
// the query found in the accent), then a line saying how many more there
// are. No top bar, no crumb (‹ goes back to the keys), no rail. Taps as
// anywhere: an artist or an album opens, a song its bar (Play: its album
// from it; Play next, + Queue: the song), a hold its sheet. The engine's
// query changed since its push (or its block gone): no rows.
//
// The tab's pages are three objects (Ui::pageFor()): LibraryPage, these
// lists (the search's results too), StatsPage, and SearchPage, the search's
// keys (below); what the first two share is LibraryTabPage and
// ui/LibraryParts.h's pieces.

// The Library tab's header texts: a line (the title's) and a longer one (a folder's path; a closed shelf's
// line, the empty hub's two). One set for the tab's two list pages
// (LibraryPage, StatsPage; the search's keys draw their own header): one
// of them shows at a time, and each writes a text anew before the draw
// that reads it. Here, in PSRAM with the Ui, not in static RAM.
struct LibraryTexts {
  char sub[64] = "";
  char path[160] = "";
};

// A list page of the Library tab (LibraryPage, StatsPage; the search's
// keys, SearchPage, are a Page of their own), and what the two have in
// common (LibraryTabPage.cpp): the place shown (its kind, its id, its nav
// entry) and the way in; what plays now and its mark in the rows; an
// album's cover arriving; a row's and a container's Play, Play next and
// + Queue with their toasts; a held row's sheet. A page says what its rows
// are (rowAt()), which of them holds what plays (playingRow()) and what a
// row's action does (onRowAction()).
class LibraryTabPage : public Page, public ListView::Source, public ListView::HeadRows, public ListView::Rail {
public:
  const char* name() const override { return "Library"; }
  bool scrolls() const override { return true; }
  void leave() override;
  void repaint() override;
  bool animating() const override;
  void onSheet(int choice) override;
  void home() override;
  void thumbReady(uint32_t album) override;
  bool showsCover(uint32_t album) const override;
  // A row a sheet left held (its sheet closed unanswered as another screen
  // took the display: suspend()'s closeModal(false)) forgotten, so no later
  // sheet's answer acts on it: as a playlist's edit mode begins (Ui::beginPlaylistEdit(): the
  // Edit pill and the console's uiYe), whose More sheet falls through to
  // the held row once its editor has ended under it.
  void forgetHeld() {
    held_ = RowRef{};
    heldDj_ = false;
  }

  // ListView::Source, with the two parts a list of this tab has: rows of
  // its own above its data rows (the Albums list's filters and the Artists
  // list's stats row, LibraryPage's; Most played's tray, StatsPage's) and
  // the A-Z rail (its rows and its title are the page's).
  uint16_t accent() override;
  ListView::HeadRows* headRows() override { return this; }
  ListView::Rail* rail() override { return this; }
  void onAction(int32_t row, int action) override;
  void onHold(uint32_t row) override;
  const char* railName(uint32_t row) override;
  bool tinted(uint32_t row) override;

protected:
  LibraryTabPage(Ui& ui, LibraryTexts& texts) : Page(ui), texts_(texts) {}

  // Disc: an album's "Disc 2" divider (5.4), not a control. The stats
  // shelves' (7.6): Ranked, a track of the visit's snapshot (its id, its
  // row in the snapshot's list); Section, Recently played's heading, drawn
  // as a Disc; StatsTryAgain, a shelf's one row when its ask came to
  // nothing or the card is back; Not played yet's albums are Album rows.
  // The search's results (PageKind::SearchResults): its artists, albums
  // and songs are Artist, Album and Track rows (index: the result's row);
  // SearchMore, the last when more were found than ranked ("19,248 more:
  // add a letter to narrow them": its id the count), no control. The
  // Playlists view: Section, its "On this player" heading too; Playlist, a
  // playlist's row (the view's and the picker's: id the playlist's, index
  // its place in the list).
  enum class RowKind : uint8_t { None, Artist, Album, AllTracks, Track, Folder, File, Disc, Ranked, Section,
                                 StatsTryAgain, SearchMore, Playlist };
  struct RowRef {
    RowKind kind = RowKind::None;
    uint32_t id = 0;     // the artist, album, folder or track; a divider's disc
    uint32_t index = 0;  // a track's or a file's place in pageTracks() (a divider: the next track's; a
                         // ranked row's: its row in the snapshot's list)
  };

  const LibraryIndex* index() const;
  // The card's library (not the synthetic one of 'uil<n>'): the queue and
  // the covers can be used.
  bool real() const;
  // The root's view (segment), its PageRef id. A stats shelf's id_ is shelf
  // * 4 + window (statsview::shelfId()), so ids 0-3 read as segments too:
  // every use is behind root() or a PageKind test (docs/LISTENING-STATS.md
  // 7.1; playlistsRoot() too).
  LibrarySegment segment() const { return static_cast<LibrarySegment>(id_ < kLibrarySegments ? id_ : 0); }
  bool root() const { return kind_ == PageKind::Library; }
  // The root on its Playlists view.
  bool playlistsRoot() const { return root() && segment() == LibrarySegment::Playlists; }
  // The playlist picker (on any tab: PageKind::PlaylistPick).
  bool playlistPick() const { return kind_ == PageKind::PlaylistPick; }
  // The host's blocks this page shows, read anew at each use (a block can
  // go between a layout and a draw: every reader takes null as no rows):
  // the list while the root shows Playlists or the playlist picker shows,
  // else null; the playlist while this playlist's page shows (its id), else
  // null.
  const playlist::Catalogue* catalogue() const;
  const playlist::Doc* playlistDoc() const;
  // It shows a stats page (the hub, a shelf, Last 7 days): StatsPage's
  // kinds.
  bool statsShown() const { return statsview::statsKind(static_cast<uint8_t>(kind_)); }
  // Row `row` of the page.
  virtual RowRef rowAt(uint32_t row) const = 0;
  // The row that holds what plays now (-1: none), and whether a row does.
  virtual int32_t playingRow() const = 0;
  virtual bool playing(const RowRef& r) const;
  // What plays, in this index's ids, read again (enter(), a track change).
  virtual void notePlaying();
  // Play (0) / Play next (1) / + Queue (2) / + Playlist… (3:
  // libraryparts::kToPlaylist): the ids handed to the playlist picker
  // (Ui::pickPlaylist()), no queue edit. `start` >= 0 plays `ids` from
  // there. `name`: what the toast calls a whole container. The ids as the
  // queue's view reads them (IdView.h): a Library list's u32 array
  // (IdView::of() of a span), or a stats shelf's u16 ids in place in the
  // visit's snapshot (7.6: nothing copied or carved). By reference: its
  // arguments then go in registers, as main's span did (a 12-byte view by
  // value put `name` on the caller's stack, 32 B more under every act).
  void act(const IdView& ids, int32_t start, int action, const char* name);
  // What a container row (or, kind None, the page itself) plays, and its name.
  bool container(const RowRef& r, LibraryIndex::Span* span, const char** name) const;
  // A row's action (its bar, its sheet), or the top bar's (`topBar`: the
  // page's own, onAction(-1)'s; a stats shelf's None row is no top bar).
  virtual void onRowAction(const RowRef& r, int action, bool topBar = false) = 0;
  // The long-press sheet's "Auto DJ from here" on `track`.
  void autoDjFromHere(uint32_t track);
  bool crumb() const;
  const char* rowName(uint32_t row) const;
  size_t titleOf(uint32_t track, char* buf, size_t size) const;
  // enter()'s two ends: the place taken (the last touch forgotten), and,
  // once the page has read what it shows, the header drawn and the list
  // attached (from Now Playing: at the row that holds what plays).
  void enterPlace(NavModel::PageRef& ref);
  void enterList(NavModel::PageRef& ref);
  // update()'s first: a track change's marks, the rows on screen whose mark
  // moved drawn again in place.
  void marksFollow();

  PageKind kind_ = PageKind::Library;
  bool touchInList_ = false;
  bool heldDj_ = false;  // the held row's sheet has "Auto DJ from here" (the first row)
  uint32_t id_ = 0;
  NavModel::PageRef* ref_ = nullptr;
  int headerPressed_ = 0;  // Header::hit() of the finger on the header; the root: 9 its search button, 10 its pill
  // What plays now, in this index's ids (kNone: none of it).
  uint32_t drawnTrack_ = 0xFFFFFFFFu;
  uint32_t playTrack_ = LibraryIndex::kNone, playAlbum_ = LibraryIndex::kNone, playArtist_ = LibraryIndex::kNone;
  // A long press's row, for its sheet (forgotten at the sheet's answer, a
  // dismissal too: onSheet(); and as a playlist's edit mode begins:
  // forgetHeld()).
  RowRef held_;
  LibraryTexts& texts_;
};

// The Library's own lists (LibraryPage.cpp).
class LibraryPage final : public LibraryTabPage, public FilterOwner {
public:
  LibraryPage(Ui& ui, LibraryTexts& texts);
  void enter(NavModel::PageRef& ref) override;
  void leave() override;
  void repaintHeader() override;
  // (A playlist's edit mode: its bar too.)
  void repaint() override;
  bool update(uint32_t nowMs, bool frameDue, bool wholeRows) override;
  void onEvent(const InputEvent& e) override;
  // A playlist's edit mode's More sheet (Rename…, Delete playlist…) while
  // its editor asks: the Ui's (Ui::editSheetAnswer()); else a held row's
  // sheet (LibraryTabPage's).
  void onSheet(int choice) override;
  // A playlist's edit mode's delete dialog while its editor asks: the Ui's
  // (Ui::editDialogAnswer()).
  void onDialog(int button) override;
  void describe(char* buf, size_t size) const override;
  // The view the root shows (for a jump from Now Playing that keeps it).
  LibrarySegment segmentShown() const { return segment(); }
  // The New playlist row was tapped (onTopRowTap()): the Ui opens the name
  // pad once the page's event is done (Ui::route()), and this says so once.
  bool takeNewPlaylistAsk() {
    const bool a = newPlaylistAsk_;
    newPlaylistAsk_ = false;
    return a;
  }
  // A row of the playlist picker tapped (onTap(): its place in the list, in
  // the byte after newPlaylistAsk_): the Ui adds the item to it once the
  // page's event is done (Ui::route(): the add's card chain never runs
  // under ListView's touch frames). Its playlist's id, said once (0: none,
  // or the list gone since).
  uint32_t takePick() {
    const uint8_t k = pickAsk_;
    pickAsk_ = kNoPick;
    const playlist::Catalogue* c = catalogue();
    return k != kNoPick && c && k < c->count ? c->entries[k].id : 0;
  }
  // The page shows the store's list: the Playlists root or the picker.
  bool listsPlaylists() const { return playlistsRoot() || playlistPick(); }
  // The Playlists root, a playlist's page or the picker shows (the Ui's
  // news pass re-attaches them when the host took a block back or the
  // folder changed under them).
  bool showsPlaylists() const { return listsPlaylists() || kind_ == PageKind::Playlist; }
  // ---- the view tiles (Ui's LibraryTiles: the pill's tap opens them) ----
  // Each tile's face for a draw: the four views (label, icon, the list's
  // row count), Stats (live while the hub can show).
  void tileFaces(LibraryTiles::Face* faces);
  // A view's tile picked (the tiles closed): saved (UiHost::saveLibraryView(),
  // written once the taps rest), whichever it is; another view switches the
  // root to it (its place kept), the view shown scrolls to its top.
  void pickView(LibrarySegment s);
  // The Stats tile: the hub (after the tap's tick) while it can show,
  // else the double buzz; false if refused.
  bool openStats();
  // The page's own tracks (an album's, an artist's, a folder's files): the
  // scan reads what the listener looks at first (METADATA.md 3.3.3).
  LibraryIndex::Span shownTracks() const { return real() ? pageTracks() : LibraryIndex::Span{}; }

  // ListView::Source
  uint32_t rows() override;
  void drawRow(ListView::Row& r) override;
  bool topBar() override;
  // A playlist's edit mode: its editor (ListView's checkboxes, a tap
  // ticks); else none.
  ListView::Selection* selection() override;
  // ListView::HeadRows: the Albums list's top bar is its first row, the
  // mood filters'.
  bool topBarIsRow() override;
  void drawTopRow(ListView::Row& r) override;
  void onTopRowTap(int x, bool rightEdge) override;
  int actions(int32_t row, const char* labels[3]) override;
  ListView::Tap onTap(uint32_t row) override;
  bool holds(uint32_t row) override;
  bool pressable(uint32_t row) override;
  uint32_t railRows() override;
  const char* jumpTitle() override;
  const char* emptyText() override;
  bool emptyState(EmptyState& e) override;
  void onEmptyAction(int i) override;

  // FilterOwner: the Albums list's filter, which the editor and uiMa set.
  // Behind the fence (no index) it is kept and nothing is worked out; no
  // memory for its albums: the old one stays and a toast says so (4.2).
  uint16_t filterWord() override { return filter_.pack(); }
  bool setFilterWord(uint16_t q) override;
  uint32_t filterFits() override;
  uint32_t filterTotal() override;
  filtergrid::Scope filterScope() override { return filtergrid::Scope::Albums; }
  // A changed filter: the Albums list, if it shows, reloads at its top
  // once (7.5).
  void onFiltersClosed(bool changed) override;
  // The library update's fence went up, or the index was rebuilt
  // (Ui::libraryUpdating(), libraryChanged()): the albums' ids are stale.
  void dropFilteredAlbums() { albums_.drop(); }
  // A filter on with no albums held (dropped as above): worked out again
  // over the index there is now; no memory for them, the filter goes
  // (4.2). Nothing behind the fence.
  void refreshFilter();
  // uiM: the filter, what it holds, the last pass, the carve.
  void printFilter() const;
  // A page of the tab comes up (enter(); a stats page's: Ui::
  // libraryEntering()): on a card with no mood data, or a synthetic library,
  // the filter goes (4.2's "No data", "Update ends").
  void dropUnfilterable();

  // uiS on a Library list: whether the Stats tile opens the hub now.
  void printStats();

private:
  bool folderList() const { return kind_ == PageKind::Folder || (root() && segment() == LibrarySegment::Folders); }
  uint32_t folderId() const { return kind_ == PageKind::Folder ? id_ : LibraryIndex::rootFolder(); }
  RowRef rowAt(uint32_t row) const override;
  // The page's own tracks: an album's, an artist's, a folder's files (what
  // a track's Play plays from it).
  LibraryIndex::Span pageTracks() const;
  int32_t playingRow() const override;
  // (A folder on the playing track's path too.)
  bool playing(const RowRef& r) const override;
  void notePlaying() override;
  void onRowAction(const RowRef& r, int action, bool topBar) override;
  Header header() const;
  // The root's header: the search button and the view pill (its icon, its
  // label, the dot, the row count, the caret: up while the tiles are).
  void drawRootHeader();
  void switchSegment(LibrarySegment s);
  // The rows a view's list has (the pill's and its tile's count); false with
  // no index (the update's fence, no card).
  bool viewRows(LibrarySegment s, uint32_t* n) const;
  // drawRow()'s for the Library's own rows (an artist, an album, a track...).
  __attribute__((noinline)) void drawLibraryRow(ListView::Row& r);

  // ---- the search's results (PageKind::SearchResults; the keys are SearchPage's) ----
  // Nothing to show: the engine closed, its query changed since the push
  // (id_, its generation then), or over another index than `i`.
  bool searchStale(const LibraryIndex* i) const;
  // (Its rows' titles: drawFound(), below StatsPage.)
  // A song's Play: its album from it (its place in tracksOfAlbum()), as on
  // the album's page.
  void playFound(uint32_t track);

  // ---- this player's playlists (the Playlists view, PageKind::Playlist, the picker) ----
  // The list, read now (the host's line): at enter() (the Playlists root's
  // and the picker's) and the view's switch. The view's: nothing behind the
  // fence, on uil's library or with no store. The picker's: on the store
  // alone, uil's browse included (its item is the card index's ids, its
  // list the card's playlists).
  void listPlaylists();
  // The page's playlist, read now (the host's line): at enter(), before
  // anything reads index() (its ids are the doc's index's).
  void openPlaylist();
  // A Playlists row's sheet: Play (0), Play next (1), + Queue (2) or
  // + Playlist… (3, libraryparts::kToPlaylist: its tracks and name handed
  // to the playlist picker) of playlist `id`, its file read for the act and
  // given back after it.
  void actPlaylist(uint32_t id, int action);
  // The page's top bar's Shuffle: the playlist shuffled, playing (Ui::
  // shuffleAll()'s way: shuffle on, Undo on the toast).
  void shufflePlaylist();
  // The rows (frames of their own: drawLibraryRow()'s, every Library row's,
  // doesn't grow): a playlist's, the "On this player" heading, the New
  // playlist row (the top bar).
  __attribute__((noinline)) void drawPlaylistRow(ListView::Row& r, const playlist::Entry& e);
  __attribute__((noinline)) void drawSectionRow(ListView::Row& r);
  __attribute__((noinline)) void drawNewPlaylistRow(ListView::Row& r);
  // The Ui's editor when edit mode is on over this page's playlist (null:
  // off). Read anew at each use: every way off the page frees it.
  PlaylistEditor* editor() const;
  // The Edit pill shows: a playlist of this player read on the card's
  // library, outside the fence, with a store (an empty one too: it can be
  // renamed or deleted).
  bool editPill() const;

  int32_t segScroll_[kLibrarySegments] = {-1, -1, -1, -1};
  char playAll_[48] = "";  // the Folders root's "Play all N"
  // The folders on the playing track's path, innermost first (their rows
  // are tinted too).
  uint32_t playFolders_[NavModel::kMaxDepth + 2] = {};
  int playDepth_ = 0;
  // The Album page's disc dividers (read at enter()).
  librarytext::Discs discs_;
  // The Albums list's mood filter (4.6), the albums that fit it, the last
  // pass's time.
  const LibraryIndex* filterIndex() const;
  // The Albums root with its first row: the card's library (not a
  // synthetic one), with mood data (4.2).
  bool moodRow() const;
  // The Albums list's albums: the filter's when held over this index
  // (FilteredAlbums::shown()), else albumsAZ().
  LibraryIndex::Span albumsShown(const LibraryIndex& i) const;
  // On the way in (enter()): a card with no mood data, or a synthetic
  // library, drops the filter (4.2's "No data", "Update ends"); the Albums
  // list then works out its albums again (albumsShowing()).
  void enterFilter(NavModel::PageRef& ref);
  // The Albums list about to show (enter(), switchSegment()): its albums
  // worked out again if the fence or a rebuild dropped them, and its top
  // once after a filter change it didn't show (7.5).
  void albumsShowing(NavModel::PageRef& ref);
  // A changed filter on the Albums list shown: read again, from its top.
  void reloadAlbums();
  // The dot after the pill's "Albums" is due (7.2): a filter on, the list
  // scrolled past its first row.
  bool dotDue();
  moodfilter::Filter filter_;
  bool newPlaylistAsk_ = false;  // the New playlist row tapped (in the padding after filter_: no growth)
  static constexpr uint8_t kNoPick = 0xFF;
  // The picker's row tapped (its place in the list; in the padding after
  // newPlaylistAsk_: no growth).
  uint8_t pickAsk_ = kNoPick;
  FilteredAlbums albums_;
  uint32_t passUs_ = 0;
  uint32_t passes_ = 0;
  bool drawnDot_ = false;   // the dot as drawRootHeader() last drew it
  bool albumsTop_ = false;  // the filter changed while the Albums list didn't show
  // The first row's right edge as last drawn (284, 312, 320): an int16_t,
  // the 2 B after albumsTop_ pay for the 4th view's place (ui::Ui's size is
  // pinned).
  int16_t topRight_ = 320;
};

// ---- the listening stats' pages (docs/LISTENING-STATS.md 7.1-7.7; StatsPage.cpp) ----
//
// PageKinds StatsHub, StatsShelf and StatsWeek: lists of the Library tab,
// under its header and (but Last 7 days) its status band, reached from the
// view tiles' Stats (LibraryPage::openStats()).
// The hub (7.4): six rows (Last 7 days, Most played, New finds, Old
// favourites, Not played yet, Recently played), each open (a tick and its
// page; the stats gone off while it shows, the tick, then the double buzz
// and nothing pushed), disabled (the double buzz and a toast), or the
// status row with no clock (nothing), and a Try again row after them when
// the visit's ask came to nothing or the card is back; its lines the
// visit's snapshot's, or the phase's ("Counting plays…"); with nothing
// played, the empty state and Shuffle all (7.5); with the card out, no
// rows and the No card line. What it draws is read anew at each draw (the
// lifetime, the phase, the snapshot: Ui's accessors), never kept: the
// stats' news, a change of its rows' shape (the card back among them) and
// a new minute (row 6's "25 min ago") draw it again in place, one row a
// pass. The snapshot is held while the stats pages show (Ui's held
// condition), not by the page.
// The shelves (7.6): Most played (its tray of windows over its rows), New
// finds, Old favourites, Recently played (its rows under their days'
// headings; with no clock, This session's, then Earlier's), each a ranked
// list of the snapshot's tracks with a top bar; Not played yet, its albums
// A-Z with covers and the rail. A ranked row's tap opens its bar (Play
// plays the shelf from it), its hold the track's sheet; they act through
// the queue's id view over the snapshot (nothing copied). Before the ask
// lands a shelf has no rows and the phase's line, its place kept in its
// ref (pending()), the rows then staged in one a pass where it was; a
// tray tap stages the window's rows the same way.
// Last 7 days (7.7): no items and no top bar, its picture the list's body
// (drawBody(): "Listening time" and the week's time, "Plays" and its count;
// seven bars and their days; the big day and Auto DJ's rate), drawn whole
// in three strips; the phase's line alone while the ask runs, and the No
// card line the same way while the card is out; the band blank with the
// stats off or nothing played; the empty state (the chart's disc, the
// reason, Try again) when the ask came to nothing or the card is back, its
// reason alone with no clock (Week shut). No targets but that button;
// never the status band.
class StatsPage final : public LibraryTabPage {
public:
  StatsPage(Ui& ui, LibraryTexts& texts) : LibraryTabPage(ui, texts) {}
  void enter(NavModel::PageRef& ref) override;
  void repaintHeader() override;
  bool update(uint32_t nowMs, bool frameDue, bool wholeRows) override;
  void onEvent(const InputEvent& e) override;
  void describe(char* buf, size_t size) const override;

  // The stats' news (StatsLists' version moved: a phase, a landing, a
  // release), once a pass from Ui::loop() while a stats page shows: the hub
  // restages its rows in place (one a pass). True: attach the page again at
  // 0 rows (Ui's, after closing what reads the snapshot): a page that drew
  // the snapshot's rows has none to draw now (S3a released it). `why`: its
  // [ui] words ("the stats' news"; "the wake": Ui::setDark()'s, before the
  // wake's whole draw). `wake`: that one, a new visit's rise drawn whole
  // next, so the page takes its counting days again (7.10: as at an
  // enter(), statsview::latchDays()).
  bool statsNews(const char* why, bool wake = false);
  // uiS: the page's part (its kind, look, the rows drawn and their lines).
  void printStats();

  // ListView::Source
  uint32_t rows() override;
  void drawRow(ListView::Row& r) override;
  bool topBar() override;
  int actions(int32_t row, const char* labels[3]) override;
  ListView::Tap onTap(uint32_t row) override;
  bool holds(uint32_t row) override;
  bool pressable(uint32_t row) override;
  uint32_t railRows() override;
  const char* jumpTitle() override;
  const char* emptyText() override;
  bool emptyState(EmptyState& e) override;
  void onEmptyAction(int i) override;
  // ListView::Source: a disabled hub row (7.2 item 2).
  bool inert(uint32_t row) override;
  void onInertTap(uint32_t row) override;
  // ListView::HeadRows: Most played's tray, its lead item (7.6: the picked
  // window, a cell's tap; StatsPage.cpp).
  bool leadRow() override;
  void drawLeadRow(ListView::Row& r) override;
  void onLeadRowTap(int x, bool rightEdge) override;
  // ListView::Source: a shelf's rows pending (7.2: its place kept in its
  // ref until they land).
  bool pending() override;
  // ListView::Source: Last 7 days' picture, strip by strip, through the
  // list's body hook (7.2 item 6, 7.7: no items; StatsPage.cpp). False on
  // every other page, and for Week's looks that draw the empty state.
  bool drawBody(M5Canvas& c, int y0, int h) override;

private:
  RowRef rowAt(uint32_t row) const override;
  int32_t playingRow() const override;
  void onRowAction(const RowRef& r, int action, bool topBar) override;
  // Not played yet's album, the Library's own row (libraryparts::
  // albumRow()), in a frame of its own once drawShelfRow() has returned.
  __attribute__((noinline)) void drawAlbumRow(ListView::Row& r);

  // ---- a stats page's life ----
  // A stats page entered: its counting days latched (7.10), its shape, the
  // minute, an ask due (D9 as replaced: Idle with nothing served and the
  // stats on).
  void statsEntering();
  // The lifetime as a stats page reads it (Ui's, its counting days as the
  // page latched them: statsview::holdDays()), and the same read that
  // keeps the latch up first (statsview::latchDays(): `entering` at
  // enter() and the wake, else a pass's or the news's reading).
  void statsLife(statsview::Lifetime& l) const;
  void statsLatch(statsview::Lifetime& l, bool entering);
  // update()'s part: a new shape restages the page (no news brings the
  // card back), a new minute redraws row 6, the entry row's line at the
  // boot fold's end.
  void statsUpdate();
  // After update()'s frame: one line an item a recount staged in place
  // (D17: a landing's lines arriving one a pass, at a still pass).
  void statsFrame();
  // The page follows what it reads (the news, each pass's look): an ask
  // due made (D9 as replaced); a moved shape or text drawn again in place,
  // the rows staged one a pass (ListView::recountStaged()), and kept; the
  // header again when its line came or went (not at the wake, `wake`:
  // redrawAll() draws it next); the band whole from the empty state to No
  // card's line (statsview::hubDrawsWhole()).
  void statsFollow(const statsview::Lifetime& l, const char* why, bool wake = false);
  // The hub as it is now (the phase, the snapshot: Ui's; `l` the lifetime).
  statsview::HubLook hubNow(const statsview::Lifetime& l) const;
  // What the stats page draws now, as its shape (the hub's
  // statsview::hubShape(), with kShapeSub when its header draws the
  // lifetime line; a shelf's statsview::shelfShape(); Week's its look,
  // its header's days moving with its texts: statsview::weekHeaderMoved())
  // in bits 16-23 and its texts (statsview::lookText()) in 0-15; and its
  // look. statsShape_ and statsText_ keep what it drew.
  uint32_t statsSigNow(const statsview::Lifetime& l, statsview::PageLook* look = nullptr) const;
  uint32_t statsSigDrawn() const { return static_cast<uint32_t>(statsShape_) << 16 | statsText_; }
  void keepSig(uint32_t sig) {
    statsShape_ = static_cast<uint8_t>(sig >> 16);
    statsText_ = static_cast<uint16_t>(sig);
  }
  uint32_t statsRows();
  // The hub's rows (drawRow()'s dispatch: each in a frame of its own).
  void drawStatsRow(ListView::Row& r);
  Header statsHeader() const;
  ListView::Tap statsTap(uint32_t row);
  statsview::Control statsControl(uint32_t row);

  // ---- a shelf (7.6; StatsPage.cpp) ----
  // Its look as it is now (the lifetime `l`, the phase and the snapshot:
  // Ui's), and row `row` of it (statsview::shelfItem(): read anew at each
  // draw and act, D6). Not inlined: their locals stay out of the frames
  // that draw.
  statsview::ShelfLook shelfNow(const statsview::Lifetime& l) const;
  __attribute__((noinline)) statsview::ShelfItem shelfItemAt(uint32_t row, uint32_t* nowMin = nullptr) const;
  // rowAt()'s for a shelf: a ranked row (its track, its snapshot row), a
  // heading, an album, the Try again row.
  __attribute__((noinline)) RowRef statsRowAt(uint32_t row) const;
  // A shelf's row drawn (a rank, a heading, Try again); the Library's own
  // row (Not played yet's albums) handed back for drawLibraryRow(), drawn
  // once this frame is gone; else nullptr.
  __attribute__((noinline)) ListView::Row* drawShelfRow(ListView::Row& r);
  bool statsTopBar();
  uint32_t statsRailRows();
  // The row that holds what plays (kShowPlaying: from Now Playing, or the
  // rows' arrival at the place kept for it); -1: none.
  int32_t statsPlayingRow() const;
  // A ranked row's Play, Play next and + Queue (its bar, its sheet), its
  // sheet's + Playlist… (3: the ids handed to the playlist picker), and
  // the shelf's top bar (`topBar`, `r` None): through the queue's id view
  // over the snapshot's list, read anew now (D6: its key the live index's,
  // every id a track of it; a ranked row still the track it was). A None
  // row that isn't the top bar acts on nothing.
  void statsAct(const RowRef& r, int action, bool topBar);
  // statsAct()'s reading: the view over the shelf's list and its title, or
  // false (the double buzz and a [ui] line: nothing acted on). Not inlined:
  // the lifetime and the look it reads stay out of the frame that runs
  // act() and playNow()'s start.
  __attribute__((noinline)) bool statsActIds(const RowRef& r, bool topBar, IdView* ids, const char** name);
  // statsFollow()'s for a shelf: its rows arriving at the place kept for
  // them (listlayout::arrival(), kShowPlaying resolved, D7's window
  // written back), or restaged where it stands; the tray and the header
  // drawn again when theirs moved (the header only `headerHere`: the page
  // shows, and not the wake, whose redrawAll() draws it).
  void shelfFollow(uint32_t drawn, uint32_t sig, const statsview::Lifetime& l, const char* why, bool headerHere);
  // A new minute on Recently played: its rows on screen from the first
  // whose "25 min ago" moved, drawn again in place one a pass.
  void recentMinute(const statsview::Lifetime& l, uint32_t was);
  // ---- Last 7 days (7.7; StatsPage.cpp, S3b's S11) ----
  // A page of no items and no top bar, its picture the list's body (A's
  // time and plays, B's seven bars and days, C's big day and Auto DJ's
  // rate, from the snapshot's week), the phase's or the No card line alone
  // in A (statsview::weekBodyLine()), or the empty state (its reason, Try
  // again with Retry). Its look as it is now (the lifetime `l`, the phase,
  // the snapshot: Ui's).
  statsview::WeekLook weekNow(const statsview::Lifetime& l) const;
  // drawBody()'s for Week: the look read, then each 56-row strip filled and
  // drawn whole at its offset (as drawEmptyState() does: the strip isn't
  // kept) and pushed; the strip's A and B, and its C, each in a frame of
  // its own (their texts' buffers never stacked under the glyph store's
  // draw). False: the empty state's look.
  __attribute__((noinline)) bool weekBody(M5Canvas& c, int y0, int h);
  __attribute__((noinline)) void weekStrip(M5Canvas& c, int top, int h, const statsview::WeekFigures& w);
  __attribute__((noinline)) void weekLines(M5Canvas& c, int top, int h, const statsvisit::Snapshot& s,
                                           const statsview::WeekFigures& w);
  // statsFollow()'s for Week: the header again when its days moved
  // (`header`: statsview::weekHeaderMoved(); `headerHere` as
  // shelfFollow()'s), the body (or the empty state) whole at the next still
  // pass.
  void weekFollow(statsview::Look now, const char* why, bool header, bool headerHere);
  // Its empty state's button (Retry: the visit asked again).
  void weekTryAgain();
  // uiS's parts (printStats()): the hub's rows, a shelf's, Week's.
  void printHub(const statsview::Lifetime& l);
  void printShelf(const statsview::Lifetime& l);
  void printWeek(const statsview::Lifetime& l);
  const char* statsEmptyText();
  bool statsEmptyState(EmptyState& e);
  // A hub row's line (statstext::hubLine(), the catalog's titles).
  size_t hubLineOf(const statsview::HubItem& it, const statsview::Lifetime& l, const statsvisit::Snapshot* snap,
                   char* out, size_t size);
  static size_t statsTitle(uint16_t id, char* out, size_t size, void* ctx);

  // The minute the hub's row 6, or Recently played's rows, were drawn at,
  // its low 16 bits (statsview::minuteFrom()).
  uint16_t minute_ = 0;
  // The stats page's shape and texts as drawn (statsview::hubShape(),
  // shelfShape(), lookText(); Week's its look): a change restages it, the
  // news's or one no news brings (the card back: No card's line to Try
  // again).
  uint8_t statsShape_ = 0;
  uint16_t statsText_ = 0;
  // The page's counting days as latched (statsview::latchDays(), 7.10:
  // taken at its enter() and the wake, held to the next).
  uint8_t days_ = 0;
};

// ---- the search's results as rows: the results page's, and the keys
// page's previews of them (LibraryPage.cpp) ----
//
// A result's title in `font`, the part the query found in the accent
// (Search::highlight(): the first word a typed word starts; a title too
// wide is cut once, where the room runs out, its "…" in the accent inside
// that part), from `x`, centred on `y`, to `right`, on `bg`. Returns the x
// it ends at. The pieces' widths are measured as suffixes, so no piece is
// copied anywhere.
__attribute__((noinline)) int drawFoundTitle(M5Canvas& c, const librarysearch::Search& s, Font font, int x, int y,
                                             int right, const char* title, size_t len, uint16_t bg);
// ListView::lines() for a result: that title in Body over its line (Small,
// DIM).
__attribute__((noinline)) void drawFound(ListView::Row& r, const librarysearch::Search& s, int x, int right,
                                         const char* title, size_t len, const char* sub, size_t subLen);
// The keys page's previews of the engine's ranked rows (SearchPage: the
// phone's best match and the smart keys' result rows, a list row each;
// QWERTY's best match on its line): a result as the results page draws it
// (an artist's disc, an album's cover place, a song's note; its title as
// found, its line), at the band's full width (a results list longer than the
// band is 312 wide, beside its scroll bar), the album's place the
// placeholder (no cover is looked up while keys are typed) and nothing
// marked as playing. A line (QWERTY's, the canvas's): its kind's word on a
// chip (search.kind_artist, _album, _song), the title as found, then " · "
// and its line (DIM), all in Small, from x 8 to 312, centred on `y`.
// False: nothing drawn (no index browsed, or `it` none of its items).
bool drawPreviewRow(Ui& ui, ListView::Row& r, librarysearch::Search::Item it);
bool drawPreviewLine(Ui& ui, M5Canvas& c, int y, uint16_t bg, librarysearch::Search::Item it);

// ---- the Library's search: the keys page (Output > Search keys picks
// the board: the letter grid, the phone's keys, the smart keys or QWERTY;
// the design canvas's, but its letter slider) ----
//
//   36-71    ‹  [(magnifier) gla|               ]  (10 >)
//            the field: the query (Bold; its end, after "…", when it is
//            too long; on the phone's keys the letters its best match
//            spells: "452" is "gla"), the caret in the accent after it;
//            empty, the caret and "Search" dim. With a query, the count
//            pill (the accent, DARK: the last finished work's count, never
//            a count under way) ending at x 314, the field ending 4 px
//            before it when it is wide. ‹ back (x 0-55), the pill from x
//            240 to the edge.
//   72-239   the board (lib/core/SearchLayout):
//            Letters: the jump grid's keys (7 x 4, 40 x 37): A-Z, the
//              space, delete.
//            Phone: the best match (a list row; empty, the hint and its
//              example), then 4 x 3 keys: 2 ABC to 9 WXYZ, delete, Clear,
//              the space. A key finds what its letters find together.
//            Smart: only the keys that find something, as large as their
//              count allows, at the band's bottom; the rows they leave show
//              the first results (list rows).
//            QWERTY: the best match on a line (its kind's chip; empty,
//              the hint), then the keyboard: touch a key, slide to the one
//              wanted (it shows in a bubble above the finger), lift to type
//              it.
//            A key that leaves something found is live (a BTN plate, the
//            accent under a finger); one that would leave nothing is faint,
//            no plate, and nothing happens on it (no press, no tick: on
//            QWERTY the finger shows on it, and lifting there types
//            nothing). A hold on delete clears the query. A tap on a
//            result row (QWERTY's line too) opens an artist or an album; a
//            song's, the results with its bar open.
// The query and everything it found are the engine's (lib/core
// LibrarySearch, its block in PSRAM: carved at the way in, given back when
// no Search page is left in the Library tab's stack, a rebuild, the
// update's fence or a synthetic library: Ui::showTop(), libraryChanged()...),
// kept while the page is left for the results, another tab, the dark. Each
// key's work is sliced over the loop's passes (update(): about 8 ms a pass);
// a key tapped while it runs waits (4 at most, the oldest first) and is
// applied when it ends, checked against the keys live then. The field is
// drawn at once (the phone's when the work ends: the letters it spells
// are the work's); the keys whose look changed, the result rows and the
// pill when the work ends, never the whole board for a key (but the smart
// keys', whose places move with it).
class SearchPage : public Page {
public:
  explicit SearchPage(Ui& ui);
  const char* name() const override { return "Search"; }
  // (No list: Ui::ensureScroller(false) keeps the band's mapping, and every
  // push goes through it.)
  bool scrolls() const override { return false; }
  void enter(NavModel::PageRef& ref) override;
  void leave() override;
  void repaint() override;
  void repaintHeader() override;
  bool update(uint32_t nowMs, bool frameDue, bool wholeRows) override;
  // Its work runs, or keys wait for it: the loop keeps the frame cadence.
  bool animating() const override;
  void onEvent(const InputEvent& e) override;
  void describe(char* buf, size_t size) const override;

  // The engine (the results' rows read it: LibraryPage's SearchResults).
  librarysearch::Search& engine() { return search_; }
  const librarysearch::Search& engine() const { return search_; }
  // The keys it types with (searchboards' number: Output > Search keys),
  // kept here for ui::Ui, whose setSearchKeys() clamps it and closes an
  // open search.
  uint8_t board() const { return board_; }
  void setBoard(uint8_t b) { board_ = b; }
  // Opens it over `index` (the precompute begun: update() runs it), the
  // page's own state forgotten (a press, the keys waiting); and lets it go.
  librarysearch::Search::Open open(const LibraryIndex& index);
  void close();
  // The work left and the keys waiting, done now (the pill's tap before the
  // results, the console). `draw`: the keys and the header drawn as they
  // then are (the page shows).
  void finish(bool draw);
  // Key `key` as a tap presses it (SearchLayout's ids: a letter, the space
  // or delete; on the phone's keys a group, '2'-'9', or Clear): applied now,
  // or waiting while the work runs (Clear at once: it drops the work and
  // the keys waiting). False: a dead key (as drawn) or none of this
  // board's, refused.
  bool press(int key);
  // The key that types letter `c` ('a'-'z') on this board: its own, on the
  // phone's keys its group's ('g' is '4''s); -1 for any other character
  // (the console's uiQk).
  int keyFor(char c) const;
  // To "" (the console's uiQ-; a hold on delete), drawn when it shows.
  void clearQuery(bool draw);
  // The console's (uiQ): the engine's state, the last work.
  void print() const;
  // "gla" 10 (2 artists, 3 albums, 5 songs) live abcz_< (the log's and
  // the console's words).
  size_t summary(char* buf, size_t size) const;

private:
  static constexpr int kQueueMax = 4;
  // A step() between two looks at the clock (items: an artist, an album or
  // a song looked at, each up to three names read: the slice overshoots by
  // one step at most, a few hundred us on long titles).
  static constexpr uint32_t kStepItems = 32;
  static constexpr uint32_t kSliceUs = 8000;   // a pass's work, about
  // What a finger is on (down_): a key or a result row (SearchLayout's
  // ids), the pill, "‹", nothing; on QWERTY a slide over no key (off the
  // keys' reach, or above them: lifted there, nothing is typed).
  static constexpr int8_t kDownNone = -1, kDownSlide = -2, kDownPill = 28, kDownBack = 29;
  // A key as the board draws it: its id (-1: an empty smart cell), its box,
  // its corners' radius.
  struct Face {
    int key = -1;
    searchlayout::Box box;
    int radius = 0;
  };
  searchboards::Board kind() const;  // board_ as a board (clamped)
  bool pillShown() const;
  // Where the count pill starts (kW: none shown).
  int pillLeft() const;
  // The keys as drawn live (repaint()): the engine's, every letter while
  // the way in's fold runs.
  uint32_t shownLive() const;
  // Whether key `key` leaves something found under live bits `live`: a
  // letter's, the space's and delete's own bit; a phone key's, any of its
  // letters'; Clear's, delete's (a query to clear).
  static bool keyLive(int key, uint32_t live);
  // The smart keys as drawn (drawnLive_'s: delete there with a query).
  searchlayout::smart::Layout smartLayout() const;
  // The board's i-th key (the phone's cells, the smart layout `l`'s,
  // QWERTY's left to right, row by row; not the letter grid's: drawGrid()'s
  // own); false past the last. And the face of key `key` (false: not drawn).
  bool face(int i, const searchlayout::smart::Layout& l, Face* f) const;
  bool faceOf(int key, const searchlayout::smart::Layout& l, Face* f) const;
  // The band's region k (top-down, tiling y 72-239: the result rows or the
  // line, then each row of keys); false past the last.
  bool region(int k, const searchlayout::smart::Layout& l, int* top, int* h) const;
  // The result rows the board shows (the phone's best match, QWERTY's line:
  // 1; the rows the smart keys leave), the engine's rows ranked for them
  // (after every work and at a repaint, when fewer are ranked: on the
  // device up to several ms when only late-sorting songs match,
  // ARCHITECTURE.md), and the row a Down at y is on (QWERTY's line too;
  // -1: none shown there).
  uint32_t previewRows(const searchlayout::smart::Layout& l) const;
  void rankPreviews();
  int previewAt(int y, const searchlayout::smart::Layout& l) const;
  // A tap on result row r: an artist or an album opens; a song, the results
  // with that row's bar open (Ui::openSearchResults(r)).
  void openRow(int r);
  // A key applied (typed, erased): the field drawn at once (`draw`; the
  // phone's when the work ends: the letters it spells are the work's; with
  // no work, workDone() draws the rest there and then).
  bool apply(int key, bool draw);
  // The oldest key waiting, applied if the work just ended left it live
  // (else dropped, said, and the next one tried). False: none applied.
  bool applyQueued(bool draw);
  // A slice of the work (its time counted in workUs_), and its end's log
  // line.
  void step(uint32_t items);
  void logWork();
  // Everything ended: the keys whose look changed, the result rows and the
  // header (`draw`; `header` false: the caller drew it, as it now is; the
  // phone's is drawn first here whatever `header` says).
  void workDone(bool draw, bool header = true);
  // The header, its columns [x0, x1) pushed (QWERTY's bubble over a row 0
  // letter reaches into it).
  void drawHeader(int x0 = 0, int x1 = kW);
  // The board's band whole.
  void drawBand();
  // The letter grid's band: every key (with its margins), or those in
  // `which` (bits); one key alone, in place, as one picture (a press or its
  // end); key `key` into `s` at (x, y) (ui/Overlays' paintKey(): the jump
  // grid's look): its letter, the space's or delete's icon; live as drawn.
  void drawGrid();
  void drawKeys(uint32_t which);
  void drawKey(int key);
  void paintCell(M5Canvas& s, int key, int x, int y) const;
  // The other boards' (the phone's, the smart keys, QWERTY): rows [top, top
  // + h) of the band into `s`, row `top` at its 0: every key in them, a
  // result row, the line or a hint, QWERTY's bubble. Then its pieces: a
  // key's face; the bubble; the result row, the line or the hint whose
  // region starts at `top`.
  void paintRows(M5Canvas& s, int top, int h, const searchlayout::smart::Layout& l);
  void paintFace(M5Canvas& s, const Face& f, int top) const;
  void paintBubble(M5Canvas& s, int top) const;
  void paintPreview(M5Canvas& s, int top);
  // Region k painted, its columns [x0, x1) pushed; false past the last.
  bool drawRegion(int k, const searchlayout::smart::Layout& l, int x0, int x1);
  // One key or result row alone, in place, as one picture (a press or its
  // end), and the keys whose look changed between live bits `was` and
  // `live`.
  void drawFace(int key);
  void drawChanged(uint32_t was, uint32_t live);
  // QWERTY: the finger on key `key` now (kDownSlide: on none; kDownNone:
  // lifted), the key it left and the one it is on drawn again, a letter's
  // with its bubble, over the rows and columns either covers; and those of
  // `b` drawn again (the header's, the line's, each key row's).
  bool sliding() const;
  void slideTo(int key);
  void drawSpan(const searchlayout::Box& b);
  void unpress();

  librarysearch::Search search_;
  uint32_t enteredMs_ = 0;   // (a Down sooner than Sheet::kSettleMs after it is the tap that came here)
  uint32_t drawnLive_ = 0;   // the keys' live bits as drawn: what a finger can press
  uint32_t workUs_ = 0;      // the work since the last change (its step() calls)
  int8_t down_ = kDownNone;
  uint8_t queuedN_ = 0;
  uint8_t queued_[kQueueMax] = {};
  bool opening_ = false;     // the work under way is the precompute (open())'s
  uint8_t board_ = 0;        // the keys, searchboards::Board (the object's tail padding: no growth)
};

// ---- Queue (spec §6.4, mockups 16-18, with the review's grafts and the
// usability fixes) ----
//
// Normal:
//   36-71    "Queue  4 of 16 · 12 up next · 49 min"                 [Edit]
//            (too wide: "4 of 16 · 49 min", the position kept, then
//            "4 of 16", never the count without it; the position alone
//            too wide beside the title, as German's "Warteschlange" from
//            "100 von 120": on a second line under it, the Folder page's
//            two)
//            (a tap on the title: the playing track, the top, the end)
//   72-239   every entry; the playing one tinted with the accent's edge,
//            the played ones dim, a failed one with an amber "!", one
//            Auto DJ added with its small DJ mark there (dim; the "!"
//            wins), what a Library add put in highlighted on the next
//            visit (scrolled to; never Auto DJ's appends). A tap opens the
//            row's bar: Play now / Play next / Remove. A long press:
//            selection mode, that row selected.
// Selection mode (mockup 17):
//   36-71    [✕]  "2 selected  of 16"                              [All]
//   72-197   the entries, three rows, checkboxes (the LCD's scroll band
//            ends above the bar)
//   198-239  [Remove 2] [Play next] [More...]  (More: a sheet, "Save as a
//            playlist..." the ticked tracks, or with none ticked the
//            whole queue, through the playlist picker, whose push ends
//            selection mode; "Clear up next" keeps
//            what plays; "Clear queue" (red) stops it after a
//            confirmation; every edit has Undo)
// Empty (mockup 18): "Your queue is empty" [Open Library] [Shuffle all],
// or [Auto DJ] in Shuffle all's place while the card has a usable Auto DJ
// index (D4), or [Open Library] alone under "No track on this card fits
// these filters" while Auto DJ's mood filter fits none (MOOD-FILTERS.md
// 4.4); with no card and nothing queued, the no-card state.
class QueuePage : public Page, public ListView::Source, public ListView::Selection {
public:
  // The band in selection mode: three rows over the bar.
  static constexpr int kEditBand = 126;
  static constexpr int kBarY = ListView::kTop + kEditBand;  // 198

  explicit QueuePage(Ui& ui);
  const char* name() const override { return "Queue"; }
  bool scrolls() const override { return true; }
  void enter(NavModel::PageRef& ref) override;
  void leave() override;
  void repaint() override;
  void repaintHeader() override;
  bool update(uint32_t nowMs, bool frameDue, bool wholeRows) override;
  bool animating() const override;
  void onEvent(const InputEvent& e) override;
  void onSheet(int choice) override;
  void onDialog(int button) override;
  void home() override;
  void describe(char* buf, size_t size) const override;
  // The next enter() shows entry `pos` (the toast's "View"), not where the
  // page was.
  void showOnEnter(uint32_t pos) { showPos_ = static_cast<int32_t>(pos); }

  // ListView::Source
  uint32_t rows() override;
  void drawRow(ListView::Row& r) override;
  uint16_t accent() override;
  int actions(int32_t row, const char* labels[3]) override;
  void onAction(int32_t row, int action) override;
  ListView::Tap onTap(uint32_t row) override;
  bool holds(uint32_t row) override {
    (void)row;
    return !selecting_;  // selection mode
  }
  void onHold(uint32_t row) override;
  // ListView::Selection: selection mode.
  ListView::Selection* selection() override { return this; }
  bool selecting() override { return selecting_; }
  bool selected(uint32_t row) override { return selection_.get(row); }
  bool tinted(uint32_t row) override;
  bool emptyState(EmptyState& e) override;
  void onEmptyAction(int i) override;
  // (Behind the library update's fence the queue is the build's: its line.)
  const char* emptyText() override;

private:
  enum class Ask : uint8_t { None, ClearSheet, ClearConfirm };
  int32_t drawnCurrent_ = -2;  // the current position the rows show (a track change draws what moved)
  void setSelecting(bool on);
  void removeSelected();
  void playSelectedNext();
  void selectAll();
  void clearUpNext();
  void clearQueue();
  // Behind the library update's fence: selection mode ends and the note
  // says to wait (true: the edit doesn't happen).
  bool fenced();
  void jump();  // the title's tap: the playing track, the top, the end, in turn
  Header header() const;
  uint32_t headerSig() const;
  void drawBar();
  int barAt(const InputEvent& e) const;
  // The header's summary, redone when the queue, its position or the
  // lengths learned change (a pass over what's up next).
  void refreshSummary();
  bool noCard() const;

  NavModel::PageRef* ref_ = nullptr;
  // The queue when the page was left: a different one on return (replaced,
  // added to) makes the remembered open row and place meaningless.
  bool left_ = false;
  uint32_t leftContent_ = 0;
  int32_t showPos_ = -1;
  bool showAdded_ = false;  // what the Library added is highlighted (this visit)
  bool emptyDj_ = false;    // the empty state has Auto DJ's button (not Shuffle all)
  bool emptyNoFit_ = false; // ... says Auto DJ's mood filter fits no track (no second button)
  uint8_t jump_ = 0;
  BitSet selection_;
  bool selecting_ = false;
  enum class TouchOn : uint8_t { None, Header, List, Bar } touchOn_ = TouchOn::None;
  int headerPressed_ = 0;
  int barPressed_ = -1;
  Ask ask_ = Ask::None;
  uint32_t content_ = 0, position_ = 0;
  uint32_t headerSig_ = 0;
  // The summary and what it was made from.
  uint32_t sumContent_ = 0xFFFFFFFFu, sumPosition_ = 0xFFFFFFFFu, sumBook_ = 0xFFFFFFFFu;
  uint8_t sumLang_ = 0xFF;  // ... and the language they were written in
  char summaryLong_[64] = "";   // "4 of 16 · 12 up next · 49 min"
  char summaryMid_[48] = "";    // "4 of 16 · 49 min" (the long one too wide)
  char summaryShort_[48] = "";  // "12 up next · 49 min" (tried last, only with no position)
  mutable char headerTitle_[48] = "";  // the header's texts (PSRAM, with the Ui)
  mutable char headerSub_[64] = "";
};

// ---- Dance ----
class DancePage : public Page {
public:
  explicit DancePage(Ui& ui) : Page(ui) {}
  const char* name() const override { return "Dance"; }
  bool hasHeader() const override { return false; }
  void enter(NavModel::PageRef& ref) override;
  void leave() override;
  void repaint() override;
  // The header row alone (y 36-71, a toast's): the rows above the box and
  // the panels, the box's own (the dancer's next frame is whole), the two
  // panels that reach it; not the whole tab (~50 ms until 0.12.0).
  void repaintHeader() override;
  bool update(uint32_t nowMs, bool frameDue, bool wholeRows) override;
  void onEvent(const InputEvent& e) override;
  void describe(char* buf, size_t size) const override;

private:
  // `topOnly`: the two panels in the header row (y 44-99) alone.
  void drawPanels(bool all, bool topOnly = false);
  uint32_t nextPanelMs_ = 0;
  // What the panels show (redrawn when it changes, at most twice a second).
  int bpmX10_ = -1;
  int conf_ = -1;
  int lock_ = -1;
  int skin_ = -1;
  uint32_t track_ = 0xFFFFFFFFu;
  int progress_ = -1;
  int host_ = -1;  // a computer drives the dancer (the USB visualizer): its texts at the bottom
};

// ---- Output (spec §6.6, mockups 19-21, with the review's grafts) ----
//
// The Output tab is six pages, each a list on the hardware scroll under
// the tab's header: its root (OutputPage: the cards, then the settings) and
// what its rows open: Pair, Equalizer, Language, About, and About's Device
// info. One object each (Ui::pageFor()); what they share is OutputTabPage
// and ui/OutputParts.h's pieces. Auto DJ's page is one of these lists too
// (an OutputTabPage), on the Now Playing tab: its "..." menu opens it.

// A page of the Output tab: its header (a "‹" where there is a way back, a
// title, its line), the list under it, and a touch on either. (Auto DJ's
// page, on the Now Playing tab, is one too.)
class OutputTabPage : public Page, public ListView::Source {
public:
  const char* name() const override { return "Output"; }
  bool scrolls() const override { return true; }
  void leave() override;
  void repaint() override;
  void repaintHeader() override;
  bool update(uint32_t nowMs, bool frameDue, bool wholeRows) override;
  bool animating() const override;
  void onEvent(const InputEvent& e) override;
  void home() override;
  // "Output (<the page's kind>): where it plays, the Bluetooth card, the
  // volumes", then the page's own words (describeMore()).
  void describe(char* buf, size_t size) const override;

  // ListView::Source
  uint16_t accent() override;
  bool emptyState(EmptyState& e) override;

protected:
  explicit OutputTabPage(Ui& ui) : Page(ui) {}
  virtual PageKind kind() const = 0;
  virtual Header header() const = 0;
  virtual const char* describeMore() const { return ""; }
  // The way in, after the page's own: the last touch forgotten, the header
  // drawn, the list attached (at `scrollPx` when the entry has no place of
  // its own yet).
  void show(NavModel::PageRef& ref, int32_t scrollPx = 0);
  // The list shows this page (a dialog's answer acts only then).
  bool shown() const;

private:
  bool touchInList_ = false;
  int headerPressed_ = 0;
};

// The tab's root: a list (it scrolls: the cards, then the settings):
//   the Bluetooth card (two rows): the headphones in their state's colour
//       (OutputModel: not paired, off, connecting "try 2 of 3",
//       searching, pairing, connected "SBC 44.1 kHz, 175 ms", failed,
//       lost), and its buttons: Pair new / Connect / Cancel / Try again /
//       Disconnect, Forget (a second tap within 3 s: "Tap again" in red),
//       the volume chip (the headphones' volume sheet); connected, "..."
//       instead of Forget: a sheet with Disconnect, Pair new headphones
//       and Forget (red, then a dialog), so Forget isn't a slip away from
//       Disconnect and the volume; a tap on the card makes it the output
//       (connecting first: the audio stays where it is until they are up)
//   the speaker card: its volume chip (the speaker's sheet), "Here until
//       SPYDRONE connects" while they're on their way; a tap: the output
//       (pausing first, like the B hold)
//   line out: the 3.5 mm / RCA module's place (not fitted yet)
//   + Pair new headphones  >  the Pair screen
//   Equalizer >  (its page: the preset under it, "Bass boost", "Off")
//   Haptics (on / off), Screen off after (15 s ... Never), Brightness
//   (Low ... Max), Touch when off (Nothing / Wake / Track), Turn off when
//   idle (10 min ... Never), Touch calibration >, Language > (the one in
//   use, in its own name), Search keys (Letters / Phone / Smart / QWERTY),
//   About >
class OutputPage : public OutputTabPage {
public:
  explicit OutputPage(Ui& ui) : OutputTabPage(ui) {}
  void enter(NavModel::PageRef& ref) override;
  bool update(uint32_t nowMs, bool frameDue, bool wholeRows) override;
  void onDialog(int button) override;
  void onSheet(int choice) override;

  // ListView::Source
  uint32_t rows() override;
  void drawRow(ListView::Row& r) override;
  ListView::Tap onTapAt(uint32_t row, int x, bool rightEdge) override;

protected:
  PageKind kind() const override { return PageKind::Output; }
  Header header() const override;

private:
  // What the dialog or sheet up is asking.
  enum class Ask : uint8_t { None, More, Forget, CpuRestart, Touch, RemoveCal, Rescan };
  enum RootRow : uint8_t {
    BtTop,
    BtButtons,
    SpeakerRow,
    LineOut,
    PairNew,
    EqRow,
    Haptics,
    ScreenOff,
    Brightness,
    ScreenTouch,
    IdleOff,
    CpuSpeed,
    BtPower,
    Calibrate,
    LanguageRow,
    SearchKeysRow,
    LibraryRow,
    AboutRow,
    kRootRows
  };

  void drawBtTop(ListView::Row& r);
  void drawBtButtons(ListView::Row& r);
  void drawSpeaker(ListView::Row& r);
  void drawSetting(ListView::Row& r, const icons::Icon& icon, const char* title, const char* sub, uint16_t ink,
                   bool chevron);
  // "Screen off after" and "Brightness": the title, its line, and the
  // value in a pill at the right; a tap takes the next choice.
  void drawScreenSetting(ListView::Row& r, bool brightness);
  // "Touch when off" (ScreenPower::OffTouch, saved), the same way.
  void drawTouchSetting(ListView::Row& r);
  // "Turn off when idle" (IdlePolicy's choices, saved), the same way.
  void drawIdleSetting(ListView::Row& r);
  // "CPU speed" and "Bluetooth power" (PowerChoices', saved), the same way.
  void drawPowerSetting(ListView::Row& r, bool bluetooth);
  // A tap on "CPU speed": the restart asked first, or saved at once.
  void onCpuSpeed();
  // A tap on "Touch calibration": its sheet (Calibrate, Test taps,
  // and Remove while a table is saved).
  void onTouch();
  // The Library row (docs/METADATA.md 3.3.6): its count, where the names
  // come from, the Rescan tags pill; a tap asks first (the dialog).
  void drawLibraryRow(ListView::Row& r);
  void onRescan();
  static uint32_t librarySig(const AppState& s);
  static uint32_t screenSig(const AppState& s);
  // "Language" on the list (a globe drawn here).
  void drawLanguageRow(ListView::Row& r);
  // "Equalizer" on the list (three sliders drawn here), the preset that
  // plays under it.
  void drawEqRow(ListView::Row& r);
  // "Search keys" (lib/core/SearchBoards' boards, saved), as Touch when
  // off's row; a tap takes the next (Ui::setSearchKeys()).
  void drawSearchKeysRow(ListView::Row& r);
  // The card's buttons: how many, and each one's x and width.
  int buttonBoxes(const BtCardView& v, int* x, int* w) const;
  void onCardButton(BtButton b);
  void onCard();
  void forget();
  uint32_t btSig() const;
  uint32_t speakerSig() const;
  const char* btName() const;

  ConfirmTap forget_;
  uint32_t drawnBt_ = 0, drawnSpeaker_ = 0;
  bool drawnHaptics_ = false;
  bool drawnCalibrated_ = false;
  uint8_t drawnSearchKeys_ = 0;  // the board the Search keys row shows (in the padding before drawnScreen_)
  uint8_t drawnEqPreset_ = 0;    // the preset the Equalizer row shows (that padding's last byte)
  uint32_t drawnScreen_ = 0xFFFFFFFFu;  // the screen, idle and power settings drawn (screenSig())
  uint32_t drawnLibrary_ = 0xFFFFFFFFu;  // the Library row drawn (librarySig())
  uint32_t nextSpinMs_ = 0;
  uint8_t spin_ = 0;  // the card's spinner's step (8 a turn)
  Ask ask_ = Ask::None;
  uint16_t askCpuMhz_ = 0;  // Ask::CpuRestart: the speed it restarts at
};

// Output > Pair new headphones (mockup 21): "Searching", the audio devices
// found (their kind and a signal of 4 bars); a tap pairs (after a
// confirmation when it replaces the remembered headphones), and the card
// shows how it goes.
class PairPage : public OutputTabPage {
public:
  explicit PairPage(Ui& ui) : OutputTabPage(ui) {}
  void enter(NavModel::PageRef& ref) override;
  void leave() override;
  bool update(uint32_t nowMs, bool frameDue, bool wholeRows) override;
  void onDialog(int button) override;
  void screenOff() override;
  void tick(uint32_t nowMs) override;
  // Its search runs: from the page's entry or Search again until its 2
  // minutes, the screen off, a device picked or the page closed (leave()
  // stops it). Ui::pairSearching().
  bool searching() const { return search_.searching(); }

  // ListView::Source
  uint32_t rows() override;
  void drawRow(ListView::Row& r) override;
  ListView::Tap onTapAt(uint32_t row, int x, bool rightEdge) override;

protected:
  PageKind kind() const override { return PageKind::Pair; }
  Header header() const override;
  const char* describeMore() const override;

private:
  void drawDevice(ListView::Row& r, const BtDevice& d);
  void drawPairStatus(ListView::Row& r);
  void pick(int device);

  // The scan's list as last copied, and the device picked.
  BtScanList scan_;
  PairSearch search_;  // its scan stops by itself after 2 min
  bool searchEnded_ = false;  // ... just now (tick(), screenOff()): the status row to redraw
  bool asking_ = false;       // the dialog up is its question (these instead of the ones remembered?)
  uint8_t spin_ = 0;          // the status row's spinner's step (8 a turn)
  uint32_t scanVersion_ = 0;
  uint32_t nextScanMs_ = 0;
  uint32_t nextSpinMs_ = 0;
  int picked_ = -1;
  mutable char headerSub_[48] = "";
};

// Output > About: the battery, storage, the library, the headphones,
// memory, Device info >, the version, the licence and where the source is,
// and "Show the tips again" (the coach cards). Refreshed on the way in and
// every few seconds.
class AboutPage : public OutputTabPage {
public:
  explicit AboutPage(Ui& ui) : OutputTabPage(ui) {}
  void enter(NavModel::PageRef& ref) override;
  bool update(uint32_t nowMs, bool frameDue, bool wholeRows) override;

  // ListView::Source
  uint32_t rows() override;
  void drawRow(ListView::Row& r) override;
  ListView::Tap onTapAt(uint32_t row, int x, bool rightEdge) override;

protected:
  PageKind kind() const override { return PageKind::About; }
  Header header() const override;

private:
  enum AboutItem : uint8_t {
    Battery,
    Storage,
    LibraryInfo,
    Headphones,
    PowerInfo,
    Memory,
    DeviceInfoRow,
    Version,
    LicenceInfo,
    SourceInfo,
    Tips,
    kAboutRows
  };

  AboutInfo about_;
  uint32_t nextAboutMs_ = 0;
};

// About > Device info: what the boot screen used to list (the board, the power
// chip, the IMU, the chip, flash, PSRAM, the last reset, the battery, the
// library, internal RAM), with the CPU's clock, the uptime, the firmware
// and its build: DeviceInfo's rows, a label over each value, refreshed
// every 3 s while the page is open, as About.
class DeviceInfoPage : public OutputTabPage {
public:
  explicit DeviceInfoPage(Ui& ui) : OutputTabPage(ui) {}
  void enter(NavModel::PageRef& ref) override;
  bool update(uint32_t nowMs, bool frameDue, bool wholeRows) override;

  // ListView::Source
  uint32_t rows() override;
  void drawRow(ListView::Row& r) override;
  ListView::Tap onTapAt(uint32_t row, int x, bool rightEdge) override;

protected:
  PageKind kind() const override { return PageKind::DeviceInfo; }
  Header header() const override;

private:
  deviceinfo::Facts info_;
  uint32_t nextMs_ = 0;
};

// Output > Language: the ten languages, each in its own name (English, Deutsch,
// 日本語...), a radio on the one in use; a tap uses one at once (saved, and
// the whole UI drawn again in it: Ui::chooseLanguage()). The same page is a
// fresh unit's first screen (kFirstBootPicker: no back arrow; a pick goes
// on to Now Playing, the touch check and the tips). Full-width rows hit by
// y, as the touch check's: a panel that reads x wrong still picks right.
class LanguagePage : public OutputTabPage {
public:
  explicit LanguagePage(Ui& ui) : OutputTabPage(ui) {}
  void enter(NavModel::PageRef& ref) override;

  // ListView::Source
  uint32_t rows() override;
  void drawRow(ListView::Row& r) override;
  ListView::Tap onTapAt(uint32_t row, int x, bool rightEdge) override;

protected:
  PageKind kind() const override { return PageKind::Language; }
  Header header() const override;

private:
  bool firstBoot_ = false;  // the page as the first boot's picker
};

// Auto DJ's page (the engine design's 5.1, the user's D6; lib/core/AutoDjView),
// over Now Playing: the playback menu's Auto DJ row ("...") pushes it on
// the Now Playing tab, and its Back goes there (until 0.16.0 it was Output
// > Auto DJ, a row of the Output tab's root). In its tab's accent, as every
// page: Now Playing's coral (Ui::accent()).
// Language's list (no icons, from x 16): Auto DJ (a switch; on with
// nothing queued, a toast: it follows the next track played, nothing
// starts), Anchor (Follow the vibe / Stay on seed, its value right on the
// title's line, its hint under it; a tap swaps), Match strictness ("55% or
// closer", the steps 55-75 by 5: a tap the next), BPM continuity and
// Smart filters (the mood filter: "Any", or what is set; a tap opens the
// mood filters' editor, in the page's accent, counting tracks:
// docs/MOOD-FILTERS.md 4.4), BPM continuity and Harmonic mixing
// (switches), and a status row that is no control (the index's coverage,
// or how many tracks fit the filter, or why there is none, or why Auto DJ
// waits; its first line amber when nothing or 50 or fewer fit, or paused).
// Without a usable index Anchor, Match strictness and the two switches are
// dim, "needs an Auto DJ index" under each (a value that can't sit beside
// its title, Match strictness's in some languages, there instead), a tap a
// note; the switch and the status stay live. Smart filters is dim exactly
// while the card has no mood data ("No mood data", a tap a note to sync
// the card from mStream; a saved filter kept, its picks unfiltered: D4).
// Behind the library update's fence the rows keep their last values, and
// Smart filters' tap says to wait. Each change saved once the taps rest
// (NVS, app/AutoDjStore) and applied from the next pick; the editor's each
// tap.
class AutoDjPage : public OutputTabPage, public FilterOwner {
public:
  explicit AutoDjPage(Ui& ui) : OutputTabPage(ui) {}
  const char* name() const override { return "Auto DJ"; }
  void enter(NavModel::PageRef& ref) override;
  bool update(uint32_t nowMs, bool frameDue, bool wholeRows) override;
  void describe(char* buf, size_t size) const override;
  // Smart filters' tap (and uiMe over this page): the mood filters'
  // editor for Auto DJ's filter (Ui::openFilters()), or why not: no mood
  // data on the card (a note to sync it from mStream), the library update's
  // fence (wait). False: not opened.
  bool editMoods();

  // FilterOwner: Auto DJ's mood filter (MOOD-FILTERS.md 4.3's "From Auto
  // DJ"), applied and saved at each tap (UiHost::autoDjSetMoods(), which
  // counts the tracks inside it at once); the count is that count, of the
  // library's tracks. Its close, with a change, settles it
  // (UiHost::autoDjMoodSettled()) and draws the page's rows again.
  uint16_t filterWord() override { return editWord_; }
  bool setFilterWord(uint16_t q) override;
  uint32_t filterFits() override { return editFit_; }
  uint32_t filterTotal() override;
  filtergrid::Scope filterScope() override { return filtergrid::Scope::Tracks; }
  void onFiltersClosed(bool changed) override;
  // ListView::Source
  uint32_t rows() override;
  void drawRow(ListView::Row& r) override;
  ListView::Tap onTapAt(uint32_t row, int x, bool rightEdge) override;
  bool pressable(uint32_t row) override;
  // Its tab's (Ui::accent(): Now Playing's), not the Output tab's blue.
  uint16_t accent() override;

protected:
  PageKind kind() const override { return PageKind::AutoDj; }
  Header header() const override;

private:
  // What the page's rows show: drawn again when it changes.
  static uint32_t autoDjSig(const autodjview::State& d);
  // A row of the page (autodjview::PageRow): its switch rows, its value
  // rows, and a tap on one.
  void drawAutoDjSwitch(ListView::Row& r, const char* title, const char* sub, bool on, bool live);
  // `hintInk`: the hint's (beside: the value on the first line), DIM: a
  // dim row's hint says why it is dim; Smart filters' doesn't (FAINT then).
  void drawAutoDjValue(ListView::Row& r, const char* title, const char* value, const char* hint, bool live,
                       uint16_t hintInk = col::DIM);
  void onAutoDjTap(uint32_t row);

  uint32_t drawnAutoDj_ = 0xFFFFFFFFu;  // the rows drawn (autoDjSig())
  // The mood filters' editor over Auto DJ's page: the filter its last tap
  // set and the tracks that fit it, as counted then (the snapshot catches
  // up at the next pass).
  uint16_t editWord_ = 0;
  uint32_t editFit_ = 0;
};

// Output > Equalizer (docs/EQ.md section 8; lib/core/EqView): Language's
// list from x 12: the Preset row (the curve that plays under its title, the
// preset's name in a pill: a tap takes the next), a row a band (60 Hz ...
// 14 kHz, its name under it, [-] the gain [+]: only the stepper is a
// control, and a sign at its end, +12 or -12, is dim and none), and the
// Level row (how far the curve is lowered so nothing clips, as text: no
// control). For the headphones: the speaker plays without it. A tap's
// change applies at once (ramped there in the Bluetooth output, no click),
// is saved once the taps rest (UiHost::setEq(); app/EqSettings), and the
// rows it changed are drawn again from the next pass's snapshot.
class EqPage : public OutputTabPage {
public:
  explicit EqPage(Ui& ui) : OutputTabPage(ui) {}
  void enter(NavModel::PageRef& ref) override;
  bool update(uint32_t nowMs, bool frameDue, bool wholeRows) override;
  void describe(char* buf, size_t size) const override;

  // ListView::Source
  uint32_t rows() override;
  void drawRow(ListView::Row& r) override;
  ListView::Tap onTapAt(uint32_t row, int x, bool rightEdge) override;
  bool pressable(uint32_t row) override;
  bool pressableAt(uint32_t row, int x, bool rightEdge) override;

protected:
  PageKind kind() const override { return PageKind::Eq; }
  Header header() const override;

private:
  // What the rows show (the preset, the curve that plays, its precut in
  // quarter dB): each is drawn again when its part changes.
  eqcurve::EqSetting drawn_;
  uint8_t drawnPrecutQ_ = 0;
};

}  // namespace ui
