// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstdint>

#include "AutoDjView.h"
#include "ButtonPolicy.h"
#include "CardFormat.h"
#include "DeviceInfo.h"
#include "EqCurve.h"
#include "LibraryText.h"
#include "OutputModel.h"
#include "PlayGate.h"
#include "PlaybackController.h"
#include "PlaylistText.h"
#include "QueueView.h"
#include "SpeakerPace.h"
#include "StatsView.h"

class BitSet;  // (by reference only: a playlist page's ticks, lib/core BitSet)

// What the UI reads of the rest of the firmware, and the few things it asks
// of it. main.cpp implements UiHost; the UI takes one AppState snapshot a
// loop pass (spec §10.1), and every screen redraws only what differs from
// what it drew. The player, the queue and the library the UI reaches
// directly (their edits are the Library and Queue screens' whole point);
// everything about the outputs, Bluetooth, the card and the battery goes
// through here.
namespace ui {

struct AppState {
  // The player and the queue (Waiting: a play waits for the headphones, or
  // for a moment for the listening stats: headphonesWait()).
  PlayState play = PlayState::Stopped;
  bool failed = false;           // the current track can't be played
  bool seekable = true;          // ... can start part of the way in (PlaybackController::seekable(): the entry's path asked of the backend; the seek bar's knob)
  // The backend knows the playing file's length (its header's, or its end
  // reached); false: `durationMs`, while it is the backend's, is an estimate
  // that moves as the file is read (the waveform's bars: wave::showsBars()).
  // (In the 2 B after `seekable`: ui::Ui's size is pinned, Ui.cpp.)
  bool durationKnown = true;
  uint32_t trackId = 0xFFFFFFFFu;  // TrackCatalog id of the current entry
  uint32_t currentKey = 0xFFFFFFFFu;
  int32_t current = -1;          // queue position
  uint32_t queueSize = 0;
  uint32_t upNext = 0;
  uint32_t contentVersion = 0;   // QueueModel's
  uint32_t positionVersion = 0;
  uint32_t positionMs = 0;
  uint32_t durationMs = 0;       // 0: not known (yet)
  // Shuffle and repeat (docs/QUEUE-MODES.md): the queue shuffled; repeat
  // as PlaybackController::Repeat (0 Off, 1 All, 2 One).
  bool shuffle = false;
  uint8_t repeat = 0;
  // The outputs.
  bool onBluetooth = false;
  bool btConnected = false;
  bool btLost = false;           // the headphones dropped while they were the output
  char btName[32] = "";
  uint8_t volume = 0;            // the active output's
  uint8_t speakerVolume = 0;
  uint8_t btVolume = 0;
  bool headphonesSetVolume = false;  // AVRCP absolute volume
  bool silent = false;           // silent test mode (console z)
  // `p` (the player's state, now or as this snapshot has it) waits for the
  // headphones: Bluetooth the output and them not connected (main.cpp's
  // Hold, PlayGate's wait: "Waiting for SPYDRONE...", [Play on speaker] and
  // [Cancel]). A wait on the speaker, or with them connected, is a start the
  // listening stats hold a moment (their boot fold's overflow chunks: docs/
  // LISTENING-STATS.md 5.14): the play button's spinner alone says it.
  bool headphonesWait(PlayState p) const {
    return p == PlayState::Waiting && onBluetooth && !btConnected && !silent;
  }
  bool headphonesWait() const { return headphonesWait(play); }
  // Bluetooth for the Output card (OutputModel): what the link is doing,
  // and what the listener asked for (btSession.wanted(): the audio moves
  // to the headphones once they are linked; until then it stays put).
  BtLink btLink;
  BtSession btSession;
  // Play while the headphones aren't connected (PlayGate): waiting, or the
  // last wait failed; `gateFailures` counts the failures (the notice, once each).
  PlayGate::State gate = PlayGate::State::Idle;
  uint32_t gateFailures = 0;
  char btDetail[40] = "";        // "SBC 44.1 kHz, 175 ms" while connected
  // Storage and the library.
  bool card = false;             // a microSD card is mounted (not the flash fallback)
  // None mounted: what the card that is in is (LocalStorage::cardKind(),
  // the empty state's message); Unreadable with none in, or one mounted.
  cardformat::Kind cardKind = cardformat::Kind::Unreadable;
  // For the format's question (docs/HOST-STATUS.md, "@format"): the card's
  // size, mounted or not (the CSD's: 0 not known); the mounted card's root
  // has a transfer's plan on it (cardroot::Root::plan: a sync that didn't
  // finish).
  uint64_t cardBytes = 0;
  bool cardPlan = false;
  uint32_t libraryTracks = 0;
  // The card worker's news for the Library's status line (3.3.6): checking
  // the card, reading tags (done / total), updating, a transfer that didn't
  // finish; Idle: no line.
  librarytext::Status libraryStatus;
  // The library update's fence (docs/METADATA.md 3.4.2, N12): the index and
  // the queue are the build's. The lists show their "Updating" line and the
  // status line; the player's fields above are the queue as it was at the
  // fence (Now Playing keeps its track, its names from the catalog's held
  // copy); skips, seeks and edits wait.
  bool libraryFenced = false;
  // The Output tab's Library row (3.3.6): where the index's tracks' names
  // come from (librarytext::sourcesOf(), counted at each build or load),
  // and whether the card's records are here (Rescan tags is the card's).
  // `libraryHeld`: they are, but the card failed a read the jobs would have to trust
  // (Library::cardJobsHeld()), so none run this session: the sources shown, Rescan
  // refused.
  uint32_t libTransfer = 0, libDevice = 0, libNone = 0;
  bool libraryRecords = false;
  bool libraryHeld = false;
  // The boot couldn't read queue.txt, and nothing has replaced it (QueueStore::fileUnread()):
  // Now Playing's and the Queue tab's empty states say a restart may bring it back.
  bool queueUnread = false;
  // The rest.
  uint8_t battery = 0;
  bool charging = false;
  uint32_t ringMs = 0;           // audio buffered
  uint32_t underruns = 0;
  bool ringMatters = false;      // playing, and the ring has filled once (a low ring is a risk)
  ButtonPolicy::Feedback feedback;  // the touch buttons' last hold (the HUD)
  // The screen's settings (ScreenPower's choices: "Screen off after",
  // "Brightness", "Touch when off"), for the Output tab's rows.
  uint8_t screenTimeout = 1;
  uint8_t brightness = 1;
  uint8_t screenTouch = 0;  // ScreenPower::OffTouch: Nothing, Wake, Track
  // The sleep timer (SleepTimer; ENERGY.md section 3): running (counting,
  // armed for an end, or fading), fading, the sheet's outlined choice
  // (SleepSheet's 0-7, -1 none), the "..." row's state ("Off", "23 min",
  // "End of track"), the Sleep timer sheet's title after "Sleep timer: "
  // ("23 min left", "end of track", "fading", "off"), and the moon's text
  // on Now Playing ("23 min", "track", "fading"; "" when it doesn't run).
  // `sleepCanExtend`: +10 min would do something (SleepTimer::canExtend():
  // not on End of album / queue before its last track).
  bool sleepRunning = false;
  bool sleepFading = false;
  bool sleepCanExtend = false;
  int8_t sleepPick = -1;
  // (Their texts are SleepTimer's, the snapshot's: the first one fills
  // them before anything is drawn.)
  char sleepRow[48] = "";
  char sleepTitle[96] = "";
  char sleepShort[32] = "";
  // The idle power-off (IdlePolicy; ENERGY.md item 4): the setting ("Turn
  // off when idle": its choice), and while it warns (its last 30 s), the
  // seconds left (0: no warning).
  uint8_t idleOff = 1;
  uint8_t idleWarnS = 0;
  // CPU speed and Bluetooth power (PowerChoices; ENERGY.md items 6 and 7):
  // the speed saved (the next boot's) and the clock set at boot (they
  // differ after the console's Pcb, until a restart), the Bluetooth power choice, and
  // whether the link that is up still has another choice's levels (the new
  // one applies from the next connection).
  uint16_t cpuMhz = 160;
  uint16_t cpuRunMhz = 160;
  uint8_t btPower = 1;
  bool btPowerPending = false;
  // The equalizer (docs/EQ.md; app/EqSettings): the preset and the
  // listener's own curve, and the precut of the curve that plays, in
  // quarter dB (eqcurve::precutQuartersOf()).
  eqcurve::EqSetting eq;
  uint8_t eqPrecutQ = 0;
  // Auto DJ (app/AutoDj::view(); lib/core/AutoDjView): on or off, its
  // settings, whether the card's index is usable (the empty states'
  // button, "Auto DJ from here", Auto DJ's page's live rows), what holds
  // it, the index's state and coverage, its appends (no badge flash).
  autodjview::State autoDj;
};

// About (the Output tab): what the device is and has.
struct AboutInfo {
  char storage[96] = "";   // "microSD card, 29.7 GB"
  char version[40] = "";   // "v0.5.0", "v0.5.0-3-gabc1234-dirty" (app/Version)
  char built[12] = "";     // the commit's date, "2026-09-30"
  char elf[12] = "";       // the ELF's SHA-256, 8 hex digits
  char bluetooth[96] = ""; // "WH-1000XM4, connected", "paired", "none paired"
  char power[96] = "";     // "160 MHz; Normal (-12..+3 dBm)" (PowerChoices::aboutText())
  uint32_t ramFree = 0, ramMin = 0, psramFree = 0;
};

class UiHost {
public:
  virtual void snapshot(AppState& s) = 0;
  // Play / pause (while play waits for the headphones: cancels the wait).
  virtual void playPause() = 0;
  // Play, not a toggle ("Couldn't reach" notice's Try again): paused or
  // stopped, it plays (or waits for the headphones again).
  virtual void play() = 0;
  // Play on speaker: the listener's explicit choice while play waits for the
  // headphones, or after they couldn't be reached. The speaker becomes the
  // output (paused first, the connection on its way cancelled), then plays
  // at its own volume.
  virtual void playOnSpeaker() = 0;
  virtual void next() = 0;
  virtual void prev() = 0;
  // Now Playing's playback menu (docs/QUEUE-MODES.md): shuffle on or off,
  // the repeat mode (PlaybackController::Repeat's value); applied, saved
  // (repeat in NVS; shuffle with the queue's file) and logged.
  virtual void setShuffle(bool on) = 0;
  virtual void setRepeat(uint8_t mode) = 0;
  // The active output's volume, by `delta` %.
  virtual void stepVolume(int delta) = 0;
  // One output's volume, by `delta` % (the Output tab's per-output sheet),
  // whichever is active.
  virtual void stepOutputVolume(bool bluetooth, int delta) = 0;
  // Makes Bluetooth (or the speaker) the output. To the speaker pauses
  // first, like the B hold: the music never moves out loud by itself. To
  // Bluetooth while the headphones aren't connected only connects them:
  // the audio stays where it is until they are linked. False: refused
  // (silent test mode; no headphones paired since Forget).
  virtual bool selectOutput(bool bluetooth) = 0;
  // The touch calibration screen (it takes the display; the UI resumes
  // when it closes): the crosses, or (`check`) the check page.
  virtual void openCalibration(bool check) = 0;

