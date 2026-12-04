// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <BluetoothA2DPSource.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include <atomic>
#include <cstdint>

#include "AudioTap.h"
#include "DeclickReader.h"
#include "EqStage.h"
#include "GainRamp.h"
#include "OutputModel.h"
#include "PairFinds.h"
#include "PcmRing.h"
#include "SinkSearch.h"
#include "StreamRestart.h"
#include "VolumeMath.h"
#include "audio/AudioShared.h"

class PlayerA2dp;  // BtSink.cpp: ESP32-A2DP's source with the fixes below

// Streams the ring to Bluetooth headphones with ESP32-A2DP (A2DP source). The
// Bluetooth stack pulls 44.1 kHz stereo on its BTC task (128 frames at a
// time, several times per ~30 ms tick) while the media stream runs; that
// callback must never block, so it takes what the ring has, pads the rest with
// silence and applies our gain stage (GainRamp). A DeclickReader fades that in
// and out (pause, skip, underrun, output switch) so none of it clicks.
//
// Which headphones: the ones the listener paired on the Pair screen
// (Output > Pair new headphones: startPairScan(), pairWith()). Once
// connected, that device is remembered: after a drop or a boot the Core2
// pages it 3 times, one page after the other (~20 s, 15 of them on the
// air), on a listener's ask 8 times (~56 s: headphones that sit on a
// phone answer only now and then), then once at 30 s, 1, 2 and 5 min and
// every 5 min, and rests after 15 min (at once after the tries while
// nobody is around: setQuiet()); it never scans for remembered headphones
// (ReconnectPlanner). All along, from under a second after the stack
// starts, it stays connectable (not discoverable) so the headphones can
// come back by themselves, as they do to a phone. Other devices can't
// connect in. forgetDevice() clears it. Every page's result is in the
// serial log: no answer, answered after so long, or answered and why the
// link then closed (the HCI code).
// With none remembered it never picks a device by itself (SinkSearch): a
// release build doesn't scan at all, at the boot or on any ask, and stays
// quiet, connectable only. A developer build with a name (BT_SINK_NAME)
// scans for a device whose name contains it for 2 min after the boot or a
// connect(). Never by signal strength (once a TV in the next room was
// paired that way), except for one scan after the console's Bs.
//
// Volume works like a phone's (AbsVolumePolicy): headphones that take AVRCP
// absolute volume get the Bluetooth volume as their own, their buttons change
// it, and the PCM goes out at full resolution with a fixed 2 dB of headroom.
// Headphones without it get a software volume. Every link starts at the safe
// software level and at most 60 %. The volume is handed to the headphones
// before anything plays on a link, or, when their remote control comes up
// later, during a short dip to silence (their level changes at once when
// asked). Our gain falls fast and rises slowly.
//
// The media stream (StreamControl) starts as soon as there is something to
// play and is suspended 3 s after playback stops, again like a phone
// (headphones pick PLAY or PAUSE for their button from it), or at once after
// a pause from their own key (suspendPromptly()). A stream the headphones
// suspend themselves pauses the player (Event::Suspended) and stays down
// until the player plays again. BtControl (lib/core) makes these decisions.
//
// Headphone buttons and link changes arrive as events for the loop task
// (takeEvent()); nothing is acted on inside the Bluetooth callbacks.
//
// The Output screen (OutputModel) drives the link as a listener would:
// connect() pages the remembered headphones now, disconnect() lets go and
// stops trying (and refuses them coming back by themselves) until the next
// connect(), and the Pair screen scans (startPairScan(): audio devices are
// listed, none is connected to) and pairs with one it picked (pairWith():
// it replaces the remembered headphones once it is linked; a pairing that
// fails keeps the old ones). link() says what it is doing, for the card.
// Each such search is in the serial log (PairFinds): a line per audio
// device it finds (one more when a nameless one's name comes), and when it
// ends, what it saw (how many devices, how many of them audio, which).
class BtSink {
public:
  static constexpr uint8_t kConsumerId = 1;
  static constexpr uint8_t kDefaultVolume = 30;  // percent, until changed (not saved)

