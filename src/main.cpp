// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// mstream-mp3-player — firmware entry point (M5Stack Core2).
//
// Wires the portable core (PlaybackController over the queue and the
// library index) to the Core2 audio backend, storage, the UI (ui/Ui: the
// tab bar and its pages, the one owner of the display), the input layer
// (touch buttons and glass) and a serial console. The queue is restored
// from the card at boot; the first time it's the whole library followed by
// the built-in test tones. A computer can drive the Dance tab's dancer over
// the same USB serial port (app/UsbViz: the USB visualizer), and ask
// what the board is and has, set its clock, and bring up the question
// that formats its card (app/HostQuery: @status, @count, @identify, @time,
// @format; the format itself at the next boot: storage/CardFormatter).

#include <Arduino.h>
#include <M5Unified.h>
#include <Preferences.h>
#include <esp_attr.h>
#include <esp_chip_info.h>
#include <esp_heap_caps.h>
#include <esp_random.h>
#include <esp_rom_sys.h>
#include <esp_timer.h>
#include <nvs_flash.h>

#include <cmath>
#include <cstring>
#include <vector>

#include "ButtonPolicy.h"
#include "CardBreaker.h"
#include "CardMkfs.h"
#include "ChipRevision.h"
#include "DeviceInfo.h"
#include "HeadsetKeys.h"
#include "HostStatus.h"
#include "IdlePolicy.h"
#include "InputEvent.h"
#include "LibraryText.h"
#include "NvsLayout.h"
#include "OrderlyEnd.h"
#include "OutputModel.h"
#include "PlayGate.h"
#include "PlaybackController.h"
#include "PowerChoices.h"
#include "QueueModel.h"
#include "QueueView.h"
#include "RateConverter.h"
#include "RestartWait.h"
#include "RingCutStress.h"
#include "SearchBoards.h"
#include "SleepTimer.h"
#include "ToneTrack.h"
#include "TrackCatalog.h"
#include "UiStrings.h"
#include "UiText.h"
#include "app/AutoDj.h"
#include "app/CardTasks.h"
#include "app/CardWorker.h"
#include "app/DanceMode.h"
#include "app/BoardClock.h"
#include "app/BoardGuard.h"
#include "app/BoardLcd.h"
#include "app/BoardPower.h"
#include "app/Diagnostics.h"
#include "app/EqSettings.h"
#include "app/Haptics.h"
#include "app/HostQuery.h"
#include "app/IdlePower.h"
#include "app/Library.h"
#include "app/MainParts.h"
#include "app/NvsLater.h"
#include "app/NvsSchema.h"
#include "app/PlayHistory.h"
#include "app/PlaylistStore.h"
#include "app/PowerLab.h"
#include "app/PowerSettings.h"
#include "app/Psram.h"
#include "app/QueueStore.h"
#include "app/ScreenControl.h"
#include "app/Screenshot.h"
#include "app/SerialConsole.h"
#include "app/TagConsole.h"
#include "app/UiLang.h"
#include "app/UsbViz.h"
#include "app/Version.h"
#include "audio/Core2AudioBackend.h"
#include "spike/Spike.h"
#include "storage/CardFormatter.h"
#include "storage/CardSpace.h"
#include "storage/LocalStorage.h"
#include "storage/SectorDisk.h"
#include "ui/BootScreen.h"
#include "ui/CalibrationScreen.h"
#include "ui/Fonts.h"
#include "ui/Gfx.h"
#include "ui/HotMem.h"
#include "ui/Input.h"
#include "ui/Ui.h"
#include "ui/UiHost.h"

// Headphones to connect to; set in a gitignored local.ini (see platformio.ini).
#ifndef BT_SINK_NAME
#define BT_SINK_NAME ""
#endif

using Output = Core2AudioBackend::Output;
// The player's objects that the console's commands drive too, and those
// commands (app/MainParts.h; the commands are app/MainConsole.cpp's). The
// objects are defined here, in the order they are built in.
using namespace mainparts;

static LocalStorage storage;
static BootScreen bootScreen;
Core2AudioBackend mainparts::audio;
// The library (a LibraryIndex, the single store) and the play queue (track
// ids): both in PSRAM, only these small objects in internal RAM.
Library mainparts::library(storage);
// The one card worker (app/CardWorker: the covers, and on the card the
// validation walk, the compactions and the tag scan: docs/METADATA.md
// 3.3.4) and its loop side (app/CardTasks, in PSRAM, made at boot).
static CardWorker cardWorker;
static CardTasks* cardTasks = nullptr;
// Auto DJ (app/AutoDj: the card's AutoDJ index, its join, the picks, the
// console's D; in PSRAM, made at boot after the library and the queue). It
// only ever appends to the queue (at a finished queue its pick is cued,
// paused): it never starts playback, nor touches the output or the volume.
static AutoDj* autoDj = nullptr;
// This player's playlists (app/PlaylistStore: /.player/playlists on the card).
// PSRAM, made in setup(); the playlists' blocks, all given back (the views',
// the pages', the playlist picker's and the name pad's ends, the library
// update's memory check).
static PlaylistStore* playlistStore = nullptr;
// What Auto DJ's step and its console commands are told of the rest of the
// firmware this pass (below, with the card's guard and the restarts).
static AutoDj::Env autoDjEnv(uint32_t now);
// The loop's idle wait while Auto DJ's join works (loop()'s end).
static constexpr uint32_t kJoinLoopDelayMs = 2;
// The library update's fence (docs/METADATA.md 3.4.2; N12): while the
// update step's build runs on the card worker, the queue's memory is the
// build's and the index is hidden from the loop. What the loop shows and
// decides from the queue meanwhile (the snapshot, the sleep timer, the
// buttons' "nothing to play", the console) is the queue as it was when the
// fence went up (enterFence()), until it is read back (leaveFence()).
struct Frozen {
  bool on = false;
  int32_t current = -1;
  uint32_t trackId = QueueModel::kNone, currentKey = QueueModel::kNone;
  uint32_t size = 0, upNext = 0, contentVersion = 0, positionVersion = 0;
  bool lastOfQueue = false, lastOfAlbum = false;  // the sleep timer's, as they were
  uint32_t libraryTracks = 0;
};
static Frozen frozen;
// (Shuffles draw from esp_random(): fresh hardware entropy for each one.)
QueueModel mainparts::queue(psramAlloc, psramFree, esp_random);
PlaybackController mainparts::player(audio, queue, library.catalog());
QueueStore mainparts::queueStore(storage, queue, player, library.catalog(), library.unlisted());
// The play log on the card (/.player/plays.jnl, docs/METADATA.md 2.20): the
// player's plays, a slot each at its end, written on the loop out of the
// gapless window; flushed before every orderly power-off and restart.
static PlayHistory playHistory(library, player);
DanceMode mainparts::danceMode(audio, player);
// The Dance tab's tracker scratch (4,096 B of PSRAM, carved at the boot and
// kept) lent to the stats pages' snapshot while the tab is down, and taken
// back as it comes up, the snapshot released first (the owner's "Borrow
// Dance's block", 2026-11-21: the stats own no memory; StatsLists).
void* statshold::borrow(size_t bytes) { return danceMode.lendScratch(bytes); }
bool statshold::danceUp() { return danceMode.active(); }
void dancelend::reclaim() { playHistory.statsRelease("the Dance tab"); }
static Screenshot shot;
Haptics mainparts::haptics;
// The one input layer: the glass (corrected) and the button strip, as events.
Input mainparts::input(haptics);
// The screen policy (docs/ENERGY.md item 2; ScreenPower): lit, dim for the
// last 10 s, then off after the chosen time without input, or at once by
// the PWR key. The PWR key on an off one wakes it, and so do the events
// that need the listener; a touch there does what "Touch when off" says
// (nothing by default, a wake, or the glance), and a touch on a dim one
// only brightens it (each swallowed by the input layer).
ScreenControl mainparts::screen(input);
// What the touch buttons do, the same on every screen.
static ButtonPolicy buttonPolicy;
// The touch check and calibration (Output > Touch calibration, the first
// boot's check, the rescue hold, console a): in PSRAM, made on first use.
CalibrationScreen* mainparts::calibration = nullptr;
bool mainparts::calibrationUp() { return calibration && calibration->active(); }
// The rescue (README: touch trouble): while the start-up screen shows (the
// UI not started, the glass's events going nowhere), a finger held anywhere
// on the glass for kRescueHoldMs opens the calibration, which needs no
// accuracy to reach. The UI's start waits while that finger is down. (A
// strip press isn't one: B's hold would switch the output at 500 ms.)
// The start-up screen stays at least kRescueWindowMs after its line about
// it shows (at the end of setup(), which may outlast kBootScreenMs).
static constexpr uint32_t kRescueHoldMs = 2000;
static constexpr uint32_t kRescueWindowMs = 1500;
static bool rescueFinger = false;
static uint32_t rescueDownMs = 0;
static uint32_t bootHintMs = 0;
// The first boot's touch check was offered (or the rescue used) this boot.
// On a fresh unit it waits for the language picker (Ui::languageFirst()),
// so it speaks the language picked.
static bool touchCheckOffered = false;
// UI spike tools (docs/UI-SPIKE.md): input lab, scroll lab, library index,
// font and thumbnail probes. Created in PSRAM on first use.
Spike mainparts::spike(audio, haptics, storage, library, input);
// Silent test mode (console z), until restart: the output stays on the
// speaker at volume 0 and headphones connecting don't take it over, so
// tests can run at night with the headphones connected.
bool mainparts::silent = false;
// The headphones dropped while they were the output (the tab bar's icon
// turns red) until they're back or the output moves.
static bool btLost = false;
// The UI (ui/Ui): the tab bar and its pages. In PSRAM, made in setup(); up
// once the boot screen (the logo and the version) has been shown for
// kBootScreenMs.
ui::Ui* mainparts::userInterface = nullptr;

// Behind the library update's fence (frozen.on), a skip, a seek, an edit,
// or a console command that reads the queue or the library waits: the
// queue's memory and the index are the build's (a few seconds; 3.4.2).
// True: `what` waits (said on the console, and in a note on the screen).
// Pause and resume of the track the backend holds act as ever: the
// listener can always stop the sound. A play that would start an entry
// (playPause() below) waits like a skip.
static bool waitsForLibrary(const char* what) {
  if (!frozen.on) return false;
  Serial.printf("[lib] the library is updating: %s waits (try again in a few seconds)\n", what);
  if (userInterface) userInterface->note(uistr::tr(uistr::S::library_updating_wait), 1500);
  return true;
}
// B, the console's ' ', the UI's play and play/pause: behind the fence a
// play that would start an entry (stopped, or a cued one: the player can't
// start it without a path) waits with the note instead of doing nothing
// unsaid; pause, and resume of the held track, act as ever.
static void playPause() {
  if (player.playStartsEntry() && waitsForLibrary("play")) return;
  player.togglePlayPause();
}
// The same for the console's commands that read the card's records or wait
// for the card worker (g..., j...): from the fence to the save's end.
static bool cardBusyForConsole(const char* what) {
  if (!cardTasks || !cardTasks->updating()) return false;
  Serial.printf("[lib] the library is updating (its build or its save on the card worker): %s waits (try again "
                "in a few seconds)\n",
                what);
  return true;
}
// What the listener asked of Bluetooth (OutputModel): the audio waits on
// its output until the headphones they asked for are linked.
static BtSession btSession;
// Play while Bluetooth is the output and the headphones aren't connected
// (PlayGate): the player waits (PlayState::Waiting), the headphones are
// connected at once, and the wait ends playing on them, or paused with a
// notice when they can't be reached.
static PlayGate playGate;
// The name of the headphones being paired from the Pair screen: once they
// are linked it becomes the sink name, so a later scan by name finds them.
static char pairName[32] = "";
// The sleep timer (docs/ENERGY.md section 3): RAM only, fed every loop
// pass (stepSleep()); what it says is carried out here: the fade's target,
// the pause, the screen off, and 5 min later the headphones let go.
static SleepTimer sleepTimer;
// The idle power-off (docs/ENERGY.md item 4; IdlePolicy): off after the
// chosen minutes stopped or paused on the battery with nobody around;
// stepIdle() feeds it and carries it out (the queue flushed, the
// headphones let go, then the power off).
static IdlePower idlePower;
// CPU speed and Bluetooth power (docs/ENERGY.md items 6 and 7; the Output
// tab's, saved): the speed set at boot (a change restarts:
// MainUiHost::setCpuSpeed()), the TX power handed to BtSink.
static PowerSettings powerSettings;
// The equalizer (docs/EQ.md; Output > Equalizer, the console's Q, saved):
// its setting, handed to BtSink's data callback.
static EqSettings eqSettings;
// Input this pass that the screen doesn't see: a headphone key that acted,
// the console, the idle warning's Keep on (the idle countdown starts again).
static bool idleInput = false;
// Track lengths learned as they play (the Queue's "49 min"): PSRAM.
static queueview::DurationBook durations(psramAlloc, psramFree);
// A restart the loop carries out (restartAtMs) at this time, the UI's toast
// shown first: a card found by "Try again", the card's guard (another card,
// or the same one back with a card job under way), the console's Bf. 0:
// none.
uint32_t mainparts::restartAtMs = 0;

// The loop's restarts (restartAtMs; the console's forget): the card
// worker's step under way finishes first (at most kRestartWaitMs: a save,
// the update step's build, a compaction's end), then
// PowerSettings::restart(), which holds the SPI bus the card shares with
// the panel. A CPU reset doesn't cut the card's power: a transfer cut
// mid-block (the worker at 0 or 1, preempted by the loop inside the SD
// driver) would leave the card in its data phase, where the next boot's
// CMD0 may be taken as data, and SD.begin() fail until a power cycle.
static constexpr uint32_t kRestartWaitMs = 5000;
// The end of every orderly restart and power-off (lib/core OrderlyEnd's
// order): the settings the taps queued, the play log (`why`: its log's
// words; the open play, stopped; not to another card; to the first play
// the card fails or its deadline, PlayHistory::kFlushBudgetMs: no end
// waits on a card gone bad), then `end`. The motor is stopped before
// them, not after: a pattern under way doesn't buzz through the saves
// (esp_restart() doesn't cut its supply, so it is off before `end` too).
template <class End>
static void endInOrder(const char* why, End end) {
  haptics.stop();
  orderlyend::finish([] { nvslater::flushNow(); }, [why] { playHistory.flush(why); }, end);
}
static void restartNow() {
  if (!cardWorker.waitIdle(kRestartWaitMs))
    Serial.printf("[card] the card worker's step still under way after %lu s: restarting once its SD call ends\n",
                  (unsigned long)(kRestartWaitMs / 1000));
  endInOrder("restart", [] { powerSettings.restart(); });  // (Serial flushed; doesn't return)
}

static constexpr uint32_t kBootScreenMs = 3000;
// Volume keys of headphones without absolute volume (AVRCP passthrough):
// about 1/16 of the range per press, like a phone.
static constexpr int kHeadphoneVolumeStep = 6;

// What the device is and has (DeviceInfo's facts, its texts host-tested):
// Output > About > Device info, and the boot log's [diag] lines (the rows
// the boot screen used to show). The battery is read from the power chip
// each time (I2C; the page asks every 3 s while it's open). Where the
// library's names come from is the caller's (the page: the Library row's
// counts, MainUiHost::sources; the boot log: counted once).
static void deviceFacts(deviceinfo::Facts& f) {
  esp_chip_info_t chip;
  esp_chip_info(&chip);
  const diag::Heap h = diag::heap();
  f.board = diag::boardName();
  f.pmic = diag::pmicName();
  f.imu = diag::imuName();
  f.chip = ESP.getChipModel();
  f.chipRevision = chip.revision;
  f.cpuMhz = static_cast<uint16_t>(getCpuFrequencyMhz());
  f.flashBytes = ESP.getFlashChipSize();
  f.psramBytes = ESP.getPsramSize();
  f.psramFree = h.psramFree;
  f.lastReset = diag::resetReason();
  f.battery = M5.Power.getBatteryLevel();
  const int16_t mv = M5.Power.getBatteryVoltage();
  f.batteryMv = mv > 0 ? static_cast<uint16_t>(mv) : 0;
  f.charging = M5.Power.isCharging() == m5::Power_Class::is_charging;
  f.storage = storage.name();
  // Behind the library update's fence the index is hidden (nullptr): the
  // count from before it, as the snapshot's (frozen).
  const LibraryIndex* index = library.index();
  f.tracks = frozen.on ? frozen.libraryTracks : index && index->ready() ? index->trackCount() : 0;
  f.updating = frozen.on;
  f.ramFree = h.internalFree;
  f.ramMin = h.internalMin;
  f.ramBlock = h.internalLargest;
  f.uptimeS = static_cast<uint32_t>(esp_timer_get_time() / 1000000);
  f.version = version::player();
  f.commit = version::commit();
  f.built = version::commitDate();
  f.elf = version::elfSha();
}

static void logDeviceFacts() {
  deviceinfo::Facts f;
  deviceFacts(f);
  const LibraryIndex* index = library.index();
  if (index && index->ready()) {
    const librarytext::Sources s = librarytext::sourcesOf(*index);
    f.fromTransfer = s.transfer;
    f.fromDevice = s.device;
    f.fromNone = s.none;
  }
  char value[64];
  for (int i = 0; i < deviceinfo::kLogged; ++i) {
    const auto item = static_cast<deviceinfo::Item>(i);
    Serial.printf("[diag] %-10s %s\n", deviceinfo::label(item), deviceinfo::value(item, f, value, sizeof(value)));
  }
}

// ---- actions shared by the touch buttons and the serial console ----

// Console o: as the B hold does (ButtonTransport::selectOutput(), below):
// to Bluetooth connects them when they aren't linked (it used to select
// Bluetooth and page nothing after a Disconnect: "Not connected" until
// Connect was tapped), and to the speaker pauses first.
static bool selectOutputFromConsole();
static void toggleOutput() {
  if (silent) {
    Serial.println("[test] silent mode: the output stays on the speaker");
    return;
  }
  (void)selectOutputFromConsole();
}

static void enterSilentMode() {
  silent = true;
  // Muted before the speaker takes the ring: the pump preempts loop(), so
  // muting after the switch could let a buffer play at the old volume.
  audio.setSpeakerVolume(0);
  if (audio.output() != Output::Speaker) audio.setOutput(Output::Speaker);
  Serial.println("[test] silent mode: speaker muted, bluetooth won't take over");
}

// A screen of its own (the touch calibration, a spike screen: the scroll
// lab, a probe) owns the display while it's up: the UI is suspended.
static bool screenTaken() { return calibrationUp() || spike.ownsScreen(); }

// A spike command is running: the UI stays suspended until it's done (a
// screen it closes on the way mustn't bring the UI back in between).
bool mainparts::uiHeld = false;

// The UI draws again once no other screen has the display.
void mainparts::uiResume() {
  if (userInterface && !uiHeld && !screenTaken()) userInterface->resume();
}

// The search keys saved (Output > Search keys: "ui"/"search_keys", schema
// 7), once the UI is up: none saved, or keys this firmware doesn't know (a
// later one's), is Letters.
static void loadSearchKeys() {
  bool have = false;
  uint8_t stored = 0;
  Preferences p;
  // (Read-write: a read-only open of a namespace never written logs an error.)
  if (p.begin(nvslayout::kUiNamespace, false)) {
    have = p.isKey(nvslayout::kSearchKeysKey);
    if (have) stored = p.getUChar(nvslayout::kSearchKeysKey, 0);
    p.end();
  }
  const uint8_t keys = nvslayout::searchKeysFrom(have, stored);
  if (!have) {
    Serial.printf("[ui] search keys: %s (none saved)\n", searchboards::name(keys));
  } else if (keys != stored) {
    Serial.printf("[ui] search keys: %s (the saved %u is a later firmware's)\n", searchboards::name(keys),
                  static_cast<unsigned>(stored));
  } else {
    Serial.printf("[ui] search keys: %s\n", searchboards::name(keys));
  }
  userInterface->setSearchKeys(keys, false);
}

// Console d: the Dance tab, and back to where you were.
static void toggleDance() {
  if (screenTaken()) {
    Serial.println("[dance] not while another screen is up (close it first)");
    return;
  }
  if (userInterface) userInterface->toggleDance();
}

static bool headphonesSetVolume() {
  return audio.output() == Output::Bluetooth && audio.bluetooth().headphonesControlVolume();
}

// The active output's volume (the speaker and Bluetooth each keep their own).
// Bluetooth applies the step on its own task, so the value logged is where
// it should land (the screen shows the result at its next redraw).
static void stepVolume(int delta) {
  if (silent && audio.output() == Output::Speaker) {
    Serial.println("[test] silent mode: the speaker stays at volume 0");
    return;
  }
  const int expected = constrain(audio.volume() + delta, 0, 100);
  audio.stepVolume(delta);
  Serial.printf("[audio] volume %d%% (%s)\n", expected,
                audio.output() == Output::Speaker ? "speaker"
                : headphonesSetVolume()           ? "bluetooth, sent to the headphones"
                                                  : "bluetooth, applied by the Core2");
}

// Headphone volume keys change the Bluetooth volume, whichever output is active.
static void stepBluetoothVolume(int delta) {
  BtSink& bt = audio.bluetooth();
  bt.stepVolume(delta);
  Serial.printf("[bt] volume %d%%\n", constrain(bt.volume() + delta, 0, 100));
}

// Prev from the Core2 (Now Playing's, the console's p):
// PlaybackController's rule, past a track's first 3 s the same track from
// 0:00 (paused: still paused), said in the log.
static void prevTrack() {
  const bool restart = player.prevAction() == PlaybackController::Prev::Restart;
  player.prev();
  if (restart) {
    // (Said after: a restart that must wait for the headphones waits.)
    const PlayState s = player.state();
    Serial.printf("[player] prev: this track again from 0:00 (%s)\n",
                  s == PlayState::Playing   ? "playing"
                  : s == PlayState::Waiting ? "waiting for the headphones"
                                            : "nothing starts");
  }
}

// Playing, or waiting for the headphones (the wait counts as playing on
// them: a move to the speaker ends it paused, never playing out loud).
static bool pauseIfPlaying() {
  if (player.state() == PlayState::Waiting) {
    player.cancelWait();
    return true;
  }
  if (player.state() != PlayState::Playing) return false;
  player.togglePlayPause();
  return true;
}

// The player's hold (PlaybackController::Hold): a play waits while
// Bluetooth is the output and the headphones aren't connected (PlayGate
// connects them, and releases or ends the wait), and while the listening
// stats' boot fold holds overflow chunks (docs/LISTENING-STATS.md 5.14: a
// decoder's blocks carved under them would land where the next library
// update needs room; a fold past the 40 records, a full log's once a card,
// about 1.4 s and the boot's save; PlayGate's statsHold releases such a
// wait). Not a track that follows one playing (a remount's scan again,
// rare, while a track plays: a gap would be worse): only a start from a
// pause, a stop or a wait. Nor any start while the fold holds only its
// ranges' block (no overflow chunk). Those decoders open in the hold, so
// the hold keeps their room itself (app/ListeningStats' topAlloc(): the
// caps given back, and the overflow's arena, when the largest free block
// wouldn't take the Opus's buffers; the ranges' block asks at every take,
// the arena and its chunks while a track plays).
struct OutputHold : PlaybackController::Hold {
  bool headphones() const { return !silent && audio.output() == Output::Bluetooth && !audio.bluetooth().connected(); }
  bool holdPlay() const override {
    return headphones() || (playHistory.overflowHeld() && player.state() != PlayState::Playing);
  }
};
static OutputHold outputHold;

// The player's NextGate: the sleep timer ends at the current entry (End of
// track; End of album or queue on its last track), so the next track is
// never decoded ahead and the pause at the boundary hears nothing of it
// (docs/GAPLESS.md section 5.4). Worked out from the current entry when
// the player asks: in the same update that makes an album's last track
// current, not a pass later (below, with the rest of the timer).
static bool sleepEndsAtCurrent();
struct SleepGate : PlaybackController::NextGate {
  bool endsHere() const override { return sleepEndsAtCurrent(); }
};
static SleepGate sleepGate;

// The player's card (PlaybackController::Card): the SD wrapper says the mount's card is out, FatFs's
// last mount having found nothing answering, or another card having answered (CachedDrive::
// mountCardOut(); never without the wrapper). A track that fails to start then holds where it is,
// and is tried again (docs/METADATA.md 3.8); with another card, until the guard's restart.
struct CardWatch : PlaybackController::Card {
  bool out() const override { return sectordisk::cardOut(); }
};
static CardWatch cardWatch;

// What the touch buttons drive (ButtonPolicy decides which button does what).
struct ButtonTransport : ButtonPolicy::Transport {
  // (Waiting: cancels the wait, paused.)
  void playPause() override { ::playPause(); }
  // Waiting for the headphones counts: a B hold then ends the wait paused.
  bool playing() const override {
    return player.state() == PlayState::Playing || player.state() == PlayState::Waiting;
  }
  void pause() override { (void)pauseIfPlaying(); }
  void stepVolume(int delta) override { ::stepVolume(delta); }
  int volume() const override { return audio.volume(); }
  // Bluetooth, or on its way to it (asked for, not linked yet): a B hold
  // then goes back to the speaker, which cancels the connection.
  bool onBluetooth() const override { return audio.output() == Output::Bluetooth || btSession.wanted(); }
  // Only music on the headphones is paused by a B hold: music still on the
  // speaker while they connect plays on (as the Output tab's Speaker row).
  bool audioOnBluetooth() const override { return audio.output() == Output::Bluetooth; }
  // Nothing queued: B's click is inert (the "inert" buzz, not the tick).
  // (Behind the library update's fence, the queue as it was: B pauses.)
  bool idle() const override { return (frozen.on ? frozen.size : queue.size()) == 0; }
  // The screen woke from off and nobody has touched the glass since (a
  // pocket, maybe): B doesn't start the speaker (ScreenPower's pocket rule).
  // The headphones aren't out loud: B plays on them (or waits for them).
  bool startRefused() const override { return audio.output() != Output::Bluetooth && screen.unattended(); }
  // Now Playing is the screen: its own play button is right above B, with
  // the volume's - and + on both sides, and B's click does nothing there
  // (the owner's call, 2026-11-30). B's hold still switches the output.
  bool clickOff() const override { return userInterface && userInterface->onNowPlaying(); }
  bool switchOutput() override {
    if (silent) {
      Serial.println("[test] silent mode: the output stays on the speaker");
      return false;
    }
    return selectOutput(!onBluetooth());
  }
  // False: refused (no headphones paired, and nothing scans for any:
  // BtSink::nothingToFind()). The output stays; nothing is scanned.
  static bool selectOutput(bool bluetooth);
};
static ButtonTransport buttonTransport;