  // ---- Bluetooth (the Output card and the Pair screen) ----
  virtual void btConnect() = 0;     // Connect, Try again
  virtual void btDisconnect() = 0;  // Disconnect, Cancel: the audio moves to the speaker, paused
  virtual void btForget() = 0;      // after Forget's second tap
  // The Pair screen's scan: on (the screen opened, Search again), off
  // (the screen closed: back to what it was doing).
  virtual void btPairScan(bool on) = 0;
  // The scan stopped by itself (its 2 min, the screen off) while the Pair
  // screen stays up: nothing else starts until it closes.
  virtual void btPairScanPause() = 0;
  // The scan's list, copied; returns its version.
  virtual uint32_t btScan(BtScanList& out) = 0;
  // Pair with a device the scan listed (it replaces the remembered pair
  // once it is linked). False: nothing to pair, it is the device linked
  // now (it is made the output instead).
  virtual bool btPairWith(const BtDevice& d) = 0;

  // ---- the card, the library ----
  // "Try again" with no card: false if there still is none, or it still
  // doesn't mount (the next snapshot's cardKind says which); with one
  // the firmware restarts to use it.
  virtual bool retryCard() = 0;
  // "Try again" with no music: walks /music again (the queue follows). With a
  // card's records and no card jobs (rescanRestarts()) only a boot asks again: the
  // queue saved, and a restart.
  virtual void rescanLibrary() = 0;
  virtual bool rescanRestarts() const = 0;
  // The format's question answered "Format" twice (docs/HOST-STATUS.md,
  // "@format"; `fromComputer`: a computer's @format brought it up): the
  // card in the slot is formatted at a restart, the CPU speed's orderly
  // way (paused, the queue and the play log saved, the headphones let go;
  // storage/CardFormatter at the next boot). False: refused (another
  // restart under way, no card answering, the console's pretend card).
  virtual bool formatCard(bool fromComputer) = 0;
  // ... or it went without a format (Cancel, a tab, its minute up, another
  // dialog in its place): logged, and "@format no" for a computer's.
  virtual void formatDeclined(bool fromComputer, const char* how) = 0;
  // Rescan tags (the Output tab's Library row, after its dialog: 3.3.6):
  // the device's own files' tags read again, the transfer's left as they
  // are; the library updates at the scan's end. False: no card's records
  // here.
  virtual bool rescanTags() = 0;
  // What the player learned of track lengths (the Queue's summary).
  virtual const queueview::DurationBook& durations() = 0;
  virtual void about(AboutInfo& a) = 0;
  // Device info (About's): the board, the chips, memory, the battery, the
  // library, the uptime, the build. The battery is read from the power
  // chip each time (I2C: the page asks every 3 s while it's open).
  virtual void deviceInfo(deviceinfo::Facts& f) = 0;