  enum class Event : uint8_t {
    None,
    Connected,      // headphones connected: switch the output to them
    Disconnected,   // link lost: pause, like a phone
    Suspended,      // the headphones stopped our stream themselves: pause
    VolumeChanged,  // volume() changed by itself (headphone buttons, or capped on connect)
    Play,           // headphone buttons (AVRCP passthrough), on press
    Pause,          //   (STOP arrives as Pause)
    Next,
    Prev,
    VolumeUp,       // only from headphones without absolute volume
    VolumeDown,
  };

  struct Stats {
    const char* reconnect;      // ReconnectPlanner's phase: "idle", "burst", "backoff", "resting", "scan"
    int radioBusyPercent;       // the last minute's share paging or scanning, -1 before a minute
    uint8_t volume;             // percent, as the UI shows it
    const char* volumeControl;  // "headphones" (absolute volume), "asking", "software"
    int headsetVolume;          // last absolute volume the headphones reported (0-127), -1 unknown
    uint16_t gainQ15;           // our gain stage now (32768 = 0 dB, headroom included)
    uint16_t headroomQ15;       // the fixed attenuation it keeps (setHeadroomDb())
    const char* stream;         // "started", "starting", "suspending", "suspended", "held off"
    uint32_t maxGapMs;          // longest wait between two data callbacks of a running stream since the
                                // last stats(); a stream's stop and restart isn't one (StreamRestart)
    bool rssiKnown;             // rssiDelta was read on this link (every 5 s while linked)
    int rssiDelta;              // the link's signal against the controller's golden receive range, in
                                // dB: 0 in it, negative that much below it (weak), positive above
    const char* linkMode;       // the link's power mode: "active", "sniff", "hold", "park"; "?" unlinked
    uint32_t modeChanges;       // mode changes the controller reported (a sniff mid-stream: a stutter's cause)
    uint32_t eventsDropped;     // events lost because the loop didn't collect them
    uint32_t appTaskStackFree;  // bytes of ESP32-A2DP's app task (BtAppT) stack never used
    uint32_t dataTaskStackFree; // ... and of the data callback's task (Bluedroid's BTC_TASK, 8,192 B: the
                                // equalizer runs on it); 0 before the first callback
    bool eqOn;                  // the equalizer's curve (the setting) isn't flat
    bool eqEngaged;             // its stage filters (as of the last data callback)
    uint32_t eqCycles;          // CPU cycles the data callback spent in it since the last stats()
    uint32_t eqFrames;          // frames it was handed since the last stats()
    uint32_t eqClipped;         // samples it held at full scale since boot
  };

  // Starts the Bluetooth stack. Call early: it claims ~70 KB of internal RAM,
  // best taken before the heap fragments. `defaultSinkName`: the BT_SINK_NAME
  // build flag ("" in a release build: no scan by name, ever). With one, the
  // name saved by setSinkName() wins over it. A fresh-unit test armed for
  // this boot (armFreshBoot()) is used up here.
  void begin(PcmRing& ring, AudioShared& shared, const char* defaultSinkName);

  // Loop task, every pass. `wantAudio`: Bluetooth is the output and the player
  // is playing (a rising edge is a fresh play). Hands that and pending volume
  // changes to BtAppT, and lets it check its timers a few times a second.
  void update(uint32_t nowMs, bool wantAudio);

  // Changes which headphones to look for and saves it; applies from the next
  // device discovered. Only a build with BT_SINK_NAME scans by name
  // (scansByName()); empty: nothing is looked for. The Pair screen's
  // pairing saves the headphones' name here too (the name shown until
  // their own is read). Not saved during a fresh-unit test.
  void setSinkName(const char* name);
  const char* sinkName() const { return sinkNames_[sinkNameIdx_.load()]; }
  // A scan by name can run at all: a build with BT_SINK_NAME, not in a
  // fresh-unit test (it still takes a name, and none remembered).
  bool scansByName() const { return buildName_ && fresh() == Fresh::No; }