static bool selectOutputFromConsole() { return ButtonTransport::selectOutput(!buttonTransport.onBluetooth()); }
// (For the console's Bluetooth tests, app/MainConsole.cpp: the transport is this file's.)
bool mainparts::selectOutput(bool bluetooth) { return ButtonTransport::selectOutput(bluetooth); }

// The one way the output changes (the B hold, the Output tab):
//   - to Bluetooth: at once if the headphones are linked; otherwise they
//     are connected and the audio stays where it is until they are
//     (handleBluetooth() moves it on Connected);
//   - to the speaker: paused first (ButtonPolicy pauses before a B hold;
//     the Output tab's tap here), and a connection on its way is
//     cancelled.
bool ButtonTransport::selectOutput(bool bluetooth) {
  BtSink& bt = audio.bluetooth();
  if (bluetooth) {
    if (bt.connected()) {
      if (audio.output() != Output::Bluetooth) audio.setOutput(Output::Bluetooth);
      Serial.println("[output] bluetooth");
      return true;
    }
    if (bt.nothingToFind()) {
      // (The UI's note says where: toast.no_headphones.)
      Serial.println("[output] bluetooth: no headphones paired: pair them on Output > Pair new headphones (nothing is "
                     "scanned for); the output stays on the speaker");
      return false;
    }
    btSession.connect(millis());
    bt.connect();
    Serial.println("[output] bluetooth asked for: connecting; the audio stays on the speaker until it's up");
    return true;
  }
  const bool paused = audio.output() == Output::Bluetooth && pauseIfPlaying();
  if (btSession.wanted()) {
    btSession.cancel();
    bt.disconnect();
    Serial.println("[output] the connection on its way is cancelled");
  }
  if (audio.output() != Output::Speaker) audio.setOutput(Output::Speaker);
  btLost = false;
  Serial.printf("[output] the speaker%s\n", paused ? " (paused first)" : "");
  return true;
}

// Disconnect (and Forget): the audio goes to the speaker, paused, and the
// headphones are let go; nothing tries to connect until the listener asks.
static void letGoOfHeadphones(bool forget) {
  BtSink& bt = audio.bluetooth();
  // Off the headphones: paused first (only then: music already on the
  // speaker, waiting for a connection that is cancelled, plays on).
  const bool paused = audio.output() == Output::Bluetooth && pauseIfPlaying();
  if (audio.output() != Output::Speaker) audio.setOutput(Output::Speaker);
  btLost = false;
  if (bt.connected()) btSession.expectDrop(millis());  // no "lost" dialog for it
  btSession.cancel();
  // For good: not looked for by name either, so they can't come back by
  // themselves (at the next boot, or a B hold) until paired again.
  if (forget) bt.forgetDevice(0, /*forGood=*/true);
  bt.disconnect();
  Serial.printf("[output] %s the headphones%s\n", forget ? "forgot" : "disconnected", paused ? " (paused first)" : "");
}

// The sleep timer, 5 min after its pause (ENERGY.md section 3, step 5),
// and the idle power-off before the power goes (item 4): the headphones
// are let go (their battery; their keys go quiet) and the search rests.
// Not letGoOfHeadphones(): the output stays as it is (on Bluetooth a later
// play waits for them and pages them: PlayGate), nothing is refused (the
// Core2 stays connectable: they come back when switched on), and the drop
// is expected (no "lost" dialog). Unlinked: the search rests (no pages
// while nobody listens). `why` begins the log line.
static void releaseHeadphones(const char* why) {
  BtSink& bt = audio.bluetooth();
  const bool linked = bt.connected();
  if (linked) btSession.expectDrop(millis());  // no "lost" dialog for it
  bt.releaseHeadphones();
  Serial.printf("%s: %s; the output stays %s\n", why,
                linked ? "letting go of the headphones (resting after, still connectable)"
                       : "not linked: the search for them rests",
                audio.output() == Output::Bluetooth ? "bluetooth" : "the speaker");
}

// [Play on speaker] (Now Playing while play waits for the headphones, the
// "Couldn't reach" notice): the listener's explicit choice. The wait ends
// paused, the speaker becomes the output, and then it plays, at the
// speaker's own volume. From both places the headphones are still looked
// for quietly in the background: only the ask is withdrawn (not the radio
// let go, as the Speaker row does for a connection on its way), so they
// can come back by themselves once they are on.
static void playOnSpeaker() {
  btSession.withdraw(/*failed=*/false);
  const bool playing = PlayGate::playOnSpeaker(player, [] { return ButtonTransport::selectOutput(false); });
  Serial.printf("[output] play on the speaker%s\n", playing ? "" : ": nothing to play");
}

// Shuffle and repeat (docs/QUEUE-MODES.md), the one way for Now Playing's
// menu and the console's qS / qR: applied, saved and logged. Shuffle is
// saved with the queue (the file follows by itself: a toggle is a content
// change for QueueSaver); repeat in NVS at once.
void mainparts::applyShuffle(bool on) {
  if (player.shuffle() == on) {
    Serial.printf("[player] shuffle %s: already\n", on ? "on" : "off");
    return;
  }
  const uint32_t t0 = micros();
  player.setShuffle(on);
  const uint32_t ms = (micros() - t0 + 500) / 1000;
  if (on && queue.upNext() == 0) {
    Serial.println("[player] shuffle on: nothing up next to shuffle");
  } else if (on) {
    Serial.printf("[player] shuffle on: %lu up next shuffled; %d of %lu plays on\n", (unsigned long)queue.upNext(),
                  queue.current() + 1, (unsigned long)queue.size());
  } else {
    Serial.printf("[player] shuffle off: the queue's own order again, now %d of %lu (%lu up next), in %lu ms\n",
                  queue.current() + 1, (unsigned long)queue.size(), (unsigned long)queue.upNext(), (unsigned long)ms);
  }
}

static const char* repeatName(PlaybackController::Repeat r) {
  using R = PlaybackController::Repeat;
  return r == R::One ? "one" : r == R::All ? "all" : "off";
}

void mainparts::applyRepeat(PlaybackController::Repeat r) {
  using R = PlaybackController::Repeat;
  if (player.repeat() == r) {
    Serial.printf("[player] repeat: %s already\n", repeatName(r));
    return;
  }
  player.setRepeat(r);
  queueStore.saveRepeat(r);
  Serial.printf("[player] repeat: %s\n", r == R::Off   ? "off (the queue stops after its last track)"
                                          : r == R::All ? "all (the queue starts again after its last track)"
                                                        : "one (this track again at its end; next and prev still move)");
}

// uiF<k>: a state the UI is shown, for screenshots of the states a
// test can't safely cause (the radio and the card are left alone): c
// connecting, s searching, p pairing, r resting (the search stopped: "They'll
// reconnect when switched on"), l the headphones lost (the dialog too), n
// no card (on Now Playing), and a card that didn't mount, each kind's
// page (the same): f exFAT, t NTFS, g a GPT, u nothing recognised ("Can't
// read this card"); w play waiting for the headphones (Now Playing's
// panel); uiF0 (or uiF) the real state. Display only: a button on a faked
// card still does what it does, but for Format... (its question shows; its
// Format is refused: the card in the slot isn't the one shown).
static char uiFake = 0;

// ---- the format in the player (docs/HOST-STATUS.md, "@format") ----

// The listener confirmed it twice (MainUiHost::formatCard()): the card's
// identity as the boot will hold it (the sector cache's mount identity,
// or what LocalStorage read of a card that didn't mount), who asked, when;
// stepFormatRestart() restarts once the player has let go of everything.
struct FormatRestart {
  bool on = false;
  uint32_t askedMs = 0;
  CachedDrive::Identity id;
  cardmkfs::Origin origin = cardmkfs::Origin::None;
};
static FormatRestart formatRestart;
// What this boot's format did (ran false: none was asked): the UI's note.
static cardformatter::Outcome formatOutcome;

// What the UI reads and asks for (ui/UiHost.h).
struct MainUiHost : ui::UiHost {
  uint32_t batteryAtMs = 0;
  uint8_t battery = 0;
  // The reading as it came (-1: not read yet; a failed read is negative
  // too): the scan's battery floor keeps its state then (ScanScheduler),
  // where the UI's 0-100 would hold the scan.
  int batteryRaw = -1;
  bool charging = false;
  librarytext::Sources sources;  // the Library row's (snapshot())
  uint64_t sourcesStamp = 0;

  void snapshot(ui::AppState& s) override {
    s.play = player.state();
    s.failed = audio.failed();
    s.seekable = player.seekable();  // the current entry's, by its path (a joined track has no play() of its own)
    s.libraryFenced = frozen.on;
    if (frozen.on) {
      // Behind the library update's fence: the queue as it was (Now
      // Playing keeps its track; its names come from the catalog's held
      // copy), the backend's time as it plays.
      s.current = frozen.current;
      s.trackId = frozen.trackId;
      s.currentKey = frozen.currentKey;
      s.queueSize = frozen.size;
      s.upNext = frozen.upNext;
      s.contentVersion = frozen.contentVersion;
      s.positionVersion = frozen.positionVersion;
      s.positionMs = audio.positionMs();
      s.durationMs = audio.durationMs();
    } else {
      s.current = queue.current();
      s.trackId = queue.currentTrack();
      s.currentKey = queue.currentKey();
      s.queueSize = queue.size();
      s.upNext = queue.upNext();
      s.contentVersion = queue.contentVersion();
      s.positionVersion = queue.positionVersion();
      // Where it is and how long (PlaybackController::shownTime()): a start
      // point's second and length until the play that starts there (the
      // resume point after a boot, qs, a paused seek); a start the backend
      // hasn't taken up yet, where it was asked to start with the length the
      // player was told (never the backend's, which may still be the track
      // before's: Now Playing's seek bar, docs/SEEK-BAR.md, would seek the
      // new entry by it); else the backend's, with the told length while it
      // knows none.
      player.shownTime(&s.positionMs, &s.durationMs);
    }
    s.durationKnown = audio.durationKnown();
    s.shuffle = player.shuffle();
    s.repeat = static_cast<uint8_t>(player.repeat());
    BtSink& bt = audio.bluetooth();
    s.onBluetooth = audio.output() == Output::Bluetooth;
    s.btConnected = bt.connected();
    s.btLost = btLost && s.onBluetooth && !s.btConnected;
    // Their name (read at each link; before the first, the name looked for;
    // none with nothing paired: BtSink::shownName()).
    snprintf(s.btName, sizeof(s.btName), "%s", bt.shownName());
    s.volume = audio.volume();
    s.speakerVolume = audio.speakerVolume();
    s.btVolume = bt.volume();
    s.headphonesSetVolume = headphonesSetVolume();
    s.silent = silent;
    s.btLink = bt.link();
    s.btSession = btSession;
    s.gate = playGate.state();
    s.gateFailures = playGate.failures();
    s.btDetail[0] = 0;
    if (s.btConnected) {
      const BtSink::Codec codec = bt.codec();
      btDetailText(codec.name, codec.hz, bt.delayReportUs() / 1000, s.btDetail, sizeof(s.btDetail));
    }
    s.card = storage.onCard();
    s.cardKind = s.card ? cardformat::Kind::Unreadable : storage.cardKind();
    s.cardBytes = s.card ? storage.totalBytes() : storage.unmountedBytes();
    s.cardPlan = s.card && library.root() && library.root()->plan;
    const LibraryIndex* index = library.index();
    s.libraryTracks = frozen.on ? frozen.libraryTracks : index && index->ready() ? index->trackCount() : 0;
    s.libraryStatus = cardTasks ? cardTasks->status() : librarytext::Status{};
    // The Library row's sources: counted once a build or a load (its stamp).
    if (!frozen.on) {
      if (index && index->ready()) {
        if (index->buildStamp() != sourcesStamp) {
          sources = librarytext::sourcesOf(*index);
          sourcesStamp = index->buildStamp();
        }
      } else {
        sources = librarytext::Sources{};
        sourcesStamp = 0;
      }
    }
    s.libTransfer = sources.transfer;
    s.libDevice = sources.device;
    s.libNone = sources.none;
    s.libraryRecords = cardTasks && cardTasks->active();
    s.libraryHeld = library.cardJobsHeld();
    s.queueUnread = queueStore.fileUnread();
    // The battery is an I2C read of the power chip: every 10 s is plenty.
    const uint32_t now = millis();
    if (batteryAtMs == 0 || now - batteryAtMs >= 10000) {
      batteryAtMs = now ? now : 1;
      batteryRaw = M5.Power.getBatteryLevel();
      battery = static_cast<uint8_t>(constrain(batteryRaw, 0, 100));
      charging = M5.Power.isCharging() == m5::Power_Class::is_charging;
    }
    s.battery = battery;
    s.charging = charging;
    s.ringMs = audio.bufferedMsNow();
    s.underruns = audio.underrunsNow();
    s.ringMatters = audio.isPlaying() && audio.ringSteady();
    s.feedback = buttonPolicy.feedback();
    s.screenTimeout = static_cast<uint8_t>(screen.timeoutChoice());
    s.brightness = static_cast<uint8_t>(screen.brightnessChoice());
    s.screenTouch = static_cast<uint8_t>(screen.offTouchChoice());
    s.sleepRunning = sleepTimer.running();
    s.sleepFading = sleepTimer.fading();
    s.sleepPick = static_cast<int8_t>(sleepPick());
    s.sleepCanExtend = sleepTimer.canExtend();
    sleepTimer.rowText(now, s.sleepRow, sizeof(s.sleepRow));
    sleepTimer.titleText(now, s.sleepTitle, sizeof(s.sleepTitle));
    sleepTimer.shortText(now, s.sleepShort, sizeof(s.sleepShort));
    s.idleOff = static_cast<uint8_t>(idlePower.choice());
    s.idleWarnS = static_cast<uint8_t>(idlePower.policy().warnSeconds(now));
    s.cpuMhz = powerSettings.cpuSaved();
    s.cpuRunMhz = PowerSettings::cpuBootMhz();
    s.btPower = static_cast<uint8_t>(powerSettings.btChoice());
    s.btPowerPending = powerSettings.btPending();
    s.eq = eqSettings.setting();
    s.eqPrecutQ = eqcurve::precutQuartersOf(eqSettings.curveWord());
    if (autoDj) {
      autoDj->view(&s.autoDj);
    } else {
      s.autoDj = autodjview::State{};  // (no PSRAM for it: off, no index)
    }
    fake(s);
  }
  static void fake(ui::AppState& s) {
    if (!uiFake) return;
    if (strchr("nftgu", uiFake)) {
      // As after a boot with no card (n), or with one that didn't mount:
      // exFAT (f), NTFS (t), a GPT (g), nothing recognised (u): nothing
      // indexed, nothing queued (Now Playing shows it; the Library and
      // Queue lists read the real index and queue, so they don't).
      using cardformat::Kind;
      s.card = false;
      s.cardKind = uiFake == 'f'   ? Kind::ExFat
                   : uiFake == 't' ? Kind::Ntfs
                   : uiFake == 'g' ? Kind::Gpt
                   : uiFake == 'u' ? Kind::Other
                                   : Kind::Unreadable;
      s.cardPlan = false;
      s.libraryTracks = 0;
      s.current = -1;
      return;
    }
    s.btConnected = false;
    s.btDetail[0] = 0;
    s.btLink.remembered = true;
    s.btLink.phase = uiFake == 's' ? BtLink::Phase::Scanning
                     : uiFake == 'p' ? BtLink::Phase::Pairing
                     : uiFake == 'r' ? BtLink::Phase::Resting
                                     : BtLink::Phase::Paging;
    s.btLink.attempt = uiFake == 'r' ? 0 : 2;
    s.btLink.attempts = 3;
    if (uiFake == 'w') {
      s.onBluetooth = true;
      if (s.current >= 0) s.play = PlayState::Waiting;
      s.gate = PlayGate::State::Waiting;
      return;
    }
    if (uiFake == 'l') {
      s.onBluetooth = true;
      s.btLost = true;
    }
  }
  SpeakerPace::Taken takeSpeakerPace() override { return audio.speaker().takePace(SpeakerPace::Window::Motion); }
  void playPause() override { ::playPause(); }
  void play() override {
    if (player.state() == PlayState::Paused || player.state() == PlayState::Stopped) ::playPause();
  }
  void playOnSpeaker() override { ::playOnSpeaker(); }
  // (Behind the library update's fence a skip waits: the queue is the build's.)
  void next() override {
    if (!waitsForLibrary("next")) player.next();
  }
  void prev() override {
    if (!waitsForLibrary("prev")) prevTrack();
  }
  // (Shuffle reorders the queue: behind the library update's fence it waits.)
  void setShuffle(bool on) override {
    if (!waitsForLibrary("shuffle")) applyShuffle(on);
  }
  void setRepeat(uint8_t mode) override {
    if (mode < 3) applyRepeat(static_cast<PlaybackController::Repeat>(mode));
  }
  void stepVolume(int delta) override { ::stepVolume(delta); }
  void stepOutputVolume(bool bluetooth, int delta) override {
    if (bluetooth == (audio.output() == Output::Bluetooth)) {
      ::stepVolume(delta);  // the active one: as the buttons do
    } else if (bluetooth) {
      stepBluetoothVolume(delta);  // as the headphones' keys do
    } else if (silent) {
      Serial.println("[test] silent mode: the speaker stays at volume 0");
    } else {
      const int v = constrain(audio.speakerVolume() + delta, 0, 100);
      audio.setSpeakerVolume(static_cast<uint8_t>(v));
      Serial.printf("[audio] speaker volume %d%% (not the output now)\n", v);
    }
  }
  bool selectOutput(bool bluetooth) override {
    if (silent && bluetooth) {
      Serial.println("[test] silent mode: the output stays on the speaker");
      return false;
    }
    Serial.printf("[ui] output: %s\n", bluetooth ? "bluetooth" : "the speaker");
    const bool ok = ButtonTransport::selectOutput(bluetooth);
    // Refused: none paired (the card's Connect or Try again after the
    // fresh-unit test, say). Nothing is scanned: the note says where
    // pairing is, as for a B hold.
    if (!ok && userInterface) userInterface->warn(uistr::tr(uistr::S::toast_no_headphones));
    return ok;
  }
  void openCalibration(bool check) override;
  void btConnect() override {
    if (silent) {
      Serial.println("[test] silent mode: bluetooth stays off");
      return;
    }
    if (audio.bluetooth().nothingToFind()) {
      Serial.println("[ui] bluetooth: connect: no headphones paired");
      if (userInterface) userInterface->warn(uistr::tr(uistr::S::toast_no_headphones));
      return;
    }
    btSession.connect(millis());
    audio.bluetooth().connect();
    Serial.println("[ui] bluetooth: connect");
  }
  void btDisconnect() override { letGoOfHeadphones(false); }
  void btForget() override { letGoOfHeadphones(true); }
  void btPairScan(bool on) override {
    BtSink& bt = audio.bluetooth();
    if (on) {
      bt.startPairScan();
    } else {
      bt.stopPairScan();
    }
  }
  void btPairScanPause() override { audio.bluetooth().pausePairScan(); }
  uint32_t btScan(BtScanList& out) override { return audio.bluetooth().scanList(out); }
  bool btPairWith(const BtDevice& d) override {
    BtSink& bt = audio.bluetooth();
    if (bt.isLinkedTo(d.addr)) {
      // The headphones linked now (still discoverable): nothing to pair,
      // nothing to let go. They are the output, as a tap on the card does.
      Serial.printf("[ui] bluetooth: pair with \"%s\": linked already\n", d.name);
      if (!silent && audio.output() != Output::Bluetooth) audio.setOutput(Output::Bluetooth);
      return false;
    }
    // The link that is up goes away: paused on the speaker meanwhile; the
    // new headphones take the audio once linked.
    const bool paused = audio.output() == Output::Bluetooth && pauseIfPlaying();
    if (audio.output() != Output::Speaker) audio.setOutput(Output::Speaker);
    btLost = false;
    if (bt.connected()) btSession.expectDrop(millis());
    btSession.pairStarted(millis());
    snprintf(pairName, sizeof(pairName), "%s", d.name);
    bt.pairWith(d.addr);
    Serial.printf("[ui] bluetooth: pair with \"%s\" %02x:%02x:%02x:%02x:%02x:%02x%s\n", d.name, d.addr[0], d.addr[1],
                  d.addr[2], d.addr[3], d.addr[4], d.addr[5], paused ? " (paused first)" : "");
    return true;
  }
  bool retryCard() override {
    if (!storage.probeCard()) {
      Serial.printf("[storage] try again: still %s (\"%s\")\n", cardformat::name(storage.cardKind()),
                    uistr::tr(uitext::cardMessage(storage.cardKind()).title));
      return false;
    }
    Serial.println("[storage] try again: a card is in: restarting to use it");
    restartAtMs = millis() + 1200;  // the toast shows first
    return true;
  }
  void rescanLibrary() override;
  // (Only a boot asks for a card's root, or its jobs' memory, again.)
  bool rescanRestarts() const override { return library.records() && !(cardTasks && cardTasks->active()); }
  bool formatCard(bool fromComputer) override;
  void formatDeclined(bool fromComputer, const char* how) override;
  bool rescanTags() override {
    if (!cardTasks || !cardTasks->active() || frozen.on) return false;
    Serial.println("[ui] Rescan tags: the player's own files read again (the transfer's stay as they are)");
    return cardTasks->rescan(false);
  }
  const queueview::DurationBook& durations() override { return ::durations; }
  void about(ui::AboutInfo& a) override {
    // The card's size, kept since the mount: free to ask every 3 s while
    // About is open (OutputPage's refresh). No free space: counting it can
    // hold the card for minutes (LocalStorage::totalBytes()).
    const uint64_t bytes = storage.totalBytes();
    using uistr::S;
    if (!storage.available()) {
      uistr::trf(a.storage, sizeof(a.storage), S::about_storage_none);
    } else if (storage.onCard()) {
      if (bytes) {
        uistr::trf(a.storage, sizeof(a.storage), S::about_storage_card_size, uistr::decimal(bytes / 1e9, 1));
      } else {
        uistr::trf(a.storage, sizeof(a.storage), S::about_storage_card);  // its CSD didn't say (the driver's 0)
      }
    } else {
      uistr::trf(a.storage, sizeof(a.storage), S::about_storage_flash, uistr::decimal(bytes / 1e6, 1));
    }
    snprintf(a.version, sizeof(a.version), "%s", version::player());
    snprintf(a.built, sizeof(a.built), "%s", version::commitDate());
    snprintf(a.elf, sizeof(a.elf), "%s", version::elfSha());
    BtSink& bt = audio.bluetooth();
    const BtLink l = bt.link();
    const char* paired = !l.remembered          ? uistr::tr(S::about_headphones_none)
                         : bt.deviceName()[0] ? bt.deviceName()
                                              : uistr::tr(S::about_headphones_paired);
    if (bt.connected()) {
      uistr::trf(a.bluetooth, sizeof(a.bluetooth), S::about_headphones_connected, paired);
    } else {
      snprintf(a.bluetooth, sizeof(a.bluetooth), "%s", paired);
    }
    powerchoice::aboutText(PowerSettings::cpuBootMhz(), powerSettings.btChoice(), a.power, sizeof(a.power));
    const diag::Heap h = diag::heap();
    a.ramFree = h.internalFree;
    a.ramMin = h.internalMin;
    a.psramFree = h.psramFree;
  }
  void deviceInfo(deviceinfo::Facts& f) override {
    deviceFacts(f);
    // Where the names come from: the Library row's counts (snapshot(),
    // counted at each build or load; the ones from before the fence while
    // it's up).
    f.fromTransfer = sources.transfer;
    f.fromDevice = sources.device;
    f.fromNone = sources.none;
  }
  void sleepChoose(int pick) override;
  // The Sleep timer sheet's outlined pill (SleepSheet's 0-7), or -1.
  static int sleepPick() {
    if (!sleepTimer.running()) return -1;
    switch (sleepTimer.choice()) {
      case SleepTimer::Choice::Timed: return sleepTimer.timedIndex();
      case SleepTimer::Choice::EndOfTrack: return ui::SleepSheet::kTrack;
      case SleepTimer::Choice::EndOfAlbum: return ui::SleepSheet::kAlbum;
      case SleepTimer::Choice::EndOfQueue: return ui::SleepSheet::kQueue;
      default: return -1;
    }
  }
  void setScreenTimeout(int choice) override { screen.setTimeout(choice); }
  void setIdleOff(int choice) override { idlePower.setChoice(choice); }
  bool setCpuSpeed(uint16_t mhz) override;
  void setBtPower(int choice) override { powerSettings.setBt(choice, audio.bluetooth()); }
  void setEq(const eqcurve::EqSetting& e) override { eqSettings.set(e, "ui"); }
  // Output > Search keys (Ui::setSearchKeys() applied it): written once the
  // taps rest; read back at the next boot (loadSearchKeys()).
  void saveSearchKeys(int board) override {
    nvslater::putU8(nvslayout::kUiNamespace, nvslayout::kSearchKeysKey, static_cast<uint8_t>(board));
  }
  // The Library's view (a view tile picked: LibraryPage::pickView()):
  // written once the taps rest; read back at the next boot (Ui::begin()).
  void saveLibraryView(int view) override {
    nvslater::putU8(nvslayout::kUiNamespace, nvslayout::kLibraryViewKey, static_cast<uint8_t>(view));
  }
  bool touchLandedUnattended() const override { return screen.landedUnattended(); }
  void idleKeepOn() override {
    idleInput = true;
    Serial.println("[power] idle: Keep on");
  }
  void setBrightness(int choice) override { screen.setBrightness(choice); }
  void setScreenTouch(int choice) override { screen.setOffTouch(choice); }
  void wakeScreen(const char* why) override { screen.wake(why); }
  // Auto DJ (app/AutoDj). Its own [dj] lines say what each did. The Plays
  // (the button, "Auto DJ from here") are the listener's taps; behind the
  // library update's fence they wait (the queue is the build's).
  bool autoDjSetOn(bool on) override { return autoDj && autoDj->setOn(on); }
  bool autoDjSetMode(autodj::Mode m) override { return autoDj && autoDj->setMode(m); }
  bool autoDjSetFloor(uint8_t pct) override { return autoDj && autoDj->setFloor(pct); }
  bool autoDjSetMatch(bool tempo, bool key) override { return autoDj && autoDj->setMatch(tempo, key); }
  uint32_t autoDjSetMoods(uint16_t q) override {
    if (!autoDj) return 0;
    autoDj->setMoods(q);  // (false: as it was; its count stands)
    return autoDj->moodFit();
  }
  void autoDjMoodSettled() override {
    if (autoDj) autoDj->moodSettled();
  }
  autodjview::Started autoDjStart() override {
    if (!autoDj) return autodjview::Started::NoIndex;  // (no PSRAM for it at boot)
    if (frozen.on) return autodjview::Started::Refused;
    return autoDj->start();
  }
  bool autoDjFromHere(uint32_t track) override { return autoDj && !frozen.on && autoDj->fromHere(track); }
  bool autoDjHasNeighbours(uint32_t track) override { return autoDj && !frozen.on && autoDj->hasNeighbours(track); }
  bool autoDjMarked(uint32_t key) const override { return autoDj && autoDj->marked(key); }
  // The listening stats' pages (app/PlayHistory's forwarders of StatsLists'
  // asks; docs/LISTENING-STATS.md 7.11, 9.7). The two that read the card's
  // hold (cardHeld, with the card's swap below: a static can't be declared
  // ahead) are defined after it, beside stepPlays().
  bool statsAsk(statsview::UiAsk a) override;
  void statsCancel() override { playHistory.statsCancel(); }
  void statsRelease(const char* why) override { playHistory.statsRelease(why); }
  void statsPhase(statsview::PhaseInfo& out) override { playHistory.statsPhase(out); }
  bool statsNews() override { return playHistory.statsNews(); }
  const statsvisit::Snapshot* statsSnapshot() const override { return playHistory.statsSnapshot(); }
  void statsSetWindow(uint8_t window) override { playHistory.statsSetWindow(window); }
  void statsLifetime(statsview::Lifetime& out) override;
  bool statsMadeUp(uint8_t n) override { return playHistory.statsMadeUp(n); }
  // This player's playlists (app/PlaylistStore; its own [playlist] lines). The ten that ask
  // the card read its hold (cardHeld, declared after this, as the stats' are): defined
  // after it, beside statsAsk().
  bool playlistsAvailable() const override { return playlistStore && playlistStore->available(); }
  const playlist::Catalogue* playlistsList(const char* why) override;
  const playlist::Catalogue* playlists() const override { return playlistStore ? playlistStore->listed() : nullptr; }
  void playlistsRelease(const char* why) override {
    if (playlistStore) playlistStore->release(why);
  }
  bool playlistsCount(uint32_t* n) override;
  playlist::Opened playlistOpen(uint32_t id) override;
  const playlist::Doc* playlistDoc() const override { return playlistStore ? playlistStore->doc() : nullptr; }
  void playlistClose(const char* why) override {
    if (playlistStore) playlistStore->close(why);
  }
  uint32_t* playlistStash(uint32_t n, uint32_t offered, const char* label) override {
    return playlistStore ? playlistStore->stash(n, offered, label) : nullptr;
  }
  const char* playlistStashLabel() const override { return playlistStore ? playlistStore->stashLabel() : ""; }
  uint32_t playlistStashOffered() const override { return playlistStore ? playlistStore->stashOffered() : 0; }
  uint32_t playlistStashed() const override { return playlistStore ? playlistStore->stashed() : 0; }
  void playlistStashDrop(const char* why) override {
    if (playlistStore) playlistStore->dropStash(why);
  }
  playlist::Made playlistCreate(const char* name, bool fromStash) override;
  playlist::Added playlistAdd(uint32_t id) override;
  playlist::Edited playlistRemove(uint32_t id, const BitSet& ticks) override;
  playlist::Edited playlistMove(uint32_t id, BitSet& ticks, bool up) override;
  playlist::Edited playlistRename(uint32_t id, const char* name) override;
  playlist::Edited playlistDelete(uint32_t id) override;
  playlist::UndoKind playlistUndoKind(uint32_t* id) const override {
    if (playlistStore) return playlistStore->undoKind(id);
    return UiHost::playlistUndoKind(id);
  }
  playlist::Undid playlistUndo(uint32_t id) override;
  bool playlistsTakeNews() override { return playlistStore && playlistStore->takeNews(); }
};
static MainUiHost uiHost;