  // ---- the screen (ScreenPower; saved) ----
  // "Screen off after", "Brightness" and "Touch when off": ScreenPower's
  // choice indices.
  virtual void setScreenTimeout(int choice) = 0;
  virtual void setBrightness(int choice) = 0;
  virtual void setScreenTouch(int choice) = 0;
  // Something needs the listener (the headphones lost, "Couldn't reach", a
  // track that failed): the screen lights if it was dim or off, and the
  // countdown starts again. `why` is logged.
  virtual void wakeScreen(const char* why) = 0;

  // ---- the sleep timer (SleepTimer) ----
  // A choice on the Sleep timer sheet or the fade's toast: SleepSheet's
  // 0-4 (15-90 min: restarts from now), kTrack, kAlbum, kQueue, kExtend
  // (+10 min), kTurnOff.
  virtual void sleepChoose(int pick) = 0;

  // ---- the idle power-off (IdlePolicy; saved) ----
  // "Turn off when idle": IdlePolicy's choice index.
  virtual void setIdleOff(int choice) = 0;
  // The warning's Keep on (any touch keeps it on as well: logged).
  virtual void idleKeepOn() = 0;

  // ---- CPU speed and Bluetooth power (PowerChoices; saved) ----
  // "CPU speed": saves `mhz` (160 or 240). When that isn't the clock set
  // at boot, the player restarts at it (the UI asked first): paused, the queue and
  // its place saved, the headphones let go and the speaker's amp switched
  // off, then the restart (at most 3 s later); after it nothing plays by
  // itself. True: that restart is under way. False: saved with no restart
  // needed, or refused and nothing saved (a pairing under way, which the
  // restart would drop; NVS failed; a restart under way already).
  virtual bool setCpuSpeed(uint16_t mhz) = 0;
  // "Bluetooth power": PowerChoices' choice, saved and applied at once (a
  // link that is up keeps its level until the next connection).
  virtual void setBtPower(int choice) = 0;
  // Output > Equalizer: the setting, applied at once (ramped there on the
  // headphones, no click) and saved once the taps rest.
  virtual void setEq(const eqcurve::EqSetting& s) = 0;