  bool connected() const;
  // The link as the loop hears of it: up from CONNECTED until DISCONNECTED.
  // connected() (the library's) goes false as soon as a disconnect starts
  // (the stack's DISCONNECTING, right after esp_a2d_source_disconnect()),
  // 0.15-1.5 s before the link is really gone (measured). A release that
  // waits before a restart or a power-off (the CPU speed, the idle
  // power-off) waits for this, so the headphones see the disconnect finish.
  bool linkUp() const { return linked_.load(); }
  // linkUp()'s ups and downs, counted where they happen (free-running; odd
  // while the link is up): one read gives the loop the link and its events
  // together, and a drop and a relink between two of its passes still show
  // (ScanScheduler's In::btSeq: a new link waits for its own AVRCP).
  uint32_t linkEvents() const { return linkEvents_.load(); }
  // AVRCP is up on the link that is up (BtControl::avrcpOnLink(): connected
  // since the link last went down; false while linkUp() isn't): the card's
  // background work waits for it after a link (ScanScheduler's
  // In::btControlUp), as Bluedroid's AVRCP set-up, an SDP search 3.5 s after
  // A2DP opens, dips internal RAM about 5.5 KB for a moment.
  bool avrcpUp() const { return linked_.load() && avrcpUp_.load(); }
  // The remembered headphones' radio link (their ACL) is up and A2DP isn't
  // up over it yet, whoever opened it (they, or a page of ours they
  // answered): the link being set up, SDP, A2DP and often AVRCP with it,
  // in 0.6-2 s. Its rises and ends, counted where they happen on BtAppT
  // (RadioLinkNotes; free-running, odd while one is set up), a new radio
  // link over one never seen to close, or a page of ours over one up with
  // no A2DP, counting two: one read gives the loop the set-up and its
  // events together (ScanScheduler's In::btLinkSetup and btLinkSetupSeq:
  // the card's background work waits through it, as the walk's worker and
  // an incoming set-up together went under G5's floor).
  // It ends when A2DP comes up, counted after linkEvents()' rise, so a
  // pass that reads this first and linkEvents() after sees one or the
  // other, never neither.
  uint32_t linkSetups() const { return linkSetups_.load(); }
  bool linkSettingUp() const { return (linkSetups() & 1u) != 0; }
  // The headphones' name: from discovery, or read after each connection.
  const char* deviceName() const { return deviceNames_[deviceNameIdx_.load()]; }

  // The Bluetooth volume, 0-100 %, kept across reconnects. Loop task. Changes
  // are applied on BtAppT, in order; volume() shows the result a moment later.
  void setVolume(uint8_t percent);
  void stepVolume(int delta);  // relative to whatever it is by then (no lost steps)
  // Diagnostic: the fixed attenuation our gain stage keeps, -db dB (default
  // 2, vol::kHeadroomDb), to find where loud masters start to distort in SBC.
  // Not saved. Loop task; applied on BtAppT.
  void setHeadroomDb(uint8_t db);
  // The player was paused from the headphones' key: suspend the stream as
  // soon as the pause reaches it, not 3 s later. ESP-IDF's AVRCP target can't
  // tell them the play status, so they pick their next key (PLAY or PAUSE)
  // from the stream; a quick pause and play on them works only this way.
  void suspendPromptly();
  uint8_t volume() const { return volume_.load(std::memory_order_relaxed); }
  // The connected headphones apply the volume themselves (AVRCP absolute volume).
  bool headphonesControlVolume() const;
  // The media stream is running: the headphones are being sent audio.
  bool streaming() const { return streaming_.load(); }