// The library walked and built again (g0, the UI's "Try again" with no
// music): the queue follows its tracks by path, the UI's ids start over,
// the lengths learned are for the old ids.
static bool rebuildLibrary() {
  const bool ok = queueStore.remap([](void*) { return library.rebuild(); }, nullptr);
  const LibraryIndex* index = library.index();
  durations.reset(index && index->ready() ? index->trackCount() : 0);
  if (userInterface) userInterface->libraryChanged();  // every index id changed
  return ok;
}

// g0 and the UI's "Try again" with no music: on the card, the validation
// walk now and the update step after it (the card worker's: the Library's
// status line follows them); on the flash, /music walked and built at once.
// A card's records with no card jobs (their boot held them, or no PSRAM for
// them): nothing walks, and the queue, the lengths and the UI's ids stay.
static bool walkAndRebuild() {
  if (cardTasks && cardTasks->active()) {
    cardTasks->askWalkAndUpdate();
    Serial.println("[index] the card is walked now, and the library updated after it (gs follows them)");
    return false;
  }
  if (library.records()) {
    if (library.cardJobsHeld()) {
      Serial.printf("[index] %s: no walk, a restart asks again\n", library.heldWhy());
    } else {
      Serial.println("[index] no PSRAM for the card jobs: no walk this session");
    }
    return false;
  }
  return rebuildLibrary();
}

void MainUiHost::rescanLibrary() {
  if (rescanRestarts()) {
    Serial.println("[ui] try again: no card jobs this session: restarting");
    queueStore.flushNow();  // (it says how that went)
    restartAtMs = millis() + 1200;  // the toast shows first
    return;
  }
  Serial.println("[ui] try again: walking /music");
  walkAndRebuild();
}

const char* mainparts::stateName() {
  if (audio.failed()) return "failed";
  switch (player.state()) {
    case PlayState::Playing: return "playing";
    case PlayState::Paused: return "paused";
    case PlayState::Waiting: return "waiting";
    default: return "stopped";
  }
}

// Power measurements and their A/B knobs (the console's P, app/PowerLab):
// nothing runs until a P command.
static PowerLab powerLab(audio, player, danceMode, storage, screen, powerSettings,
                         {[] { return stateName(); }, [] { return silent; }});

// The whole library from the first track: played now, or (start false) only
// queued, stopped. The built-in test tones and click tracks stay out (the
// console's qb queues them): a new player's first queue is its music only,
// and with no card it is empty (Now Playing shows the no-card state).
bool mainparts::queueEverything(bool start) {
  const LibraryIndex* index = library.index();
  const LibraryIndex::Span lib = index && index->ready() ? index->allTracks() : LibraryIndex::Span{};
  const uint32_t n = lib.count;
  if (n == 0) {
    if (start) return false;
    const bool ok = queue.assign(nullptr, 0, 0);
    player.queueReplaced(false);
    return ok;
  }
  auto* ids = static_cast<uint32_t*>(psramAlloc(n * sizeof(uint32_t)));
  if (!ids) return false;
  memcpy(ids, lib.ids, n * sizeof(uint32_t));
  bool ok;
  if (start) {
    ok = player.playNow(ids, n, 0);
  } else {
    ok = queue.assign(ids, n, 0);
    player.queueReplaced(false);
  }
  psramFree(ids);
  return ok;
}

// A calibration asked for while the screen is off (the console's a, ac,
// ab): the screen is woken and it opens once the panel is awake (loop()).
// Nothing may be drawn into a sleeping panel (ScreenControl: the pixels
// land garbled), and Ui::suspend() lets the screen that takes over draw at
// once: measured, the A hint band drawn in sleep-in came out shifted and
// in the wrong colours.
static bool calibrationPending = false;
static CalibrationScreen::Start pendingHow = CalibrationScreen::Start::Crosses;
static int pendingTargets = CalibrationScreen::kMaxTargets;

void mainparts::openCalibration(CalibrationScreen::Start how, int targets) {
  if (!userInterface) {
    Serial.println("[input] the calibration draws with the UI's sprites: not without the UI (no PSRAM)");
    return;
  }
  // (The glance too: the UI is dark under it; the wake opens the whole
  // screen, then the calibration.)
  if (screen.off() || screen.panelAsleep() || screen.glancing()) {
    const bool onGlance = screen.glancing();  // (before the wake ends it)
    calibrationPending = true;
    pendingHow = how;
    pendingTargets = targets;
    screen.wake("the touch calibration");
    Serial.println(onGlance ? "[cal] on the glance: it opens with the whole screen"
                            : "[cal] the screen is off: it opens once the screen is awake");
    return;
  }
  calibrationPending = false;
  if (!calibration) {
    calibration = psramNew<CalibrationScreen>(input);
    if (!calibration) {
      Serial.println("[input] no PSRAM for the calibration screen");
      return;
    }
    calibration->onClosed(uiResume);  // the UI draws again
  }
  // It takes the screen: whatever had it lets go first.
  if (userInterface) userInterface->suspend();
  spike.closeAll();
  if (danceMode.active()) danceMode.setActive(false);
  input.cancelTouch(millis());
  calibration->open(how, targets);
}

void MainUiHost::openCalibration(bool check) {
  mainparts::openCalibration(check ? CalibrationScreen::Start::Check : CalibrationScreen::Start::Crosses);
}

void mainparts::closeCalibration() {
  calibrationPending = false;
  if (calibration) calibration->close();
}

// The sleep timer's console command (T; below, with the rest of the timer).
static void sleepCommand(const char* a);
// The idle power-off's (I; below, with stepIdle()).
static void idleCommand(const char* a);

// ---- the USB visualizer (docs/USB-VISUALIZER.md; app/UsbViz) ----

// A pairing under way (below, with the idle power-off).
static bool pairingUnderWay();

// Why a computer's @hello can't start host mode now.
static HostLink::Busy vizBusy() {
  if (!userInterface || !userInterface->started()) return HostLink::Busy::Ui;  // the start-up screen
  if (screenTaken() || uiHeld || userInterface->suspended()) return HostLink::Busy::Screen;
  // A computer's @identify banner (5 s at most): under it the UI stops the
  // dancer as in the dark, and vizDanceGone() would end the session in the
  // pass it began (@bye dance). The sender's retry comes after it.
  if (userInterface->identifying()) return HostLink::Busy::Screen;
  if (pairingUnderWay()) return HostLink::Busy::Pairing;
  if (!danceMode.ready()) return HostLink::Busy::Dance;  // no PSRAM for the dancer: for good
  return HostLink::Busy::None;
}

// Host mode starts: the player paused (Playing pauses, a wait for the
// headphones ends paused; nothing resumes by itself afterwards), a track
// the console's Rt/Rf plays on its own stopped, the screen woken, the
// Dance tab up. True: something was playing.
static bool vizEnter() {
  const PlayState was = player.state();
  player.pauseByComputer();  // (marked: headphone Play won't resume it, HeadsetKeys)
  bool test = false;
  if (player.state() == PlayState::Stopped && audio.isPlaying()) {
    audio.stop();  // (the player is stopped already: nothing to keep)
    test = true;
  }
  screen.wake("the computer's visualizer");
  if (userInterface) userInterface->showDance();
  return was == PlayState::Playing || was == PlayState::Waiting || test;
}

// The Dance tab isn't up any more: another screen took the display, or the
// console moved the UI (d, ui<n>). Not while the screen is dark: the dancer
// stops then, and comes back when it wakes (host mode wakes it, keeps it lit).
static bool vizDanceGone() { return !danceMode.active() && !(userInterface && userInterface->dark()); }

// ---- the computer's questions (docs/HOST-STATUS.md; app/HostQuery) ----

static bool hostModeOn();  // (the visualizer's session: below)

// What @status says, from what the firmware holds (the free space is
// app/HostQuery's: storage/CardSpace). No card I/O, no lock: the card's
// size is the CSD's kept since the mount (About's), the battery the UI's
// reading (every 10 s), the library the index's count, the card's id and
// generation the root the boot read.
static void hostFacts(hoststatus::Facts& f) {
  using hoststatus::Card;
  f.fw = version::appDesc();
  f.elf = version::elfSha();
  if (storage.onCard()) {
    f.card = cardspace::card();
    f.sizeBytes = storage.totalBytes();
  } else {
    switch (storage.cardKind()) {
      case cardformat::Kind::ExFat: f.card = Card::ExFat; break;
      case cardformat::Kind::Ntfs: f.card = Card::Ntfs; break;
      case cardformat::Kind::Gpt: f.card = Card::Gpt; break;
      case cardformat::Kind::Other: f.card = Card::Other; break;
      case cardformat::Kind::Unreadable: f.card = storage.cardAnswered() ? Card::Unreadable : Card::None; break;
    }
    f.sizeBytes = storage.unmountedBytes();
  }
  // Behind the library update's fence the index is hidden: "building".
  const LibraryIndex* index = library.index();
  if (!storage.onCard()) {
    f.tracks = hoststatus::Tracks::None;
  } else if (frozen.on) {
    f.tracks = hoststatus::Tracks::Building;
  } else if (index && index->ready()) {
    f.tracks = hoststatus::Tracks::Count;
    f.trackCount = index->trackCount();
  }
  f.battery = uiHost.batteryRaw;  // (-1 until the UI's first reading)
  const PlayState s = player.state();
  f.state = hostModeOn()                                         ? hoststatus::State::Host
            : s == PlayState::Playing || s == PlayState::Waiting ? hoststatus::State::Playing
            : s == PlayState::Paused                             ? hoststatus::State::Paused
                                                                 : hoststatus::State::Idle;
  // The paired headphones' name (theirs once linked, else the one saved at
  // the pairing: BtSink::shownName()); none with nothing paired.
  BtSink& bt = audio.bluetooth();
  f.bt = bt.link().remembered ? bt.shownName() : nullptr;
  // cid=: the root the boot read (Library::root(): setup() reads it before
  // the loop answers anything, and nothing writes it again), while a FAT
  // card is mounted. Another card put in is a restart (the card's guard);
  // the same card put back keeps the boot's root, as the library does.
  // From the remount that found another card until that restart (the
  // toast's 1.2 s, the worker's step), FatFs has that card mounted (card=
  // says its kind) and the root is still the boot card's: '-'. (The
  // guard's flag, an atomic read: no card I/O. cardHeld isn't the test:
  // it also holds the same card for a restart, whose cid= is right.)
  const cardroot::Root* root = library.root();
  if ((f.card == Card::Fat32 || f.card == Card::Fat16) && root && !sectordisk::guard().foreign) {
    f.cidKnown = root->hasRoot;
    f.cardId = root->cardId;
    f.generation = root->generation;
    f.cidUnknown = !root->hasRoot && root->readFailed();  // (it may have one: '?', not '-')
  }
}

// Why @count can't start, or go on, now: music (a play waiting for the
// headphones, a console test track too), the library update (its build
// behind the fence, then its save).
static const char* countBlocked() {
  const PlayState s = player.state();
  if (s == PlayState::Playing || s == PlayState::Waiting || audio.isPlaying()) return "playing";
  if (frozen.on || (cardTasks && cardTasks->updating())) return "library";
  return nullptr;
}

// @identify: the banner (ui/Ui::identify()), once the panel is awake.
static char identifyPending[hoststatus::kMaxLabel + 1] = "";
static const char* identifyBoard(const char* label) {
  if (!userInterface || !userInterface->started()) return "ui";  // the start-up screen
  if (screenTaken() || uiHeld || userInterface->suspended()) return "screen";
  if (hostModeOn()) return "viz";  // (the dancer is on screen for the computer already)
  Serial.printf("[host] identify: \"%s\" and \"%s\" on the screen for %lu s\n", uitext::kIdentifyTitle, label,
                static_cast<unsigned long>(ui::Ui::kIdentifyMs / 1000));
  screen.wake("a computer's @identify");
  if (screen.off() || screen.panelAsleep() || userInterface->dark()) {
    snprintf(identifyPending, sizeof(identifyPending), "%s", label);  // loop(): once it is awake
    return nullptr;
  }
  userInterface->identify(label, millis());
  return nullptr;
}

// A restart asked for and not yet carried out (the format's, the CPU
// speed's, the loop's restartAtMs, the card guard's while it waits for the
// queue's flush: below, with the guard).
static bool restartPending();

// @format: the format's question on the board's screen (ui/Ui::askFormat()),
// all a computer can do: the listener answers it there, twice
// (MainUiHost::formatCard(), formatDeclined()). Not on the start-up screen
// or another screen's, nor under the dancer a computer drives, nor while a
// restart is under way; nor with nothing in the slot.
static const char* askFormatQuestion() {
  if (!userInterface || !userInterface->started()) return "ui";
  if (screenTaken() || uiHeld || userInterface->suspended()) return "screen";
  if (hostModeOn()) return "viz";
  if (restartPending()) return "busy";
  if (!storage.onCard() && !storage.cardAnswered()) return "card";  // (card=none)
  return userInterface->askFormat(true) ? nullptr : "ui";
}

static HostQuery hostQuery({hostFacts, countBlocked, identifyBoard, askFormatQuestion});

static UsbViz usbViz(danceMode, hostQuery, {vizBusy, vizEnter, vizDanceGone});

static bool hostModeOn() { return usbViz.active(); }

// The console's Y (app/PlaylistStore; its Yn, Ya and Yg are main's: the queue,
// the memory check's give-back). Defined after cardHeld.
static void playlistsCommand(const char* a);

// (Behind the library update's fence, the commands that read the queue or
// the library wait: waitsForLibrary(), cardBusyForConsole().)
static SerialConsole console({
    [] {
      if (!waitsForLibrary("n")) player.next();
    },
    [] {
      if (!waitsForLibrary("p")) prevTrack();
    },
    [] { playPause(); },
    toggleOutput,
    stepVolume,
    [] {
      printStats();
      if (!danceMode.active()) danceMode.printStats(millis());  // on request also when not dancing
    },
    [] {
      if (!waitsForLibrary("l")) listTracks();
    },
    [](int i) {
      if (!waitsForLibrary("i")) player.play(static_cast<size_t>(i));
    },
    [](const char* a) {
      // b<n>: queue entry n; b</path>: a file by its path (one the library
      // doesn't list: the card set under /bench/opus/, docs/OPUS.md). The
      // bench decodes into nothing: no sound either way.
      if (waitsForLibrary("b")) return;
      char path[TrackCatalog::kMaxPath];
      if (a[0] == '/') {
        snprintf(path, sizeof(path), "%s", a);
      } else {
        const long i = atol(a);
        if (!isDigit(a[0]) || i < 0 || static_cast<uint32_t>(i) >= queue.size()) {
          Serial.println("[bench] b<n> benches queue entry n (l lists them); b</path> a file by its path");
          return;
        }
        library.catalog().path(queue.trackAt(static_cast<size_t>(i)), path, sizeof(path));
      }
      stopForTest("bench");
      audio.bench(path);
    },
    [] {
      audio.bluetooth().forgetDevice(/*waitMs=*/3000);  // before the restart
      Serial.printf("[bt] forgot the remembered device; restarting (%s)\n",
                    audio.bluetooth().scansByName() ? "it scans by name" : "no name to scan by: pair on the Output tab");
      restartNow();
    },
    [](const char* name) {
      BtSink& bt = audio.bluetooth();
      bt.setSinkName(name);
      Serial.printf("[bt] headphones: %s (%s)%s\n",
                    name[0] ? ("name contains \"" + String(name) + "\"").c_str() : "no name: nothing scanned for",
                    bt.fresh() == BtSink::Fresh::No ? "saved" : "the fresh-unit test: not saved",
                    bt.scansByName() || !name[0]
                        ? ""
                        : ": not scanned for (no BT_SINK_NAME in this build, or the fresh-unit test); pair on the "
                          "Output tab");
    },
    [](int db) {
      audio.bluetooth().setHeadroomDb(static_cast<uint8_t>(db));
      Serial.printf("[bt] headroom -%d dB (until restart; the stats line shows it once applied)\n", db);
    },
    enterSilentMode,
    toggleDance,
    [] { danceMode.cycleSkin(); },
    [](bool full) {
      DanceView& v = danceMode.view();
      M5Canvas* figure = danceMode.active() ? &v.sprite() : nullptr;  // what the box should show
      if (full) {
        shot.request(0, 0, M5.Display.width(), M5.Display.height(), figure, DanceView::kBoxX, DanceView::kBoxY);
      } else {
        shot.request(DanceView::kBoxX, DanceView::kBoxY, DanceView::kBoxW, DanceView::kBoxH, figure,
                     DanceView::kBoxX, DanceView::kBoxY);
      }
    },
    [] { danceMode.toggleVerbose(); },
    [](float bpm) { danceMode.setPrior(bpm); },
    [](int ms) {
      danceMode.setOffsetMs(ms);
      Serial.printf("[dance] latency offset %+d ms (not saved)\n", ms);
    },
    [](int n) { danceMode.freeze(n); },
    [](const char* a) {
      // uk0/uk1/uk2: the scripted finger on a skewed panel (Input::setSimSkew).
      if (a[0] == 'k') {
        input.setSimSkew(static_cast<uint8_t>(a[1] == '1' ? 1 : a[1] == '2' ? 2 : 0));
        Serial.printf("[input] scripted finger: %s\n",
                      input.simSkew() == 2 ? "skewed like the input lab's panel (x reads up to ~40 px right), with "
                                             "up to 4 px of jitter a touch"
                      : input.simSkew()    ? "skewed like the input lab's panel (x reads up to ~40 px right)"
                                           : "where it's told (already corrected)");
        return;
      }
      // ui (u + "i"): the UI's navigation state; ui0-ui4 a tab, uib back;
      // uiM... the mood filters (Ui::filtersCommand()); uiS... the listening
      // stats' pages (Ui::statsCommand(); a bare uiS doesn't wake the screen;
      // uiSx<n> a made-up view, look only, kept in the Ui's RAM); uiQ... the
      // Library's search (Ui::searchCommand(); a bare uiQ doesn't wake it).
      if (a[0] == 'i') {
        if (a[1] == 'l') {
          browseCommand(a + 2);
          return;
        }
        if (simulatedTouch(a + 1)) return;
        if (a[1] == 'F') {
          uiFake = a[2] == '0' ? 0 : a[2];
          Serial.printf("[ui] shown state: %s\n", uiFake ? "faked (uiF0: the real one)" : "the real one");
          if (uiFake == 'l' && userInterface) userInterface->headphonesLost();
          return;
        }
        if (a[1] == 'V') {
          if (userInterface) userInterface->volumeKeys();  // the HUD, the volume unchanged
          return;
        }
        if (userInterface) userInterface->command(a + 1);
        return;
      }
      spikeCommand(&Spike::inputLab, a);
    },
    [](const char* a) { spikeCommand(&Spike::scrollLab, a); },
    [](const char* a) {
      if (!cardBusyForConsole("g") && !waitsForLibrary("g")) spikeCommand(&Spike::index, a);
    },
    [](const char* a) { spikeCommand(&Spike::fontProbe, a); },
    [](const char* a) {
      if (!cardBusyForConsole("j") && !waitsForLibrary("j")) spikeCommand(&Spike::thumbProbe, a);
    },
    [](const char* a) {
      if (!waitsForLibrary("q")) queueCommand(a);
    },
    touchCommand,
    [](const char* a) { powerLab.command(a); },
    sleepCommand,
    idleCommand,
    bluetoothTestCommand,
    diag::printPartitionTable,
    [](const char* a) {
      if (!waitsForLibrary("R")) rateCommand(a);
    },
    [](const char* a) {
      if (!waitsForLibrary("G")) gaplessCommand(a);
    },
    opusCommand,
    [](const char* a) {
      if (!autoDj) {
        Serial.println("[dj] Auto DJ isn't running (no PSRAM at boot)");
        return;
      }
      autoDj->command(a, autoDjEnv(millis()));
      // (Dp's pick can take the listener's undo: the toast's Undo goes.)
      if (autoDj->takeUndoDropped() && userInterface) userInterface->queueUndoDropped();
    },
    [](const char* a) { playHistory.statsCommand(a); },
    [](const char* a) { eqSettings.command(a); },
    [](const char* a) { playlistsCommand(a); },
    [](char* line, HostLine::Byte kind) { usbViz.onLine(line, kind); },
});