  // ---- the search keys (Output > Search keys; saved) ----
  // searchboards' number (0-3), which Ui::setSearchKeys() has applied:
  // queued, and written once the taps rest (NVS "ui"/"search_keys",
  // app/NvsLater).
  virtual void saveSearchKeys(int board) = 0;
  // The Library's view, picked on the view tiles (0 Artists, 1 Albums, 2
  // Folders, 3 Playlists: LibrarySegment): queued, and written once the taps rest (NVS
  // "ui"/"lib_view", app/NvsLater); Ui::begin() reads it at the next boot.
  virtual void saveLibraryView(int view) = 0;

  // ---- Auto DJ (app/AutoDj; the engine design's 5.1) ----
  // Its settings (Now Playing's "DJ", Auto DJ's page): applied,
  // saved in NVS and logged. True: changed (false: as it was). Switching
  // on never starts playback: Auto DJ adds a track when the queue's last
  // one starts (a finished queue's pick is cued, paused).
  virtual bool autoDjSetOn(bool on) = 0;
  virtual bool autoDjSetMode(autodj::Mode m) = 0;
  virtual bool autoDjSetFloor(uint8_t pct) = 0;
  virtual bool autoDjSetMatch(bool tempo, bool key) = 0;
  // The mood filter (Auto DJ's page's editor, each tap: MOOD-FILTERS.md
  // 4.3): applied and saved, and the tracks inside it counted at once.
  // Returns that count (all the library's tracks with no group set), so the
  // editor's count needn't wait for the next snapshot.
  virtual uint32_t autoDjSetMoods(uint16_t q) = 0;
  // The editor closed on a changed filter (as a Dq is at once): the change
  // is settled, and what it means for the queue may be said (4.5: a queued
  // pick outside it plays once). Behind the fence it says nothing.
  virtual void autoDjMoodSettled() = 0;
  // The empty states' Auto DJ button (D4, the listener's tap): a random
  // track the index knows plays as a new queue, Auto DJ on (refused
  // behind the library update's fence).
  virtual autodjview::Started autoDjStart() = 0;
  // "Auto DJ from here" (the Library's long-press sheet, the listener's
  // tap): `track` plays as a new queue, Auto DJ on, seeded by it. False:
  // nothing played (the fence, no memory).
  virtual bool autoDjFromHere(uint32_t track) = 0;
  // Library track `track` has neighbours in a usable index (the sheet's
  // first row; a few small reads before the index is joined).
  virtual bool autoDjHasNeighbours(uint32_t track) = 0;
  // Queue entry `key` is one Auto DJ added (its DJ mark; no "added" mark).
  virtual bool autoDjMarked(uint32_t key) const = 0;