  // Drops the remembered device, so the next boot doesn't page it (a build
  // with BT_SINK_NAME scans by name instead; a release build stays quiet).
  // Carried out on the Bluetooth task (which pages and re-arms
  // with that address); waits up to waitMs for it, and with a wait (for a
  // restart that follows) erases the stored copy itself if that task can't.
  // true: done. Without a wait it is posted by update().
  // `forGood` (the Output screen's Forget): nothing is looked for by name
  // either (saved), until new headphones link: the forgotten ones can't
  // come back by a scan for their name, at the next boot or a B hold.
  // Without it (the console's f), a build's scan by name is back.
  bool forgetDevice(uint32_t waitMs = 0, bool forGood = false);
  // Nothing remembered and nothing to look for (no name to scan by: a
  // release build, a fresh-unit test; or forgotten for good), and Bs not
  // armed: a connect can't find anything. Nothing is scanned for; pairing
  // (Output > Pair new headphones) is the way.
  bool nothingToFind() const {
    return !linkRemembered_.load(std::memory_order_relaxed) && !scanAllowed(false);
  }
  // The headphones' name for the screen: their own (deviceName()), else
  // the one saved or scanned for (sinkName()); none while nothingToFind(),
  // so the card reads "Bluetooth headphones" then, as on a fresh unit (a
  // fresh-unit test or a Forget leaves the old name in RAM or NVS).
  const char* shownName() const {
    if (nothingToFind()) return "";
    return deviceName()[0] ? deviceName() : sinkName();
  }
  // The device linked now has this address (the Pair screen's pick).
  bool isLinkedTo(const uint8_t addr[6]) const;
  // Next queued event, oldest first, or Event::None. Loop task.
  Event takeEvent();

  // ---- the Output screen (loop task; carried out on BtAppT) ----
  // What the link is doing (published by BtAppT a few times a second).
  BtLink link() const;
  // Page the remembered headphones now (an ask's burst of 8 tries, then
  // the back-off); with none remembered, scan by name for 2 min if there is a
  // name to look for (or Bs), else nothing (nothingToFind()). Undoes
  // disconnect().
  void connect();
  // Let go of the link (or stop connecting) and stop trying: the
  // headphones can't come back by themselves until connect().
  void disconnect();
  // The Pair screen: scan and list audio devices, connecting to none;
  // stopPairScan() (the screen closed) goes back to what it was doing.
  // pausePairScan(): the scan stopped by itself (2 min, the screen off)
  // with the screen still up: nothing is tried until it closes (the
  // remembered headphones would link while new ones are picked).
  // startPairScan() starts the search's log; stopPairScan(),
  // pausePairScan(), pairWith(), connect() and disconnect() end it (each
  // ends the scan), with its summary: "[bt] pair: the search saw ...".
  void startPairScan();
  void stopPairScan();
  void pausePairScan();
  // Pair with a device the scan listed (its address): the link that is up
  // goes first; it becomes the remembered headphones once linked.
  void pairWith(const uint8_t addr[6]);
  // Power measurements (the console's Pr): false rests the background
  // search for the remembered headphones now (ReconnectPlanner's Resting:
  // no pages, a scan by name running is stopped, a page on its way ends by
  // itself within ~5 s); true starts a burst again. The Core2 stays
  // connectable, so the headphones can still come back by themselves.
  // connect() and the Pair screen start the search again too.
  void setBackgroundReconnect(bool on);
  // Bluetooth power (the Output tab's setting, ENERGY.md item 7): the BR/EDR
  // TX power levels the controller may use, esp_power_level_t 0-7 (-12..+9
  // dBm, 3 dB apart). Before begin(): applied as the controller comes up,
  // before Bluedroid starts, so before any page, scan or page scan. After:
  // at once, from the next page, scan or connection; a link that is up
  // keeps its level (measured). Not called: the controller's default. False:
  // the controller refused it. Loop task.
  bool setTxPower(uint8_t minLevel, uint8_t maxLevel);
  // The sleep timer, 5 min after its pause (ENERGY.md section 3), and the
  // idle power-off before the power goes (item 4): let go of
  // the headphones and rest (no pages, no scans), still connectable, so
  // they come back when switched on, and not refused as after
  // disconnect(); connect() (a play through PlayGate) pages them again.
  // Unlinked: the search rests. The caller expects the drop
  // (BtSession::expectDrop()) and leaves the output as it is.
  void releaseHeadphones();
  // Nobody is around (the screen is off, nothing plays or waits): after a
  // burst the search rests at once instead of backing off. Loop task,
  // every pass (the screen policy's hook; today the probe's Ps0).
  void setQuiet(bool quiet) { quiet_.store(quiet, std::memory_order_relaxed); }
  // The search's phase (ReconnectPlanner::phaseName) and the share of the
  // last minute the radio spent paging or scanning (-1: none measured yet).
  const char* reconnectPhase() const;
  int radioBusyPercent() const { return radioBusy_.load(std::memory_order_relaxed); }
  // The scan's list, copied; returns its version (bumped when it changes).
  uint32_t scanList(BtScanList& out) const;
  uint32_t scanVersion() const { return scanVersion_.load(std::memory_order_relaxed); }
  // The link's codec once it is known: its name ("SBC") and its sample
  // rate in Hz (0 when its configuration names none); "" and 0 before.
  // Numbers, so the screen writes the rate in the UI's language
  // (btDetailText()). A copy, read as one.
  struct Codec {
    char name[8] = "";
    uint32_t hz = 0;
  };
  Codec codec() const { return codecs_[codecIdx_.load()]; }
  // Frames handed to the Bluetooth stack, silence included: ~44100/s while
  // streaming, 0 while the stream is suspended.
  uint32_t framesPulled() const { return framesPulled_.load(std::memory_order_relaxed); }
  // For the serial stats line. Resets maxGapMs.
  Stats stats();
  // The media stream's state as stats() names it, without resetting anything.
  const char* streamState() const;
  // What the data callback played (before our gain stage), for the beat
  // tracker. nullptr if its PSRAM couldn't be had.
  const AudioTap* tap() const { return tap_; }
  // Whether the data callback copies to its tap (only while the Dance tab
  // is up). Any task.
  void setTapOn(bool on) {
    if (tap_) tap_->setEnabled(on);
  }
  // The equalizer (docs/EQ.md): the curve the data callback plays from its
  // next block on (its word, eqcurve::pack(): app/EqSettings works it out
  // once a change), ramped there without a click; flat is a bit-exact
  // bypass. Any task, one at a time (an atomic word).
  void setEqWord(uint32_t word) { eq_.setWord(word); }
  bool eqEngaged() const { return eq_.engaged(); }
  uint32_t eqClipped() const { return eq_.clipped(); }  // samples held at full scale since boot
  // The headphones' last delay report (AVDTP), in microseconds; 0 when they
  // haven't sent one on this link.
  uint32_t delayReportUs() const { return delayReport_.load(std::memory_order_relaxed) * 100u; }