// Touch buttons: the same on every screen (ButtonPolicy), but B's click on
// Now Playing, which does nothing there. Each click and hold is logged;
// repeats show as the volume lines.
static void handleButton(const InputEvent& e) {
  const bool acted = buttonPolicy.handle(e, buttonTransport);
  // The tick for a click or hold that did something; a double buzz for a
  // click that did nothing (spec §4, §7: inert).
  input.buttonFeedback(e, acted);
  const char b = static_cast<char>('A' + e.button);
  if (!acted) {
    if (e.type != InputEvent::Type::Click) return;
    if (e.button == ButtonPolicy::kButtonB && buttonTransport.clickOff()) {
      // (No note: the play button is right there, and a finger that slipped
      // off the volume's - or + needs none.)
      Serial.println("[button] B click: nothing on Now Playing (its play button is on the screen)");
      return;
    }
    if (e.button == ButtonPolicy::kButtonB && !buttonTransport.idle() && buttonTransport.startRefused()) {
      // Not out loud from a pocket: the screen woke from off and nobody
      // has touched the glass since. A tap on the glass, then B plays.
      Serial.println("[button] B click: not played: the screen woke from off and nothing touched the glass since "
                     "(a pocket?); the speaker would play out loud");
      if (userInterface) userInterface->warn(uistr::tr(uistr::S::toast_touch_first));
      return;
    }
    Serial.printf("[button] %c click: nothing to play\n", b);
    return;
  }
  if (e.type == InputEvent::Type::Repeat) return;
  const ButtonPolicy::Feedback& f = buttonPolicy.feedback();
  if (e.type == InputEvent::Type::Hold && f.kind == ButtonPolicy::Hud::Output) {
    Serial.printf("[button] B hold: output to %s%s%s\n", f.toBluetooth ? "bluetooth" : "the speaker",
                  f.paused ? " (paused first: B plays)" : "", f.refused ? ": refused" : "");
  } else if (e.type == InputEvent::Type::Click && e.button == ButtonPolicy::kButtonB) {
    Serial.println("[button] B click: play/pause");
  } else if (e.type == InputEvent::Type::Click) {
    Serial.printf("[button] %c click: volume %s to %d %%\n", b, b == 'A' ? "down" : "up", f.volume);
  }
}

// Every input event, to whoever owns the screen: the calibration screen, a
// spike screen, or the UI. The input lab reads the panel and the buttons
// itself: no events while it's open.
// A finger landed this pass (the glass, or a strip button's first event):
// the sleep timer's fade shows its toast.
static bool touchedThisPass = false;

// While a computer drives the dancer (the USB visualizer), the listener's
// first touch outside the dancer's box, or any button (the PWR key too),
// ends it, and does nothing else: the rest of that touch, or of that
// button's hold, is dropped. A tap on the dancer still switches it.
static bool vizSwallowTouch = false;  // until the next touch lands
static int vizSwallowButton = -1;     // until this button's HoldEnd, or its next press

// True: the event is taken (it ended host mode, or belongs to what did).
static bool vizInput(const InputEvent& e) {
  using T = InputEvent::Type;
  if (e.isButton()) {
    if (vizSwallowButton == e.button) {
      if (e.type == T::Repeat) return true;
      const bool ended = e.type == T::HoldEnd;
      vizSwallowButton = -1;
      if (ended) return true;
      // A Click or a Hold: a new press. That hold's HoldEnd never came (the
      // PWR key turned the screen off under it: the wake latch drops it).
    }
    if (!usbViz.active()) return false;
    Serial.printf("[button] %c %s: ends the computer's visualizer\n", static_cast<char>('A' + e.button),
                  InputEvent::name(e.type));
    usbViz.userEnded(HostLink::Why::Button);
    input.tapTick();
    if (e.type == T::Hold || e.type == T::Repeat) vizSwallowButton = e.button;
    return true;
  }
  const bool lands = e.type == T::Down || (e.type == T::DragStart && e.fromStrip);
  if (lands) vizSwallowTouch = false;  // a new touch
  if (vizSwallowTouch) return true;
  if (!usbViz.active() || !lands) return false;
  if (e.type == T::Down && DanceView::inBox(e.x, e.y)) return false;  // the dancer: switches it
  Serial.printf("[touch] %s %d,%d (raw %d,%d): ends the computer's visualizer\n", InputEvent::name(e.type), e.x,
                e.y, e.rawX, e.rawY);
  usbViz.userEnded(HostLink::Why::Touch);
  input.tapTick();
  vizSwallowTouch = true;
  return true;
}

static void handleInput(uint32_t now) {
  // The screen: the PWR key, USB, and whether a touch now acts (not on a
  // dim or off screen, nor the glance: the input layer swallows that touch
  // through its lift, and "Touch when off" says what it does).
  screen.beginPass(now);
  // (The visualizer keeps the screen lit, so the PWR key only counts as
  // input there: ending the visualizer is all it does.)
  if (usbViz.active() && screen.powerKeyClicked()) {
    Serial.println("[button] PWR click: ends the computer's visualizer");
    usbViz.userEnded(HostLink::Why::Button);
  }
  input.setSuspended(spike.ownsInput());
  input.update(now);
  screen.afterInput(now);  // the swallowed touch it saw (logged), or input: the countdown again
  touchedThisPass = false;
  for (InputEvent e; input.poll(e);) {
    if (e.type == InputEvent::Type::Down || e.isButton()) touchedThisPass = true;
    if (vizInput(e)) continue;
    // The one exception to "the buttons do the same everywhere": while the
    // touch check or calibration is up, A's click is its way out (Cancel,
    // Not now, Discard, Done), which works however far off the glass reads.
    // A's hold, and all of B and C, stay ButtonPolicy's.
    if (e.isButton() && e.type == InputEvent::Type::Click && e.button == ButtonPolicy::kButtonA && calibrationUp()) {
      Serial.println("[button] A click: the calibration's way out");
      calibration->leave();
      continue;
    }
    if (e.isButton()) {
      handleButton(e);
      continue;
    }
    // The rescue hold: a glass finger while the start-up screen shows.
    if (!(userInterface && userInterface->started()) && !calibrationUp()) {
      using T = InputEvent::Type;
      if (e.type == T::Down) {
        rescueFinger = true;
        rescueDownMs = e.ms;
      } else if (e.type == T::Tap || e.type == T::Release || e.type == T::DragEnd || e.type == T::Cancel) {
        rescueFinger = false;
      }
    } else {
      rescueFinger = false;
    }
    if (calibrationUp()) {
      calibration->onEvent(e);
      continue;
    }
    if (spike.onGlass(e)) continue;
    // A line per touch (its landing and how it ended): what a finger did is
    // in the log next to what it caused.
    using T = InputEvent::Type;
    if (e.type == T::Down || e.type == T::Tap || e.type == T::LongPress || e.type == T::Fling) {
      Serial.printf("[touch] %s %d,%d (raw %d,%d)%s%s\n", InputEvent::name(e.type), e.x, e.y, e.rawX, e.rawY,
                    e.fromStrip ? " from the strip" : "", input.scriptedNote());
    }
    if (userInterface) userInterface->onEvent(e);
  }
}

// The link-up volume cap lands within this long of a connection: not a HUD.
static constexpr uint32_t kLinkUpQuietMs = 2000;

// Link changes and headphone buttons, queued by BtSink on the Bluetooth tasks.
static void handleBluetooth() {
  static uint32_t connectedAtMs = 0;
  BtSink& bt = audio.bluetooth();
  for (BtSink::Event e = bt.takeEvent(); e != BtSink::Event::None; e = bt.takeEvent()) {
    switch (e) {
      case BtSink::Event::Connected: {
        Serial.printf("[bt] connected%s%s\n", bt.deviceName()[0] ? " to " : "", bt.deviceName());
        connectedAtMs = millis();
        btLost = false;
        // Whether the listener asked for this link (and paired it): the
        // session answers the same whether its phase or this event came first.
        const BtSession::Answer answer = btSession.onConnected();
        if (answer.paired && pairName[0]) {
          // Paired from the Pair screen: a later scan by name finds them.
          bt.setSinkName(pairName);
          Serial.printf("[bt] headphones: \"%s\" from now on (saved)\n", pairName);
          pairName[0] = 0;
        }
        if (silent) {
          Serial.println("[test] silent mode: staying on the speaker");
        } else {
          audio.setOutput(Output::Bluetooth);
          // Asked for: the audio moved, seconds after the tap; say where. (A
          // play waiting for them: PlayGate's release says it, once; a wait
          // cancelled in this pass, before PlayGate withdrew its ask: paused,
          // nothing to say.)
          if (answer.asked && userInterface && !playGate.waiting() && player.state() != PlayState::Waiting) {
            userInterface->headphonesConnected();
          }
        }
        diag::logHeap("bt-link");
        break;
      }
      case BtSink::Event::Disconnected: {
        Serial.println("[bt] disconnected");
        // BtSession decides: let go on purpose (Disconnect, Forget, a new
        // pairing: the audio is on the speaker already, paused; the sleep
        // timer's or the idle power-off's release: the output stays
        // Bluetooth), or lost.
        const bool expected = btSession.dropExpected();
        const BtSession::Drop d =
            btSession.onDisconnected(audio.output() == Output::Bluetooth, player.state() == PlayState::Playing);
        if (expected) {
          if (d.pause) {
            // A play between a release and its drop: no link to carry it.
            (void)pauseIfPlaying();
            Serial.println("[bt] let go while a play had just started: paused (play pages them)");
          }
          break;
        }
        // Like a phone: don't carry on through the speaker, pause (and say why).
        if (d.lost) {
          btLost = true;
          if (d.pause && pauseIfPlaying() && userInterface) userInterface->headphonesLost();
        }
        break;
      }
      case BtSink::Event::Suspended:
        // The headphones stopped the stream themselves: show it as paused;
        // play (here or on them) starts it again.
        if (audio.output() == Output::Bluetooth) (void)pauseIfPlaying();
        break;
      case BtSink::Event::VolumeChanged:
        // The headphones' own keys with absolute volume (or the link-up cap,
        // just after connecting: no HUD for that). The Output tab's % follows
        // at its next redraw either way.
        Serial.printf("[bt] volume now %u%%\n", bt.volume());
        if (userInterface && bt.connected() && millis() - connectedAtMs >= kLinkUpQuietMs) {
          userInterface->volumeKeys();  // the same HUD as the A/C holds
        }
        break;
      // Transport keys: HeadsetKeys decides (headphone input never starts
      // music that wasn't playing); this adds the output and the stream.
      case BtSink::Event::Play:
        // The computer's visualizer ends first (a key on the headphones is
        // someone there). What played before it stays paused: the computer
        // paused it, not them, and in-ear detection sends Play as a bud goes
        // back in (pausedByComputer(); the Core2's play button resumes it).
        if (usbViz.active()) usbViz.userEnded(HostLink::Why::HeadsetKey);
        if (HeadsetKeys::decide(player.state(), HeadsetKeys::Key::Play, player.pausedNotByListener()) !=
            HeadsetKeys::Action::Resume) {
          // (Paused by the sleep timer: in-ear detection sends Play when a
          // sleeper turns over. The Core2's play button resumes it.)
          Serial.printf("[bt] headphones: play (ignored: %s%s)\n", stateName(),
                        player.pausedByTimer()      ? ", paused by the sleep timer"
                        : player.pausedByComputer() ? ", paused for the computer's visualizer"
                                                    : "");
          break;
        }
        Serial.println("[bt] headphones: play");
        idleInput = true;  // (it resumes: HeadsetKeys::isInput())
        if (bt.connected() && audio.output() != Output::Bluetooth && !silent) audio.setOutput(Output::Bluetooth);
        HeadsetKeys::apply(player, HeadsetKeys::Key::Play);
        break;
      case BtSink::Event::Pause: {
        if (audio.output() != Output::Bluetooth) {
          Serial.println("[bt] headphones: pause (ignored: the speaker's playback)");
          break;
        }
        // Only a pause that acted is someone's input for the idle power-off
        // (a bud taken out sends PAUSE while paused too).
        const bool notTheirs = player.pausedNotByListener();
        const HeadsetKeys::Action a = HeadsetKeys::apply(player, HeadsetKeys::Key::Pause);
        Serial.printf("[bt] headphones: pause%s\n", a == HeadsetKeys::Action::Ignore ? " (nothing plays)" : "");
        if (HeadsetKeys::isInput(a, notTheirs)) idleInput = true;
        // They pick their next key from the stream: suspend it now, so the
        // next press is PLAY. Also when we were paused already (paused on the
        // Core2, the stream still in its 3 s tail): this press did nothing,
        // the next one plays.
        bt.suspendPromptly();
        break;
      }
      case BtSink::Event::Next:
      case BtSink::Event::Prev: {
        const bool next = e == BtSink::Event::Next;
        const bool notTheirs = player.pausedNotByListener();
        // (Past a track's first 3 s their PREV restarts it, as every prev does.)
        const bool restart = !next && player.prevAction() == PlaybackController::Prev::Restart;
        const HeadsetKeys::Action a =
            HeadsetKeys::apply(player, next ? HeadsetKeys::Key::Next : HeadsetKeys::Key::Prev);
        // (A cue after the sleep timer's or the computer's pause isn't
        // input: a bud adjusted in bed sends these too.)
        if (HeadsetKeys::isInput(a, notTheirs)) idleInput = true;
        Serial.printf("[bt] headphones: %s (track %d, %s)\n",
                      next ? "next" : restart ? "previous: this track from 0:00" : "previous", player.currentIndex(),
                      a == HeadsetKeys::Action::Skip ? "playing" : "selected, not started");
        break;
      }
      case BtSink::Event::VolumeUp:
        idleInput = true;
        stepBluetoothVolume(+kHeadphoneVolumeStep);
        if (userInterface) userInterface->volumeKeys();  // the same HUD as the A/C holds
        break;
      case BtSink::Event::VolumeDown:
        idleInput = true;
        stepBluetoothVolume(-kHeadphoneVolumeStep);
        if (userInterface) userInterface->volumeKeys();
        break;
      case BtSink::Event::None:
        break;
    }
  }
}

// Play while Bluetooth is the output and the headphones aren't connected,
// and a start the listening stats hold (their boot fold's overflow chunks,
// OutputHold): PlayGate's decisions (the player and the session are done in
// step()), and what is left to do here: the radio and what the UI says.
// Nothing starts by itself at a boot: a start the listener asked, a tap on
// Play or the headphones' play key, is what the stats hold.
static void stepPlayGate(uint32_t now) {
  BtSink& bt = audio.bluetooth();
  PlayGate::In in;
  in.play = player.state();
  in.onBluetooth = audio.output() == Output::Bluetooth;
  in.linked = bt.connected();
  in.link = bt.link();
  in.sessionFailed = btSession.failed();
  in.nothingToFind = bt.nothingToFind();
  in.statsHold = playHistory.overflowHeld();
  in.nowMs = now;
  const PlayGate::Do d = playGate.step(in, player, btSession);
  if (d == PlayGate::Do::None) return;
  const char* name = bt.shownName();
  if (!name[0]) name = "the headphones";
  switch (d) {
    case PlayGate::Do::Connect:
      // The paging burst now: try 1 of 8 (a background page on its way
      // counts as that try: BtSink doesn't page on top of it).
      bt.connect();
      // fall through
    case PlayGate::Do::Track:
      // Asked for now: connecting, not lost (the tab bar and the card agree).
      btLost = false;
      Serial.printf("[play] waiting for %s: %s\n", name,
                    d == PlayGate::Do::Connect ? "connecting now" : "the Pair screen has the radio");
      break;
    case PlayGate::Do::Release:
      Serial.printf("[play] %s connected after %lu ms: playing\n", name, (unsigned long)(now - playGate.sinceMs()));
      if (userInterface) userInterface->headphonesConnected();
      break;
    case PlayGate::Do::GiveUp:
      // The session's ask is withdrawn as failed: the card and the tab turn
      // red with the notice; the radio carries on quietly (no disconnect).
      Serial.printf("[play] %s not reached in %lu ms (link %s): paused\n", name,
                    (unsigned long)(now - playGate.sinceMs()), btPhaseName(in.link.phase));
      break;
    case PlayGate::Do::Cancel:
      Serial.println("[play] the output isn't bluetooth any more: the wait ends, paused");
      break;
    case PlayGate::Do::NotPaired:
      // Nothing to wait for: paused, the output left as it is, no scan.
      Serial.println("[play] no headphones paired: not waiting (paused); pair them on Output > Pair new headphones");
      if (userInterface) userInterface->warn(uistr::tr(uistr::S::toast_no_headphones));
      break;
    case PlayGate::Do::Ended:
      // Cancelled (or the speaker, or stopped): a link that comes later
      // answers nothing; the radio carries on as it was.
      Serial.printf("[play] the wait for %s ended (%s)\n", name, stateName());
      break;
    case PlayGate::Do::Held:
      Serial.println("[play] the start waits for the listening stats (their boot fold holds overflow chunks until "
                     "its save)");
      break;
    case PlayGate::Do::Start:
      Serial.println("[play] the listening stats gave their overflow back: playing");
      break;
    case PlayGate::Do::None:
      break;
  }
}

// ---- the sleep timer (docs/ENERGY.md section 3) ----

static const char* sleepEndName(SleepTimer::Choice c) {
  return c == SleepTimer::Choice::EndOfTrack   ? "the end of this track"
         : c == SleepTimer::Choice::EndOfAlbum ? "the end of this album"
                                               : "the end of the queue";
}

// Whether the backend's position and length are the current entry's yet
// (stepSleep() feeds it every pass).
static EntryStart sleepEntry;

static bool sleepEndsAtCurrent() {
  const SleepTimer::Choice c = sleepTimer.choice();
  if (c != SleepTimer::Choice::EndOfTrack && c != SleepTimer::Choice::EndOfAlbum &&
      c != SleepTimer::Choice::EndOfQueue) {
    return false;
  }
  // (Behind the library update's fence: the queue as it was then.)
  if (frozen.on) return frozen.current >= 0 && SleepTimer::endsAt(c, frozen.lastOfAlbum, frozen.lastOfQueue);
  const int cur = queue.current();
  if (cur < 0) return false;
  // (Repeat One: this track is the last; as stepSleep() has it.)
  const bool last = SleepTimer::lastOfQueue(cur, queue.size(), player.repeat() == PlaybackController::Repeat::One);
  // (The queue's end is an album's end too, as stepSleep() has it.)
  const bool lastOfAlbum = c == SleepTimer::Choice::EndOfAlbum &&
                           (last || SleepTimer::albumEndsBetween(library.index(), queue.currentTrack(),
                                                                 queue.trackAt(static_cast<uint32_t>(cur) + 1)));
  return SleepTimer::endsAt(c, lastOfAlbum, last);
}

// What is left of the playing track (0: not known).
static uint32_t trackLeftMs() {
  if ((frozen.on ? frozen.current : queue.current()) < 0 || !sleepEntry.started()) return 0;
  const uint32_t d = audio.durationMs(), p = audio.positionMs();
  return d > p ? d - p : 0;
}

static void printSleep() {
  const uint32_t now = millis();
  char row[48];  // (AppState::sleepRow's: a translation's row whole)
  sleepTimer.rowText(now, row, sizeof(row));
  const uint16_t target = audio.fadeTargetQ15(), level = audio.fadeLevelQ15();
  char fade[40] = "none";
  if (target < SleepTimer::kUnity || level < SleepTimer::kUnity) {
    snprintf(fade, sizeof(fade), "level %.1f dB, target %.1f dB", level ? 20.0f * log10f(level / 32768.0f) : -99.0f,
             target ? 20.0f * log10f(target / 32768.0f) : -99.0f);
  }
  Serial.printf("[sleep] %s (%s, %s); fade: %s; player %s%s%s\n", row, SleepTimer::phaseName(sleepTimer.phase()),
                SleepTimer::choiceName(sleepTimer.choice()), fade, stateName(),
                player.pausedByTimer() ? ", paused by the timer (headphone play ignored)" : "",
                sleepTimer.releasePending() ? "; the headphones are let go 5 min after the pause" : "");
}

// A choice from the Sleep timer sheet, the fade's toast or the console:
// SleepSheet's 0-4 (15-90 min), kTrack, kAlbum, kQueue, kExtend, kTurnOff.
static void chooseSleep(int pick) {
  const uint32_t now = millis();
  char text[96];  // (AppState::sleepTitle's: the sleep.title_* texts whole in any language)
  if (pick >= 0 && pick < SleepTimer::kTimedChoices) {
    sleepTimer.setTimed(SleepTimer::kMinutes[pick] * 60000u, now);
    uistr::trf(text, sizeof(text), uistr::S::sleep_toast_minutes, SleepTimer::kMinutes[pick]);
  } else if (pick >= ui::SleepSheet::kTrack && pick <= ui::SleepSheet::kQueue) {
    const SleepTimer::Choice c = pick == ui::SleepSheet::kTrack   ? SleepTimer::Choice::EndOfTrack
                                 : pick == ui::SleepSheet::kAlbum ? SleepTimer::Choice::EndOfAlbum
                                                                  : SleepTimer::Choice::EndOfQueue;
    sleepTimer.setEnd(c);
    SleepTimer::endText(c, text, sizeof(text));
    Serial.printf("[sleep] pauses at %s\n", sleepEndName(c));
  } else if (pick == ui::SleepSheet::kExtend) {
    if (!sleepTimer.extend(now, trackLeftMs())) {
      // (Nothing runs; or End of album / queue before its last track, or
      // a track of unknown length: what is left isn't known, and +10 must
      // never shorten it. The sheet shows +10 min dim then.)
      Serial.printf("[sleep] +10 min: %s\n", sleepTimer.running() ? "refused (what is left isn't known)"
                                                                   : "no timer runs");
      return;
    }
    sleepTimer.titleText(now, text, sizeof(text));
  } else if (pick == ui::SleepSheet::kTurnOff) {
    sleepTimer.cancel();
    uistr::trf(text, sizeof(text), uistr::S::sleep_toast_off);
  } else {
    return;
  }
  Serial.printf("[sleep] %s\n", text);
  if (userInterface) userInterface->toast(text, false);
  printSleep();
}

void MainUiHost::sleepChoose(int pick) { chooseSleep(pick); }

// T...: the sleep timer from the console. T status, T<min> minutes (from
// now), Ts<sec> seconds (tests), Tt / Ta / Tq the end of the track, album,
// queue, T+ +10 min, T0 off.
static void sleepCommand(const char* a) {
  const uint32_t now = millis();
  if (!a[0]) {
    printSleep();
    return;
  }
  if (a[0] == 's' && a[1] >= '0' && a[1] <= '9') {
    const long sec = atol(a + 1);
    if (sec <= 0) {
      Serial.println("[sleep] Ts<sec>: a timer of that many seconds");
      return;
    }
    sleepTimer.setTimed(static_cast<uint32_t>(sec) * 1000u, now);
    Serial.printf("[sleep] %ld s (a test length)\n", sec);
    printSleep();
    return;
  }
  if (a[0] >= '0' && a[0] <= '9') {
    const long min = atol(a);
    if (min <= 0) {
      chooseSleep(ui::SleepSheet::kTurnOff);
      return;
    }
    sleepTimer.setTimed(static_cast<uint32_t>(min) * 60000u, now);
    Serial.printf("[sleep] %ld min\n", min);
    printSleep();
    return;
  }
  switch (a[0]) {
    case 't': chooseSleep(ui::SleepSheet::kTrack); return;
    case 'a': chooseSleep(ui::SleepSheet::kAlbum); return;
    case 'q': chooseSleep(ui::SleepSheet::kQueue); return;
    case '+': chooseSleep(ui::SleepSheet::kExtend); return;
    default:
      Serial.println("[sleep] T status, T<min> minutes, Ts<sec> seconds (tests), Tt/Ta/Tq end of track/album/queue, "
                     "T+ +10 min, T0 off");
      return;
  }
}