  // ---- the screen's pocket rule (ScreenPower) ----
  // The touch on the glass now landed on a screen woken from off that
  // nobody had looked at yet (maybe a pocket's second contact): the fade
  // toast's +10 min and Turn off don't act on it (they raise the level).
  virtual bool touchLandedUnattended() const = 0;

  // ---- the listening stats' pages (docs/LISTENING-STATS.md 7.11, 9.7) ----
  // app/StatsLists' asks and the lifetime, through app/PlayHistory: RAM, us
  // each, no card I/O, and no AppState field (its 496 B stay main's). Each
  // has a default that reads as a host with no play log (the stats off,
  // nothing asked or served), so a host without them still builds.
  // A visit's ask, or Not played yet's lean ask (S3a's ask(): the card held
  // or away dropped at once, No card). True: queued; false: dropped (the
  // stats off, the card gone, Not played yet with no landed snapshot).
  virtual bool statsAsk(statsview::UiAsk a) {
    (void)a;
    return false;
  }
  // The page's ask cancelled (Asked: dropped; queued: its block back; on the
  // card worker: its result dropped at its step's end).
  virtual void statsCancel() {}
  // ... and the snapshot released (`why`: its [listen] line's words).
  virtual void statsRelease(const char* why) { (void)why; }
  // The phase, why, outcome and version (the pages' line, their redraws).
  virtual void statsPhase(statsview::PhaseInfo& out) { out = statsview::PhaseInfo(); }
  // True once each time the version moves (StatsLists' one news byte: one
  // reader, Ui::loop).
  virtual bool statsNews() { return false; }
  // The held snapshot once the visit's ask has landed (resolved); else null.
  // Read at each use: null from a re-ask's write to its landing.
  virtual const statsvisit::Snapshot* statsSnapshot() const { return nullptr; }
  // Most played's window into the held snapshot's header (no ask).
  virtual void statsSetWindow(uint8_t window) { (void)window; }
  // The lifetime from RAM (HEAD, the clock, the stats on or folding, the
  // card in: statsview::lifetimeOf()), read at each page's update().
  virtual void statsLifetime(statsview::Lifetime& out) { out = statsview::Lifetime(); }
  // A made-up view (9.3's uiSx<n>, look only: 1-9; 0 ends it, a made-up
  // snapshot released, a real one kept: true). For 1-9 whatever is held is
  // released first (a page's ask cancelled, a console visit or lean ask
  // under way ended, the snapshot held released), then for 1, 3 and 4 its
  // made-up snapshot written into the Dance tab's block, lent, and served.
  // True: written, or a view with none (2, 5-9). False: past 9 (no such
  // view: nothing done), or for 1, 3 and 4 not written (no play log, no
  // index ready, the Dance tab up, the write refused: its [listen] line says
  // why), with nothing held; the pages then draw the view's look with
  // nothing served (S12; statsview::pageLook(): Pending, nothing due). So
  // for 1-9 no view stands on a real snapshot. The default is a host with
  // no play log's (statsview::madeUpNoLog(), as app/PlayHistory's).
  virtual bool statsMadeUp(uint8_t n) { return statsview::madeUpNoLog(n); }