  // ---- developer tests (the console's B; nothing saved but Bf's flag) ----
  // Bs: the next scan may take an audio device at sinksearch::kMinRssi or
  // closer, whatever its name (main.cpp starts one: connect()). RAM only,
  // off at boot; used up by the device it takes, a link, the scan's end,
  // or anything that ends that scan (a Disconnect, the Pair screen, a
  // pairing, the search resting).
  void setBySignal(bool on);
  bool bySignal() const { return bySignal_.load(); }
  // The fresh-unit test: BtSink behaves as if no headphones were
  // remembered and the build had no BT_SINK_NAME, without reading,
  // erasing or changing the stored address (NVS) or the stack's bond: the
  // remembered address lives in RAM meanwhile (a pairing made during the
  // test too), and the sink name and Forget aren't saved.
  //   Boot: armFreshBoot() (Bf) saves a flag that the next begin() uses and
  //     clears: that boot is the test, the one after is normal again.
  //   Session: setFreshSession(true) (Bn), for the running session, RAM
  //     only; refused (logged) while linked, pairing or on the Pair screen.
  //     false (Bn0), or any restart, ends it: the stored address is read
  //     again. Loop task.
  enum class Fresh : uint8_t { No, Boot, Session };
  Fresh fresh() const { return static_cast<Fresh>(fresh_.load()); }
  static void armFreshBoot();
  void setFreshSession(bool on);

private:
  friend class PlayerA2dp;

  static int32_t onData(Frame* frames, int32_t count);
  static bool onDeviceFound(const char* name, esp_bd_addr_t address, int rssi);
  static void onConnectionChanged(esp_a2d_connection_state_t state, void* obj);
  static void onKey(uint8_t key, bool released);