// Every loop pass, before the player's (its "pause after this track" must
// be set for a track that ends in this pass). The order at expiry is the
// timer's: the pause, then (confirmed, silent) the factor back to 1.0 and
// the screen off, then 5 min later the headphones let go.
static void stepSleep(uint32_t now) {
  SleepTimer::In in;
  in.nowMs = now;
  in.play = player.state();
  in.boundaryStops = player.timerStops();
  // (Behind the library update's fence: the queue as it was then; the
  // backend's time goes on.)
  const int cur = frozen.on ? frozen.current : queue.current();
  // The position and length are this entry's only once it has started
  // (EntryStart: after a skip the backend reports the last track's for a
  // moment). Unknown (0) until then, as the lengths the Queue learns (in
  // loop()). A gapless advance is a start too (trackSeq() counts it).
  const bool started =
      sleepEntry.update(frozen.on ? frozen.currentKey : queue.currentKey(), audio.trackSeq(), audio.positionMs());
  if (cur >= 0 && frozen.on) {
    in.positionMs = audio.positionMs();
    in.durationMs = started ? audio.durationMs() : 0;
    in.lastOfQueue = frozen.lastOfQueue;
    if (sleepTimer.choice() == SleepTimer::Choice::EndOfAlbum) in.lastOfAlbum = frozen.lastOfAlbum;
  } else if (cur >= 0) {
    in.positionMs = audio.positionMs();
    in.durationMs = started ? audio.durationMs() : 0;
    // Repeat One: nothing after this track would ever play, so it is the
    // last (sleepEndsAtCurrent() asks the same: the two must agree).
    const bool last =
        SleepTimer::lastOfQueue(cur, queue.size(), player.repeat() == PlaybackController::Repeat::One);
    in.lastOfQueue = last;
    // The queue's end is an album's end too (with repeat, what comes next
    // may be the same album again: it still ends here).
    if (sleepTimer.choice() == SleepTimer::Choice::EndOfAlbum) {
      in.lastOfAlbum = last || SleepTimer::albumEndsBetween(library.index(), queue.currentTrack(),
                                                       queue.trackAt(static_cast<uint32_t>(cur) + 1));
    }
  }
  const SleepTimer::Phase before = sleepTimer.phase();
  const SleepTimer::Out o = sleepTimer.update(in);
  audio.setFade(o.fadeQ15);  // never sent to the headphones: our gain only
  if (player.pauseAfterTrack() != o.pauseAfterTrack) {
    player.setPauseAfterTrack(o.pauseAfterTrack);
    Serial.printf("[sleep] %s\n", o.pauseAfterTrack ? "this track is the last: pausing at its end"
                                                    : "not pausing at this track's end");
  }
  // (Once when it goes off, and again when its fade ends: said apart.)
  if (o.expired) {
    Serial.printf("[sleep] %s (%s)\n", before == SleepTimer::Phase::Fading ? "the fade ended" : "the timer went off",
                  stateName());
  }
  if (o.fadeStarted) {
    Serial.printf("[sleep] fading out (%s; our gain only, nothing sent to the headphones)\n",
                  sleepTimer.phase() == SleepTimer::Phase::Fading && before == SleepTimer::Phase::Armed
                      ? "the track's last 10 s"
                      : "30 s, then pause");
    if (userInterface) userInterface->sleepFading();
  }
  if (o.pauseNow) {
    const PlayState was = player.state();
    player.pauseByTimer();
    Serial.printf("[sleep] %s: paused by the timer (headphone play won't resume it; the Core2's does)\n",
                  was == PlayState::Waiting ? "the wait for the headphones ended" : "pause");
  }
  if (o.restore) {
    audio.restoreFade();
    Serial.println("[sleep] the pause is confirmed (silent): the fade back to 0 dB");
  }
  if (o.screenOff) {
    screen.sleepTimerOff();
    Serial.println("[sleep] the screen off; the headphones are let go in 5 min unless something plays");
  }
  if (o.release) releaseHeadphones("[sleep] 5 min paused");
  if (before != sleepTimer.phase() && sleepTimer.phase() == SleepTimer::Phase::Off &&
      (before == SleepTimer::Phase::Ending || before == SleepTimer::Phase::Ended) && !o.release) {
    Serial.println("[sleep] playing again: nothing more to do");
  }
}

// ---- the idle power-off (docs/ENERGY.md item 4) ----

// A console test only (Iu1, until restart): the policy is told "on
// battery" while USB is in, so the countdown, the warning and the release
// can be run on the bench. The last-moment read in stepIdle() is the real
// register's, so on USB it still stays on ("USB power at the last moment").
static bool idleFakeBattery = false;

// I...: I status, I<min> a test length in minutes, Is<sec> in seconds
// (until restart, in place of the setting), I0 the setting's again. Tests:
// Iu1/Iu0 pretend on battery (above), Ib<sec> leave the power-off note
// for the next boot's toast (as if it had turned off after that long).
static void idleCommand(const char* a) {
  const uint32_t now = millis();
  IdlePolicy& p = idlePower.policy();
  if (a[0] == 'u' && (a[1] == '0' || a[1] == '1')) {
    idleFakeBattery = a[1] == '1';
    Serial.printf("[power] idle: %s\n", idleFakeBattery ? "TEST: told on battery while USB is in (until restart; "
                                                          "the last-moment USB read still keeps it on)"
                                                        : "the real USB state again");
  } else if (a[0] == 'b' && a[1] >= '0' && a[1] <= '9') {
    const long sec = atol(a + 1);
    idlePower.noteOff(sec > 0 ? static_cast<uint32_t>(sec) * 1000u : p.lengthMs());
    Serial.println("[power] idle: TEST: the power-off note is left for the next boot's toast");
    return;
  } else if (a[0] == 's' && a[1] >= '0' && a[1] <= '9') {
    const long sec = atol(a + 1);
    p.setTestMs(sec > 0 ? static_cast<uint32_t>(sec) * 1000u : 0, now);
    Serial.printf("[power] idle: %s\n", sec > 0 ? "a test length (until restart)" : "the setting's length again");
  } else if (a[0] >= '0' && a[0] <= '9') {
    const long min = atol(a);
    p.setTestMs(min > 0 ? static_cast<uint32_t>(min) * 60000u : 0, now);
    Serial.printf("[power] idle: %s\n", min > 0 ? "a test length (until restart)" : "the setting's length again");
  } else if (a[0]) {
    Serial.println("[power] I status, I<min> a test length in minutes, Is<sec> in seconds (until restart), I0 the "
                   "setting's again (Output tab: Turn off when idle); tests: Iu1/Iu0 pretend on battery, Ib<sec> "
                   "the boot toast's note");
    return;
  }
  idlePower.printStatus(now);
}

// A pairing under way (the Pair screen's scan, or one picked there): the
// idle power-off waits for it, and the CPU speed's restart isn't offered.
static bool pairingUnderWay() {
  const BtLink link = audio.bluetooth().link();
  return link.phase == BtLink::Phase::PairScan || link.phase == BtLink::Phase::Pairing || btSession.pairingUnderWay();
}

// Every loop pass, after the player's (a pause this pass counts from now).
// IdlePolicy decides; this carries it out: the warning (the UI reads it
// from the snapshot), then the queue flushed, the note for the next boot,
// the headphones let go, and once they are gone (at most 3 s) the power.
static void stepIdle(uint32_t now, bool input) {
  BtSink& bt = audio.bluetooth();
  IdlePolicy::In in;
  in.nowMs = now;
  in.play = player.state();
  in.usb = screen.externalPower() && !idleFakeBattery;
  in.input = input;
  in.pairing = pairingUnderWay();
  in.queueWrite = queueStore.busy();
  in.libraryWrite = cardTasks && cardTasks->libraryWrite();
  // (The visualizer: someone is watching. A count a computer asked for:
  // it waits for the answer.)
  in.busy = screenTaken() || usbViz.active() || hostQuery.counting();
  in.linked = bt.linkUp();  // (until the disconnect is done: connected() drops as it starts)
  IdlePolicy& p = idlePower.policy();
  const IdlePolicy::Phase before = p.phase();
  const IdlePolicy::Out o = p.update(in);
  // What it waits for, when that changes (not every touch: those restart
  // the countdown quietly).
  if (p.phase() != before && (p.phase() == IdlePolicy::Phase::Blocked || before == IdlePolicy::Phase::Blocked) &&
      p.phase() != IdlePolicy::Phase::Releasing) {
    if (p.phase() == IdlePolicy::Phase::Blocked) {
      Serial.printf("[power] idle: waiting (%s)\n", IdlePolicy::blockerName(p.blocker()));
    } else {
      Serial.printf("[power] idle: counting: off in %lu s unless something happens\n",
                    (unsigned long)((p.msLeft(now) + 999) / 1000));
    }
  }
  if (o.warn) {
    Serial.printf("[power] idle: turning off in %lu s (%s); any input keeps it on\n",
                  (unsigned long)p.warnSeconds(now),
                  screen.off()        ? "the screen is off and stays off: it may be night"
                  : screen.glancing() ? "on the glance (it goes off in its 10 s; the PWR key keeps it on)"
                                      : "the warning is up, and the screen stays lit until it ends");
  }
  if (o.warnEnd) {
    Serial.printf("[power] idle: kept on (%s)\n", p.blocker() != IdlePolicy::Blocker::None
                                                      ? IdlePolicy::blockerName(p.blocker())
                                                      : "input");
  }
  if (o.shutdown) {
    const uint32_t len = p.lengthMs();
    Serial.printf("[power] off after idle (%lu %s %s, on battery, no input): saving the queue, letting go of the "
                  "headphones\n",
                  (unsigned long)(len >= 60000 ? len / 60000 : len / 1000), len >= 60000 ? "min" : "s", stateName());
    queueStore.flushNow();
    if (cardTasks) cardTasks->flushNow();  // the scan's records next to the queue (METADATA.md 3.3.5)
    idlePower.noteOff(p.lengthMs());
    releaseHeadphones("[power] turning off");
  }
  if (o.cancelled) {
    idlePower.clearNote();
    Serial.printf("[power] idle: not turning off after all (%s); the headphones stay let go (play pages them)\n",
                  p.blocker() != IdlePolicy::Blocker::None ? IdlePolicy::blockerName(p.blocker()) : "input");
  }
  if (o.powerOff) {
    // The last look at the power: plugged in during the release, it stays
    // on (the AXP192 wouldn't stay off anyway).
    if (ScreenControl::readExternalPower()) {
      p.cancel(now);
      idlePower.clearNote();
      Serial.println("[power] idle: USB power at the last moment: staying on");
      return;
    }
    Serial.printf("[power] off now (%s)\n", bt.linkUp() ? "the headphones still linked after 3 s" : "headphones let go");
    endInOrder("power-off", [] {  // (the motor stopped; the open play, paused: stopped)
      idlePower.powerOff();  // (doesn't return)
    });
  }
}

// ---- the CPU speed (docs/ENERGY.md item 6) ----

// A restart asked for at a new CPU speed (the Output tab's, after its
// dialog): the speed (0: none), and when.
static uint16_t cpuRestartMhz = 0;
static uint32_t cpuRestartAskedMs = 0;

// The Output tab's CPU speed. 240 <-> 160 retunes the PLL the Bluetooth
// radio runs from, so the clock is set at boot only: the choice is saved,
// and when it isn't the clock that runs, the player restarts at it, the
// idle power-off's orderly way: paused first (after the restart nothing
// plays by itself: the queue comes back stopped, as after any boot, at the
// second it paused at: the flush saves the resume point), the queue and its
// place flushed, the note for the next boot's toast, the
// headphones let go (a clean disconnect, no "lost" dialog). The speaker's
// amp is switched off too, the orderly way (its enable before its I2S, once
// the pause's fade has played out): esp_restart() doesn't reset the AXP192,
// so the amp would otherwise stay live while the reset and M5.begin()
// reconfigure its clock pins (a pop). stepCpuRestart() restarts once both
// are done, at most 3 s later. Not while a pairing is under way: the
// restart would drop it, maybe half-bonded (the UI says to wait).
bool MainUiHost::setCpuSpeed(uint16_t mhz) {
  if (cpuRestartMhz) {
    // (Another tap on the row in the restart's last 3 s.)
    Serial.printf("[power] CPU speed %u MHz: ignored, restarting at %u MHz already\n", (unsigned)mhz,
                  (unsigned)cpuRestartMhz);
    return false;
  }
  const bool restart = powerchoice::validCpuMhz(mhz) && mhz != PowerSettings::cpuBootMhz();
  if (restart && pairingUnderWay()) {
    Serial.printf("[power] CPU speed %u MHz: not now, a pairing is under way (nothing saved)\n", (unsigned)mhz);
    return false;
  }
  // Not while the library updates (its build or its save, or a compaction:
  // LibraryWrite): the queue's memory may be the build's, and the restart
  // would cut a save.
  if (restart && cardTasks && cardTasks->libraryWrite()) {
    Serial.printf("[power] CPU speed %u MHz: not now, the library is updating (nothing saved)\n", (unsigned)mhz);
    if (userInterface) userInterface->note(uistr::tr(uistr::S::library_updating_wait), 1500);
    return false;
  }
  const uint16_t before = powerSettings.cpuSaved();
  if (!powerSettings.saveCpu(mhz)) {
    Serial.printf("[power] CPU speed %u MHz: couldn't save it\n", (unsigned)mhz);
    return false;
  }
  if (!restart) {
    // (The console's Pcb had saved the other one since this boot.)
    Serial.printf("[power] CPU speed: %u -> %u MHz (saved): it runs at that already, no restart\n",
                  (unsigned)before, (unsigned)mhz);
    return false;
  }
  const bool paused = pauseIfPlaying();
  const bool amp = SpeakerSink::ampOn();
  Serial.printf("[power] CPU speed: %u -> %u MHz (saved): restarting%s; saving the queue, letting go of the "
                "headphones%s\n",
                (unsigned)before, (unsigned)mhz, paused ? " (paused first)" : "",
                amp ? ", the speaker's amp off" : "");
  queueStore.flushNow();
  if (cardTasks) cardTasks->flushNow();
  powerSettings.noteRestart(mhz);
  releaseHeadphones("[power] restarting");
  // Carried out by the speaker's pump once its fade has played out (as Pa0).
  if (amp) audio.speaker().requestAmp(SpeakerSink::Amp::Off);
  cpuRestartMhz = mhz;
  cpuRestartAskedMs = millis();
  return true;
}

// Every loop pass: the restart setCpuSpeed() asked for, once the headphones
// are gone and the speaker's amp is off (at most 3 s, as before the idle
// power-off). Never while the card's library is written (LibraryWrite: a
// compaction, which may start after the ask, or the update step from its
// fence to its save's end, which doesn't: stepCard()): that waits, however
// long, as the idle power-off does.
static void stepCpuRestart(uint32_t now) {
  if (!cpuRestartMhz) return;
  // (Until the disconnect is done: connected() drops as soon as it starts.)
  const bool linked = audio.bluetooth().linkUp();
  const bool amp = SpeakerSink::ampOn();
  const bool libraryWrite = cardTasks && cardTasks->libraryWrite();
  if (!powerchoice::cpuRestartDue(now, cpuRestartAskedMs, linked, amp, libraryWrite)) return;
  if (queueStore.busy()) queueStore.flushNow();  // an edit meanwhile (or the queue read back after an update step)
  Serial.printf("[power] restarting now at %u MHz (%s%s)\n", (unsigned)cpuRestartMhz,
                linked ? "the headphones still linked after 3 s" : "headphones let go",
                amp ? "; the speaker's amp still on after 3 s" : "");
  endInOrder("restart", [] {  // (the motor stopped; the open play, paused first: stopped)
    powerSettings.restart();  // (doesn't return)
  });
}

// ---- the format in the player (docs/HOST-STATUS.md, "@format") ----

// The format's question answered Format twice (ui/Ui::askFormat()): the
// card in the slot formatted at the next boot (storage/CardFormatter),
// before anything mounts it. The restart is the CPU speed's orderly one:
// paused first (nothing plays after it by itself), the queue and the card
// jobs' state saved, the headphones let go and the speaker's amp off, then
// stepFormatRestart() once they are (at most 3 s; never while the
// library's files are written), the settings saved and the play log
// flushed (restartNow()).
// Refused: the console's pretend card (uiF...: the card in the slot isn't
// the one on screen), a restart under way, no card answering, a card the
// boot couldn't hold to (no identity), a size FAT32 can't take; each
// said in the log, and to a computer that asked as its @err.
bool MainUiHost::formatCard(bool fromComputer) {
  auto refuse = [fromComputer](const char* why, const char* detail) {
    Serial.printf("[format] confirmed, but not now (%s): nothing formatted\n", why);
    if (fromComputer) Serial.printf("@err 4 format %s\n", detail);
    return false;
  };
  if (uiFake) return refuse("the console's pretend card state is up (uiF0 ends it)", "card");
  if (restartPending()) return refuse("a restart is under way", "busy");
  CachedDrive::Identity id;
  if (storage.onCard()) {
    if (sectordisk::guard().foreign) return refuse("another card is in the slot since the boot", "card");
    id = sectordisk::mountIdentity();
    if (!id.valid) return refuse("the mounted card's identity isn't kept (no sector cache)", "card");
  } else {
    if (!storage.cardAnswered()) return refuse("no card answered", "card");
    id = storage.unmountedIdentity();
  }
  const cardmkfs::Layout l = cardmkfs::plan(id.sectors);
  if (!l.ok()) return refuse(cardmkfs::text(l.why), cardmkfs::detail(l.why));
  const bool paused = pauseIfPlaying();
  const bool amp = SpeakerSink::ampOn();
  queueStore.flushNow();
  if (cardTasks) cardTasks->flushNow();
  releaseHeadphones("[format] restarting");
  if (amp) audio.speaker().requestAmp(SpeakerSink::Amp::Off);
  formatRestart.on = true;
  formatRestart.askedMs = millis();
  formatRestart.id = id;
  formatRestart.origin = fromComputer ? cardmkfs::Origin::Computer : cardmkfs::Origin::Screen;
  Serial.printf("@format 0\n");
  Serial.printf("[format] confirmed twice (%s): restarting to format the card (%lu sectors, %s, %.1f GB) at the "
                "boot%s\n",
                cardmkfs::originName(formatRestart.origin), static_cast<unsigned long>(id.sectors),
                storage.onCard() ? "mounted" : cardformat::name(storage.cardKind()), l.cardBytes() / 1e9,
                paused ? "; paused first" : "");
  return true;
}

void MainUiHost::formatDeclined(bool fromComputer, const char* how) {
  Serial.printf("[format] the question went (%s): nothing formatted\n", how);
  if (fromComputer) Serial.printf("@format no\n");
}

// Every loop pass: the format's restart, once the headphones are gone and
// the speaker's amp is off (at most 3 s), and the library's files aren't
// being written; the request goes into RTC memory just before it.
static void stepFormatRestart(uint32_t now) {
  if (!formatRestart.on) return;
  const bool linked = audio.bluetooth().linkUp();
  const bool amp = SpeakerSink::ampOn();
  const bool libraryWrite = cardTasks && cardTasks->libraryWrite();
  if (!powerchoice::cpuRestartDue(now, formatRestart.askedMs, linked, amp, libraryWrite)) return;
  if (queueStore.busy()) queueStore.flushNow();
  cardformatter::ask(formatRestart.id, formatRestart.origin);
  Serial.printf("[format] restarting now (%s%s)\n", linked ? "the headphones still linked after 3 s" : "headphones let go",
                amp ? "; the speaker's amp still on after 3 s" : "");
  haptics.stop();
  restartNow();  // (the card worker's step ends first, the settings and the play log saved; doesn't return)
}

// The boot's format, as it goes: the boot screen's bar.
static void formatProgress(uint8_t percent, void* ctx) {
  (void)ctx;
  bootScreen.formatting(percent);
}

// ---- a card swapped while on (docs/METADATA.md 3.8; storage/SectorDisk) ----

// The card jobs and the queue's saves held until the restart (restartAtMs):
// another card is in the slot, or the card came back with a job under way.
static bool cardHeld = false;
// The guard's restart for the same card back under a job, waiting for the queue's flush (lib/core
// RestartWait): the flush tried again on the saver's backoff, the restart once one works, or 30 s on.
static RestartWait restartWait;
// (Declared with the format's question, which a restart under way refuses. The guard's, waiting
// for the flush, has no restartAtMs yet: for up to 30 s it would otherwise be no restart at all.)
static bool restartPending() {
  return powerchoice::restartAsked(formatRestart.on, cpuRestartMhz, restartAtMs, restartWait.active());
}
// The card's breaker (lib/core CardBreaker): RTC slow memory, which outlives
// esp_restart(), not a power-on.
RTC_NOINIT_ATTR static cardbreaker::Word cardBreakerWord;
static bool heldByBreaker = false;

// Every pass while the guard's restart waits for the queue's flush (restartWait: the same card
// back with a job under way, its first flush failed): a flush again on the saver's backoff, the
// toast again if the restart comes after it has gone, the restart once a flush works or 30 s on.
// No flush can work while the card refuses every write (writes off, another card put in since)
// or while the queue is text in PSRAM behind an update step's fence: the restart then, as ever.
static bool flushCanWork(const sectordisk::Guard& g) { return !g.writesOff && !g.foreign && !queueStore.carrying(); }
static void stepRestartWait(const sectordisk::Guard& g) {
  const bool canFlush = flushCanWork(g);
  switch (restartWait.step(millis(), canFlush)) {
    case RestartWait::Do::Nothing:
      return;
    case RestartWait::Do::Flush: {
      const bool ok = queueStore.flushNow();  // (it says how that went)
      const uint32_t now = millis();
      restartWait.tried(now, ok, queueStore.retryWaitMs());
      const unsigned long secs = (now - restartWait.sinceMs()) / 1000;
      if (ok) {
        Serial.printf("[card] the queue saved %lu s after the card came back (flush %lu): restarting\n", secs,
                      (unsigned long)restartWait.tries());
      } else if (!restartWait.decided()) {
        Serial.printf("[card] the queue not saved yet (flush %lu): the restart waits; the next flush in %lu s\n",
                      (unsigned long)restartWait.tries(), (unsigned long)(restartWait.nextTryInMs(now) / 1000));
      }
      return;
    }
    case RestartWait::Do::Announce:
      if (userInterface) userInterface->note(uistr::tr(uistr::S::card_back), RestartWait::kToastMs);
      return;
    case RestartWait::Do::Restart:
      if (restartWait.flushed()) {
        // An edit or a move since the flush that worked: once more, nothing written when there's
        // none. Not if busy(): the saver notes changes in its loop() and flushNow() only, and
        // cardHeld holds its loop.
        queueStore.flushNow();
      } else {
        Serial.printf("[card] restarting with the queue unsaved after %lu flushes in %lu s%s: queue.txt keeps the "
                      "last one saved\n",
                      (unsigned long)restartWait.tries(), (unsigned long)((millis() - restartWait.sinceMs()) / 1000),
                      restartWait.cantFlush() ? " (no flush can work: the card refuses writes, or the queue is in PSRAM)"
                                              : "");
      }
      restartAtMs = millis();  // (restartNow(), at the loop's check)
      return;
  }
}