  // ---- playlists (app/PlaylistStore; docs/ARCHITECTURE.md "Playlists") ----
  // This player's playlists, /.player/playlists/<8 hex>.txt on the card. Every block is the store's
  // (PSRAM), made on the listener's own navigation and given back at its end: the list (the
  // Playlists view's or the playlist picker's while it shows, or the name pad's for the pad's life:
  // read at its open when none is held, given back at its close), one playlist read whole (its page,
  // or a Playlists row's sheet for the act), the playlist picker's item (made at "+ Playlist…", Now
  // Playing's Add to playlist… or the Queue's Save as a playlist…, dropped when the picker closes).
  // But one: a Remove's Undo record (its rows' block, 10 B a removed row, up to 50 KB), kept past
  // the page until the next change, its Undo, the memory check's give-back or the library update's
  // fence (PlaylistStore::fenced()). All of them given back by the library update's memory check
  // (main.cpp's updateGiveBack()) and counted in its alsoFreed. Read anew at each draw and act,
  // never kept. A new playlist is written whole beside the others; an add and its Undo, a page's
  // edit (Remove, ▲ / ▼), a rename, a delete and every Undo rewrite or rename a file (its tmp, then
  // the swap; a delete one rename aside), each at the tap.
  // Each has a default that reads as a host with no store, so a host without them still builds.
  // The card's FatFs (not the flash fallback) and a store: playlists can be read and made.
  virtual bool playlistsAvailable() const { return false; }
  // The list: read now (synchronous, its [playlist] line) unless held. Null: none (no store, the fence,
  // the card held, failed or out, no memory; an empty or missing folder holds a list of 0).
  virtual const playlist::Catalogue* playlistsList(const char* why) {
    (void)why;
    return nullptr;
  }
  virtual const playlist::Catalogue* playlists() const { return nullptr; }  // as held; null: none
  // The list given back (its line); nothing held: nothing, no line.
  virtual void playlistsRelease(const char* why) { (void)why; }
  // How many <id>.txt (the view tile's count): the held list's, else one pass over the folder's names,
  // kept until a create, a delete, a delete's or a new playlist's Undo, or another index. False: not
  // known.
  virtual bool playlistsCount(uint32_t* n) {
    (void)n;
    return false;
  }
  // One playlist read whole now (its page, a Playlists row's sheet), replacing one held.
  virtual playlist::Opened playlistOpen(uint32_t id) {
    (void)id;
    return playlist::Opened::NoStore;
  }
  virtual const playlist::Doc* playlistDoc() const { return nullptr; }
  virtual void playlistClose(const char* why) { (void)why; }
  // The playlist picker's item (PageKind::PlaylistPick; made at the tap that asks for the picker,
  // dropped when it closes: the Ui's edge): a block of exactly `n` ids (1 to 5,000: the caller takes
  // the first 5,000 of a bigger item) for the caller to fill at once, the live index's buildStamp()
  // noted; `offered` its whole count (0: n), the "m" of "Added n of m"; `label` the picker's line
  // under its title (copied, cut at a character boundary). A stash held is dropped first. Null: no
  // store, no index, n 0 or past 5,000, no memory.
  virtual uint32_t* playlistStash(uint32_t n, uint32_t offered = 0, const char* label = "") {
    (void)n;
    (void)offered;
    (void)label;
    return nullptr;
  }
  virtual const char* playlistStashLabel() const { return ""; }
  virtual uint32_t playlistStashOffered() const { return 0; }
  virtual uint32_t playlistStashed() const { return 0; }
  virtual void playlistStashDrop(const char* why) { (void)why; }
  // A new playlist named `name`, empty or with the stash's tracks (`fromStash`: the stash is
  // consumed on Ok), written now (tmp, then the rename). Its [playlist] line.
  virtual playlist::Made playlistCreate(const char* name, bool fromStash) {
    (void)name;
    (void)fromStash;
    playlist::Made m;
    m.what = playlist::Made::What::NoStore;
    return m;
  }
  // The stash added to playlist `id` now (synchronous, its [playlist] line): deduped by path against
  // its lines, up to 5,000, a new header and seq, written aside and swapped in; consumed on Ok, its
  // Undo kept (playlistUndo()); the folder's change is news.
  virtual playlist::Added playlistAdd(uint32_t id) {
    playlist::Added a;
    a.what = playlist::Added::What::NoStore;
    a.id = id;
    return a;
  }
  // The shown page's playlist edited now (synchronous, its [playlist] line): the ticked rows (`ticks`, over
  // the held doc's shown rows) out of the file; or moved one place up or down (the ticks follow on Ok).
  // The held doc replaced by the new file's (no news for the page); the Undo record a Remove's, or dropped
  // by a move.
  virtual playlist::Edited playlistRemove(uint32_t id, const BitSet& ticks) {
    (void)ticks;
    return noEdit(id);
  }
  virtual playlist::Edited playlistMove(uint32_t id, BitSet& ticks, bool up) {
    (void)ticks;
    (void)up;
    return noEdit(id);
  }
  // A new name (trimmed, valid), "in use" against the held list (the rename pad's) else a listing made for
  // the call (its own id excepted, ASCII case-blind); the same name: Same, nothing written. The held doc
  // (that playlist's) replaced by the renamed file's; the record a Rename's.
  virtual playlist::Edited playlistRename(uint32_t id, const char* name) {
    (void)name;
    return noEdit(id);
  }
  // Playlist `id` put aside as <id>.del (its Undo renames it back); the held doc closed, the list freed
  // (news); the record a Delete's (its .del kept from the listings' purge while it lasts).
  virtual playlist::Edited playlistDelete(uint32_t id) { return noEdit(id); }
  // What the Undo record is (uiY's line): its kind, `*id` its playlist.
  virtual playlist::UndoKind playlistUndoKind(uint32_t* id) const {
    if (id) *id = 0;
    return playlist::UndoKind::None;
  }
  // The last change's Undo (an add, the picker's New, a rename, a remove, a delete), if it was playlist
  // `id`'s (0: whichever: Yu) and its file is as the change left it: put back as it was (a rewrite
  // through its tmp, then the swap; a delete's rename back). The record goes once the file was asked
  // (Ok, Changed, Missing, CardFailed, Failed), but a delete's is kept on CardFailed or Failed (its .del
  // perhaps the only copy; or a half rename back, the playlist back with its .del on its chain: Yu tries
  // again); refused before that (Refused, NoStore, NoMemory, no card answering) it stays. The toast
  // keeps its Undo only after Refused and NoMemory: a tap on it, or the console's Yu, takes the change
  // back once the fence lifts (but a remove's: the fence drops its record,
  // PlaylistStore::fenced(), so its toast then answers Nothing to undo) or memory comes back. After no
  // card answering the amber "not saved" note replaces it, and the card's return is a remount, after
  // which the record answers Changed (but a delete's: a rename back is safe). (NoStore never follows a
  // change: a store, once there, stays.)
  virtual playlist::Undid playlistUndo(uint32_t id) {
    (void)id;
    return playlist::Undid::NoStore;
  }
  // A block the UI showed was taken back (the memory check, the console's Yg) or the folder changed
  // under it (a create, an add, an edit, a rename, a delete or an Undo, the console's
  // Yn/Ye/Ya/Yx/Ym/Yr/Yd/Yu, a listing that promoted a cut write's tmp): read again. True once each
  // time. Its readers: the Ui's news pass, once a loop pass before the dark's return and the modal's
  // check, in the memory check's own pass, and on the wake (Ui::playlistsNewsPass()); a New pad's
  // Save on its Ok (Ui::playlistSaved()), and the pad's Save over the picker; a pick
  // (Ui::playlistPicked()); the picker's give-back (Ui::dropPlaylistPick()); an edit's, a rename's
  // and a delete's own act; the Undo of the picker's New with that playlist's page shown
  // (Ui::undoPlaylistAdd(): taken, then back(); its other answers go through the news pass). Each
  // drops it, any news set before it with it: the page it opens reads anew.
  virtual bool playlistsTakeNews() { return false; }

  // ---- the speaker's pace, for a motion's line ----
  // How the speaker's path kept time since this was last asked (lib/core
  // SpeakerPace.h: its buffers timed, the late ones, the longest wait for
  // one after another): asked as a motion begins, and dropped, and as it
  // ends, for its "[ui] scroll:" line. The window is the host's, so no
  // AppState field and no byte of the UI's. The default is a host with no
  // speaker: nothing timed.
  virtual SpeakerPace::Taken takeSpeakerPace() { return SpeakerPace::Taken{}; }

protected:
  ~UiHost() = default;
  // An edit's answer from a host with no store (the playlists' defaults).
  static playlist::Edited noEdit(uint32_t id) {
    playlist::Edited e;
    e.what = playlist::Edited::What::NoStore;
    e.id = id;
    return e;
  }
};

}  // namespace ui