  void post(Event e);                    // any task; never blocks
  void setForgotForGood(bool on);        // saves it (loop task, or BtAppT on a link); RAM only in a fresh-unit test
  // What a scan may look for (SinkSearch): the name only in a build with
  // one, outside a fresh-unit test; Forget; Bs. Any task.
  sinksearch::Setup searchSetup() const;
  bool scanAllowed(bool remembered) const { return sinksearch::mayScan(remembered, searchSetup()); }
  void reloadSaved();                    // the saved name and Forget, from NVS again (loop task)
  void setDeviceName(const char* name);  // Bluedroid's BTC task only
  bool applyTxPower(const char* when);    // setTxPower()'s levels; `when` ends the log line

  PcmRing* ring_ = nullptr;
  AudioShared* shared_ = nullptr;
  QueueHandle_t events_ = nullptr;
  std::atomic<uint32_t> eventsDropped_{0};

  void setCodec(const char* name, uint32_t hz);  // BtAppT
  void flushAsks();                        // hands the Output screen's asks to BtAppT
  void noteScanResult(const uint8_t* addr, const char* name, int rssi, uint32_t cod);  // BTC task
  // The Pair screen's search in the log (PairFinds). postFind(): BTC task,
  // every result of the search (an inquiry result or a name alone), into
  // the ring. The rest: loop task. openFinds() starts a search's log
  // (ending one still open); drainFinds() (update(), every pass) tells
  // the results apart and says what is new; closeFinds() drains, then the
  // summary. postFind() tags `f` with the search (its `search`) before
  // the copy.
  void postFind(PairFind& f);
  void openFinds();
  void drainFinds();
  void closeFinds();

  // Two copies each, so a writer never rewrites the one another task reads.
  char sinkNames_[2][64] = {"", ""};
  std::atomic<uint8_t> sinkNameIdx_{0};
  char deviceNames_[2][64] = {"", ""};
  std::atomic<uint8_t> deviceNameIdx_{0};
  char lastLogged_[64] = "";
  Codec codecs_[2];
  std::atomic<uint8_t> codecIdx_{0};

  // The link for the Output screen, published by BtAppT (BtLink's fields).
  std::atomic<uint8_t> linkPhase_{0};
  std::atomic<uint8_t> linkAttempt_{0};
  std::atomic<uint8_t> linkAttempts_{0};
  std::atomic<bool> linkRemembered_{false};
  std::atomic<uint8_t> reconnectPhase_{0};  // ReconnectPlanner::Phase, published by BtAppT
  std::atomic<int8_t> radioBusy_{-1};       // RadioMeter's last minute, %
  std::atomic<bool> quiet_{false};          // setQuiet()
  // The pairing scan's list (PSRAM), written on the BTC task, copied out
  // by the loop, under scanLock_.
  BtScanList* scan_ = nullptr;
  mutable portMUX_TYPE scanLock_ = portMUX_INITIALIZER_UNLOCKED;
  std::atomic<uint32_t> scanVersion_{0};
  // The search's log: the BTC task's results on their way (PSRAM, under
  // scanLock_), and the loop's record of this search (PSRAM, loop only).
  // findSearch_ counts searches opened and closed (the loop's): odd while
  // one is open. A result is tagged with it as posted, so one that comes
  // after its search closed (the inquiry stops a moment later, on BtAppT)
  // isn't taken for the next search's.
  PairFindRing* findRing_ = nullptr;
  PairFinds* finds_ = nullptr;
  std::atomic<uint16_t> findSearch_{0};
  uint8_t pairAddr_[6] = {};  // pairWith()'s, read by BtAppT after the work is posted
  // The Output screen's asks not handed to BtAppT yet (its queue was full).
  uint16_t askPending_ = 0;