// Every loop pass, before the queue's save and the card jobs: what the SD
// wrapper's guard found at FatFs's remounts (the card pulled and put back,
// or another put in, while on; or FatFs's own remount after a status check
// the card failed twice). Another card: the jobs and the queue's saves
// held, "Another card: restarting", and the restart, whose boot reads that
// card's records, library and queue (FatFs refuses every write to it from
// the remount that found it: nothing of this session's reaches it; the
// Opus cache's save and a cover's card copy are refused there too). The
// same card: its records opened again and the jobs begun again (what was
// open is gone, and it may have been written elsewhere meanwhile;
// cardjobs::Jobs::begin() asks for this; the session's scan and update
// state kept: CardTasks::begin()), unless a job was under way (a step on
// the worker, a walk, a compaction, the update step): then the queue saved
// and a restart, which waits for a flush that works, at most 30 s
// (stepRestartWait(): the card can be silent again). Either restart waits for
// the worker's step under way (cardHeld hands no other) and holds the SPI bus
// (restartNow()). And the
// card's refused writes, as they come. A command with no answer that the
// card came back from at once isn't a remount at all (the look, METADATA.md
// 3.8): its line only. What still restarts is counted (the breaker, 3.8):
// two in a row and the next boot holds the card jobs.
static void stepCardGuard() {
  if (!sectordisk::installed()) return;
  const sectordisk::Guard g = sectordisk::guard();
  static uint32_t retriesSeen = 0, failsSeen = 0, remountsSeen = 0;
  if (g.writeRetries > retriesSeen || g.writeFails > failsSeen) {
    Serial.printf("[card] writes the card refused and took the second time: %lu; refused twice: %lu (since the boot "
                  "or gc)\n",
                  (unsigned long)g.writeRetries, (unsigned long)g.writeFails);
  }
  retriesSeen = g.writeRetries;  // (gc's reset brings them down: followed)
  failsSeen = g.writeFails;
  // A command with no answer, the card back at its init, the same card: a read asked once
  // more, and that read's error only when that fails too; nothing else (CachedDrive::
  // lookAfterFault(), afterRead()). One line in 5 s at most.
  static uint32_t keptSeen = 0, keptSaidMs = 0;
  if (g.kept != keptSeen && (keptSeen == 0 || millis() - keptSaidMs >= 5000)) {
    keptSeen = g.kept;
    keptSaidMs = millis();
    Serial.printf("[card] a command got no answer, and the card was back at once, the same card: %lu since the "
                  "boot, %lu of them reads that worked when asked once more; the last read or write that failed "
                  "at sector %lu\n",
                  (unsigned long)g.kept, (unsigned long)g.healed, (unsigned long)g.faultLba);
  }
  static bool writesOffSaid = false;
  if (g.writesOff && !writesOffSaid) {
    writesOffSaid = true;
    Serial.println("[card] writes kept failing (FatFs's FAT or a directory refused twice, or the card silent at 4 "
                   "writes): no more this session (the queue's saves and the card jobs fail, playing goes on); a "
                   "restart asks again");
  }
  static bool tooSilentSaid = false;
  if (g.tooSilent && !tooSilentSaid) {
    tooSilentSaid = true;
    Serial.println("[card] the card kept going silent: no covers from now on and, at the next remount, no card jobs, "
                   "Auto DJ index or waveform reads (playing goes on); a restart asks again");
  }
  // The card back: the queue's next save doesn't sit out the wait its failures built up.
  static uint32_t cardBacksSeen = 0;
  if (g.cardBacks != cardBacksSeen) {
    cardBacksSeen = g.cardBacks;
    queueStore.cardBack();
  }
  static bool calmed = false;
  // (Not while a restart the guard counted waits: it's counted, whenever it comes.)
  if (!calmed && !cardHeld && millis() >= cardbreaker::kCalmMs) {
    calmed = true;
    cardbreaker::clear(cardBreakerWord);
  }
  if (restartWait.active()) stepRestartWait(g);
  if (cardHeld) return;
  char id[112];
  if (g.foreign) {
    // An identity that couldn't be read says nothing of another card, and the next boot may
    // find the same. It counts; a boot already holding the jobs stays up, its writes refused.
    const bool unread = !g.known || !g.lastKnown;
    if (unread && heldByBreaker) {
      static bool said = false;
      if (!said) {
        Serial.println("[card] the card's identity couldn't be read at a remount: every write to it refused; no "
                       "restart (this boot holds the card jobs)");
      }
      said = true;
      return;
    }
    if (unread) {
      cardbreaker::noteRestart(cardBreakerWord);
    } else {
      cardbreaker::clear(cardBreakerWord);
    }
    cardHeld = true;
    // (The one that couldn't be read: the mount's, or then the last remount's.)
    sectordisk::identityText(id, sizeof(id), g.known);
    if (unread) {
      Serial.printf("[card] the card's identity couldn't be read at %s (%s): every write to it refused; the card jobs "
                    "and the queue's saves stop; restarting\n",
                    g.known ? "a remount" : "the mount", id);
    } else {
      Serial.printf("[card] ANOTHER CARD in the slot (FatFs mounted it again: %s): every write to it refused; the card "
                    "jobs and the queue's saves stop; restarting to use it\n",
                    id);
    }
    // (No word for an unread card: for a player with one card, "back" is the nearer.)
    if (userInterface) userInterface->note(uistr::tr(unread ? uistr::S::card_back : uistr::S::card_another), 3000);
    restartAtMs = millis() + 1200;  // the toast first
    return;
  }
  if (g.remounts == remountsSeen) return;
  remountsSeen = g.remounts;
  // The play log first, whatever follows (a restart's flush() included):
  // its cut-rename rule again, and before the boot's first slot its boot's
  // scan again (a file it held open is gone).
  playHistory.remounted();
  const bool active = cardTasks && cardTasks->active();
  if (!active) {
    Serial.println("[card] the card answered again (FatFs mounted it again: the same card)");
    return;
  }
  using Phase = librarytext::Status::Phase;
  const Phase phase = cardTasks->status().phase;
  if (cardTasks->worker().busy() || cardTasks->libraryWrite() || cardTasks->updating() || phase == Phase::Checking ||
      phase == Phase::Updating) {
    cardHeld = true;
    Serial.println("[card] the card answered again (the same card) with a card job under way: restarting");
    const bool flushed = queueStore.flushNow();  // (it says how that went)
    cardbreaker::noteRestart(cardBreakerWord);
    if (userInterface) userInterface->note(uistr::tr(uistr::S::card_back), RestartWait::kToastMs);
    // Flushed: the restart 1.2 s on, as ever. Not: it waits for a flush that works (stepRestartWait()).
    restartWait.begin(millis(), flushed, queueStore.retryWaitMs());
    if (!flushed && flushCanWork(g)) {
      Serial.printf("[card] the queue not saved: the restart waits for a flush that works, the next in %lu s, "
                    "at most %lu s\n",
                    (unsigned long)(restartWait.nextTryInMs(millis()) / 1000),
                    (unsigned long)(RestartWait::kMaxMs / 1000));
    }
    return;
  }
  const tagstore::TagStore::Opened o = library.store()->open();
  // (This open may be a remount itself: FatFs's first read-mode call once writes are off, its
  // write-mode calls having counted and mounted nothing. No job holds anything of it yet.)
  remountsSeen = sectordisk::guard().remounts;
  // A read the card failed at this open says nothing of the records: the jobs, started
  // on what it left, would replace them. Off until the next boot, which asks again (no
  // asking here: a card silent past its init makes the next call a remount, and the next
  // pass would ask again).
  if (o.readFailed) library.holdCardJobs("the card failed a read of the records when it answered again");
  // Read after read that left it silent, each a cut, and the jobs begin again at each: the
  // stop can't end that when the files move on (CachedDrive::tooSilent()).
  if (g.tooSilent) library.holdCardJobs("the card kept going silent: no card jobs this session");
  const bool begun = cardTasks->begin();
  Serial.printf("[card] the card answered again (the same card): its records opened again (D %s, %lu journal "
                "chunks), the card jobs %s%s\n",
                o.readFailed ? "unread" : library.store()->device().present ? "present" : "none", (unsigned long)o.chunks,
                begun ? "begun again" : "COULDN'T begin again",
                library.store()->tmpKept() ? "; tags.tmp KEPT: alone and unchecked (no PSRAM for its check)" : "");
}

// ---- Auto DJ (app/AutoDj; the engine design's 2.3, 3.2) ----

// The decoder fills the ring from empty after a start or a skip: flat out
// until it holds 500 ms (Core2AudioBackend's pacer), above the loop on its
// core. Auto DJ's due pick waits for that (autodj::Env::refilling: a pick
// timed across it measured the decoder, 108 ms on 2026-10-13), until the
// track's source has ended (one shorter than 500 ms: a jingle as the
// queue's last entry would end before the pick), and at most
// kRefillWaitMs after the start was seen (one that never fills: a file
// that didn't open). A gapless join is no start: nothing waits then.
static constexpr uint32_t kRefillWaitMs = 1500;
static bool decoderRefilling(uint32_t now) {
  static uint32_t seq = 0, seenMs = 0;
  const Core2AudioBackend::StartTiming t = audio.startTiming();
  if (t.seq != seq) {
    seq = t.seq;
    seenMs = now;
  }
  return t.ring500Ms < 0 && now - seenMs < kRefillWaitMs && !audio.heardSourceEnded();
}

// The library update's memory check (LibraryUpdate::setGiveBack()): a new
// track table that doesn't fit the largest free block while Auto DJ's join
// holds blocks at its top (AutoDjJoin's placement: those that fit no
// smaller free block): the join given back, PSRAM measured again. It joins
// again after the update's Live, or at once when the update waits for the
// next boot after all. (The listening stats hold nothing to give back: a
// fixed resident set in internal RAM; their boot's hold, the scan's blocks
// at PSRAM's top, ends before an update may begin, and where caps close the
// free block above them (fix A; its [listen] line says when not), nothing
// carved meanwhile pins the largest free block split after it,
// docs/LISTENING-STATS.md 5.14.)
static size_t autoDjGiveBack(void*, size_t* psramFree, size_t* psramLargest) {
  if (!autoDj) return 0;
  const size_t before = *psramLargest;
  const size_t given = autoDj->giveBack();
  if (!given) return 0;
  *psramFree = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
  *psramLargest = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
  Serial.printf("[dj] the library update's memory check: the join given back (%u B): PSRAM's largest free block %u B "
                "-> %u B (up to %u B: the join's blocks at its top); it joins again after the update\n",
                (unsigned)given, (unsigned)before, (unsigned)*psramLargest,
                (unsigned)(before + autoDj->joinTopBytes()));
  return given;
}

// The playlists' blocks (app/PlaylistStore: the list, a playlist, the
// picker's item, the last remove's Undo record), given back by the memory
// check (updateGiveBack()) and by the console's Yg, the same way. Their UI
// goes in the same pass (Ui::dropSearchPages()): the picker left without
// its item closed, a page or a view that showed a block read again (the
// Ui's news pass).
static size_t playlistsGiveBack(size_t* psramFree, size_t* psramLargest) {
  if (!playlistStore) return 0;
  const size_t before = *psramLargest;
  const size_t given = playlistStore->giveBack();
  if (!given) return 0;
  *psramFree = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
  *psramLargest = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
  Serial.printf("[lib] the library update's memory check: the playlists' blocks given back (%u B): PSRAM's largest "
                "free block %u B -> %u B\n",
                (unsigned)given, (unsigned)before, (unsigned)*psramLargest);
  return given;
}

// The memory check's give-back (setGiveBack()): what the step frees
// anyway, given back now so the largest free block shows what it will be.
// The Library's search's block first (Ui::giveSearchBack()): carved at the
// way in from the largest free block's low end, it splits that block
// (188,656 B at 21,889 items), and the fence closes it a moment later
// anyway; its pages go after the card tasks' pass (Ui::dropSearchPages()).
// Then the playlists' (the list, a playlist, the picker's item, the last
// remove's Undo record: app/PlaylistStore; their UI goes in the same pass,
// Ui::dropSearchPages(): the picker, the Ui's news pass), then Auto DJ's
// join, as before.
static size_t updateGiveBack(void* ctx, size_t* psramFree, size_t* psramLargest) {
  size_t given = 0;
  if (userInterface) {
    const size_t before = *psramLargest;
    given = userInterface->giveSearchBack();
    if (given) {
      *psramFree = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
      *psramLargest = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
      Serial.printf("[lib] the library update's memory check: the search's block given back (%u B): PSRAM's largest "
                    "free block %u B -> %u B\n",
                    (unsigned)given, (unsigned)before, (unsigned)*psramLargest);
    }
  }
  given += playlistsGiveBack(psramFree, psramLargest);
  return given + autoDjGiveBack(ctx, psramFree, psramLargest);
}

static AutoDj::Env autoDjEnv(uint32_t now) {
  AutoDj::Env e;
  e.nowMs = now;
  e.audioPlaying = audio.isPlaying();
  e.positionKnown = audio.positionKnown();
  e.trackSeq = audio.trackSeq();
  e.positionMs = audio.positionMs();
  e.cardHeld = cardHeld;
  e.restartSet = restartPending();
  e.sleepEndOfQueue = sleepTimer.running() && sleepTimer.choice() == SleepTimer::Choice::EndOfQueue;
  e.listMoving = userInterface && userInterface->listMoving();
  e.uiStarted = !userInterface || userInterface->started();
  e.refilling = decoderRefilling(now);
  // The listening stats' boot scan holds blocks (its ranges', its
  // overflow's), or an S2 ask its block (Hr, Hl, Hw, Hp): no join begins
  // around them (docs/LISTENING-STATS.md 5.14, 6.8's Block reason).
  e.statsHold = playHistory.statsScanHolds() || playHistory.listsHold();
  return e;
}

// Every loop pass, right after the card's guard (a remount is seen before
// any read of the index) and before the card's step (a pick lands before
// the update step can raise its fence in the same pass; its owed() holds
// that fence while the index joins): a remount, a try at opening the index that
// is due, a slice of the join, the trigger and a pick (or a slot read ahead), a
// long D command's step.
static void stepAutoDj(uint32_t now) {
  if (!autoDj) return;
  autoDj->step(autoDjEnv(now));
  // Its pick took the listener's undo: an Undo toast still up goes.
  if (autoDj->takeUndoDropped() && userInterface) userInterface->queueUndoDropped();
  // What it has to say on the screen (a cued pick, the failure pause, a
  // seed with no neighbours, picks at random; a mood filter's few tracks,
  // a pick that plays once, no close match): a toast, with the count of
  // the tracks that fit as it is now.
  const uint8_t news = autoDj->takeNews();
  if (news && userInterface) {
    autodjview::State v;
    autoDj->view(&v);
    userInterface->autoDjNews(news, autodjview::fewCount(v));
  }
}

// The listening stats' S2 asks (app/StatsLists: Hl, Hw): the walk's slices,
// right after Auto DJ's step (docs/LISTENING-STATS.md 6.2: never in a pass
// the join works, up to 8 ms a pass; the loop's idle wait short meanwhile).
// S3a's visit asks walk up to 4 ms a pass while lit, none in a pass that
// handled input (`input`: this pass's), and S2's way in the dark (9.7, 7.10).
static void stepStatsMap(uint32_t now, bool input) {
  StatsLists* lists = playHistory.statsLists();
  if (!lists || !lists->walking()) return;
  StatsLists::Gates g = playHistory.listsGates(now, cardHeld);
  g.uiStarted = !userInterface || userInterface->started();
  g.listMoving = userInterface && userInterface->listMoving();
  g.lit = userInterface && userInterface->coversAllowed();
  g.input = input;
  lists->stepMap(g);
}

// ---- the card worker (docs/METADATA.md 3.3.4, 3.4.2) ----

// The library update's fence goes up (3.4.2, steps 1-3; Do::Fence): the
// queue as it is now kept for what the loop shows and decides (Frozen),
// queue.txt flushed and the queue's memory given to the build (the player
// fenced: it reads neither the queue nor the catalog, and pause and resume
// still act), the playing track's names kept for Now Playing and the index
// hidden (Library::index() nullptr, the catalog without one), Thumbs'
// pools given back; then the old index is cleared (CardTasks::fenceUp():
// LibraryUpdate::fencedUp()), and only then the UI's lists go to their
// "Updating" line (they count their rows from Library::index(), nullptr
// from fenceUp(): before it they'd keep the old index's rows, blank).
// False: the queue can't be carried (no PSRAM for the carry; or the card
// refused queue.txt and its text in PSRAM, held through the build, would
// take more than the memory check had to spare): nothing done (the step
// defers).
static uint32_t fencePsramBefore = 0;
static bool fenceLowWindow = false;  // diag's low window runs (the fence's own lowest)
static bool enterFence() {
  const int32_t cur = queue.current();
  Frozen f;
  f.on = true;
  f.current = cur;
  f.trackId = queue.currentTrack();
  f.currentKey = queue.currentKey();
  f.size = queue.size();
  f.upNext = queue.upNext();
  f.contentVersion = queue.contentVersion();
  f.positionVersion = queue.positionVersion();
  if (cur >= 0) {
    f.lastOfQueue = SleepTimer::lastOfQueue(cur, queue.size(), player.repeat() == PlaybackController::Repeat::One);
    f.lastOfAlbum = f.lastOfQueue || SleepTimer::albumEndsBetween(library.index(), queue.currentTrack(),
                                                                  queue.trackAt(static_cast<uint32_t>(cur) + 1));
  }
  const LibraryIndex* index = library.index();
  f.libraryTracks = index && index->ready() ? index->trackCount() : 0;
  fencePsramBefore = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
  // Auto DJ's DJ marks: their positions while the queue is here.
  if (autoDj) autoDj->beforeFence();
  // 1. queue.txt is the queue; its memory the build's.
  if (!queueStore.remapBegin(library.update()->spare())) return false;
  frozen = f;
  // 2. The readers: the names kept, the index hidden.
  library.fence(f.trackId);
  if (userInterface) userInterface->thumbs().lend();  // 3. Thumbs' pools (about 315 KB)
  // Auto DJ's join (its maps hold the old index's ids; a join under way
  // reads it): given back before the index goes (counted in the memory
  // check's alsoFreed); it joins again after the fence.
  const size_t djFreed = autoDj ? autoDj->fence() : 0;
  // An S2 ask's block (the lists' ids are the old index's): never held here
  // (the update waits for it in Asked: statsWait), so this is the guard;
  // given back, the ask begins again after the Live. And the stats pages'
  // snapshot (S3a: its ids are the old index's), released here: the Dance
  // tab's block, lent, so no heap bytes (none in the memory check's
  // alsoFreed, none in the count this returns).
  StatsLists* lists = playHistory.statsLists();
  const size_t listsFreed = lists ? lists->drop() : 0;
  // 3. The old index (and the scan's memory); then the UI, which sees none.
  cardTasks->fenceUp();
  // The fence's own lowest PSRAM free (leaveFence()'s "lowest", the
  // since-boot one beside it), from here: the IDF's window starts at the
  // free of the moment, so begun before the frees above it would give their
  // level (the "before" figure, often under the build's own low), not the
  // build's margin (3.5; the r3 review). The 2026-10-09 run's line gave
  // only the since-boot lowest, 0 B from a moment outside the fence.
  fenceLowWindow = diag::beginLowWindow();
  // A remove's Undo record (its block: the memory check counted it in alsoFreed; after the build its
  // ids would be another index's anyway).
  if (playlistStore) playlistStore->fenced();
  if (userInterface) userInterface->libraryUpdating();
  char listsText[80] = "";
  if (listsFreed)
    snprintf(listsText, sizeof(listsText), ", the listening stats %u B (an ask's block)", (unsigned)listsFreed);
  Serial.printf("[lib] the update step (%s): the fence is up; the build on the card worker (the loop goes on); PSRAM "
                "free %u B before, %u B now (Auto DJ's join gave back %u B%s)\n",
                library.update()->why(), (unsigned)fencePsramBefore,
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), (unsigned)djFreed, listsText);
  return true;
}

// The fence comes down (3.4.2, step 5; Do::Live): the index back for the
// readers, queue.txt read back with the new ids (the player told: a track
// that ended behind the fence starts nothing), the lengths learned
// forgotten (new ids), Thumbs' pools back, the UI's ids stale; then the
// save on the worker (CardTasks::live(): LibraryUpdate::lived()).
static void leaveFence() {
  const LibraryUpdate::Step& s = library.update()->last();
  const uint32_t fenceLow = diag::endLowWindow();
  // Beside it, the running player's lowest (since setup()'s end: PSRAM's
  // since-boot lowest is the init's 0 B, diag::restartLows()).
  const uint32_t runLow = diag::lowest(MALLOC_CAP_SPIRAM);
  char lowest[96];
  if (fenceLowWindow) {
    snprintf(lowest, sizeof(lowest), "%u B during the fence (%u B since the player started)", (unsigned)fenceLow,
             (unsigned)runLow);
  } else {
    snprintf(lowest, sizeof(lowest), "%u B since the player started (no window)", (unsigned)runLow);
  }
  fenceLowWindow = false;
  library.unfence();
  frozen = Frozen{};
  // The jobs start over with the new index, the index readable again
  // (LibraryUpdate::lived()), "Library updated"; the save next.
  cardTasks->live();
  // The same entry under a new key (the read back's): its time stays known
  // (the sleep timer's, the next update step's safe point).
  if (queueStore.remapFinish(s.built)) sleepEntry.rekey(queue.currentKey());
  // Auto DJ: its DJ marks and its place in the queue under the new keys;
  // the join again on the new index (its next steps).
  if (autoDj) autoDj->live(s.built, s.reloaded);
  const LibraryIndex* index = library.index();
  durations.reset(index && index->ready() ? index->trackCount() : 0);
  if (userInterface) {
    userInterface->thumbs().restore();
    userInterface->libraryChanged();  // every index id changed
  }
  Serial.printf("[lib] the update step: %s in %.0f ms on the card worker (the loop live; the fence up %lu ms); PSRAM "
                "free %u B before, %u B after, lowest %s\n",
                s.built      ? (s.walked ? "walked /music" : "built")
                : s.reloaded ? "FAILED (a read of the card's records failed: the last library.idx loaded again)"
                : s.cardGone ? "FAILED (the card's records didn't open, or a read failed: the card pulled?)"
                             : "FAILED (out of PSRAM)",
                s.buildMs, (unsigned long)s.fenceMs, (unsigned)fencePsramBefore,
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), lowest);
  if (s.built && !s.walked) {
    const LibraryBuilder::Result& r = s.build;
    Serial.printf("[lib] built from the records: %lu tracks, %lu from the transfer's, %lu from the device's, %lu by "
                  "their paths (%lu for the scan)%s%s; peak %u B of PSRAM\n",
                  (unsigned long)(index ? index->trackCount() : 0), (unsigned long)r.fromTransfer,
                  (unsigned long)r.fromDevice, (unsigned long)r.fromPath, (unsigned long)r.pending,
                  r.restarted ? "; restarted without a file that failed its checks" : "",
                  library.transferBad() ? "; T left out" : "", (unsigned)(index ? index->memory().buildPeak : 0));
  }
  if (s.built && s.journalsLeft) {
    Serial.println("[lib] the journals couldn't be compacted first: built from tags.bin alone");
  }
}

// The loop's one rule for its own card writes (lib/core PlayLog's
// WriteGate), asked once a pass, after the player's update() (a join taken
// first), and its word given to each of them: the play log's slot and the
// listening stats' saves (stepPlays()), the queue's file (QueueStore), the
// Opus open cache (the audio backend's loop()). Never in the gapless window
// or a start's refill (the card's other reader is the decoder), nor while a
// list moves or a finger is on the glass (a write holds the loop, which
// draws the list's frames and answers the finger). Until this the play log
// alone waited: the queue's file was written 2 s after an edit and the Opus
// cache 3 s after an open, whatever the list did.
struct LoopWrites {
  playlog::WriteGate::In in;
  playlog::WriteGate::Wait wait = playlog::WriteGate::Wait::None;
};
// (The one gate: it was the play log's own, in PlayHistory.)
static playlog::WriteGate loopGate;
static LoopWrites loopWrites(uint32_t now) {
  LoopWrites w;
  playlog::WriteGate::In& in = w.in;
  in.nowMs = now;
  in.playing = player.state() == PlayState::Playing;
  in.ringMs = audio.bufferedMsNow();
  in.ringCapacityMs = audio.ringCapacityMs();
  in.underruns = audio.underrunsNow();
  in.trackSeq = audio.trackSeq();
  in.seeking = !audio.positionKnown();
  in.decoderAtEnd = in.playing && audio.heardSourceEnded();
  in.trackLeftMs = trackLeftMs();
  // (As the last pass's Ui::loop() left it: this pass's comes after.)
  in.listMoving = userInterface && userInterface->listMoving();
  // (This pass's: the touch is read at its top.)
  in.fingerDown = input.touching();
  w.wait = loopGate.update(in);  // (every pass: it follows the starts)
  return w;
}
// What that word holds of the queue's file: a list or a finger however
// long, the audio's moments until the file is too far behind (QueueSaver).
static QueueSaver::Hold queueHold(playlog::WriteGate::Wait w) {
  if (w == playlog::WriteGate::Wait::None) return QueueSaver::Hold::None;
  return playlog::WriteGate::forScreen(w) ? QueueSaver::Hold::Screen : QueueSaver::Hold::Audio;
}

// Every loop pass: the play log's look at the backend, then a piece of its
// boot's scan or one play's slot when the loop's rule for its card writes
// lets it (`writes`: loopWrites()). Never while the
// card is held for the guard's restart, nor (PlayHistory's own look at the
// guard) while it is out of the slot or refuses every write: the plays
// wait for the remount, or the end's flush. `input`: this pass's (the
// listening stats' visit asks take no turn in it: StatsLists).
static void stepPlays(bool input, const LoopWrites& writes) {
  PlayHistory::Look look;
  look.input = input;
  look.state = player.state();
  look.positionMs = audio.positionMs();
  look.positionKnown = audio.positionKnown();
  look.durationMs = audio.durationMs();
  look.restartAsked = restartPending();
  look.lit = userInterface && userInterface->coversAllowed();
  playHistory.loop(look, writes.in, writes.wait, cardHeld);
}

// The stats pages' calls that read the card's hold (MainUiHost's, declared
// with it: cardHeld comes after it). The card's word as the play log's own
// pass gives it (stepPlays()), so a page's No card and an ask's drop agree.
bool MainUiHost::statsAsk(statsview::UiAsk a) { return playHistory.statsAsk(a, cardHeld); }
void MainUiHost::statsLifetime(statsview::Lifetime& out) { playHistory.statsLifetime(out, cardHeld); }

// The playlists' calls that ask the card (MainUiHost's, declared with it): refused while the
// card is held (another card in the slot, the guard's restart under way).
const playlist::Catalogue* MainUiHost::playlistsList(const char* why) {
  return playlistStore ? playlistStore->list(why, cardHeld) : nullptr;
}
bool MainUiHost::playlistsCount(uint32_t* n) { return playlistStore && playlistStore->count(n, cardHeld); }
playlist::Opened MainUiHost::playlistOpen(uint32_t id) {
  return playlistStore ? playlistStore->open(id, cardHeld) : playlist::Opened::NoStore;
}
playlist::Made MainUiHost::playlistCreate(const char* name, bool fromStash) {
  if (playlistStore) return playlistStore->create(name, fromStash, cardHeld);
  playlist::Made m;
  m.what = playlist::Made::What::NoStore;
  return m;
}
playlist::Added MainUiHost::playlistAdd(uint32_t id) {
  // (No store: the default's NoStore. Either made in place: no copy of the 120 B in this frame.)
  return playlistStore ? playlistStore->add(id, cardHeld) : UiHost::playlistAdd(id);
}
// (No store: the defaults' NoStore. Each result made in place: no copy of it in these frames.)
playlist::Edited MainUiHost::playlistRemove(uint32_t id, const BitSet& ticks) {
  return playlistStore ? playlistStore->remove(id, ticks, cardHeld) : UiHost::playlistRemove(id, ticks);
}
playlist::Edited MainUiHost::playlistMove(uint32_t id, BitSet& ticks, bool up) {
  return playlistStore ? playlistStore->move(id, ticks, up, cardHeld) : UiHost::playlistMove(id, ticks, up);
}
playlist::Edited MainUiHost::playlistRename(uint32_t id, const char* name) {
  return playlistStore ? playlistStore->rename(id, name, cardHeld) : UiHost::playlistRename(id, name);
}
playlist::Edited MainUiHost::playlistDelete(uint32_t id) {
  return playlistStore ? playlistStore->erase(id, cardHeld) : UiHost::playlistDelete(id);
}
playlist::Undid MainUiHost::playlistUndo(uint32_t id) {
  return playlistStore ? playlistStore->undo(id, cardHeld) : playlist::Undid::NoStore;
}