  // Set on Bluetooth tasks, read anywhere.
  std::atomic<bool> linked_{false};     // the A2DP link as reported to the loop
  std::atomic<uint32_t> linkEvents_{0};  // linked_'s changes (linkEvents())
  std::atomic<bool> avrcpUp_{false};    // BtControl::avrcpOnLink(), published by PlayerA2dp
  std::atomic<uint32_t> linkSetups_{0};  // the radio link's set-ups (linkSetups()): RadioLinkNotes' count
  std::atomic<bool> streaming_{false};  // the stack reports the stream started
  std::atomic<uint8_t> streamState_{0};  // for stats(): StreamControl::State, bit 7 = held off
  // The link's signal and power mode, so a stutter can be told from a weak
  // link or a sniff: the RSSI delta BtAppT asks the controller for every 5 s
  // while linked (PlayerA2dp::pollLink), kept by the GAP callback (BTC task:
  // stored, never logged); the power mode from each ESP_BT_GAP_MODE_CHG_EVT,
  // with a count the loop logs every change by (update()). Unknown while
  // unlinked. For stats() and the "[stats] bt" line.
  static constexpr int16_t kRssiUnknown = INT16_MIN;
  static constexpr uint8_t kModeUnknown = 0xFF;
  std::atomic<int16_t> rssiDelta_{kRssiUnknown};
  std::atomic<uint8_t> linkMode_{kModeUnknown};   // esp_bt_pm_mode_t
  std::atomic<uint16_t> modeInterval_{0};         // the mode's interval, baseband slots of 0.625 ms
  std::atomic<uint32_t> modeChanges_{0};
  // The volume state, published by PlayerA2dp (BtAppT) for the UI and stats.
  std::atomic<uint8_t> volume_{kDefaultVolume};
  std::atomic<uint8_t> control_{0};  // AbsVolumePolicy::Mode
  std::atomic<int16_t> headsetVolume_{-1};
  std::atomic<uint16_t> headroom_{vol::kHeadroomQ15};
  std::atomic<uint16_t> delayReport_{0};  // 1/10 ms, from BtAppT

  // Loop task only.
  int8_t txMin_ = -1, txMax_ = -1;  // setTxPower()'s levels, -1: never set
  uint32_t modeLogged_ = 0;         // modeChanges_ as last logged by update()
  bool wantAudio_ = false;      // as last handed to BtAppT
  uint32_t nextTickMs_ = 0;
  int16_t unsentVolume_ = -1;   // a setVolume() BtAppT's queue had no room for yet
  int unsentStep_ = 0;          // stepVolume()s it had no room for yet
  int16_t unsentHeadroom_ = -1; // a setHeadroomDb() it had no room for yet
  bool forgetPending_ = false;  // a forgetDevice() not handed to BtAppT yet
  bool suspendPending_ = false; // a suspendPromptly() waiting for the pause to reach BtAppT
  uint32_t suspendPendingMs_ = 0;

  // The gain stage: requests from BtAppT, applied by the data callback.
  GainRamp gain_;
  // Bumped by BtAppT before every START and on every link: the next audio
  // after a pause in the callbacks belongs to a new stream (fade in).
  std::atomic<uint32_t> streamEpoch_{0};

  std::atomic<bool> forgotten_{false};  // set by BtAppT once it forgot the device
  std::atomic<bool> forgotForGood_{false};  // forgetDevice(forGood): no scan by name (NVS "bt_forgot")
  bool buildName_ = false;                  // begin()'s defaultSinkName isn't empty (a developer build)
  std::atomic<bool> bySignal_{false};       // Bs: the next scan takes a device close enough
  std::atomic<uint8_t> fresh_{0};           // Fresh: set by begin() (Boot) or BtAppT (Session)

  // Data callback only, apart from the atomics.
  DeclickReader reader_{kConsumerId};
  AudioTap* tap_ = nullptr;  // written only here; read by the loop
  StreamRestart restart_;  // when its audio fades in from 0
  bool wasShort_ = false;  // the last callback came up short (AudioShared::noteRead: a break's first)
  std::atomic<uint32_t> maxGapUs_{0};
  std::atomic<uint32_t> framesPulled_{0};
  // The equalizer: its curve set from any task, run here (1.3 KB, most of it
  // its float block: internal RAM, as BtSink is).
  EqStage eq_;
  std::atomic<uint32_t> eqCycles_{0};
  std::atomic<uint32_t> eqFrames_{0};
  // The task the data callback runs on (Bluedroid's BTC_TASK), noted at its
  // first call: stats() reads its stack's high-water mark. Never deleted:
  // nothing here takes the Bluetooth stack down.
  std::atomic<TaskHandle_t> dataTask_{nullptr};
};