// The console's Y (app/SerialConsole.h lists the forms). Yg, Yn and Ya are here: Yg is the
// memory check's own give-back (playlistsGiveBack(), as updateGiveBack() calls it) and then the
// UI's hook of the same pass (Ui::dropSearchPages(): the shown page reads anew, the playlist
// picker left without its item closes), so a trial runs the real path, which a plain gb of the
// same library never reaches (the give-back runs only when the new track table alone is short);
// Yn and Ya read the queue (the store stays queue-free). The rest is the store's (Yu, Yx, Ym, Yr,
// Yd among it: Yd needs no queue).
static void playlistsCommand(const char* a) {
  if (!playlistStore) {
    Serial.println("[playlist] no store (no PSRAM at boot)");
    return;
  }
  if (a[0] == 'g' && !a[1]) {
    size_t freeB = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    size_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
    if (!playlistsGiveBack(&freeB, &largest)) Serial.println("[playlist] Yg: nothing held");
    if (userInterface) userInterface->dropSearchPages();  // (the same pass's UI hook, as stepCard()'s)
    return;
  }
  if (a[0] == 'n') {
    // Yn<name>: the whole queue's tracks through the store's one stash slot, which an open
    // playlist picker holds (its item): refused then (it would take the picker's tracks).
    if (playlistStore->stashed()) {
      Serial.println("[playlist] not made from the console: a picker is open (a stash is held)");
      return;
    }
    if (waitsForLibrary("Yn")) return;  // (the queue's memory is the build's)
    const uint32_t n = queue.size();
    if (!n) {
      Serial.println("[playlist] Yn: the queue is empty (Ye<name>: a new empty playlist)");
      return;
    }
    const char* name = a + 1;
    while (*name == ' ') ++name;
    if (uint32_t* ids = playlistStore->stash(n, n, "the console's Yn")) {  // (none: create() says why, NoStash)
      for (uint32_t p = 0; p < n; ++p) ids[p] = queue.trackAt(p);
    }
    playlistStore->create(name, true, cardHeld);  // (its line)
    playlistStore->dropStash("the console's Yn");  // always: a refused create leaves none behind
    return;
  }
  // Ya<8 hex>: the whole queue (its first 5,000) added to that playlist, through the same slot and
  // refused the same way; the add's Undo is kept (Yu). Exactly 9 characters: Y and 8 hex digits
  // that begin with "a" is one file's dump (the store's Y<8 hex>).
  if (a[0] == 'a' && std::strlen(a) == 9) {
    uint32_t id = 0;
    if (!PlaylistStore::hexId(a + 1, &id)) {
      Serial.println("[playlist] Ya<8 hex>: a playlist's id (Y lists them)");
      return;
    }
    if (playlistStore->stashed()) {
      Serial.println("[playlist] not added from the console: a picker is open (a stash is held)");
      return;
    }
    if (waitsForLibrary("Ya")) return;  // (the queue's memory is the build's)
    const uint32_t n = queue.size();
    if (!n) {
      Serial.println("[playlist] Ya: the queue is empty");
      return;
    }
    const uint32_t k = n < playlist::kMaxTracks ? n : playlist::kMaxTracks;
    if (uint32_t* ids = playlistStore->stash(k, n, "the console's Ya")) {  // (none: add() says why, NoStash)
      for (uint32_t p = 0; p < k; ++p) ids[p] = queue.trackAt(p);
    }
    playlistStore->add(id, cardHeld);              // (its line)
    playlistStore->dropStash("the console's Ya");  // always: a refused add leaves none behind
    return;
  }
  playlistStore->command(a, cardHeld);
}

// Every loop pass, after the UI's (its covers taken in, its list's motion
// known): what the card worker does next (ScanScheduler's inputs, as
// METADATA.md 3.3.9 maps them; the update step's, LibraryUpdate's), the
// update step's fence when it is due, the toasts.
static void stepCard(uint32_t now, bool input) {
  if (!cardTasks) return;
  ScanScheduler::In in;
  in.nowMs = now;
  in.listMoving = userInterface && userInterface->listMoving();
  // A list moving counts as input too: the walk, the scan and a compaction
  // then wait ScanScheduler::Config::inputQuietMs after a fling comes to
  // rest, so a listener flicking through a long list doesn't get a slice
  // of the card between flicks (a cover isn't held by that wait).
  in.input = input || in.listMoving;
  in.playing = player.state() == PlayState::Playing;
  in.ringMs = audio.bufferedMsNow();
  in.ringCapacityMs = audio.ringCapacityMs();
  in.underruns = audio.underrunsNow();
  in.decodePassUs = audio.takePassPeakUs();
  in.decoderAtEnd = in.playing && audio.heardSourceEnded();
  in.trackSeq = audio.trackSeq();
  in.seeking = !audio.positionKnown();  // a start not taken up yet (a seek's, a skip's)
  in.seekSeq = player.seeks();
  BtSink& bt = audio.bluetooth();
  in.btSetup = pairingUnderWay() || bt.link().phase == BtLink::Phase::Paging;
  // The link and its events in one read (BtSink counts them as they
  // happen, odd while up): a drop and a relink between two passes still
  // show. A link holds the background work until its AVRCP is up (capped),
  // and 3 s after: Bluedroid's AVRCP set-up, 3.5 s after A2DP opens,
  // otherwise lands on the walk's worker (ScanScheduler.h, "The wait for
  // AVRCP"). Before the link, the headphones' radio link being set up holds
  // it too (capped), as the set-up and the walk's worker together went
  // under G5's floor (ScanScheduler.h, "The radio link's set-up"): the
  // set-up and its events in one read, before the link's (BtSink counts the
  // link's rise before the set-up's end, so this pass sees one or the
  // other).
  const uint32_t linkSetups = bt.linkSetups();
  in.btLinkSetup = (linkSetups & 1u) != 0;
  in.btLinkSetupSeq = linkSetups;
  const uint32_t linkEvents = bt.linkEvents();
  const bool linked = (linkEvents & 1u) != 0;
  in.btSeq = linkEvents;
  in.btLinked = linked;
  in.btControlUp = linked && bt.avrcpUp();
  in.usb = screen.externalPower();
  in.battery = uiHost.batteryRaw;
  CardTasks::Sources src;
  const uint32_t t = queue.currentTrack();
  src.playing = t != QueueModel::kNone && !TrackCatalog::isBuiltin(t) ? t : LibraryIndex::kNone;
  src.queue = &queue;
  if (userInterface) src.shown = userInterface->shownTracks();
  // The update step's safe point (3.4.2: nothing plays, or the heard track
  // has 20 s left and no seek came in the last 2 s; a play waiting for the
  // headphones isn't one) and what it frees besides the index.
  CardTasks::UpdateEnv env;
  env.playing = player.state() == PlayState::Playing;
  // (A restart asked, whichever: not a safe point either. Its pause would
  // make one, and the restart would then wait for the whole build it let
  // start, or cut it: restartNow() waits for the worker's step 5 s at most.)
  env.waiting = player.state() == PlayState::Waiting || restartPending();
  env.trackLeftMs = trackLeftMs();
  env.seekSeq = player.seeks();
  env.alsoFreed = queue.memoryBytes() + queueStore.savingBytes() +
                  (userInterface ? userInterface->thumbs().poolBytes() : 0) + (autoDj ? autoDj->fenceBytes() : 0) +
                  playHistory.statsHeldBytes() +
                  // (The Library's search's block: the fence closes it, Ui::libraryUpdating().)
                  (userInterface ? userInterface->search().bytes() : 0) +
                  // (The playlists' blocks: the fence's resetLibraryTab() gives the view's and a
                  // page's back, its closeModal() the name pad's list, and the picker it pops
                  // its item; and the last remove's Undo record, dropped at the fence
                  // (PlaylistStore::fenced()).)
                  (playlistStore ? playlistStore->heldBytes() : 0);
  // (An S2 ask's block isn't in it: the step waits for it, statsWait below.
  // The stats pages' snapshot's heap bytes are, which are none: it sits in
  // the Dance tab's block, lent; the fence releases it, StatsLists::drop().)
  // A pick owed while Auto DJ's index joins: no fence until it lands
  // (autodj::decide(), this pass's: stepAutoDj() ran before).
  env.autoDjOwed = autoDj && autoDj->owed();
  // The listening stats' boot scan holds blocks across passes (its ranges'
  // block, its overflow's chunks until its save lands): no memory check or
  // fence until it gives them back, so they are never held across a build
  // (docs/LISTENING-STATS.md 5.14; the scan's first piece waits for an asked
  // update instead: never both).
  // An S2 ask's block (Hr, Hl, Hw, Hp: a second or two) the same: never in
  // the memory check, never across a build.
  env.statsWait = playHistory.statsScanHolds() || playHistory.listsHold();
  cardTasks->loop(in, src, userInterface ? &userInterface->thumbs() : nullptr,
                  userInterface ? &userInterface->waves() : nullptr, playHistory.statsLists(),
                  userInterface && userInterface->coversAllowed(), env);
  switch (cardTasks->takeAct()) {
    case LibraryUpdate::Do::Fence:
      if (!enterFence()) {
        // (No PSRAM for the carry: the step can't start; it waits for the
        // next boot, as a short PSRAM would.)
        library.update()->cantFence();
      }
      break;
    case LibraryUpdate::Do::Live: leaveFence(); break;
    case LibraryUpdate::Do::Deferred: {
      char why[160];
      library.deferralWhy(why, sizeof(why));
      const LibraryUpdate::Step& s = library.update()->last();
      Serial.printf("[lib] the update step waits for the next boot (%s)%s\n", why,
                    s.markerWritten   ? ""
                    : s.markerSkipped ? "; no marker: this boot's own build ran out of PSRAM too (the library "
                                        "stays as it is)"
                                      : "; the marker COULDN'T be written");
      break;
    }
    case LibraryUpdate::Do::Failed:
      Serial.println("[lib] the update step: the card doesn't answer (/music, or its records: the card pulled?): the "
                     "library stays as it was");
      break;
    case LibraryUpdate::Do::Saved: {
      const LibraryUpdate::Step& s = library.update()->last();
      if (s.built) {
        Serial.printf("[lib] the update step: library.idx %s in %.0f ms on the card worker%s%s\n",
                      s.saved ? "saved" : "COULDN'T be saved (the next boot builds again)", s.saveMs,
                      s.saved && s.readErrors ? " (a read of T failed: saved as records left out, rebuilt at the "
                                                "next boot's scan's end)"
                                              : "",
                      s.markerRemoved ? "; the build-at-boot marker removed" : "");
      }
      break;
    }
    default: break;
  }
  // The memory check gave the search's block back (updateGiveBack()): its
  // pages go now, outside the card tasks' pass (a fence just made did it:
  // nothing left; the search open, or no pages: a test and nothing more).
  if (userInterface) userInterface->dropSearchPages();
  char toast[64];
  if (cardTasks->takeToast(toast, sizeof(toast))) {
    Serial.printf("[card] toast: %s\n", toast);
    if (userInterface) userInterface->note(toast, 3000);
  }
}

// NVS (Preferences: the settings, the touch calibration, the Bluetooth
// pairing and bond, the resume point) must work before the first read, the
// boot clock's. initArduino() erases and retries it only for NO_FREE_PAGES
// and NEW_VERSION_FOUND. Foreign bytes in the region (a unit moved to this
// flash layout, where NVS sits on old LittleFS blocks) are normally no
// problem: NVS treats them as corrupt pages and erases each before use. This
// is the net for anything else, which would otherwise leave every
// Preferences call failing, silently, until the flash is erased. A second
// nvs_flash_init() is ESP_OK at once when the first worked (Preferences
// calls it on every labelled begin()). Out of memory or no partition: no
// erase, nothing unreadable to fix. Logged once Serial is up.
static esp_err_t nvsBootErr = ESP_OK;    // the first init's failure, if any
static esp_err_t nvsRetryErr = ESP_OK;   // after the erase
static bool nvsErased = false;

static void ensureNvs() {
  nvsBootErr = nvs_flash_init();
  if (nvsBootErr == ESP_OK || nvsBootErr == ESP_ERR_NO_MEM || nvsBootErr == ESP_ERR_NOT_FOUND) return;
  nvsRetryErr = nvs_flash_erase();
  if (nvsRetryErr != ESP_OK) return;
  nvsErased = true;
  nvsRetryErr = nvs_flash_init();
}

static void logNvs() {
  if (nvsBootErr == ESP_OK) return;
  if (nvsErased && nvsRetryErr == ESP_OK) {
    Serial.printf("[nvs] %s: erased, now ok (the settings, calibration and pairing start over)\n",
                  esp_err_to_name(nvsBootErr));
  } else if (nvsErased) {
    Serial.printf("[nvs] FAILED: %s, and %s after an erase: settings won't be saved\n",
                  esp_err_to_name(nvsBootErr), esp_err_to_name(nvsRetryErr));
  } else {
    Serial.printf("[nvs] FAILED: %s (%s%s): settings won't be saved\n", esp_err_to_name(nvsBootErr),
                  nvsRetryErr == ESP_OK ? "not erased: it wouldn't help" : "the erase failed: ",
                  nvsRetryErr == ESP_OK ? "" : esp_err_to_name(nvsRetryErr));
  }
}

// The libraries' log lines (log_w()/log_e(), and ESP_LOGW/ESP_LOGE in
// Arduino code, which the core turns into those: ESP32-A2DP's connect_to(),
// the SD driver, Preferences) go out through the ROM's printf, straight
// into the UART's FIFO, and then the Arduino core spins, with no yield,
// until the line is idle. The console prints through the UART driver, so
// during a long list printed in one go (ql, l) the line never goes idle: on
// 2026-10-11 a page of the headphones during ql held Bluetooth's task on
// CPU 0 in that spin past 5 s, and the task watchdog reset the board. With
// the core's debug UART off, log lines skip the spin;
// turning it off also unhooks the ROM printf's output, so put back the
// ROM's own UART writer, the one the IDF installed at boot and every line
// went through until now (in ROM: fine with the flash cache off, no IRAM).
// The lines come out byte for byte as before; each character still waits
// for room in the FIFO (87 us at 115200 under a flood), never for the line.
// After M5.begin(): setDebugOutput() does nothing before Serial starts.
// Nothing turns it on again (Serial.begin() leaves it; Serial.end() resets
// it only while it is Serial's). docs/ARCHITECTURE.md, Tasks and cores.
static void stopLogLineWait() {
  Serial.setDebugOutput(false);
  esp_rom_install_uart_printf();
}

// The build leaves the rev-1 PSRAM cache workaround out of the code it
// compiles (tools/no_psram_fix.py, docs/ENERGY.md section 5, P3a), which is
// safe only from revision 3 (every Core2 is an ESP32-D0WDQ6-V3), and the
// shipped sdkconfig doesn't refuse an older chip. So on one, say so on the
// console and the screen and stop, before anything here uses PSRAM.
static void haltOnOldChip() {
  esp_chip_info_t chip;
  esp_chip_info(&chip);
  if (chiprev::supported(chip.revision)) return;
  char rev[8];
  chiprev::text(chip.revision, rev, sizeof(rev));
  char line[96];
  snprintf(line, sizeof(line), "this ESP32 is revision %s; this firmware needs revision 3 or later", rev);
  auto cfg = M5.config();
  cfg.serial_baudrate = 115200;
  cfg.internal_mic = false;
  cfg.output_power = false;
  M5.begin(cfg);
  M5.Display.setBrightness(128);
  M5.Display.fillScreen(TFT_BLACK);
  M5.Display.setTextColor(TFT_WHITE, TFT_BLACK);
  M5.Display.setTextSize(2);
  M5.Display.setCursor(0, 8);
  M5.Display.println(line);
  for (;;) {
    Serial.printf("[boot] %s\n", line);  // again every 5 s, for a console opened later
    delay(5000);
  }
}

// malloc() tries internal RAM first up to this many bytes and PSRAM first
// above it, each falling back to the other (heap_caps.c
// heap_caps_malloc_default(); new, calloc and realloc too). The Arduino core
// sets CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL, 4096, before setup()
// (esp32-hal-psram.c psramAddToHeap()); one less puts every malloc of
// exactly 4,096 B in PSRAM: the stdio buffer Arduino's VFS gives every File
// (vfs_api.cpp: setvbuf(4096) on the card, FatFs's st_blksize being 0; the
// flash library's LittleFS gives 4,096 as its st_blksize), so the playing
// file's, the queue's save's, library.idx's and the Opus cache's; and the
// response list of each of Bluedroid's SDP searches
// (SDP_MAX_LIST_BYTE_COUNT, sdp_discovery.c: the link's, AVRCP's 3.5 s
// after it, a pairing's). Both can be live at the boot's lowest internal
// RAM (by code: the play file's 4 KB under the walk, AVRCP's set-up;
// docs/OPUS.md 2.1, "G5 since the card worker"). The exact-4,096 B
// allocations of everything the image links were audited
// (docs/ARCHITECTURE.md, Build notes): each is a buffer only tasks read and
// write, with the cache on; a task stack, a DMA buffer or what an IRAM
// interrupt touches asks for internal RAM by its caps, which this limit
// doesn't touch. IDF allows the limit anywhere from 0 (its default is
// 16,384). Only where the core set its own (malloc may use PSRAM, and no
// IRAM interrupt mallocs: CONFIG_ARDUINO_ISR_IRAM leaves malloc internal on
// purpose), and only with PSRAM in the heap; a framework whose limit isn't
// 4,096 stops the build, as its allocations between the two were never
// audited.
#if CONFIG_SPIRAM_USE_MALLOC && !CONFIG_ARDUINO_ISR_IRAM
static_assert(CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL == 4096,
              "the framework's malloc limit changed: audit kMallocInternalMax again (ARCHITECTURE.md, Build notes)");
#endif
constexpr size_t kMallocInternalMax = 4095;
static bool mallocLimitSet = false;  // kMallocInternalMax is malloc's limit (the [heap] line)

// The speaker path's tasks against the priority the loop holds for a list's
// frames (ui/PanelScan.h), which a moving list keeps from frame to frame
// while a track plays: a task of that path under it is held off for as long
// as a finger flings a list about, and M5.Speaker's has only the I2S's 46 ms
// of DMA to live on (audio/SpeakerSink.h has what that sounded like, and the
// figures). Neither file sees the other's constant: this one sees both.
static_assert(SpeakerSink::kMixerPriority > ui::kHoldPriority,
              "M5.Speaker's task must be above the loop's hold, or a moving list starves the I2S (SpeakerSink.h)");
static_assert(SpeakerSink::kPumpPriority >= ui::kHoldPriority,
              "the speaker's pump must not be under the loop's hold: a moving list would hold it off (SpeakerSink.h)");

void setup() {
  haltOnOldChip();  // first: no PSRAM used yet
#if CONFIG_SPIRAM_USE_MALLOC && !CONFIG_ARDUINO_ISR_IRAM
  // (psramFound() is only the chip found: adding it to the heap can still fail.)
  if (heap_caps_get_total_size(MALLOC_CAP_SPIRAM) > 0) {
    heap_caps_malloc_extmem_enable(kMallocInternalMax);
    mallocLimitSet = true;
  }
#endif
  // A line for each failed PSRAM allocation (and any of 4 KB or more), from
  // the first: PSRAM's lowest since the boot read 0 B in every session of
  // the 2026-10-09 device run, and no caller logged a failure.
  diag::watchFailedAllocs();
  // That 0 B was there at the first [heap] line, before any of our code: the
  // IDF's and the Arduino core's init. PSRAM's lowest counts from here (the
  // [heap] stage lines give setup()'s own), and again from setup()'s end
  // (the running player's: [stats]' pmin=).
  diag::restartLows();
  ensureNvs();  // before the first Preferences read
  nvsschema::check();  // the layout's number, migrated if older, before anything reads a key
  uilang::begin();     // the UI's language, before any text is drawn (the boot screen's hint)
  // The CPU speed saved (or the default), before Bluetooth starts.
  PowerSettings::applyBootClock();
  // The computer's visualizer lines (docs/USB-VISUALIZER.md: ~3.7 KB/s)
  // must outlast a slow loop pass: 1 KB (270 ms of them) instead of 256 B.
  // Only before begin(), which M5.begin() calls.
  Serial.setRxBufferSize(SerialConsole::kRxBuffer);
  // And a transmit buffer: without one every Serial.print blocks the loop
  // until its bytes are in the UART's 128-byte FIFO (87 us a byte at
  // 115200: a tap's two [touch] lines and its "[ui] library: play ..."
  // held the loop 20-30 ms, a cover's line 17 ms, in the middle of
  // frames). With one the UART's interrupt drains it, and a print waits
  // only when 2 KB (180 ms of output) are already queued: the console's
  // long dumps (ql, l) still pace themselves on the line.
  Serial.setTxBufferSize(2048);
  auto cfg = M5.config();
  cfg.serial_baudrate = 115200;  // M5Unified leaves Serial off unless asked
  cfg.internal_mic = false;      // the mic shares GPIO0 with the speaker's I2S clock
  // The 5 V boost (EXTEN, the M-Bus/Grove 5 V) off: nothing is plugged in,
  // and the speaker amp isn't fed from it on USB (measured; ENERGY.md item
  // 9, still to check by ear on battery). The console's Pe1 turns it on.
  cfg.output_power = false;
  M5.begin(cfg);
  stopLogLineWait();  // before anything can print for long (the console, Bluetooth)
  // Before the banner (a sender waits for it): was a computer's line under
  // way as Serial started? (HostLine's Sync: its tail is no key.)
  console.begin();
  Serial.printf("\nmstream-mp3-player %s (commit %s, %s), ELF %s\n", version::player(),
                version::commit()[0] ? version::commit() : "none", version::commitDate(), version::elfSha());
  // The licence notice once (GPLv3 section 5(d); About shows it too, in the
  // UI's language: about.licence).
  Serial.printf("Copyright (C) 2026 IrosTheBeggar. Licence: %s.\n", "GPL-3.0-or-later, no warranty");
  Serial.printf("Source, licence texts and third-party notices: %s\n", uitext::kSourceUrl);
  board::requireCore2();  // another board: says so and stops here, before the card, audio and Bluetooth
  board::checkLcd();  // the setup M5.begin() sent the LCD, again if the panel lost it (a restart with the screen on)
  diag::logRunningPartition();  // the flash layout (console L: the whole table)
  logNvs();  // only when NVS needed ensureNvs()
  nvsschema::log();
  uilang::log();
  powerSettings.begin();  // what the boot clock is, the Bluetooth power, and whether it restarted for the speed
  board::applyBootPower();  // the IMU suspended: nothing reads it
  boardclock::begin();      // the RTC's time (M5.begin() found it), or unset: [clock]
  diag::logHeap("boot");
  if (mallocLimitSet) {
    Serial.printf("[heap] malloc: up to %u B internal RAM first, larger PSRAM first\n",
                  static_cast<unsigned>(kMallocInternalMax));
  } else {
    Serial.println("[heap] malloc: the framework's own limit (no PSRAM in the heap, or malloc kept off it)");
  }
  // The UI's list memory and its fonts' glyph tables, first: while PSRAM's
  // lower 2 MB are free (ui/HotMem: above 0x3FA00000 a row sprite shares
  // core 1's cache with the code that draws it, and that is where the
  // library's index, on a big card, leaves room).
  ui::hotmem::reserve(ui::ListView::hotBytes() + ui::gfx::hotBytes());
  ui::Fonts::instance().load();

  bootScreen.begin(version::player());

  // A format the listener confirmed before this restart (docs/HOST-STATUS.md,
  // "@format"; storage/CardFormatter): the card formatted now, before
  // anything mounts it, the boot screen's bar as it goes. Then the mount
  // below finds it as a new card.
  formatOutcome = storage.formatIfAsked(formatProgress, nullptr);
  if (formatOutcome.ran) bootScreen.formatDone();
  storage.begin();
  diag::logHeap("storage");

  // The Bluetooth power, applied as the controller comes up (before any page).
  powerSettings.beginBluetooth(audio.bluetooth());
  // The equalizer's saved curve, for the first stream's first block.
  eqSettings.begin(audio.bluetooth());
  if (!audio.begin(storage.available() ? &storage.fs() : nullptr, storage.available() ? storage.stateDir() : nullptr,
                   BT_SINK_NAME)) {
    Serial.println("[audio] failed to start");
  }
  // 88.2/96 kHz tracks need 240 MHz: the speed set at boot, not the clock
  // of the moment (the console's Pc80 lowers that for quiet spells).
  audio.setCpuMhz(PowerSettings::cpuBootMhz());
  diag::logHeap("audio");

  // The library (from the card's cache when /music is unchanged) and the
  // queue as it was. Both live in PSRAM: this measures what they still cost
  // in internal RAM (the old std::vector<Track> playlist, 77 tracks, took
  // ~13 KB for its two copies).
  const uint32_t freeBeforeLibrary = diag::heap().internalFree;
  library.begin();
  // (Before the breaker's hold, which says nothing of this boot's reads: the queue's file still
  // gets the boot's waits under it.)
  const bool bootReadsFailed = library.bootReadsFailed();
  {
    uint32_t restarts = 0;
    heldByBreaker = cardbreaker::atBoot(cardBreakerWord, esp_reset_reason() == ESP_RST_SW, &restarts);
    if (heldByBreaker) {
      library.holdCardJobs("the guard restarted twice in a row for this card: no card jobs this session");
      Serial.printf("[card] the guard restarted %lu times in a row: no card jobs this boot (covers, Auto DJ, the "
                    "waveform and the queue go on)\n",
                    (unsigned long)restarts);
    }
  }
  // The repeat mode saved (Off unless changed), before the queue and the
  // first play; shuffle comes back with the queue's file.
  player.setRepeat(queueStore.loadRepeat());
  void (*bootWait)(uint32_t) = [](uint32_t ms) { delay(ms); };
  const QueueStore::Restore queueRead =
      queueStore.restore(library.listsCard(), bootReadsFailed ? nullptr : bootWait);
  if (queueRead == QueueStore::Restore::None && library.cardJobsHeld()) {
    // The card is in trouble at this boot, and the file's read may have come to nothing for
    // another reason (no PSRAM for it): a default queue would be saved over a queue.txt that
    // may only be unread. Empty until a boot reads it.
    Serial.println("[queue] no queue read at a boot that holds the card jobs: queue.txt left as it is");
  } else if (queueRead == QueueStore::Restore::None) {
    queueEverything(false);
    // Past the queue's cap, the library's first 5,000 (QueueModel::assign()).
    const LibraryIndex* lib = library.index();
    const uint32_t all = lib && lib->ready() ? lib->trackCount() : 0;
    if (all > queue.size()) {
      Serial.printf("[queue] no saved queue: the library's first %lu of %lu tracks (the queue holds %lu)\n",
                    (unsigned long)queue.size(), (unsigned long)all, (unsigned long)QueueModel::kMaxEntries);
    } else {
      Serial.printf("[queue] no saved queue: the whole library, %lu tracks\n", (unsigned long)queue.size());
    }
  }
  // The card worker's jobs over the card's records (the walk 2 s after the
  // UI's first frame, then the scan), and the console's hooks into them.
  cardTasks = psramNew<CardTasks>(library, cardWorker);
  if (!cardTasks) {
    Serial.println("[card] no PSRAM for the card worker's jobs: no covers, no scan");
  } else if (cardTasks->begin()) {
    Serial.println("[card] the card worker: the validation walk 2 s after the UI, then the tag scan");
  }
  if (TagConsole* tc = spike.tags()) {
    TagConsole::Jobs j;
    j.rescan = [](bool all) { return cardTasks && cardTasks->rescan(all); };
    j.walk = [] { return cardTasks && cardTasks->walkNow(); };
    j.build = [] {
      if (!cardTasks || !cardTasks->active()) return false;
      cardTasks->askUpdate("gb");
      return true;
    };
    j.buildAtBoot = [] {
      if (!cardTasks || !cardTasks->active()) return false;
      cardTasks->askUpdate("gb!", true);
      return true;
    };
    j.verify = [] { return cardTasks && cardTasks->verify(); };
    j.state = [](librarytext::Status* st, char* line, size_t size) {
      if (cardTasks) cardTasks->state(st, line, size);
    };
    j.report = [] {
      if (cardTasks) cardTasks->report();
    };
    j.resetStats = [] {
      if (cardTasks) cardTasks->resetStats();
    };
    j.idle = [] { return !cardTasks || cardTasks->waitIdle(10000); };
    // gs reads the records a piece a loop pass: the step under way taken
    // in first, no new compaction meanwhile and D not read while one is
    // under way (gt reads nothing then: it says so), no piece while a list
    // moves on a lit screen (TagConsole reads the card's guard's remounts
    // itself).
    j.hold = [](tagcheck::Hold h) {
      if (cardTasks) cardTasks->holdForConsole(h);
    };
    j.busy = [] { return cardTasks && cardTasks->worker().busy(); };
    j.replacing = [] { return cardTasks && cardTasks->replacing(); };
    j.compactions = []() -> uint32_t { return cardTasks ? cardTasks->compactions() : 0; };
    j.listMoving = [] { return userInterface && userInterface->listMoving(); };
    // (CardTasks' ScanScheduler::In::dark: nothing drawn.)
    j.dark = [] { return !userInterface || !userInterface->coversAllowed(); };
    j.wave = [](const char* a) {
      if (userInterface) {
        userInterface->waves().command(a);
      } else {
        Serial.println("[wave] no UI, so no Now Playing and no waveforms (no PSRAM at boot)");
      }
    };
    // gx and gxs refuse while music plays or waits for the headphones.
    j.playing = [] { return player.state() == PlayState::Playing || player.state() == PlayState::Waiting; };
    tc->setJobs(j);
  }
  // Auto DJ: its settings, and the index the card's root names, opened and
  // checked (the join after the UI's first frame, in loop()).
  autoDj = psramNew<AutoDj>(library, player);
  if (autoDj) {
    autoDj->begin();
  } else {
    Serial.println("[dj] no PSRAM for Auto DJ: off for this boot");
  }
  // (The memory check's give-back: the search's block, the playlists'
  // blocks, then Auto DJ's join when there is one.)
  if (library.update()) library.update()->setGiveBack(updateGiveBack, nullptr);
  // This player's playlists: the store (PSRAM, about 500 B: the picker's line, the last change's
  // Undo record and a remove's pending one); its blocks (and a remove's Undo rows) are made at the
  // listener's acts, on the card's FatFs (none on the flash fallback: available()).
  playlistStore = psramNew<PlaylistStore>(library, durations);
  if (!playlistStore) Serial.println("[playlist] no PSRAM for the playlists' store: none this boot");
  // The play log: NVS's ids, the cut-rename rule, the root's ACKS; the
  // boot's scan and the slots on the loop (Auto DJ's marks name a play's
  // source); the listening stats' resident set (their glue's object, in
  // internal RAM's .bss: no PSRAM held) and their read of stats.bin.
  playHistory.begin(autoDj);
  Serial.printf("[lib] library + queue: internal RAM %lu B free before, %lu B after\n",
                (unsigned long)freeBeforeLibrary, (unsigned long)diag::heap().internalFree);
  diag::logHeap("library");

  // The device's facts in the log (Output > About > Device info shows them
  // on the screen).
  logDeviceFacts();
  {
    BtSink& bt = audio.bluetooth();
    const char* headphones = bt.sinkName();
    Serial.printf("[bt] headphones: %s\n",
                  bt.scansByName() && headphones[0]
                      ? ("with none remembered, a scan for a name containing \"" + String(headphones) + "\"").c_str()
                      : "paired on Output > Pair new headphones only (never picked by the Core2 itself)");
  }
  player.setHold(&outputHold);  // a play waits while the headphones aren't connected (PlayGate)
  player.setCard(&cardWatch);   // a play that fails with the card out holds there (the card hold)
  // Gapless playback (docs/GAPLESS.md): the player names what follows, the
  // backend joins it; never past the sleep timer's end.
  player.setNextGate(&sleepGate);
  player.setGapless(audio.gapless());
  danceMode.begin();
  usbViz.begin(version::player());
  diag::logHeap("dance");
  haptics.begin();
  input.begin();
  screen.begin(millis());
  idlePower.begin(millis());  // the setting, and whether it turned itself off last time
  screen.onDark([](bool dark) {
    if (userInterface) userInterface->setDark(dark);
  });
  screen.onGlance([](bool on) { return userInterface && userInterface->setGlance(on); });
  spike.onScreenReleased(uiResume);  // the UI draws again
  spike.onRebuild(walkAndRebuild);
  {
    const LibraryIndex* index = library.index();
    durations.reset(index && index->ready() ? index->trackCount() : 0);
  }
  // The UI, in PSRAM (its sprites too): it takes the display after the boot screen.
  const uint32_t freeBeforeUi = diag::heap().internalFree;
  userInterface = psramNew<ui::Ui>(uiHost, input, player, queue, library, danceMode);
  if (!userInterface || !userInterface->begin()) {
    Serial.println("[ui] can't start the UI (no PSRAM): the console still works");
    psramDelete(userInterface);
    userInterface = nullptr;
  }
  Serial.printf("[ui] internal RAM %lu B free before the UI, %lu B after\n", (unsigned long)freeBeforeUi,
                (unsigned long)diag::heap().internalFree);
  if (userInterface) loadSearchKeys();
  if (!userInterface && cardTasks) cardTasks->armWalk(millis());  // no UI to wait for
  // The rescue hold's line on the start-up screen, now that there is a UI
  // to wait for (the fonts are BootScreen::begin()'s). A hold counts from
  // here on: loop() reads the glass.
  if (userInterface) {
    bootScreen.hint(uistr::tr(uistr::S::boot_touch_hint));
    bootHintMs = millis();
  }
  diag::logHeap("ui");
  Serial.println("[console] n/p next/prev, space play/pause, o output, +/- volume, s stats, l list, "
                 "f forget bt, z silent test mode, d dance tab, m next dancer, x/X screenshot dancer/screen, v beat log; "
                 "with Enter: i<n> play, b<n> bench (b</path> a file by its path), c<name> headphones name, h<n> bt headroom -n dB, "
                 "q queue (q? for its commands; qs<sec> a resume point), "
                 "a touch calibration (a5-a9 fewer crosses, ac check, ab first-boot check, ab0 ask it again, "
                 "as status, ad remove it, ah0/1 haptics, ar0/1 rail ticks), "
                 "t<bpm> tempo prior (t clears), y<ms> dance latency offset, k<n> freeze pose 0-15 (k unfreezes); "
                 "ui the UI's navigation (ui0-ui4 tab, uib back, uic coach cards, uiL<tag> language (uiL the list, "
                 "uiL- forget it), uiP the first boot's language picker, uit/uih/uis/uid/uip scripted finger, "
                 "uk1/uk2/uk0 the scripted finger on a skewed panel (uk2 with jitter) or not, "
                 "uiF<c/s/p/r/l/n/f/t/g/u/w> show a faked Bluetooth, no-card, exFAT/NTFS/GPT/can't-read card or waiting state "
                 "(uiF0 the real one), uiV the volume HUD, uil<n> a synthetic "
                 "library of n tracks in the Library tab, uil0 the card's, uiM the Albums list's mood filter (uiMa<hex> "
                 "set it, uiMa0 clear it, uiMe the editor), uiS the listening stats' pages (no wake), uiSh their "
                 "hub, uiS<shelf>[w] a shelf (0-4; Most played's window w 0-2), uiSw Last 7 days, uiSx<n> a "
                 "made-up stats view, look only: 1-9, uiSx0 the card's own), uiQ the Library's search (no wake; "
                 "uiQk<keys> its keys as taps, a-z _ < (the phone's 2-9 too), uiQr its results, uiQ- clear, "
                 "uiQb<query> a bench, uiQm<0-3> the search keys (uiQm: which)); "
                 "UI spike (with Enter): u input lab (u0-u3, us summary), w scroll lab (w0 interactive, w1-w3 stress, wm0/wm1 redraw/hw scroll, wp refill pacing), "
                 "g library index (g0 SD card, g<n> synthetic) and its tags (gs the scan's status, gt</music/...> a "
                 "file's tags, gr rescan tags, gc the sector cache, gl the card's bench, gm the mood words, gm<hex> a filter's "
                 "tracks and albums; g? all), e font probe (e1-e5), j thumbnail probe (j<n>, jw, ja); "
                 "P power measurement (P a line, Pl log, P? the knobs; Ps the screen, Ps0/Ps1 off/on); "
                 "T sleep timer (T status, T<min>, Ts<sec> for tests, Tt/Ta/Tq end of track/album/queue, T+ +10 min, "
                 "T0 off); I idle power-off (I status, I<min>/Is<sec> a test length, I0 the setting's); "
                 "R rate converter (R status, Rt test tracks, Rt<n> play one on its own, Rf</music/...> a file on its own "
                 "(silent mode), Rx stop it, Rb bench); G gapless playback (G status, G0/G1 off/on, Gt0/Gt1 trimming, Gx<n> "
                 "the cut's stress test); O Opus (O status, Ol/Oi/Oh the decoder's state in the pinned block / internal "
                 "RAM / high PSRAM, Ot1/Ot0 the converter's table copy in the pinned PSRAM block (the default) / "
                 "internal RAM); "
                 "D Auto DJ (D status, D0/D1 off/on, D? its commands); "
                 "@ lines: a computer's (the USB visualizer, docs/USB-VISUALIZER.md; @status, @count, @identify, "
                 "@time, @format, docs/HOST-STATUS.md), never commands");
  // PSRAM's lowest from here is the running player's ([stats]' pmin=, the
  // [heap] lines' min=, the update step's line beside its fence's own):
  // setup()'s (the boot's library build among it) and the init's, once.
  const uint32_t setupLow = diag::restartLows();
  Serial.printf("[heap] PSRAM's lowest free: %u B over setup(), %u B before it (the IDF's and the Arduino core's "
                "init); pmin= and min= count from here\n",
                (unsigned)setupLow, (unsigned)diag::psramLowBeforeSetup());
}

void loop() {
  M5.update();
  const uint32_t now = millis();

  idleInput = false;
  handleInput(now);
  if (console.poll()) idleInput = true;  // someone is at the console
  handleBluetooth();
  // Nobody around: the screen is off and nothing plays or waits. After a
  // burst the search for the headphones then rests at once (ENERGY.md item
  // 1).
  // Not after a drop while listening (btLost): the pause is the drop's,
  // and the listener may still be wearing them: the back-off runs its 15
  // minutes (a range drop is what it is for).
  // (And while a computer drives the dancer: the player is paused for it.)
  // (The glance: as off. Nothing on it acts, and it may be a pocket's.)
  audio.bluetooth().setQuiet(((screen.off() || screen.glancing()) && player.state() != PlayState::Playing &&
                              player.state() != PlayState::Waiting && !btLost) ||
                             usbViz.active());
  btSession.update(audio.bluetooth().link(), now);
  stepPlayGate(now);
  // The fade's toast: a touch (swallowed as a wake, or on a lit screen; not
  // one "Touch when off" ignores, nor the glance's) or the PWR key's wake
  // while it fades; only its buttons act on the timer.
  const bool woken = screen.takeWoken();
  if (sleepTimer.fading() && (woken || touchedThisPass) && userInterface) userInterface->sleepFading();
  stepSleep(now);
  player.update(now);
  const bool anyInput = idleInput || touchedThisPass || screen.takeInput();
  stepIdle(now, anyInput);
  powerSettings.update(audio.bluetooth().connected());
  nvslater::loop(now);  // settings the taps changed: written once they rest
  stepCpuRestart(now);
  stepFormatRestart(now);
  // The loop's rule for its own card writes, for this pass: the Opus open
  // cache's save (the audio's loop), the queue's file and the play log's
  // slot below.
  const LoopWrites writes = loopWrites(now);
  audio.loop(now, writes.wait != playlog::WriteGate::Wait::None);
  powerLab.loop(now);
  stepCardGuard();
  // The waveform index: a remount seen before the card's step hands a read.
  if (userInterface) {
    userInterface->waves().remount(cardHeld, !userInterface->started() || userInterface->listMoving() || frozen.on);
  }
  stepAutoDj(now);
  stepStatsMap(now, anyInput);
  if (!cardHeld) queueStore.loop(now, queueHold(writes.wait));
  stepPlays(anyInput, writes);
  // What a track's length is, once the backend knows it (read from the
  // file; or its estimate 20 s in, exact for a constant bitrate): the
  // Queue's "49 min"; once per entry (each change redoes the Queue's sum).
  // A skip changes the entry at once, but the backend starts it a moment
  // later: until then the position and length are the last track's. So a
  // length is noted only once this entry has started: a start since the
  // change, the position gone back, or a change right at a track's start.
  // (Counted from where the track started: a resume point starts it part
  // of the way in.)
  // (The player playing it: a track the console's Rt plays on its own,
  // with the player stopped, isn't the current entry's.)
  // (EntryStart, as the sleep timer's: a gapless advance counts as a start,
  // taken however late the pass that takes it comes.)
  if (queue.current() >= 0 && player.state() == PlayState::Playing && audio.isPlaying()) {
    static uint32_t lengthKey = QueueModel::kNone;
    static uint8_t lengthNoted = 0;  // 1 the estimate, 2 the file's
    static EntryStart lengthEntry;
    const uint32_t at = audio.positionMs(), from = audio.startOffsetMs();
    const uint32_t pos = at > from ? at - from : 0;
    if (queue.currentKey() != lengthKey) {
      lengthKey = queue.currentKey();
      lengthNoted = 0;
    }
    const bool started = lengthEntry.update(queue.currentKey(), audio.trackSeq(), pos);
    if (!started) {
      // not this entry's position yet
    } else if (lengthNoted < 2 && audio.durationKnown() && pos > 3000) {
      durations.note(queue.currentTrack(), audio.durationMs());
      lengthNoted = 2;
    } else if (lengthNoted == 0 && pos > 20000) {
      durations.note(queue.currentTrack(), audio.durationMs());
      lengthNoted = 1;
    }
  }
  if (restartAtMs && static_cast<int32_t>(now - restartAtMs) >= 0) restartNow();

  // A new track (skip, jump, natural end, a queue edit) drops the tempo prior.
  // (Not behind the library update's fence: the queue is the build's. After
  // it every key is new: the same file playing on keeps the tempo.)
  static uint32_t lastEntry = QueueModel::kNone;
  static uint32_t lastFile = 0;
  if (!frozen.on && queue.currentKey() != lastEntry) {
    char path[TrackCatalog::kMaxPath];
    const uint32_t file = player.currentPath(path, sizeof(path)) ? QueueSaver::pathHash(path) : 0;
    if (lastEntry != QueueModel::kNone && (file == 0 || file != lastFile)) danceMode.onTrackChanged();
    Serial.printf("[queue] now at %d of %lu (%s)\n", queue.current() + 1, (unsigned long)queue.size(), stateName());
    lastEntry = queue.currentKey();
    lastFile = file;
  }
  // The card hold (PlaybackController's, docs/METADATA.md 3.8): a play that failed with the
  // card out holds at its entry, tried again, instead of the queue running out.
  {
    static PlaybackController::CardHolds seen;
    const PlaybackController::CardHolds& h = player.cardHolds();
    if (h.begun != seen.begun) {
      Serial.printf("[queue] the card is out: %d of %lu holds there, not skipped; tried again in %lu s, then twice as "
                    "long, up to %lu s, for %lu s, then paused\n",
                    queue.current() + 1, (unsigned long)queue.size(),
                    (unsigned long)(PlaybackController::kCardRetryMs / 1000),
                    (unsigned long)(PlaybackController::kCardRetryMaxMs / 1000),
                    (unsigned long)(PlaybackController::kCardWaitMs / 1000));
    }
    if (h.retries != seen.retries) {
      Serial.printf("[queue] the card hold: %d of %lu tried again (%lu since the boot)\n", queue.current() + 1,
                    (unsigned long)queue.size(), (unsigned long)h.retries);
    }
    if (h.resumed != seen.resumed) {
      Serial.printf("[queue] the card answered: %d of %lu plays on\n", queue.current() + 1,
                    (unsigned long)queue.size());
    }
    if (h.paused != seen.paused) {
      Serial.printf("[queue] the card still out after %lu s: paused at %d of %lu; Play tries again\n",
                    (unsigned long)(PlaybackController::kCardWaitMs / 1000), queue.current() + 1,
                    (unsigned long)queue.size());
    }
    seen = h;
  }
  // Repeat One's loops: the same entry again (no new key, so no line above;
  // the dancer keeps its tempo: the same song).
  static uint32_t lastRepeats = 0;
  if (player.repeats() != lastRepeats) {
    lastRepeats = player.repeats();
    Serial.printf("[queue] repeat one: %d of %lu again (%s)\n", queue.current() + 1, (unsigned long)queue.size(),
                  stateName());
  }
  // A screen of its own (calibration, a spike screen) owns the display
  // while it's up: the UI is suspended, the dancer too.
  spike.loop(now);
  if (calibration) calibration->loop(now);
  if (screenTaken() && danceMode.active()) danceMode.setActive(false);
  // The dancer (the Dance tab) draws its own frames (10/s idle, 24-30
  // dancing: DanceRate) into its box.
  danceMode.loop(now, silent);
  // The UI: the tab bar, overlays, the page (a moving list's frames on the panel's scan).
  if (rescueFinger && !calibrationUp() && now - rescueDownMs >= kRescueHoldMs) {
    rescueFinger = false;
    touchCheckOffered = true;  // (the calibration is what it would offer)
    Serial.println("[cal] a finger held on the start-up screen: the calibration (the rescue)");
    input.tapTick();
    openCalibration(CalibrationScreen::Start::Crosses);
  }
  if (userInterface) {
    // The first boot with nothing calibrated: the touch check, before the
    // UI (and so before its tips). The UI waits for it, and for a finger
    // resting on the start-up screen (the rescue hold). A fresh unit picks
    // its language first (the UI starts on its picker: rows hit by y, as
    // the check's), and the check follows the pick, in that language,
    // before the tips (Ui::loop() shows them once the UI is back).
    const bool bootShown = now >= kBootScreenMs && now - bootHintMs >= kRescueWindowMs;
    const bool checkNow = !touchCheckOffered && !screenTaken() && !userInterface->languageFirst() &&
                          (userInterface->started() || (bootShown && !rescueFinger));
    if (checkNow) {
      touchCheckOffered = true;
      if (touchcheck::due(input.calibrated(), input.touchCheckAnswered())) {
        openCalibration(CalibrationScreen::Start::FirstBoot);
      }
    }
    if (!userInterface->started() && bootShown && !screenTaken() && !rescueFinger) {
      userInterface->start(now);
      if (cardTasks) cardTasks->armWalk(now);  // the validation walk 2 s after the first frame (3.2.3)
      // It turned itself off last time, or restarted for a new CPU speed:
      // say so, once (stopped or paused where it was).
      char note[96];  // (settings.idle_off_note_*, settings.cpu_boot_note: i18n/en.json's "bytes")
      if (idlePower.takeBootNote(note, sizeof(note)) || powerSettings.takeBootNote(note, sizeof(note))) {
        userInterface->note(note, 6000);
      } else if (heldByBreaker) {
        userInterface->note(uistr::tr(uistr::S::library_row_rescan_unread), 6000);
      }
      // Or it restarted to format the card: what came of it.
      if (formatOutcome.ok()) {
        userInterface->note(uistr::tr(uistr::S::format_done), 6000);
      } else if (formatOutcome.ran) {
        userInterface->warn(uistr::tr(uistr::S::format_failed));
      }
    }
    userInterface->loop(now);
  }
  if (!cardHeld) stepCard(now, anyInput);
  // The computer's visualizer: its timeout, USB unplugged, the Dance tab gone.
  usbViz.loop(now, screen.externalPower());
  // A count of the card's free space a computer asked for: a piece of the
  // FAT a pass (docs/HOST-STATUS.md).
  hostQuery.loop(now);
  // The clock against the RTC: the boot's catch of its next tick, a
  // @time's write on its second (a read every 10 ms or more while one runs,
  // a few seconds at most; nothing otherwise).
  boardclock::loop();
  shot.poll();
  // The screen, last: the countdown, and what keeps it lit (the start-up
  // screen, a screen of its own, a play waiting for the headphones, a
  // pairing, a computer driving the dancer). Going off, the UI goes dark
  // first; waking, it draws everything before the panel's sleep-out. A toast
  // with a countdown (the
  // idle power-off's warning, the sleep timer's fade while it counts down
  // to the pause) holds a lit screen lit until it ends, and leaves an off
  // one off (it may be night). A track's fade held after a skip (until the
  // new track's last 10 s, or the album's end) keeps its toast but not the
  // screen: that can be minutes. The Pair screen's search holds it too
  // (its 2 minutes at most; it ends with the page, a pick or the screen
  // off): the listener watches for the headphones and taps the list, and a
  // dim screen took those taps as wakes, an off one stopped the search.
  {
    const BtLink link = audio.bluetooth().link();
    // (A pairing under way, not one whose failure the card still shows.)
    const bool keepLit = (userInterface && !userInterface->started()) || screenTaken() ||
                         player.state() == PlayState::Waiting || link.phase == BtLink::Phase::Pairing ||
                         btSession.pairingUnderWay() || usbViz.active() || identifyPending[0] ||
                         (userInterface && userInterface->identifying());
    using Hold = ScreenControl::Hold;
    const Hold hold = idlePower.policy().phase() == IdlePolicy::Phase::Warning || sleepTimer.fadeCountingDown()
                          ? Hold::Toast
                      : userInterface && userInterface->pairSearching() ? Hold::PairSearch
                                                                        : Hold::None;
    screen.step(millis(), keepLit, hold);
  }
  // A calibration asked for in the dark: now that the panel is awake.
  if (calibrationPending && !screen.off() && !screen.panelAsleep() && !screen.glancing()) {
    openCalibration(pendingHow, pendingTargets);
  }
  // A computer's @identify in the dark, likewise (dropped if another screen
  // took the display meanwhile).
  if (identifyPending[0] && !screen.off() && !screen.panelAsleep() && userInterface && !userInterface->dark()) {
    if (!screenTaken() && !uiHeld && !usbViz.active()) userInterface->identify(identifyPending, now);
    identifyPending[0] = 0;
  }

  static uint32_t lastStats = 0;
  static bool heapLoggedWhilePlaying = false;
  if (!heapLoggedWhilePlaying && audio.isPlaying() && audio.positionMs() > 2000) {
    diag::logHeap("playing");
    heapLoggedWhilePlaying = true;
  }
  if (now - lastStats >= 5000) {
    printStats();
    lastStats = now;
  }
  // Yield every pass (the decoder runs above the loop on this core), less
  // while a list frame is due soon, 20 ms while the UI is dark (the screen
  // off or the glance; the UI says so: nothing to draw but the glance's
  // second, and a touch acts on nothing; ENERGY.md item 9).
  // (A power measurement's Pd stretches the wait while nothing animates.)
  const uint32_t uiIdleMs = userInterface ? userInterface->idleMs(millis()) : screen.off() ? 20 : 5;
  uint32_t loopDelayMs = powerLab.loopDelayMs(uiIdleMs, danceMode.active());
  // Auto DJ's join under way (a second or two): a short wait, as its slices
  // come a pass at a time (2026-10-13: 20 ms a pass in the dark made a join
  // 4.6-7.2 s).
  if (autoDj && autoDj->joinWorking() && loopDelayMs > kJoinLoopDelayMs) loopDelayMs = kJoinLoopDelayMs;
  // The listening stats' walk (Hl, Hw) the same (docs/LISTENING-STATS.md 6.2).
  StatsLists* lists = playHistory.statsLists();
  if (lists && lists->walking() && loopDelayMs > kJoinLoopDelayMs) loopDelayMs = kJoinLoopDelayMs;
  delay(loopDelayMs);
}
