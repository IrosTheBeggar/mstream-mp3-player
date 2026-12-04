// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#include "audio/BtSink.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_bt.h>
#include <esp_cpu.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>

#include <algorithm>
#include <cstring>
#include <new>

#include "BtControl.h"
#include "RadioLinkNotes.h"
#include "ReconnectPlanner.h"
#include "SinkSearch.h"
#include "StreamRestart.h"
#include "VolumeMath.h"

namespace {
BtSink* sink = nullptr;  // ESP32-A2DP takes plain function pointers

// A pairing's tries (the library's retries, the one place they still run:
// every other page is ReconnectPlanner's).
constexpr int kReconnectTries = 3;
// BtAppT runs our handlers, which log and read/write NVS: the library's
// default of 3072 bytes is too tight (watch appTaskStackFree in the stats).
constexpr int kAppTaskStack = 6144;
constexpr UBaseType_t kEventQueueLength = 16;
// What the data callback played, for the beat tracker: ~0.74 s, 64 KB of PSRAM.
constexpr uint32_t kTapFrames = 32768;

// How long BtAppT waits, once the profiles are set up, before the Core2
// turns connectable and pages (PlayerA2dp::av_hdl_stack_evt()): time for
// Bluedroid's tasks to register the A2DP service. A connect that reached
// them before it would be asked of stream handle 0 (ESP-IDF 5.5.5's
// btc_av.c:364-390), which the stack drops without an answer
// (bta_av_ssm.c:406-410): its state machine would stay "opening" for good,
// where every later connect to the same device is ignored (btc_av.c:556-563)
// and a disconnect isn't handled. Those tasks run above BtAppT on its
// core, so the registration is done by the time esp_a2d_source_init()
// returns; this is the margin. (The library sleeps 10 s here.)
constexpr uint32_t kStackSettleMs = 300;
// How long a radio link the headphones opened themselves is left to them
// before the Core2 opens A2DP over it (PlayerA2dp::planStep()): they set
// the stream up in a second or two when they mean to.
constexpr uint32_t kTheirSetupMs = 4000;
// How often the loop lets BtAppT check its timers (stream retries, the delayed
// suspend, command and probe timeouts).
constexpr uint32_t kTickMs = 250;
// How long a pause from the headphones' key may take to reach the transport
// before the prompt suspend it asked for is dropped.
constexpr uint32_t kSuspendPromptlyForMs = 1000;
constexpr const char* kPrefsNamespace = "player";
constexpr const char* kPrefsSinkName = "bt_name";
// The Output screen's Forget: nothing is looked for by name until new
// headphones link (so the forgotten ones can't come back by themselves).
constexpr const char* kPrefsForgot = "bt_forgot";
// The console's Bf: the next boot is a fresh-unit test (cleared by it).
constexpr const char* kPrefsFresh = "bt_fresh";

// Name of the one bit set in an SBC configuration field (bit 3 first), or "?".
// Bit values: esp_a2dp_api.h ESP_A2D_SBC_CIE_*.
const char* bitName(unsigned bits, const char* b3, const char* b2, const char* b1, const char* b0) {
  switch (bits) {
    case 0x8: return b3;
    case 0x4: return b2;
    case 0x2: return b1;
    case 0x1: return b0;
    default: return "?";
  }
}

const char* controlName(AbsVolumePolicy::Mode m) {
  switch (m) {
    case AbsVolumePolicy::Mode::Absolute: return "headphones";
    case AbsVolumePolicy::Mode::Probing: return "asking";
    case AbsVolumePolicy::Mode::Software: break;
  }
  return "software";
}

constexpr uint8_t kHeldOffBit = 0x80;

// How often BtAppT asks the controller for the link's RSSI delta while
// linked (PlayerA2dp::pollLink): one HCI command, answered from the RSSI
// the controller measures on every packet it receives, so nothing goes
// over the air. In step with the loop's stats line.
constexpr uint32_t kRssiEveryMs = 5000;

// A link's power mode (esp_bt_pm_mode_t) by name, for the log and the stats.
const char* modeName(uint8_t mode) {
  switch (mode) {
    case ESP_BT_PM_MD_ACTIVE: return "active";
    case ESP_BT_PM_MD_HOLD: return "hold";
    case ESP_BT_PM_MD_SNIFF: return "sniff";
    case ESP_BT_PM_MD_PARK: return "park";
    default: return "?";
  }
}

const char* streamName(uint8_t published) {
  if (published & kHeldOffBit) return "held off";
  switch (static_cast<StreamControl::State>(published)) {
    case StreamControl::State::Started: return "started";
    case StreamControl::State::Checking:
    case StreamControl::State::Starting: return "starting";
    case StreamControl::State::Suspending: return "suspending";
    case StreamControl::State::Idle: break;
  }
  return "suspended";
}

// The HCI code in a status the stack hands the GAP callback for a radio
// link (btc_hci_to_esp_status(), btc_util.c:319-349: most come as
// 0x100 | code, seven as an esp_bt_status_t of their own); 0xff for a
// status that names no code (none should come: the stack maps every one).
unsigned hciCode(uint16_t status) {
  if (status & ESP_BT_STATUS_BASE_FOR_HCI_ERR) return status & 0xFFu;
  switch (status) {
    case ESP_BT_STATUS_SUCCESS: return 0x00;
    case ESP_BT_STATUS_PENDING: return 0x01;                 // unknown HCI command
    case ESP_BT_STATUS_TIMEOUT: return 0x10;                 // connection accept timeout
    case ESP_BT_STATUS_UNSUPPORTED: return 0x11;             // unsupported feature or parameter value
    case ESP_BT_STATUS_ERR_ILLEGAL_PARAMETER_FMT: return 0x12;
    case ESP_BT_STATUS_PARAM_OUT_OF_RANGE: return 0x30;
    case ESP_BT_STATUS_UNACCEPT_CONN_INTERVAL: return 0x3B;
    default: return 0xFF;
  }
}

// What an HCI code says of a link to the headphones (the Bluetooth Core
// specification's error codes, Vol 1 Part F), for the log.
const char* hciText(unsigned code) {
  switch (code) {
    case 0x04: return "no answer (the page timed out)";
    case 0x05: return "authentication failed";
    case 0x06: return "the headphones no longer have this pairing's key";
    case 0x08: return "the link timed out (out of range, or switched off)";
    case 0x09: return "too many connections";
    case 0x0B: return "a connection to them exists already (they were connecting too)";
    case 0x0D: return "refused: the headphones have no room for it (busy with another device?)";
    case 0x0E: return "refused for security reasons";
    case 0x0F: return "refused: the headphones don't take this device";
    case 0x10: return "not accepted in time";
    case 0x13: return "closed by the headphones";
    case 0x14: return "closed by the headphones (low on resources)";
    case 0x15: return "closed by the headphones (switching off)";
    case 0x16: return "closed by the Core2";
    case 0x1F: return "unspecified error";
    case 0x22: return "the headphones stopped answering during the set-up (LMP response timeout)";
    case 0x23: return "the two set-ups collided";
    case 0x3D: return "the link's integrity check failed";
    case 0x3E: return "the connection couldn't be established";
    default: return "failed";
  }
}

// A Bluetooth address as one word, so another task can read it without a lock.
// 0 = none (no device has the all-zero address).
uint64_t packBda(const uint8_t* bda) {
  uint64_t v = 0;
  for (int i = 0; i < ESP_BD_ADDR_LEN; ++i) v = (v << 8) | bda[i];
  return v;
}
}  // namespace

// ESP32-A2DP v1.8.11's source, with what a phone-like player needs and the
// library doesn't do: a media stream that starts on demand and isn't
// restarted against the headphones' will, reconnecting after every drop, AVRCP
// absolute volume without echoes or a second volume stage, and the AVRCP
// target for the headphones' buttons.
//
// The library's own media handling is bypassed: media-control acks, audio
// states and codec reports never reach its state machine (its connecting
// handler takes any of them as "connected", and its connected handler starts
// a stream on every heartbeat). BtControl (the stream and the volume) and
// ReconnectPlanner (lib/core, host-tested) make the decisions; this class
// only wires them to the stack and carries them out (BtControl::Io).
//
// Finding the headphones while no link is up is ReconnectPlanner's (a burst
// of pages, a back-off, then resting connectable; a scan by name only with
// none remembered and a name to look for: SinkSearch): the library's own
// auto-reconnect is kept disarmed (is_autoreconnect_allowed false) except
// during a pairing, so its "retries exhausted: start discovery" branch
// never runs. Its heartbeat and BtAppT's ticks from the loop step the
// planner. Its stack-up isn't used (av_hdl_stack_evt() does the same
// set-up): it kept the Core2 unconnectable and silent for 10 s, then paged
// or scanned by itself; here the Core2 is connectable 0.3 s after the
// profiles are set up, and the boot's first page is the planner's.
//
// Every page says what it came to (app_gap_callback's notes of the radio
// link, the ACL: aclOpened(), aclClosed()): no answer (the page timed
// out), answered and after how long, or answered and then what closed it,
// by the HCI code. So does a link the headphones open themselves.
//
// Every handler runs on the library's app task (BtAppT), which drains its
// event queue, except app_gap_callback and app_rc_tg_callback (Bluedroid's BTC
// task). The loop task never touches this state: it posts work to BtAppT
// (requestStream, requestVolume*, requestTick, requestSuspendNow, requestForget).
//
// Bluedroid's BTC task (BTC_TASK) also runs the data callback (BtSink::onData):
// ESP-IDF 5.5's A2DP source has no media task of its own
// (btc_a2dp_source_startup(): btc_aa_src_task_hdl = btc_get_current_thread(),
// and its media timer posts there). So audio shares that task with
// app_gap_callback, app_rc_tg_callback, BtSink::onDeviceFound and the
// library's app_a2d_callback and app_rc_ct_callback. Those hand their events
// to BtAppT through bt_app_work_dispatch(): a malloc, then up to 10 ms of
// waiting for room in BtAppT's queue (BluetoothA2DPCommon.cpp:547; 20
// entries). BtAppT must keep its queue drained (no long work in its handlers,
// the loop's requests only a few at a time), or every such event can block
// BTC_TASK, and with it the audio, for 10 ms.
//
// Library internals relied on (ESP32-A2DP v1.8.11, pinned in platformio.ini;
// re-check on any upgrade): BluetoothA2DPSource.cpp's file-local
// BT_APP_HEART_BEAT_EVT 0xff00 (:21) and BT_APP_EVT_STACK_UP 0 (:24-26); the
// protected members s_a2d_state, s_connecting_heatbeat_count, discovery_active,
// peer_bd_addr, last_connection, reconnect_status, reconnect_retries,
// max_reconnect_retries, is_autoreconnect_allowed, last_heart_beat,
// app_task_handle (BluetoothA2DPSource.h:279-305, BluetoothA2DPCommon.h:373-416)
// and discoverability (BluetoothA2DPCommon.h:464); ccall_av_hdl_avrc_tg_evt.
// For the stack-up done here instead of the library's
// (BluetoothA2DPSource.cpp:510-565: compare the two on any upgrade): dev_name,
// is_passthru_active, avrc_rn_events, s_tmr, and the callbacks it registers
// with the stack, ccall_app_gap_callback, ccall_app_rc_ct_callback,
// ccall_app_rc_tg_callback, ccall_app_a2d_callback, ccall_bt_app_a2d_data_cb
// and ccall_a2d_app_heart_beat (BluetoothA2DPCommon.h:157-168,
// BluetoothA2DPSource.h:43-46).
class PlayerA2dp : public BluetoothA2DPSource, private BtControl::Io {
public:
  enum Work : uint16_t {
    kWantOff, kWantOn, kTick, kSuspendNow, kForget,
    // The Output screen's asks (BtSink::connect() ...).
    kConnect, kDisconnect, kPairScanOn, kPairScanOff, kPairScanPause, kPairWith,
    // Power measurements: the background search rests now / starts again.
    kBgPause, kBgResume,
    // The sleep timer, the idle power-off: let go of the headphones, then rest (connectable).
    kRelease,
    // The console's Bn / Bn0: the fresh-unit test for this session, on / off.
    kFreshOn, kFreshOff,
  };
  static constexpr uint16_t kVolumeStep = 0x100;  // onVolumeWork: low byte is a signed step

  PlayerA2dp() {
    // Connectable while unconnected (see av_hdl_stack_evt), never discoverable:
    // the Core2 is a source and shouldn't show up in phones' device lists.
    // Set directly: set_discoverability() would call into a stack not yet up.
    discoverability = ESP_BT_NON_DISCOVERABLE;
  }

  // ---- loop task: work for BtAppT. false when its queue was full. ----
  bool requestStream(bool want) { return dispatch(onWork, want ? kWantOn : kWantOff); }
  bool requestTick() { return dispatch(onWork, kTick); }
  bool requestSuspendNow() { return dispatch(onWork, kSuspendNow); }
  bool requestForget() { return dispatch(onWork, kForget); }
  bool request(Work w) { return dispatch(onWork, w); }
  bool requestVolumeSet(uint8_t percent) { return dispatch(onVolumeWork, percent); }
  bool requestVolumeStep(int delta) {
    return dispatch(onVolumeWork, kVolumeStep | static_cast<uint8_t>(static_cast<int8_t>(delta)));
  }
  bool requestHeadroom(uint8_t db) { return dispatch(onHeadroomWork, db); }
  // BtAppT has finished starting the stack (av_hdl_stack_evt(): under a second).
  bool ready() const { return ready_.load(); }

  // Before start(), while BtAppT and the data callback don't run yet.
  void initVolume() {
    sink->gain_.reset(ctl_.volume().gainQ15());
    publish();
  }

  TaskHandle_t appTask() const { return app_task_handle; }

  // Any task: the device linked now is `bda`.
  bool linkedTo(const uint8_t* bda) const { return isLinked(bda); }

  // What the Output card shows (BtLink), for the loop task. BtAppT (and
  // once from begin(), right after start() read the remembered address).
  void publishLink();

  // Loop task, only when BtAppT couldn't do forgetPeer() and a restart
  // follows (which clears RAM): the NVS copy alone.
  void eraseStoredPeer() {
    esp_bd_addr_t none = {0, 0, 0, 0, 0, 0};
    write_address(last_bda_nvs_name(), none);
  }

  // The library's volume both scales the PCM and sends AVRCP absolute volume,
  // and returns early on an unchanged value (BluetoothA2DPCommon.h:232-246).
  // BtSink does both itself; nothing may call this.
  void set_volume(uint8_t) override {}

protected:
  // Data callback, on Bluedroid's BTC task (see above). No library volume
  // stage: BtSink::onData applies ours. (The library would run
  // its A2DPVolumeControl, BluetoothA2DPSource.cpp:188-192.)
  int32_t get_audio_data_volume(uint8_t* data, int32_t len) override { return get_audio_data(data, len); }

  // The library's controller start (BluetoothA2DPCommon.cpp:403), then the
  // TX power (BtSink::setTxPower()): the controller is enabled and Bluedroid
  // isn't yet, so it comes before any page, scan or page scan (the first
  // page is the planner's, once the stack is up: av_hdl_stack_evt()).
  bool bt_start() override {
    if (!BluetoothA2DPSource::bt_start()) return false;
    sink->applyTxPower("from the stack's start");
    return true;
  }

  // connect_to() calls this before paging (BluetoothA2DPCommon.cpp:100); the
  // library makes us non-connectable there (BluetoothA2DPSource.h:374-376).
  void set_scan_mode_connectable_default() override { set_scan_mode_connectable(!linkUp_.load()); }

  // Every page goes through here: ReconnectPlanner's (the boot's too) and a
  // pairing's (the library's retries: handle_reconnect_logic() counts
  // reconnect_retries down, then calls it). For the Output card's "try 2
  // of 3", the planner's timing, and what the page came to (aclOpened()).
  bool connect_to(esp_bd_addr_t peer) override {
    if (packBda(peer) == 0) return false;  // nobody to page
    const uint32_t now = millis();
    reconnect_.pageMade(now);
    pageMs_ = now;
    pageOpen_ = true;
    // The library gives a connection up at the second heartbeat it sees
    // one under way, and counts them across pages (reset only on a link):
    // each page gets its own two (10-20 s), so one answered late isn't
    // taken for over, and paged again, while its link is being set up.
    s_connecting_heatbeat_count = 0;
    attempt_ = pairing_ ? static_cast<uint8_t>(std::max(1, std::min(max_reconnect_retries - reconnect_retries, 9)))
                        : static_cast<uint8_t>(reconnect_.burstTry());
    const bool ok = BluetoothA2DPCommon::connect_to(peer);
    // Over a radio link to them already up with no A2DP (a back-off's page
    // over one that lingers, a burst's over theirs): A2DP's open goes over
    // it with no new radio link, its SDP and set-up again (RadioLinkNotes::
    // paged(): counted as a new set-up, held anew by the card's scheduler).
    if (ok) acl_.paged(packBda(peer));
    publishLink();
    return ok;
  }

  // The remembered address (NVS "src_bda"): every read and write of it
  // comes through here (the library's start(), rememberPeer(),
  // forgetPeer(), pairFailed(), eraseStoredPeer(), a scan's find). In a
  // fresh-unit test it lives in RAM instead, as if NVS had none: the
  // stored one isn't read, erased or changed.
  bool read_address(const char* name, esp_bd_addr_t& bda) override {
    if (sink->fresh() == BtSink::Fresh::No) return BluetoothA2DPCommon::read_address(name, bda);
    if (!testStored_) return false;
    std::memcpy(bda, testBda_, ESP_BD_ADDR_LEN);
    return true;
  }
  bool write_address(const char* name, esp_bd_addr_t bda) override {
    if (sink->fresh() == BtSink::Fresh::No) return BluetoothA2DPCommon::write_address(name, bda);
    std::memcpy(testBda_, bda, ESP_BD_ADDR_LEN);
    testStored_ = packBda(bda) != 0;
    Serial.println("[bt] fresh-unit test: the remembered address kept in RAM only (the stored one is untouched)");
    return true;
  }

  void bt_app_av_sm_hdlr(uint16_t event, void* param) override;
  void bt_av_hdl_avrc_ct_evt(uint16_t event, void* param) override;
  void av_hdl_stack_evt(uint16_t event, void* param) override;
  void av_hdl_avrc_tg_evt(uint16_t event, void* param) override;
  // BTC task.
  void app_gap_callback(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t* param) override;
  void app_rc_tg_callback(esp_avrc_tg_cb_event_t event, esp_avrc_tg_cb_param_t* param) override;

private:
  // File-local in BluetoothA2DPSource.cpp, mirrored here (v1.8.11).
  static constexpr uint16_t kStackUpEvt = 0;         // BT_APP_EVT_STACK_UP (:24-26)
  static constexpr uint16_t kHeartBeatEvt = 0xff00;  // BT_APP_HEART_BEAT_EVT (:21)
  // Our transaction labels for SET_ABSOLUTE_VOLUME. The library uses 0-4
  // (BluetoothA2DPCommon.h:149-153, BluetoothA2DPSource.cpp:20, :1003).
  static constexpr uint8_t kFirstLabel = 8;
  static constexpr uint8_t kLastLabel = 15;

  bool dispatch(bt_app_cb_t cb, uint16_t event) { return bt_app_work_dispatch(cb, event, nullptr, 0, nullptr); }
  static void onWork(uint16_t work, void*);
  static void onVolumeWork(uint16_t work, void*);
  static void onHeadroomWork(uint16_t db, void*);

  // What the stack reports of a radio link (the ACL under A2DP), handed
  // from app_gap_callback (BTC task) to BtAppT, which says what it means:
  // every page's result (HCI's Connection Complete: a status for a page
  // nobody answered too), a link the headphones open themselves, and why
  // a link closed (HCI's Disconnection Complete).
  struct AclNote {
    uint8_t bda[ESP_BD_ADDR_LEN];
    uint16_t status;  // esp_bt_status_t: the connection's result, or the reason it closed
  };
  enum AclWork : uint16_t { kAclOpened, kAclClosed };
  static void onAclWork(uint16_t what, void* note);
  void aclOpened(const AclNote& n);
  void aclClosed(const AclNote& n);
  // BtSink::linkSetups() from acl_'s count: after each change of acl_
  // (aclOpened(), aclClosed()), and from publishLink() (every tick, and
  // after the link's rise and fall, a page, Forget, a pairing's start and
  // its failure, Bn), so each change reaches the loop at once or within
  // 250 ms. BtAppT, the one writer (but for publishLink()'s call from
  // begin(), before the stack is up, when it is 0).
  void noteSetup();
  bool remembers(const uint8_t* bda) const {
    return packBda(bda) != 0 && (std::memcmp(bda, last_connection, ESP_BD_ADDR_LEN) == 0 ||
                                 std::memcmp(bda, peer_bd_addr, ESP_BD_ADDR_LEN) == 0);
  }

  bool isLinked(const uint8_t* bda) const { return linkUp_ && packBda(bda) == linkedBda_.load(); }
  bool acceptable(const uint8_t* bda) const;
  void beginLinkUp(const uint8_t* bda);
  void finishLinkUp(const esp_a2d_cb_param_t& a2d);
  void linkDown(const esp_a2d_cb_param_t& a2d);
  void heartbeat();
  // BtAppT's ticks and heartbeats: ReconnectPlanner decides, this carries it out.
  void planStep(uint32_t nowMs);
  // BtAppT's ticks: the link's RSSI delta asked of the controller every
  // kRssiEveryMs while linked; the answer is app_gap_callback's.
  void pollLink(uint32_t nowMs);
  void notePhase(ReconnectPlanner::Phase before, uint32_t nowMs);
  ReconnectPlanner::Lib libState() const;
  void rememberPeer(const uint8_t* bda);
  void forgetPeer();
  void logCodec(const esp_a2d_mcc_t& mcc);
  // The Output screen (BtAppT).
  void userConnect();
  void userDisconnect();
  void pairScan(bool on);
  void pairScanPause();
  void setBackground(bool on);
  void userRelease();
  void freshSession(bool on);  // the console's Bn / Bn0
  // Bs is used up (its scan is over, or something else took the radio):
  // `why` begins the log line. Nothing when it wasn't armed.
  void endBySignal(const char* why);
  void startPairing(const uint8_t* bda);
  void pairFailed(const char* why);
  void noteDiscovery(const esp_bt_gap_cb_param_t& param);  // BTC task

  // BtControl::Io (BtAppT)
  bool mediaCtrl(StreamControl::Cmd cmd) override;
  void sendAbsoluteVolume(uint8_t absolute) override;
  void setGain(uint16_t q15, BtControl::GainMove move) override;
  void volumeChanged() override;
  void volumeModeChanged(AbsVolumePolicy::Mode mode, bool probeUnanswered) override;
  void remoteSuspend() override;
  void commandGaveUp() override;
  void streamStarted(uint32_t afterMs) override;
  void publish() override;

  // Also read on the BTC task.
  std::atomic<bool> linkUp_{false};
  std::atomic<bool> pairScan_{false};  // the Pair screen's scan: list, don't connect
  std::atomic<uint64_t> linkedBda_{0};  // packBda() of the linked device, 0 while unlinked
  std::atomic<bool> ready_{false};
  // The fresh-unit test's remembered address (read_address()): BtAppT, and
  // the loop's eraseStoredPeer() when BtAppT couldn't.
  uint8_t testBda_[ESP_BD_ADDR_LEN] = {};
  bool testStored_ = false;

  // BtAppT only from here on.
  BtControl ctl_{*this, BtSink::kDefaultVolume};
  ReconnectPlanner reconnect_;
  RadioMeter radio_;  // the share of time paging or scanning, per minute
  uint32_t rssiDueMs_ = 0;  // pollLink(): when the next read is due
  uint8_t label_ = kFirstLabel;
  bool codecLogged_ = false;
  bool delayLogged_ = false;
  bool lateProbe_ = false;  // the last probe logged was a late one (its timeout)
  // The Output screen's state (BtAppT).
  bool userOff_ = false;         // the listener let go: no paging, no scanning, none let in
  bool offBeforeScan_ = false;   // userOff_ when the pair scan began
  bool pairPage_ = false;        // the Pair screen is up, its scan stopped (2 min, the screen off): nothing to plan
  bool pairing_ = false;         // connecting to a device picked on the Pair screen
  bool pendingPair_ = false;     // ... once the link that is up has gone
  uint8_t pendingAddr_[ESP_BD_ADDR_LEN] = {};
  uint8_t attempt_ = 0;          // the last page's try number
  bool releasing_ = false;       // let go (userRelease()): the drop rests instead of paging them
  // What a page came to, for the log (aclOpened(), aclClosed()).
  bool pageOpen_ = false;        // a page (connect_to()) whose radio link hasn't been reported yet
  uint32_t pageMs_ = 0;          // when it was made
  // The remembered headphones' radio link: up, opened by them (planStep()
  // leaves A2DP to them a while), A2DP up over it; the link being set up
  // (noteSetup(), BtSink::linkSetups()).
  RadioLinkNotes acl_;
};

namespace {
PlayerA2dp a2dp;
}  // namespace

// ---- PlayerA2dp: work posted by the loop task ----

void PlayerA2dp::onWork(uint16_t work, void*) {
  const uint32_t now = millis();
  switch (work) {
    case kWantOn:
    case kWantOff:
      a2dp.ctl_.setWanted(work == kWantOn, now);
      break;
    case kTick:
      a2dp.ctl_.tick(now);
      a2dp.planStep(now);
      a2dp.pollLink(now);
      a2dp.publishLink();
      break;
    case kSuspendNow:
      a2dp.ctl_.suspendNow(now);
      break;
    case kForget:
      a2dp.forgetPeer();
      break;
    case kConnect:
      a2dp.userConnect();
      break;
    case kDisconnect:
      a2dp.userDisconnect();
      break;
    case kPairScanOn:
    case kPairScanOff:
      a2dp.pairScan(work == kPairScanOn);
      break;
    case kPairScanPause:
      a2dp.pairScanPause();
      break;
    case kBgPause:
    case kBgResume:
      a2dp.setBackground(work == kBgResume);
      break;
    case kRelease:
      a2dp.userRelease();
      break;
    case kFreshOn:
    case kFreshOff:
      a2dp.freshSession(work == kFreshOn);
      break;
    case kPairWith:
      a2dp.pairScan(false);
      if (a2dp.linkUp_ && packBda(sink->pairAddr_) != a2dp.linkedBda_.load()) {
        // The link that is up goes first; linkDown() starts the pairing.
        std::memcpy(a2dp.pendingAddr_, sink->pairAddr_, ESP_BD_ADDR_LEN);
        a2dp.pendingPair_ = true;
        a2dp.pairing_ = true;
        a2dp.userOff_ = false;
        Serial.printf("[bt] pair: letting go of %s first\n", a2dp.to_str(a2dp.peer_bd_addr));
        esp_a2d_source_disconnect(a2dp.peer_bd_addr);
      } else if (!a2dp.linkUp_) {
        a2dp.startPairing(sink->pairAddr_);
      }
      break;
  }
  if (work != kTick) a2dp.publishLink();
}

void PlayerA2dp::onVolumeWork(uint16_t work, void*) {
  if (work & kVolumeStep) {
    a2dp.ctl_.stepVolume(static_cast<int8_t>(work & 0xFF), millis());
  } else {
    a2dp.ctl_.setVolume(static_cast<uint8_t>(std::min<int>(100, work & 0xFF)), millis());
  }
}

// A diagnostic: our fixed attenuation, -db dB.
void PlayerA2dp::onHeadroomWork(uint16_t db, void*) {
  a2dp.ctl_.setHeadroom(vol::dbToQ15(-static_cast<float>(db)), millis());
}

// Forgets the remembered headphones in NVS and RAM. On BtAppT, which also
// pages, accepts and re-arms with last_connection: no torn address, and a
// link coming up can't write the old one back afterwards.
// clean_last_connection() would skip the NVS write once the library's
// reconnect retries ran out (BluetoothA2DPCommon.cpp:278-281).
void PlayerA2dp::forgetPeer() {
  esp_bd_addr_t none = {0, 0, 0, 0, 0, 0};
  write_address(last_bda_nvs_name(), none);
  std::memset(last_connection, 0, ESP_BD_ADDR_LEN);
  if (!linkUp_) std::memset(peer_bd_addr, 0, ESP_BD_ADDR_LEN);
  // Nothing to page any more (the library would page the zero address).
  reconnect_status = NoReconnect;
  is_autoreconnect_allowed = false;
  pairing_ = false;
  pendingPair_ = false;
  acl_.forget();  // (the radio link's notes are about the remembered address; kept while linked)
  Serial.println("[bt] forgot the remembered headphones");
  sink->forgotten_.store(true, std::memory_order_release);
}

// ---- PlayerA2dp: A2DP ----

void PlayerA2dp::bt_app_av_sm_hdlr(uint16_t event, void* param) {
  auto* a2d = static_cast<esp_a2d_cb_param_t*>(param);
  switch (event) {
    case ESP_A2D_CONNECTION_STATE_EVT: {
      auto& c = a2d->conn_stat;
      if (!acceptable(c.remote_bda)) {
        // Something other than the remembered headphones connecting in. The
        // library would take it as ours: in DISCOVERING it ignores the event
        // but still reports it (BluetoothA2DPSource.cpp:628-634).
        if (c.state == ESP_A2D_CONNECTION_STATE_CONNECTED) {
          Serial.printf("[bt] refused %s: not the remembered headphones\n", to_str(c.remote_bda));
          esp_a2d_source_disconnect(c.remote_bda);
        }
        return;
      }
      if (c.state == ESP_A2D_CONNECTION_STATE_DISCONNECTED && !linkUp_) {
        // A try's end without a link. The radio link came up for it (the
        // page was answered, or they connected in): say so, the reason is
        // the radio link's when it closes (aclClosed()).
        pageOpen_ = false;
        if (acl_.up() && !acl_.linked()) {
          Serial.println("[bt] connect: the radio link was up, but A2DP didn't come up over it");
        }
      }
      if (c.state == ESP_A2D_CONNECTION_STATE_CONNECTED) {
        if (linkUp_) return;  // a repeated report of the link that is up
        beginLinkUp(c.remote_bda);
        BluetoothA2DPSource::bt_app_av_sm_hdlr(event, param);  // callbacks (the loop hears of it); state machine
        finishLinkUp(*a2d);
      } else if (c.state == ESP_A2D_CONNECTION_STATE_DISCONNECTED && !linkUp_ && pairing_ && !pendingPair_ &&
                 reconnect_retries <= 0) {
        // The last try to pair failed: stop there (the library would go on
        // to scan by name and could connect to something else).
        reconnect_.pageEnded(millis());
        pairFailed("no answer to the last try");
      } else {
        // Unlinked, a DISCONNECTED answers a page: nobody took it. (Before
        // the library sees it: during a pairing it pages again at once.)
        // Outside a pairing the library is disarmed and does nothing more;
        // the planner's next step decides (a burst's next page, after its
        // pause).
        if (c.state == ESP_A2D_CONNECTION_STATE_DISCONNECTED && !linkUp_) reconnect_.pageEnded(millis());
        BluetoothA2DPSource::bt_app_av_sm_hdlr(event, param);
        if (c.state == ESP_A2D_CONNECTION_STATE_DISCONNECTED) linkDown(*a2d);
      }
      return;
    }
    case ESP_A2D_AUDIO_STATE_EVT: {
      if (!isLinked(a2d->audio_stat.remote_bda)) return;
      const bool started = a2d->audio_stat.state == ESP_A2D_AUDIO_STATE_STARTED;
      ctl_.audioState(started, millis());
      if (started && !codecLogged_) {
        Serial.println("[bt] codec: not reported by the stack for this connection");
        codecLogged_ = true;
      }
      return;
    }
    case ESP_A2D_AUDIO_CFG_EVT:
      // Arrives while the link is still opening, before CONNECTED. The library
      // would take it as "connected" and send CHECK_SRC_RDY (:742-749).
      if (acceptable(a2d->audio_cfg.remote_bda)) logCodec(a2d->audio_cfg.mcc);
      return;
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 3, 0)
    case ESP_A2D_REPORT_SNK_DELAY_VALUE_EVT: {
      // Kept from every report (the dancing figure's timing), logged once.
      const unsigned d = a2d->a2d_report_delay_value_stat.delay_value;  // 1/10 ms
      sink->delayReport_.store(static_cast<uint16_t>(d), std::memory_order_relaxed);
      if (!delayLogged_) {
        delayLogged_ = true;
        Serial.printf("[bt] headphones report %u.%u ms of delay\n", d / 10, d % 10);
      }
      return;
    }
#endif
    case ESP_A2D_MEDIA_CTRL_ACK_EVT: {
      // Before the link is up these answer the library's connecting-state
      // probes (:748, :752); StreamControl ignores them then.
      StreamControl::Cmd cmd;
      switch (a2d->media_ctrl_stat.cmd) {
        case ESP_A2D_MEDIA_CTRL_CHECK_SRC_RDY: cmd = StreamControl::Cmd::CheckReady; break;
        case ESP_A2D_MEDIA_CTRL_START: cmd = StreamControl::Cmd::Start; break;
        case ESP_A2D_MEDIA_CTRL_SUSPEND: cmd = StreamControl::Cmd::Suspend; break;
        default: return;
      }
      ctl_.mediaAck(cmd, a2d->media_ctrl_stat.status == ESP_A2D_MEDIA_CTRL_ACK_SUCCESS, millis());
      return;
    }
    case kHeartBeatEvt:
      heartbeat();
      return;
    default:
      break;
  }
  BluetoothA2DPSource::bt_app_av_sm_hdlr(event, param);
}

// The linked headphones; while unlinked, the remembered ones, or the device
// we are connecting to ourselves (picked during discovery).
bool PlayerA2dp::acceptable(const uint8_t* bda) const {
  if (linkUp_) return isLinked(bda);
  if (userOff_) return false;  // the listener disconnected: none come back by themselves
  return std::memcmp(bda, last_connection, ESP_BD_ADDR_LEN) == 0 ||
         std::memcmp(bda, peer_bd_addr, ESP_BD_ADDR_LEN) == 0;
}

// Before the library's callbacks tell the loop: the BTC task's filters must
// know the link, and the gain must be at the safe level (snapped) before any
// media can flow, even a stream the headphones start themselves.
void PlayerA2dp::beginLinkUp(const uint8_t* bda) {
  linkedBda_ = packBda(bda);
  linkUp_ = true;
  sink->streamEpoch_.fetch_add(1, std::memory_order_release);  // its first audio fades in
  // Its signal is read from the next tick (pollLink()); a link is in active
  // mode until the controller reports a change (one may have come while
  // the link was set up: kept).
  sink->rssiDelta_.store(BtSink::kRssiUnknown, std::memory_order_relaxed);
  if (sink->linkMode_.load(std::memory_order_relaxed) == BtSink::kModeUnknown) {
    sink->linkMode_.store(ESP_BT_PM_MD_ACTIVE, std::memory_order_relaxed);
  }
  ctl_.linkUp(millis());
}

void PlayerA2dp::finishLinkUp(const esp_a2d_cb_param_t& a2d) {
  uint8_t bda[ESP_BD_ADDR_LEN];
  std::memcpy(bda, a2d.conn_stat.remote_bda, ESP_BD_ADDR_LEN);
  // Also for connections the library's state machine ignores: made by the
  // headphones, or while it was discovering (BluetoothA2DPSource.cpp:632-634).
  s_a2d_state = APP_AV_STATE_CONNECTED;
  s_connecting_heatbeat_count = 0;
  std::memcpy(peer_bd_addr, bda, ESP_BD_ADDR_LEN);
  rememberPeer(bda);
  reconnect_.linked();
  pageOpen_ = false;
  // Its radio link (aclClosed() says why it closes); the set-up's end,
  // counted after the library's callbacks counted the link's rise
  // (BtSink::linkSetups()).
  acl_.linkUp(packBda(bda));
  // Unconditionally: discovery_active is only set once the stack reports the
  // start, which may still be on its way. Harmless when nothing runs.
  esp_bt_gap_cancel_discovery();
  set_scan_mode_connectable(false);
  esp_bt_gap_read_remote_name(bda);  // for the UI after an automatic reconnect
  if (pairing_) Serial.printf("[bt] pair: %s is now the remembered headphones\n", to_str(bda));
  if (sink->forgotForGood_.load()) sink->setForgotForGood(false);  // headphones again
  endBySignal("linked");
  pairing_ = false;
  pendingPair_ = false;
  userOff_ = false;
  Serial.printf("[bt] A2DP up (%s), audio MTU %u\n", to_str(bda), static_cast<unsigned>(a2d.conn_stat.audio_mtu));
  publishLink();
}

void PlayerA2dp::linkDown(const esp_a2d_cb_param_t& a2d) {
  if (!linkUp_.exchange(false)) return;
  linkedBda_ = 0;
  acl_.linkDown();  // (its radio link may stay up: a relink over it is no set-up)
  s_a2d_state = APP_AV_STATE_UNCONNECTED;  // the heartbeat's reconnect logic takes over
  codecLogged_ = false;
  delayLogged_ = false;
  sink->delayReport_.store(0, std::memory_order_relaxed);  // the next headphones report their own
  sink->rssiDelta_.store(BtSink::kRssiUnknown, std::memory_order_relaxed);  // the next link's is read afresh
  sink->linkMode_.store(BtSink::kModeUnknown, std::memory_order_relaxed);
  sink->modeInterval_.store(0, std::memory_order_relaxed);
  Serial.printf("[bt] A2DP down (%s)\n",
                a2d.conn_stat.disc_rsn == ESP_A2D_DISC_RSN_ABNORMAL ? "signal lost" : "closed");
  ctl_.linkDown(millis());
  sink->setCodec("", 0);
  // The headphones may come back by themselves (unless the listener let go).
  set_scan_mode_connectable(!userOff_);
  if (pendingPair_) {
    pendingPair_ = false;
    startPairing(pendingAddr_);
  } else if (releasing_ && !userOff_) {
    // Let go (userRelease(): the sleep timer, the idle power-off): nobody is listening.
    // Resting, still connectable: no pages, they come back when switched
    // on (or a play pages them: PlayGate). The output stays Bluetooth.
    releasing_ = false;
    reconnect_.rest();
    Serial.println("[bt] reconnect: resting (let go: the sleep timer, or turning off): no pages or scans, still connectable");
  } else if (!userOff_) {
    // Lost: a burst of pages from the next tick, then the back-off.
    reconnect_.start(ReconnectPlanner::Why::Drop, has_last_connection(), sink->scanAllowed(false), millis());
    Serial.println("[bt] reconnect: paging them (3 tries, then now and then; resting after 15 min, or at once "
                   "after the tries while nobody is around)");
  }
  publishLink();
}

// The library's 10 s heartbeat.
void PlayerA2dp::heartbeat() {
  // Unlinked it can't be connected (e.g. a link the library never saw close).
  if (!linkUp_ && s_a2d_state == APP_AV_STATE_CONNECTED) s_a2d_state = APP_AV_STATE_UNCONNECTED;
  if (linkUp_) {
    // Connected, the library would start an idle stream (BluetoothA2DPSource.cpp:807-812).
    last_heart_beat = get_millis();
    publishLink();
    return;
  }
  // A pairing whose tries are used up (the last page had a heartbeat to
  // answer): it failed; the library would scan by name next.
  if (pairing_ && reconnect_retries <= 0) {
    pairFailed("no answer");
    return;
  }
  // The library's own heartbeat only where it has something to do: a
  // pairing's retries (armed only then: :675-683, :700-708), and the
  // 2-heartbeat timeout of a connection it makes itself (the boot's page, a
  // device a scan by name found: :750-757). Disarmed, its unconnected
  // handler does nothing.
  if (pairing_ || s_a2d_state == APP_AV_STATE_CONNECTING) BluetoothA2DPSource::bt_app_av_sm_hdlr(kHeartBeatEvt, nullptr);
  planStep(millis());
  publishLink();
}

// BtAppT's ticks (every 250 ms from the loop): the link's RSSI delta from
// the controller every kRssiEveryMs while linked, for the stats line. The
// answer comes to app_gap_callback (ESP_BT_GAP_READ_RSSI_DELTA_EVT).
void PlayerA2dp::pollLink(uint32_t nowMs) {
  if (!linkUp_ || static_cast<int32_t>(nowMs - rssiDueMs_) < 0) return;
  rssiDueMs_ = nowMs + kRssiEveryMs;
  esp_bt_gap_read_rssi_delta(peer_bd_addr);
}

ReconnectPlanner::Lib PlayerA2dp::libState() const {
  switch (s_a2d_state) {
    case APP_AV_STATE_UNCONNECTED: return ReconnectPlanner::Lib::Unconnected;
    case APP_AV_STATE_CONNECTED: return linkUp_ ? ReconnectPlanner::Lib::Other : ReconnectPlanner::Lib::Unconnected;
    case APP_AV_STATE_CONNECTING: return ReconnectPlanner::Lib::Connecting;
    case APP_AV_STATE_DISCOVERING: return ReconnectPlanner::Lib::Discovering;
    default: return ReconnectPlanner::Lib::Other;
  }
}

// BtAppT's ticks (every 250 ms from the loop) and heartbeats.
void PlayerA2dp::planStep(uint32_t nowMs) {
  radio_.sample(nowMs, reconnect_.pageOnItsWay(nowMs) || discovery_active || pairScan_);
  sink->radioBusy_.store(static_cast<int8_t>(radio_.lastMinutePercent()), std::memory_order_relaxed);
  // The listener's: let go, the Pair screen (scanning, or up with its scan
  // stopped), a pairing (the library's tries). Nothing to plan until they
  // are done.
  if (linkUp_ || userOff_ || pairScan_ || pairPage_ || pairing_ || pendingPair_) {
    sink->reconnectPhase_.store(static_cast<uint8_t>(reconnect_.phase()), std::memory_order_relaxed);
    return;
  }
  // The headphones opened a radio link themselves and set no A2DP up over
  // it (kTheirSetupMs): the Core2 does, as a phone does when a headset
  // connects and stops short. Resting or backing off, nothing else would
  // (a burst under way gets there by itself: below). A burst: its first
  // try goes over their link, no page needed.
  const bool theirsWaiting = acl_.theirsWaiting();
  const int32_t theirsForMs = static_cast<int32_t>(nowMs - acl_.upAtMs());
  if (theirsWaiting && theirsForMs >= static_cast<int32_t>(kTheirSetupMs) && has_last_connection() &&
      reconnect_.phase() != ReconnectPlanner::Phase::Burst && s_a2d_state != APP_AV_STATE_CONNECTING) {
    acl_.theirsHandled();  // once for this link
    Serial.println("[bt] the headphones' own radio link brought no A2DP: connecting over it from here");
    s_a2d_state = APP_AV_STATE_UNCONNECTED;
    // (Nobody asked: a drop's burst of three, not an ask's eight.)
    reconnect_.start(ReconnectPlanner::Why::Drop, true, sink->scanAllowed(false), nowMs);
  }
  const ReconnectPlanner::Phase before = reconnect_.phase();
  const ReconnectPlanner::In in{false,
                                libState(),
                                discovery_active,
                                has_last_connection(),
                                sink->scanAllowed(false),
                                sink->quiet_.load(std::memory_order_relaxed),
                                nowMs};
  switch (reconnect_.step(in)) {
    case ReconnectPlanner::Do::Page: {
      // The headphones opened the radio link themselves a moment ago:
      // A2DP is theirs to set up, and a connect of ours on top of it is
      // the stack's collision case. Left to them for kTheirSetupMs (the
      // planner asks again at the next tick); with no A2DP by then, the
      // Core2 opens it over their link.
      if (theirsWaiting && theirsForMs < static_cast<int32_t>(kTheirSetupMs)) break;
      s_a2d_state = APP_AV_STATE_UNCONNECTED;
      const bool burst = reconnect_.phase() == ReconnectPlanner::Phase::Burst;
      connect_to(last_connection);
      if (burst) {
        Serial.printf("[bt] reconnect: paging %s, try %d of %d\n", to_str(last_connection), reconnect_.burstTry(),
                      reconnect_.burstPages());
      } else {
        Serial.printf("[bt] reconnect: paging %s (backing off: the next in %lu s, unless they answer)\n",
                      to_str(last_connection), static_cast<unsigned long>(reconnect_.nextPageInMs(nowMs) / 1000));
      }
      break;
    }
    case ReconnectPlanner::Do::Scan: {
      const sinksearch::Setup set = sink->searchSetup();
      const bool named = set.name[0] && !set.forgotForGood;
      Serial.printf("[bt] reconnect: none remembered: scanning for %s%s%s%s (for %lu s)\n", named ? "\"" : "",
                    named ? set.name : "", named ? "\"" : "",
                    set.bySignal ? (named ? " or, by signal (Bs), a device this close" : "a device this close (Bs)") : "",
                    static_cast<unsigned long>(ReconnectPlanner::kScanForMs / 1000));
      s_a2d_state = APP_AV_STATE_DISCOVERING;
      esp_bt_gap_start_discovery(ESP_BT_INQ_MODE_GENERAL_INQUIRY, 10, 0);
      break;
    }
    case ReconnectPlanner::Do::StopScan:
      Serial.println("[bt] reconnect: scan by name stopped");
      s_a2d_state = APP_AV_STATE_UNCONNECTED;  // app_gap_callback won't restart discovery now
      esp_bt_gap_cancel_discovery();
      break;
    case ReconnectPlanner::Do::Nothing:
      break;
  }
  notePhase(before, nowMs);
}

// Says what the planner went on to, once.
void PlayerA2dp::notePhase(ReconnectPlanner::Phase before, uint32_t nowMs) {
  using Ph = ReconnectPlanner::Phase;
  const Ph now = reconnect_.phase();
  sink->reconnectPhase_.store(static_cast<uint8_t>(now), std::memory_order_relaxed);
  if (now == before) return;
  if (before == Ph::Scan) endBySignal("the scan ended without a device close enough");
  if (now == Ph::Backoff) {
    Serial.printf("[bt] reconnect: no answer to %d tries: backing off (a page in %lu s, then 1, 2, 5 min apart; no "
                  "scans)\n",
                  reconnect_.burstPages(), static_cast<unsigned long>(reconnect_.nextPageInMs(nowMs) / 1000));
  } else if (now == Ph::Resting) {
    // (Quiet: the screen off and nothing playing, or a computer driving the
    // dancer with the player paused for it: main.cpp's setQuiet.)
    const char* why = before == Ph::Scan ? "the scan by name is over"
                      : sink->quiet_.load(std::memory_order_relaxed)
                          ? "nobody around (the screen off and nothing playing, or the computer's visualizer)"
                          : "15 min without an answer";
    Serial.printf("[bt] reconnect: resting (%s): no pages or scans, still connectable: they come back by "
                  "themselves when switched on\n",
                  why);
  }
  publishLink();
}

// The headphones linked now are the remembered ones (RAM and NVS). The
// library's auto-reconnect stays disarmed: after a drop the planner pages
// them (reconnect_status stays AutoReconnect: set_last_connection() then
// still writes NVS for a device a scan by name finds). NVS is checked
// directly: set_last_connection() skips the write when RAM already holds
// the address (BluetoothA2DPCommon.cpp:274-281).
void PlayerA2dp::rememberPeer(const uint8_t* bda) {
  reconnect_status = AutoReconnect;
  reconnect_retries = max_reconnect_retries;
  is_autoreconnect_allowed = false;
  esp_bd_addr_t addr;
  std::memcpy(addr, bda, ESP_BD_ADDR_LEN);
  std::memcpy(last_connection, addr, ESP_BD_ADDR_LEN);
  esp_bd_addr_t stored;
  if (!read_address(last_bda_nvs_name(), stored) || std::memcmp(stored, addr, ESP_BD_ADDR_LEN) != 0) {
    write_address(last_bda_nvs_name(), addr);
  }
}

void PlayerA2dp::logCodec(const esp_a2d_mcc_t& mcc) {
  codecLogged_ = true;
  if (mcc.type != ESP_A2D_MCT_SBC) {
    sink->setCodec("", 0);
    Serial.printf("[bt] codec type 0x%02x\n", static_cast<unsigned>(mcc.type));
    return;
  }
  esp_a2d_cie_sbc_t c;  // packed bitfields: copy out
  std::memcpy(&c, &mcc.cie.sbc_info, sizeof(c));
  // The rate as a number: the Output card writes it in the UI's language.
  sink->setCodec("SBC", c.samp_freq == 0x8   ? 16000
                        : c.samp_freq == 0x4 ? 32000
                        : c.samp_freq == 0x2 ? 44100
                        : c.samp_freq == 0x1 ? 48000
                                             : 0);
  Serial.printf("[bt] codec: SBC %s, %s, %s blocks, %s subbands, %s allocation, bitpool %u-%u\n",
                bitName(c.samp_freq, "16 kHz", "32 kHz", "44.1 kHz", "48 kHz"),
                bitName(c.ch_mode, "mono", "dual channel", "stereo", "joint stereo"),
                bitName(c.block_len, "4", "8", "12", "16"), bitName(c.num_subbands, "?", "?", "4", "8"),
                bitName(c.alloc_mthd, "?", "?", "SNR", "loudness"), static_cast<unsigned>(c.min_bitpool),
                static_cast<unsigned>(c.max_bitpool));
}

// ---- PlayerA2dp: BtControl::Io ----

// Only BtControl issues media control, on BtAppT, so there is never more than
// one command outstanding (ESP-IDF answers any other BUSY,
// btc_a2dp_control.c:101-104).
bool PlayerA2dp::mediaCtrl(StreamControl::Cmd cmd) {
  esp_a2d_media_ctrl_t c = ESP_A2D_MEDIA_CTRL_CHECK_SRC_RDY;  // then START once it's acknowledged
  if (cmd == StreamControl::Cmd::Start) {
    c = ESP_A2D_MEDIA_CTRL_START;
    // Before the stream can start: the data callback fades its audio in.
    sink->streamEpoch_.fetch_add(1, std::memory_order_release);
  }
  // Our own suspend, not the library's STOPPING state: that disconnects (:906-915).
  if (cmd == StreamControl::Cmd::Suspend) c = ESP_A2D_MEDIA_CTRL_SUSPEND;
  return esp_a2d_media_ctrl(c) == ESP_OK;
}

void PlayerA2dp::sendAbsoluteVolume(uint8_t absolute) {
  // Queued to the BTC task. Fails silently if the headphones lack the
  // metadata feature (btc_avrc.c:1378-1388); the policy's timeout covers it.
  esp_avrc_ct_send_set_absolute_volume_cmd(label_, absolute);
  label_ = label_ == kLastLabel ? kFirstLabel : label_ + 1;
}

void PlayerA2dp::setGain(uint16_t q15, BtControl::GainMove move) {
  switch (move) {  // lock-free hand-over to the data callback
    case BtControl::GainMove::Ramp: sink->gain_.request(q15, false); break;
    case BtControl::GainMove::Snap: sink->gain_.request(q15, true); break;
    case BtControl::GainMove::Lift: sink->gain_.lift(q15); break;
  }
}

void PlayerA2dp::volumeChanged() { sink->post(BtSink::Event::VolumeChanged); }

void PlayerA2dp::volumeModeChanged(AbsVolumePolicy::Mode mode, bool probeUnanswered) {
  const AbsVolumePolicy& v = ctl_.volume();
  const unsigned percent = v.percent();
  switch (mode) {
    case AbsVolumePolicy::Mode::Probing:
      lateProbe_ = v.ducked();
      if (lateProbe_) {
        Serial.printf("[bt] volume: the headphones' remote control came up after playback started: dipping, "
                      "then handing them the volume (%u%%)\n",
                      percent);
      } else {
        Serial.printf("[bt] volume: asking the headphones to take it over (AVRCP absolute volume, %u%%)\n", percent);
      }
      break;
    case AbsVolumePolicy::Mode::Absolute:
      Serial.printf("[bt] volume: the headphones control it (%u%%); the Core2 only keeps %.1f dB of headroom\n",
                    percent, static_cast<double>(vol::q15ToDb(v.headroomQ15())));
      break;
    case AbsVolumePolicy::Mode::Software:
      if (probeUnanswered) {
        Serial.printf("[bt] volume: asked the headphones, no answer in %lu ms; applied by the Core2 "
                      "(software, %u%%); a late answer still hands it over\n",
                      static_cast<unsigned long>(lateProbe_ ? AbsVolumePolicy::kLateProbeTimeoutMs
                                                            : AbsVolumePolicy::kProbeTimeoutMs),
                      percent);
      } else {
        Serial.printf("[bt] volume: applied by the Core2 (software, %u%%)\n", percent);
      }
      break;
  }
}

void PlayerA2dp::remoteSuspend() {
  // Out of the ear, another source, ...: don't fight it. Pause; the next
  // play starts it again.
  Serial.println("[bt] the headphones stopped the stream: pausing");
  sink->post(BtSink::Event::Suspended);
}

void PlayerA2dp::commandGaveUp() { Serial.println("[bt] a media command got no (real) answer in 3 s: gave up on it"); }

void PlayerA2dp::streamStarted(uint32_t afterMs) {
  Serial.printf("[bt] audio stream started %lu ms after playback asked for it\n", static_cast<unsigned long>(afterMs));
}

// What the loop task and the stats see.
void PlayerA2dp::publish() {
  const AbsVolumePolicy& v = ctl_.volume();
  sink->volume_.store(v.percent());
  sink->headroom_.store(v.headroomQ15());
  sink->control_.store(static_cast<uint8_t>(v.mode()));
  sink->headsetVolume_.store(static_cast<int16_t>(v.headsetAbsolute()));
  sink->avrcpUp_.store(ctl_.avrcpOnLink());
  const StreamControl& s = ctl_.stream();
  sink->streaming_ = s.streaming();
  sink->streamState_ = static_cast<uint8_t>(s.state()) | (s.heldOff() ? kHeldOffBit : 0);
}

// ---- PlayerA2dp: AVRCP controller ----

void PlayerA2dp::bt_av_hdl_avrc_ct_evt(uint16_t event, void* param) {
  auto* rc = static_cast<esp_avrc_ct_cb_param_t*>(param);
  const uint32_t now = millis();
  switch (event) {
    case ESP_AVRC_CT_CONNECTION_STATE_EVT:
      // Library: asks for the notification capabilities (or forgets them).
      // With avrc_rn_events empty (begin()) it registers nothing beforehand.
      BluetoothA2DPSource::bt_av_hdl_avrc_ct_evt(event, param);
      if (rc->conn_stat.connected) {
        ctl_.avrcpUp(now);
      } else {
        ctl_.avrcpDown(now);
      }
      return;
    case ESP_AVRC_CT_REMOTE_FEATURES_EVT: {  // the library only logs it
      const uint32_t f = rc->rmt_feats.feat_mask;
      // ESP-IDF sends SET_ABSOLUTE_VOLUME only to targets with the metadata
      // feature (btc_avrc.c:1378-1388, BTA_AV_FEAT_METADATA).
      Serial.printf("[bt] AVRCP: headphones' features 0x%lx, target flags 0x%x (metadata, needed for absolute "
                    "volume: %s; advanced control: %s; category 2: %s)\n",
                    static_cast<unsigned long>(f), static_cast<unsigned>(rc->rmt_feats.tg_feat_flag),
                    (f & ESP_AVRC_FEAT_META_DATA) ? "yes" : "no", (f & ESP_AVRC_FEAT_ADV_CTRL) ? "yes" : "no",
                    (rc->rmt_feats.tg_feat_flag & ESP_AVRC_FEAT_FLAG_CAT2) ? "yes" : "no");
      return;
    }
    case ESP_AVRC_CT_GET_RN_CAPABILITIES_RSP_EVT: {
      // Library: keeps the capabilities and registers for VOLUME_CHANGE (label
      // 1) if listed (BluetoothA2DPSource.cpp:1065-1071, :956-965).
      BluetoothA2DPSource::bt_av_hdl_avrc_ct_evt(event, param);
      esp_avrc_rn_evt_cap_mask_t caps = rc->get_rn_caps_rsp.evt_set;
      const bool volumeEvents =
          esp_avrc_rn_evt_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_TEST, &caps, ESP_AVRC_RN_VOLUME_CHANGE);
      Serial.printf("[bt] AVRCP: headphones' notifications 0x%04x: absolute volume %s\n",
                    static_cast<unsigned>(caps.bits), volumeEvents ? "offered" : "not offered");
      // Like a phone: the Bluetooth volume becomes the headphones' volume
      // (AbsVolumePolicy; after a dip to silence if audio has played on this
      // link already). Their current one can't be known: ESP-IDF drops the
      // INTERIM reply to the registration (btc_avrc.c:961-965).
      ctl_.capabilities(volumeEvents, now);
      return;
    }
    case ESP_AVRC_CT_SET_ABSOLUTE_VOLUME_RSP_EVT:
      // ESP-IDF raises it only when accepted (btc_avrc.c:975-978). Not passed
      // on: the library would call set_volume() (BluetoothA2DPSource.cpp:1074-1078).
      ctl_.accepted(rc->set_volume_rsp.volume & 0x7F, now);
      return;
    case ESP_AVRC_CT_CHANGE_NOTIFY_EVT:
      if (rc->change_ntf.event_id == ESP_AVRC_RN_VOLUME_CHANGE) {
        // Their own buttons. Not passed on: the library echoes the volume
        // back and scales the PCM with it (BluetoothA2DPSource.cpp:967-980).
        bt_av_volume_changed();  // a notification fires once: register again
        ctl_.headsetChanged(rc->change_ntf.event_parameter.volume & 0x7F, now);
        return;
      }
      break;
    default:
      break;
  }
  BluetoothA2DPSource::bt_av_hdl_avrc_ct_evt(event, param);  // e.g. frees metadata text
}

// ---- PlayerA2dp: AVRCP target (the headphones' buttons) ----

// BTC task. The library's version copies sizeof(esp_a2d_cb_param_t) out of an
// esp_avrc_tg_cb_param_t (BluetoothA2DPSource.cpp:1109-1110), reading past it.
void PlayerA2dp::app_rc_tg_callback(esp_avrc_tg_cb_event_t event, esp_avrc_tg_cb_param_t* param) {
  switch (event) {
    case ESP_AVRC_TG_CONNECTION_STATE_EVT:
    case ESP_AVRC_TG_REMOTE_FEATURES_EVT:
    case ESP_AVRC_TG_PASSTHROUGH_CMD_EVT:
    case ESP_AVRC_TG_SET_ABSOLUTE_VOLUME_CMD_EVT:
    case ESP_AVRC_TG_REGISTER_NOTIFICATION_EVT:
    case ESP_AVRC_TG_SET_PLAYER_APP_VALUE_EVT:
      bt_app_work_dispatch(ccall_av_hdl_avrc_tg_evt, event, param, sizeof(esp_avrc_tg_cb_param_t), nullptr);
      break;
    default:
      break;
  }
}

void PlayerA2dp::av_hdl_avrc_tg_evt(uint16_t event, void* param) {
  auto* rc = static_cast<esp_avrc_tg_cb_param_t*>(param);
  switch (event) {
    case ESP_AVRC_TG_REMOTE_FEATURES_EVT:
      Serial.printf("[bt] AVRCP: headphones' controller features 0x%lx, flags 0x%x\n",
                    static_cast<unsigned long>(rc->rmt_feats.feat_mask), static_cast<unsigned>(rc->rmt_feats.ct_feat_flag));
      return;
    case ESP_AVRC_TG_REGISTER_NOTIFICATION_EVT:
      // Our target offers no notifications (begin()): ESP-IDF's target can
      // only offer VOLUME_CHANGE (btc_avrc.c cs_rn_allowed_evt), not
      // PLAY_STATUS_CHANGE, and rejects GET_PLAY_STATUS. The headphones pick
      // PLAY or PAUSE from the stream, which a pause from their key suspends
      // at once (BtSink::suspendPromptly()). Logged to learn what they want.
      Serial.printf("[bt] AVRCP: headphones asked for event %u notifications (not offered)\n",
                    static_cast<unsigned>(rc->reg_ntf.event_id));
      return;
    case ESP_AVRC_TG_SET_ABSOLUTE_VOLUME_CMD_EVT:
      Serial.printf("[bt] AVRCP: headphones sent absolute volume %u to the Core2 (ignored)\n",
                    static_cast<unsigned>(rc->set_abs_vol.volume));
      return;
    default:
      // Connection: the library marks every allowed key as supported.
      // Passthrough: the library calls BtSink::onKey (:1139-1146).
      BluetoothA2DPSource::av_hdl_avrc_tg_evt(event, param);
      return;
  }
}

// ---- PlayerA2dp: stack up, discovery ----

void PlayerA2dp::av_hdl_stack_evt(uint16_t event, void* param) {
  if (event != kStackUpEvt) {
    BluetoothA2DPSource::av_hdl_stack_evt(event, param);
    return;
  }
  // The library's stack-up (BluetoothA2DPSource.cpp:510-565), call for
  // call, up to the profiles' set-up. There it sleeps 10 s, the Core2
  // unconnectable meanwhile (Bluedroid starts that way: btm_inq.c:1251-1252),
  // and only then pages the remembered headphones or scans by name. Those
  // seconds cost the listener twice: headphones that try to come back by
  // themselves just then (switched on with the Core2, or dropped by its
  // restart) find nobody, and may go on to another device they know, from
  // where the Core2's pages have to win them back; and a play asked for
  // meanwhile spent half of its wait before the first page went out. Here
  // the Core2 is connectable and the planner pages (or scans, or rests)
  // kStackSettleMs after the profiles are set up.
  const uint32_t t0 = millis();
  esp_bt_gap_set_device_name(dev_name);
  esp_bt_gap_register_callback(ccall_app_gap_callback);
  esp_avrc_ct_init();
  esp_avrc_ct_register_callback(ccall_app_rc_ct_callback);
  // The AVRCP target: the headphones' buttons (set before start(): begin()).
  if (is_passthru_active) {
    esp_avrc_tg_init();
    esp_avrc_tg_register_callback(ccall_app_rc_tg_callback);
  }
  esp_avrc_rn_evt_cap_mask_t offered = {0};
  for (auto e : avrc_rn_events) esp_avrc_rn_evt_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_SET, &offered, e);
  if (esp_avrc_tg_set_rn_evt_cap(&offered) != ESP_OK) {
    Serial.println("[bt] AVRCP: the target's notifications couldn't be set");
  }
  esp_a2d_source_init();
  esp_a2d_register_callback(&ccall_app_a2d_callback);
  esp_a2d_source_register_data_callback(&ccall_bt_app_a2d_data_cb);
  delay(kStackSettleMs);  // the A2DP service registers itself (see kStackSettleMs)

  // Connectable while unconnected, from here on: the remembered headphones
  // reconnect by themselves when they wake up, as they do to a phone.
  // Every page is the planner's; the library's auto-reconnect stays
  // disarmed (outside a pairing).
  s_a2d_state = APP_AV_STATE_UNCONNECTED;
  is_autoreconnect_allowed = false;
  const bool remembered = has_last_connection();
  const bool canScan = sink->scanAllowed(false);
  if (remembered) std::memcpy(peer_bd_addr, last_connection, ESP_BD_ADDR_LEN);
  set_scan_mode_connectable(true);
  // The library's 10 s heartbeat (heartbeat()).
  s_tmr = xTimerCreate("connTmr", pdMS_TO_TICKS(10000), pdTRUE, nullptr, ccall_a2d_app_heart_beat);
  if (s_tmr) xTimerStart(s_tmr, portMAX_DELAY);

  const uint32_t now = millis();
  reconnect_.start(ReconnectPlanner::Why::Boot, remembered, canScan, now);
  Serial.printf("[bt] stack up in %lu ms, connectable; reconnect: %s\n", static_cast<unsigned long>(now - t0),
                remembered ? "paging the remembered headphones (3 tries, then now and then; resting after 15 min)"
                : canScan  ? "none remembered: scanning by name for 2 min"
                           : "no headphones paired, and nothing to scan for: not scanning, connectable only "
                             "(pair them on Output > Pair new headphones)");
  ready_ = true;  // the loop's work can come in now
  planStep(now);  // try 1 now, or the scan by name; with neither, nothing
  publishLink();
}

// ---- PlayerA2dp: what a page came to ----

// BtAppT: HCI's Connection Complete for a radio link, as app_gap_callback
// noted it. A page of ours: answered (and after how long), or not, and
// why. No page open: the headphones are connecting by themselves.
void PlayerA2dp::aclOpened(const AclNote& n) {
  const uint32_t now = millis();
  const unsigned code = hciCode(n.status);
  const bool up = n.status == ESP_BT_STATUS_SUCCESS;
  esp_bd_addr_t bda;
  std::memcpy(bda, n.bda, ESP_BD_ADDR_LEN);
  if (!remembers(bda)) {
    // (The stack lets any device in at this level; its A2DP is refused in
    // bt_app_av_sm_hdlr().)
    if (up) Serial.printf("[bt] a radio link from %s: not the remembered headphones\n", to_str(bda));
    return;
  }
  const bool paged = pageOpen_;
  const unsigned long ms = now - pageMs_;
  pageOpen_ = false;
  switch (acl_.opened(packBda(bda), up, paged, now)) {
    case RadioLinkNotes::Opened::Answered:
      Serial.printf("[bt] page: answered after %lu ms: setting up A2DP\n", ms);
      break;
    case RadioLinkNotes::Opened::Theirs:
      Serial.println("[bt] the headphones opened a radio link by themselves: A2DP next");
      break;
    case RadioLinkNotes::Opened::Kept:
      // The other half of a collision: they connected in while the Core2
      // paged (HCI 0x0B; any code here, their radio link being the one up).
      if (code == 0x0B) {
        Serial.printf("[bt] page: not needed, their own radio link is up (HCI 0x%02x: %s)\n", code, hciText(code));
      } else {
        Serial.printf("[bt] page: %s (HCI 0x%02x), their own radio link up: kept\n", hciText(code), code);
      }
      break;
    case RadioLinkNotes::Opened::Failed:
      if (paged) {
        Serial.printf("[bt] page: %s, after %lu ms (HCI 0x%02x)\n", hciText(code), ms, code);
      } else {
        Serial.printf("[bt] a radio link the headphones began failed: %s (HCI 0x%02x)\n", hciText(code), code);
      }
      break;
  }
  noteSetup();
}

// BtAppT: HCI's Disconnection Complete for a radio link (every one comes
// here: app_gap_callback). The headphones' (the noted radio link's address,
// or a remembered one): before A2DP came up over it, it is why a try that
// was answered failed. The noted one's close clears the notes whatever the
// remembered addresses became since it opened (a scan by name's find
// replacing peer_bd_addr), so no set-up stays counted for it.
void PlayerA2dp::aclClosed(const AclNote& n) {
  const uint64_t bda = packBda(n.bda);
  const bool noted = acl_.closes(bda);
  if (!noted && !remembers(n.bda)) return;
  const unsigned code = hciCode(n.status);
  if (noted && !acl_.linked()) {
    Serial.printf("[bt] the radio link closed %lu ms after it opened, before A2DP was up: %s (HCI 0x%02x)\n",
                  static_cast<unsigned long>(millis() - acl_.upAtMs()), hciText(code), code);
  } else {
    Serial.printf("[bt] the radio link closed: %s (HCI 0x%02x)\n", hciText(code), code);
  }
  acl_.closed(bda);
  noteSetup();
}

void PlayerA2dp::noteSetup() { sink->linkSetups_.store(acl_.count()); }

void PlayerA2dp::onAclWork(uint16_t what, void* note) {
  if (!note) return;
  const AclNote& n = *static_cast<const AclNote*>(note);
  if (what == kAclOpened) {
    a2dp.aclOpened(n);
  } else {
    a2dp.aclClosed(n);
  }
}

// BTC task. Reads s_a2d_state, which BtAppT writes (as the library itself does).
void PlayerA2dp::app_gap_callback(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t* param) {
  if (pairScan_) {
    // The Pair screen's scan: every audio device is listed, none is
    // connected to (the library would connect to the first that matches),
    // and a round that ends starts the next until the screen closes.
    if (event == ESP_BT_GAP_DISC_RES_EVT) {
      noteDiscovery(*param);
      return;
    }
    if (event == ESP_BT_GAP_DISC_STATE_CHANGED_EVT) {
      discovery_active = param->disc_st_chg.state == ESP_BT_GAP_DISCOVERY_STARTED;
      if (param->disc_st_chg.state == ESP_BT_GAP_DISCOVERY_STOPPED) {
        esp_bt_gap_start_discovery(ESP_BT_INQ_MODE_GENERAL_INQUIRY, 8, 0);
      }
      return;
    }
  }
  switch (event) {
    case ESP_BT_GAP_DISC_RES_EVT:
      // Only while we are looking. Linked, a match would overwrite
      // peer_bd_addr and last_connection (NVS too) and park the library in
      // DISCOVERED, where it ignores every event (BluetoothA2DPSource.cpp:358-364, :631-634).
      if (linkUp_ || s_a2d_state != APP_AV_STATE_DISCOVERING) return;
      break;
    case ESP_BT_GAP_DISC_STATE_CHANGED_EVT:
      if (param->disc_st_chg.state == ESP_BT_GAP_DISCOVERY_STARTED && linkUp_) {
        esp_bt_gap_cancel_discovery();  // started just before the link came up
        break;
      }
      // The library starts another round whenever one ends without a match
      // (BluetoothA2DPSource.cpp:389-395): only right while we are looking.
      // Inquiry while streaming costs airtime, and while paging it competes.
      if (param->disc_st_chg.state == ESP_BT_GAP_DISCOVERY_STOPPED &&
          (linkUp_ || (s_a2d_state != APP_AV_STATE_DISCOVERING && s_a2d_state != APP_AV_STATE_DISCOVERED) ||
           (!has_last_connection() && !sink->scanAllowed(false)))) {
        discovery_active = false;
        return;
      }
      break;
    case ESP_BT_GAP_ACL_CONN_CMPL_STAT_EVT: {
      // A page's result (a status for one nobody answered too), or a
      // device connecting in: BtAppT says which (aclOpened()). (The
      // library logs the event's name at info level, nothing more.)
      AclNote n;
      std::memcpy(n.bda, param->acl_conn_cmpl_stat.bda, ESP_BD_ADDR_LEN);
      n.status = static_cast<uint16_t>(param->acl_conn_cmpl_stat.stat);
      bt_app_work_dispatch(onAclWork, kAclOpened, &n, sizeof(n), nullptr);
      return;
    }
    case ESP_BT_GAP_ACL_DISCONN_CMPL_STAT_EVT: {
      // The library reports any ACL drop as our link going down (:465-471),
      // also one to another device, e.g. one we refused.
      const uint8_t* bda = param->acl_disconn_cmpl_stat.bda;
      const bool ours = packBda(bda) == linkedBda_.load() || std::memcmp(bda, peer_bd_addr, ESP_BD_ADDR_LEN) == 0;
      // Why it closed, for the log, and the radio link's notes cleared
      // (aclClosed()). Every close goes to BtAppT, which knows the address
      // the notes are about (RadioLinkNotes::closes()): whatever the
      // remembered addresses became meanwhile, no set-up stays counted for
      // a radio link that closed (BtSink::linkSetups()).
      AclNote n;
      std::memcpy(n.bda, bda, ESP_BD_ADDR_LEN);
      n.status = static_cast<uint16_t>(param->acl_disconn_cmpl_stat.reason);
      bt_app_work_dispatch(onAclWork, kAclClosed, &n, sizeof(n), nullptr);
      if (!ours) return;  // (the library's report: the link's or the peer's alone, as before)
      break;
    }
    case ESP_BT_GAP_READ_RSSI_DELTA_EVT: {
      // pollLink()'s answer, for the stats line: stored, never logged (BTC task).
      const auto& r = param->read_rssi_delta;
      if (r.stat == ESP_BT_STATUS_SUCCESS && packBda(r.bda) == linkedBda_.load()) {
        sink->rssiDelta_.store(r.rssi_delta, std::memory_order_relaxed);
      }
      return;
    }
    case ESP_BT_GAP_MODE_CHG_EVT: {
      // The link's power mode as the controller reports each change: kept
      // for the stats line and the loop's log (BtSink::update()). A sniff
      // while a stream plays would explain a stutter. While unlinked the
      // link being set up is the one it can be about.
      const auto& m = param->mode_chg;
      if (!linkUp_ || packBda(m.bda) == linkedBda_.load()) {
        sink->linkMode_.store(m.mode, std::memory_order_relaxed);
        sink->modeInterval_.store(m.interval, std::memory_order_relaxed);
        sink->modeChanges_.fetch_add(1, std::memory_order_release);
      }
      break;  // (the library's logs it at debug level)
    }
    case ESP_BT_GAP_READ_REMOTE_NAME_EVT:  // asked for in finishLinkUp()
      if (param->read_rmt_name.stat == ESP_BT_STATUS_SUCCESS) {
        sink->setDeviceName(reinterpret_cast<const char*>(param->read_rmt_name.rmt_name));
      }
      return;
    default:
      break;
  }
  BluetoothA2DPSource::app_gap_callback(event, param);
}

// ---- PlayerA2dp: the Output screen ----

// What the Output card shows (BtLink), for the loop task.
void PlayerA2dp::publishLink() {
  using P = BtLink::Phase;
  P p;
  if (linkUp_) {
    p = P::Linked;
  } else if (pairScan_) {
    p = P::PairScan;
  } else if (pairing_ || pendingPair_) {
    p = P::Pairing;
  } else if (userOff_ || pairPage_ || (!has_last_connection() && !sink->scanAllowed(false))) {
    // (The Pair screen with its scan stopped: not trying either. A play
    // then connects: BtSink::connect() ends the Pair screen's hold. None
    // paired and nothing to scan for: nothing is tried, connectable only.)
    p = P::Off;
  } else {
    switch (reconnect_.phase()) {
      case ReconnectPlanner::Phase::Burst: p = P::Paging; break;
      case ReconnectPlanner::Phase::Backoff: p = P::Backoff; break;
      case ReconnectPlanner::Phase::Resting: p = P::Resting; break;
      case ReconnectPlanner::Phase::Scan: p = P::Scanning; break;  // by name (or Bs's, by signal)
      case ReconnectPlanner::Phase::Idle:
      default:
        // Before the stack is up (the boot's first moments): what the
        // boot will do (with nothing to scan for: Off, above).
        p = has_last_connection() ? P::Paging : P::Scanning;
        break;
    }
  }
  sink->linkPhase_.store(static_cast<uint8_t>(p), std::memory_order_relaxed);
  const uint8_t attempt = p == P::Pairing ? attempt_ : p == P::Paging ? static_cast<uint8_t>(reconnect_.burstTry()) : 0;
  sink->linkAttempt_.store(attempt, std::memory_order_relaxed);
  sink->linkAttempts_.store(static_cast<uint8_t>(p == P::Pairing ? max_reconnect_retries : reconnect_.burstPages()),
                            std::memory_order_relaxed);
  sink->reconnectPhase_.store(static_cast<uint8_t>(reconnect_.phase()), std::memory_order_relaxed);
  sink->linkRemembered_.store(has_last_connection(), std::memory_order_relaxed);
  noteSetup();
}

// Connect (the card, a B hold, a play waiting for them): a full burst of
// pages to the remembered headphones now (an ask's eight: ReconnectPlanner's
// kAskPages), or a scan by name (2 min) when
// none is remembered and there is a name to look for (or Bs). Let in
// again. With neither, nothing is scanned for: pairing is the Pair
// screen's.
void PlayerA2dp::userConnect() {
  userOff_ = false;
  releasing_ = false;
  if (linkUp_) return;
  if (pairScan_ || pairPage_) {
    pairScan(false);
    // (Its end restores the let-go from before the Pair screen: this ask
    // overrides it, or nothing below would be tried.)
    userOff_ = false;
  }
  set_scan_mode_connectable(true);
  const uint32_t now = millis();
  const bool canScan = sink->scanAllowed(false);
  if (!has_last_connection() && !canScan) {
    // (main.cpp doesn't ask then: BtSink::nothingToFind())
    Serial.println("[bt] connect: no headphones paired and nothing to scan for: not scanning (pair them on Output > "
                   "Pair new headphones)");
    reconnect_.start(ReconnectPlanner::Why::Ask, false, false, now);  // resting: connectable only
    planStep(now);  // (a scan left running stops)
    return;
  }
  if (!has_last_connection()) {
    Serial.println("[bt] connect: none remembered, scanning by name");
    reconnect_.start(ReconnectPlanner::Why::Ask, false, true, now);
    planStep(now);
    return;
  }
  // A page still on its way (the back-off's, the last of a burst): it
  // counts as the first try of the new burst, not a page on top of it.
  const bool pageOnItsWay = !pairing_ && reconnect_.pageOnItsWay(now) && s_a2d_state != APP_AV_STATE_DISCOVERING &&
                            s_a2d_state != APP_AV_STATE_DISCOVERED;
  if (discovery_active) {
    // A page competes with a scan. The scan's end arrives later on the BTC
    // task, which doesn't publish: marked over now, so the card and Now
    // Playing say "try 1 of 3" at once instead of "looking for them".
    esp_bt_gap_cancel_discovery();
    discovery_active = false;
  }
  s_a2d_state = APP_AV_STATE_UNCONNECTED;
  reconnect_status = AutoReconnect;  // (a Disconnect cleared it; the library still pages nothing by itself)
  reconnect_.start(ReconnectPlanner::Why::Ask, true, canScan, now);  // (counts the page on its way as try 1)
  if (pageOnItsWay) {
    Serial.printf("[bt] connect: a page to %s is on its way: try 1 of %d\n", to_str(last_connection),
                  reconnect_.burstPages());
    publishLink();
    return;
  }
  Serial.printf("[bt] connect: paging %s now\n", to_str(last_connection));
  planStep(now);
}

// Disconnect / Cancel: let go and stop trying, until userConnect().
void PlayerA2dp::userDisconnect() {
  const bool wasPairing = pairing_ || pendingPair_;
  userOff_ = true;
  reconnect_.stop();
  endBySignal("stopped");
  pendingPair_ = false;
  if (pairScan_ || pairPage_) pairScan(false);
  userOff_ = true;  // (the scan's end restores what it was before)
  reconnect_status = NoReconnect;
  is_autoreconnect_allowed = false;
  esp_bt_gap_cancel_discovery();
  set_scan_mode_connectable(false);
  if (wasPairing) {
    // Also while the link that is up is still being let go for it
    // (pendingPair_): the pairing ends here, the remembered address comes
    // back from NVS, and that link goes as asked.
    pairFailed("cancelled");
    if (!linkUp_) return;
  }
  if (linkUp_) {
    Serial.printf("[bt] disconnect: letting go of %s\n", to_str(peer_bd_addr));
    esp_a2d_source_disconnect(peer_bd_addr);
  } else {
    // A page on its way: called off (harmless when there is none).
    esp_a2d_source_disconnect(last_connection);
    s_a2d_state = APP_AV_STATE_UNCONNECTED;
    Serial.println("[bt] disconnect: stopped trying");
  }
}

// On: the Pair screen scans. Off: the Pair screen closed (or a pairing,
// a connect or a disconnect took over): back to what it was doing.
void PlayerA2dp::pairScan(bool on) {
  if (on == pairScan_.load() && (on || !pairPage_)) return;
  if (on) {
    reconnect_.stop();  // no background pages or scans while it scans
    endBySignal("the Pair screen scans instead");
    // (Search again: what it was before the first scan still stands.)
    if (!pairPage_) offBeforeScan_ = userOff_;
    pairPage_ = false;
    portENTER_CRITICAL(&sink->scanLock_);
    if (sink->scan_) sink->scan_->clear();
    portEXIT_CRITICAL(&sink->scanLock_);
    sink->scanVersion_.fetch_add(1, std::memory_order_relaxed);
    if (!linkUp_) {
      // No paging while it scans: the two compete for the radio.
      reconnect_status = NoReconnect;
      is_autoreconnect_allowed = false;
      if (s_a2d_state == APP_AV_STATE_DISCOVERING || s_a2d_state == APP_AV_STATE_DISCOVERED) {
        s_a2d_state = APP_AV_STATE_UNCONNECTED;
      }
    }
    pairScan_ = true;
    // A scan by name gives way to ours (restarted whenever a round stops).
    if (discovery_active) {
      esp_bt_gap_cancel_discovery();
    } else {
      esp_bt_gap_start_discovery(ESP_BT_INQ_MODE_GENERAL_INQUIRY, 8, 0);
    }
    Serial.println("[bt] pair: scanning for audio devices");
    return;
  }
  pairPage_ = false;
  if (pairScan_) {
    pairScan_ = false;
    esp_bt_gap_cancel_discovery();
    Serial.println("[bt] pair: scan stopped");
  }
  if (linkUp_ || pairing_ || pendingPair_) return;
  userOff_ = offBeforeScan_;
  if (!userOff_ && has_last_connection()) {
    // The Pair screen closed without a pairing: the remembered headphones
    // get a burst (a listener was just here), then the back-off.
    reconnect_.start(ReconnectPlanner::Why::Ask, true, sink->scanAllowed(false), millis());
  } else if (!userOff_) {
    // None remembered: its 2 minutes of scanning were the search (and a
    // release build never scans by itself anyway).
    reconnect_.rest();
  }
  publishLink();
}

// The Pair screen's scan stopped by itself (its 2 minutes, or the screen
// went off) while the page stays up with "Search again": the inquiry
// stops, and nothing else starts. The remembered headphones get their
// burst when the page closes (pairScan(false)), not now: pages on the
// radio while the listener picks new ones would link the old ones first.
void PlayerA2dp::pairScanPause() {
  if (!pairScan_) return;
  pairScan_ = false;
  pairPage_ = true;
  esp_bt_gap_cancel_discovery();
  if (s_a2d_state == APP_AV_STATE_DISCOVERING || s_a2d_state == APP_AV_STATE_DISCOVERED) {
    s_a2d_state = APP_AV_STATE_UNCONNECTED;
  }
  Serial.println("[bt] pair: scan stopped (the Pair screen stays up: nothing tried until it closes)");
  publishLink();
}

// Power measurements (BtSink::setBackgroundReconnect, the console's Pr):
// off rests the background search now (a scan by name running is stopped
// by the next step; a page on its way ends by itself; page scan stays on:
// the headphones can come back by themselves); on starts a burst again.
// A connect, the Pair screen or a play waiting for them does that too.
void PlayerA2dp::setBackground(bool on) {
  if (linkUp_ || userOff_ || pairScan_ || pairPage_ || pairing_ || pendingPair_) {
    Serial.printf("[bt] background reconnect: nothing to %s (%s)\n", on ? "resume" : "rest",
                  linkUp_ ? "linked" : userOff_ ? "let go" : "the Pair screen or a pairing");
    return;
  }
  if (on) {
    reconnect_.start(ReconnectPlanner::Why::Ask, has_last_connection(), sink->scanAllowed(false), millis());
    Serial.println(has_last_connection() ? "[bt] background reconnect: on again (a burst from now)"
                                         : "[bt] background reconnect: none remembered (a scan by name only with a "
                                           "name to look for)");
  } else {
    reconnect_.rest();
    endBySignal("the search rests");
    Serial.println("[bt] background reconnect: resting now (no pages or scans; still connectable: the headphones "
                   "can come back by themselves)");
  }
  publishLink();
  planStep(millis());  // (resting: a scan by name running stops now)
}

// The sleep timer, 5 min after it paused (ENERGY.md section 3, step 5), and
// the idle power-off before the power goes (item 4):
// let go of the headphones (their battery; their keys go quiet) and rest.
// Unlike userDisconnect() they aren't refused: the Core2 stays
// connectable, so they come back when switched on, and a play pages them
// (the output stays Bluetooth: PlayGate). The loop expects the drop
// (BtSession::expectDrop: no "lost" dialog). Unlinked: the search rests.
void PlayerA2dp::userRelease() {
  if (userOff_ || pairScan_ || pairPage_ || pairing_ || pendingPair_) {
    Serial.printf("[bt] release: nothing to let go (%s)\n", userOff_ ? "let go already" : "the Pair screen or a pairing");
    return;
  }
  if (linkUp_) {
    releasing_ = true;
    Serial.printf("[bt] release: letting go of %s (resting after: still connectable)\n", to_str(peer_bd_addr));
    esp_a2d_source_disconnect(peer_bd_addr);
    return;
  }
  reconnect_.rest();
  endBySignal("the search rests");
  Serial.println("[bt] release: not linked: the search rests (no pages or scans, still connectable)");
  publishLink();
  planStep(millis());  // (a scan by name running stops now)
}

// The console's Bn / Bn0 (BtSink::setFreshSession()): this session as a
// fresh unit, as if nothing were remembered and there were no name to scan
// by. The stored address is neither read nor changed meanwhile
// (read_address(), write_address()); at the end it is read again.
void PlayerA2dp::freshSession(bool on) {
  const BtSink::Fresh f = sink->fresh();
  if (on == (f != BtSink::Fresh::No)) {
    Serial.printf("[bt] fresh-unit test: %s\n", !on                         ? "not on"
                                                : f == BtSink::Fresh::Boot ? "on already (this boot's, Bf)"
                                                                           : "on already");
    return;
  }
  if (!on && f == BtSink::Fresh::Boot) {
    Serial.println("[bt] fresh-unit test: this boot's (Bf): it ends at the next boot");
    return;
  }
  if (linkUp_ || pairScan_ || pairPage_ || pairing_ || pendingPair_) {
    Serial.printf("[bt] fresh-unit test: not now (%s): Output > Disconnect first\n",
                  linkUp_ ? "linked" : "the Pair screen or a pairing");
    return;
  }
  userOff_ = false;
  releasing_ = false;
  if (discovery_active || s_a2d_state == APP_AV_STATE_DISCOVERING || s_a2d_state == APP_AV_STATE_DISCOVERED) {
    esp_bt_gap_cancel_discovery();
  }
  s_a2d_state = APP_AV_STATE_UNCONNECTED;
  // The remembered address changes either way: the radio link's notes are
  // about it, so they start afresh (a radio link of theirs up with no A2DP
  // would otherwise stay counted as a set-up: publishLink() below).
  acl_.forget();
  if (on) {
    std::memset(testBda_, 0, ESP_BD_ADDR_LEN);
    testStored_ = false;
    sink->fresh_.store(static_cast<uint8_t>(BtSink::Fresh::Session));
    std::memset(last_connection, 0, ESP_BD_ADDR_LEN);
    std::memset(peer_bd_addr, 0, ESP_BD_ADDR_LEN);
    is_autoreconnect_allowed = false;
    reconnect_.start(ReconnectPlanner::Why::Ask, false, sink->scanAllowed(false), millis());
    Serial.println("[bt] fresh-unit test on (this session, RAM only): as if no headphones were remembered and there "
                   "were no BT_SINK_NAME; the stored pairing is left alone (Bn0 or a restart ends it)");
  } else {
    sink->fresh_.store(static_cast<uint8_t>(BtSink::Fresh::No));
    esp_bd_addr_t stored;
    if (!read_address(last_bda_nvs_name(), stored)) std::memset(stored, 0, ESP_BD_ADDR_LEN);
    std::memcpy(last_connection, stored, ESP_BD_ADDR_LEN);
    std::memcpy(peer_bd_addr, stored, ESP_BD_ADDR_LEN);
    reconnect_status = AutoReconnect;
    is_autoreconnect_allowed = false;
    reconnect_.rest();  // connectable: they come back when switched on; a connect or a play pages them
    Serial.printf("[bt] fresh-unit test off: %s\n", has_last_connection() ? "the stored headphones are remembered again"
                                                                          : "none stored");
  }
  set_scan_mode_connectable(true);
  publishLink();
  planStep(millis());
}

// Bs is for the one scan it started: anything that ends or replaces that
// scan ends it too (a link, a Disconnect, the scan's end, the Pair screen,
// a pairing, the search resting), so it can't linger until some later ask.
void PlayerA2dp::endBySignal(const char* why) {
  if (sink->bySignal_.exchange(false)) Serial.printf("[bt] Bs: %s: auto-pair by signal is off again\n", why);
}

// Page the device picked on the Pair screen. It is remembered (NVS) only
// once linked (rememberPeer()); until then last_connection names it, so
// its answer is accepted and the library's retries page it.
void PlayerA2dp::startPairing(const uint8_t* bda) {
  pairing_ = true;
  userOff_ = false;
  reconnect_.stop();  // a pairing's tries are the library's
  endBySignal("a pairing");
  std::memcpy(last_connection, bda, ESP_BD_ADDR_LEN);
  std::memcpy(peer_bd_addr, bda, ESP_BD_ADDR_LEN);
  acl_.forget();  // (another address: its radio link's notes start afresh)
  if (discovery_active) esp_bt_gap_cancel_discovery();
  s_a2d_state = APP_AV_STATE_UNCONNECTED;
  reconnect_status = AutoReconnect;
  is_autoreconnect_allowed = true;
  reconnect_retries = max_reconnect_retries - 1;
  set_scan_mode_connectable(true);
  esp_bd_addr_t addr;
  std::memcpy(addr, bda, ESP_BD_ADDR_LEN);
  Serial.printf("[bt] pair: connecting to %s\n", to_str(addr));
  connect_to(addr);
}

// The pairing didn't come up: the headphones remembered before are again
// (NVS still has them), and nothing is tried until the listener says.
void PlayerA2dp::pairFailed(const char* why) {
  pairing_ = false;
  pendingPair_ = false;
  userOff_ = true;
  reconnect_.stop();
  reconnect_status = NoReconnect;
  is_autoreconnect_allowed = false;
  esp_bt_gap_cancel_discovery();
  s_a2d_state = APP_AV_STATE_UNCONNECTED;
  esp_bd_addr_t stored;
  if (!read_address(last_bda_nvs_name(), stored)) std::memset(stored, 0, ESP_BD_ADDR_LEN);
  std::memcpy(last_connection, stored, ESP_BD_ADDR_LEN);
  if (!linkUp_) {
    std::memcpy(peer_bd_addr, stored, ESP_BD_ADDR_LEN);
    acl_.forget();  // (the radio link's notes are about the remembered address)
  }
  set_scan_mode_connectable(false);
  Serial.printf("[bt] pair: failed (%s); the headphones remembered before stay remembered\n", why);
  publishLink();
}

// BTC task: a scan result while the Pair screen scans. Every one goes to
// the search's log (BtSink::postFind(): the loop says what is new, and
// counts the rest), a name alone too: a result with no class (cod 0), the
// answer to the name request Bluedroid sends, once an inquiry round ends,
// to each device that answered without its name in the EIR (PairFind).
// Audio devices (the class of device's rendering service or its
// Audio/Video major class) also go to the list the screen shows; a name
// alone doesn't (no class: it would read as not audio, and the list keeps
// "(no name)" for that one).
void PlayerA2dp::noteDiscovery(const esp_bt_gap_cb_param_t& param) {
  PairFind f;
  std::memcpy(f.addr, param.disc_res.bda, ESP_BD_ADDR_LEN);
  uint8_t* eir = nullptr;
  for (int i = 0; i < param.disc_res.num_prop; ++i) {
    const esp_bt_gap_dev_prop_t& p = param.disc_res.prop[i];
    switch (p.type) {
      case ESP_BT_GAP_DEV_PROP_COD: f.cod = *static_cast<const uint32_t*>(p.val); break;
      case ESP_BT_GAP_DEV_PROP_RSSI: f.rssi = *static_cast<const int8_t*>(p.val); break;
      case ESP_BT_GAP_DEV_PROP_EIR: eir = static_cast<uint8_t*>(p.val); break;
      case ESP_BT_GAP_DEV_PROP_BDNAME: {
        const int n = std::min<int>(p.len, static_cast<int>(sizeof(f.name)) - 1);
        std::memcpy(f.name, p.val, n);
        f.name[n] = 0;
        break;
      }
      default: break;
    }
  }
  f.audio = esp_bt_gap_is_valid_cod(f.cod) && ((esp_bt_gap_get_cod_srvc(f.cod) & ESP_BT_COD_SRVC_RENDERING) ||
                                               esp_bt_gap_get_cod_major_dev(f.cod) == ESP_BT_COD_MAJOR_DEV_AV);
  if (f.audio && !f.name[0] && eir) {
    uint8_t len = 0;
    uint8_t* n = esp_bt_gap_resolve_eir_data(eir, ESP_BT_EIR_TYPE_CMPL_LOCAL_NAME, &len);
    if (!n) n = esp_bt_gap_resolve_eir_data(eir, ESP_BT_EIR_TYPE_SHORT_LOCAL_NAME, &len);
    if (n) {
      const int k = std::min<int>(len, static_cast<int>(sizeof(f.name)) - 1);
      std::memcpy(f.name, n, k);
      f.name[k] = 0;
    }
  }
  // (BtAppT changes the remembered address only for a pairing, a Forget or
  // the fresh-unit test, none of them while the Pair screen scans: read
  // here as app_gap_callback's scan by name reads it.)
  f.remembered = has_last_connection() && std::memcmp(last_connection, f.addr, ESP_BD_ADDR_LEN) == 0;
  f.linked = isLinked(f.addr);
  sink->postFind(f);
  // The headphones linked now aren't new (multipoint sets stay
  // discoverable): pairing "with" them would only let them go.
  if (!f.audio || f.linked) return;
  sink->noteScanResult(f.addr, f.name, f.rssi, f.cod);
}

// ---- BtSink ----

void BtSink::begin(PcmRing& ring, AudioShared& shared, const char* defaultSinkName) {
  ring_ = &ring;
  shared_ = &shared;
  reader_.bind(ring);
  sink = this;
  events_ = xQueueCreate(kEventQueueLength, sizeof(Event));
  // Before the stack starts: the data callback writes it from its first call.
  auto* tapBuffer = static_cast<int16_t*>(heap_caps_malloc(kTapFrames * sizeof(int16_t), MALLOC_CAP_SPIRAM));
  if (tapBuffer) {
    tap_ = new AudioTap(tapBuffer, kTapFrames);
    tap_->setEnabled(false);  // until the Dance tab is up (DanceMode)
  }
  // The Pair screen's list: PSRAM (~0.5 KB). Its search's log: PSRAM too
  // (~0.8 KB the ring, ~2.5 KB the record; none: no log, the list works).
  if (void* mem = heap_caps_malloc(sizeof(BtScanList), MALLOC_CAP_SPIRAM)) scan_ = new (mem) BtScanList();
  void* ringMem = heap_caps_malloc(sizeof(PairFindRing), MALLOC_CAP_SPIRAM);
  void* findsMem = heap_caps_malloc(sizeof(PairFinds), MALLOC_CAP_SPIRAM);
  if (ringMem && findsMem) {
    findRing_ = new (ringMem) PairFindRing();
    finds_ = new (findsMem) PairFinds();
  } else {
    heap_caps_free(ringMem);
    heap_caps_free(findsMem);
  }

  buildName_ = defaultSinkName && defaultSinkName[0];
  Preferences prefs;
  prefs.begin(kPrefsNamespace, false);
  // Bf's flag: this boot is the fresh-unit test, and only this one.
  const bool freshBoot = prefs.getBool(kPrefsFresh, false);
  if (freshBoot) prefs.remove(kPrefsFresh);
  const String saved = prefs.getString(kPrefsSinkName, defaultSinkName ? defaultSinkName : "");
  forgotForGood_.store(!freshBoot && prefs.getBool(kPrefsForgot, false));
  prefs.end();
  if (freshBoot) {
    // Before start(): the library reads the remembered address there
    // (PlayerA2dp::read_address() says there is none).
    fresh_.store(static_cast<uint8_t>(Fresh::Boot));
    Serial.println("[bt] fresh-unit test (Bf, this boot only): as if no headphones were remembered and there were no "
                   "BT_SINK_NAME; the stored pairing is left alone (not read, not changed); the next boot is normal");
  }
  if (forgotForGood_.load()) Serial.println("[bt] no headphones paired (forgotten): not looking for any by name");
  strlcpy(sinkNames_[0], saved.c_str(), sizeof(sinkNames_[0]));

  a2dp.initVolume();
  a2dp.set_local_name("mStream Player");
  a2dp.set_ssid_callback(onDeviceFound);
  a2dp.set_on_connection_state_changed(onConnectionChanged);
  a2dp.set_data_callback_in_frames(onData);
  a2dp.set_auto_reconnect(true, kReconnectTries);  // off by default in ESP32-A2DP
  // Headphone buttons. The AVRCP target is only set up when this is set before
  // start() (BluetoothA2DPSource.cpp:522-526).
  a2dp.set_avrc_passthru_command_callback(onKey);
  // Nothing registered before the capabilities are known, and our target
  // offers no notifications (default: VOLUME_CHANGE, which it never answers;
  // BluetoothA2DPSource.cpp:528-536, :1005-1013, :1154-1169).
  a2dp.set_avrc_rn_events({});
  // BtAppT (the library's event task) next to Bluedroid on core 0, off the
  // decode/UI core (default: core 1, BluetoothA2DPCommon.h:407).
  a2dp.set_task_core(0);
  a2dp.set_event_stack_size(kAppTaskStack);
  a2dp.start();
  a2dp.publishLink();  // the card knows about the remembered headphones from the start
}

bool BtSink::connected() const { return a2dp.is_connected(); }

bool BtSink::headphonesControlVolume() const {
  return static_cast<AbsVolumePolicy::Mode>(control_.load()) == AbsVolumePolicy::Mode::Absolute;
}

void BtSink::setVolume(uint8_t percent) {
  if (percent > 100) percent = 100;
  unsentStep_ = 0;  // superseded
  unsentVolume_ = a2dp.ready() && a2dp.requestVolumeSet(percent) ? -1 : percent;
}

void BtSink::stepVolume(int delta) {
  delta = std::min(100, std::max(-100, delta));
  if (unsentVolume_ < 0 && unsentStep_ == 0 && a2dp.ready() && a2dp.requestVolumeStep(delta)) return;
  unsentStep_ = std::min(100, std::max(-100, unsentStep_ + delta));  // sent with the next update()
}

void BtSink::setHeadroomDb(uint8_t db) {
  unsentHeadroom_ = a2dp.ready() && a2dp.requestHeadroom(db) ? -1 : db;
}

void BtSink::suspendPromptly() {
  suspendPending_ = true;
  suspendPendingMs_ = millis();
}

void BtSink::update(uint32_t nowMs, bool wantAudio) {
  // BtAppT is starting the stack (under a second); nothing is lost meanwhile.
  if (!a2dp.ready()) return;
  // Each is retried on the next pass when BtAppT's queue has no room.
  if (forgetPending_ && a2dp.requestForget()) forgetPending_ = false;
  flushAsks();
  drainFinds();  // what the Pair screen's search found since the last pass
  // The link's power mode, as the controller reported each change (the GAP
  // callback keeps it): every change in the log, since a sniff while a
  // stream plays would explain a stutter.
  const uint32_t modeChanges = modeChanges_.load(std::memory_order_acquire);
  if (modeChanges != modeLogged_) {
    modeLogged_ = modeChanges;
    const uint8_t mode = linkMode_.load(std::memory_order_relaxed);
    const unsigned interval = modeInterval_.load(std::memory_order_relaxed);
    char slots[48] = "";
    if (mode != ESP_BT_PM_MD_ACTIVE && interval) {
      snprintf(slots, sizeof(slots), ", interval %u slots (%.1f ms)", interval, interval * 0.625f);
    }
    Serial.printf("[bt] link mode: %s%s%s\n", modeName(mode), slots,
                  streaming_.load() && mode != ESP_BT_PM_MD_ACTIVE ? " while the stream plays" : "");
  }
  if (unsentVolume_ >= 0 && a2dp.requestVolumeSet(static_cast<uint8_t>(unsentVolume_))) unsentVolume_ = -1;
  if (unsentVolume_ < 0 && unsentStep_ != 0 && a2dp.requestVolumeStep(unsentStep_)) unsentStep_ = 0;
  if (unsentHeadroom_ >= 0 && a2dp.requestHeadroom(static_cast<uint8_t>(unsentHeadroom_))) unsentHeadroom_ = -1;
  if (wantAudio != wantAudio_ && a2dp.requestStream(wantAudio)) wantAudio_ = wantAudio;
  if (suspendPending_) {
    // Once the pause has reached BtAppT (queued in order after it).
    if (!wantAudio_) {
      if (a2dp.requestSuspendNow()) suspendPending_ = false;
    } else if (nowMs - suspendPendingMs_ >= kSuspendPromptlyForMs) {
      suspendPending_ = false;  // still playing: nothing to suspend
    }
  }
  if (static_cast<int32_t>(nowMs - nextTickMs_) >= 0) {
    a2dp.requestTick();  // a lost tick is just a late one
    nextTickMs_ = nowMs + kTickMs;
  }
}

bool BtSink::forgetDevice(uint32_t waitMs, bool forGood) {
  // Before BtAppT forgets them: from then on nothing is looked for by name
  // (or, the console's f, the scan by name is back).
  if (forGood != forgotForGood_.load()) setForgotForGood(forGood);
  forgotten_.store(false, std::memory_order_relaxed);
  forgetPending_ = true;
  const uint32_t start = millis();
  for (;;) {
    if (forgetPending_ && a2dp.ready() && a2dp.requestForget()) forgetPending_ = false;
    if (forgotten_.load(std::memory_order_acquire)) return true;
    if (millis() - start >= waitMs) break;
    delay(10);
  }
  // BtAppT is still starting the stack (the boot's first moments) or busy. Waited for:
  // a restart follows, so erasing the NVS copy here is enough; otherwise
  // update() posts it later.
  if (waitMs > 0) {
    a2dp.eraseStoredPeer();
    return true;
  }
  return false;
}

void BtSink::setForgotForGood(bool on) {
  forgotForGood_.store(on);
  if (fresh() != Fresh::No) return;  // a fresh-unit test: RAM only
  Preferences prefs;
  prefs.begin(kPrefsNamespace, false);
  prefs.putBool(kPrefsForgot, on);
  prefs.end();
}

bool BtSink::isLinkedTo(const uint8_t addr[6]) const { return a2dp.linkedTo(addr); }

void BtSink::setSinkName(const char* name) {
  const uint8_t next = sinkNameIdx_.load() ^ 1;
  strlcpy(sinkNames_[next], name, sizeof(sinkNames_[next]));
  sinkNameIdx_.store(next);
  lastLogged_[0] = '\0';  // report devices again under the new rule
  if (fresh() != Fresh::No) return;  // a fresh-unit test: RAM only

  Preferences prefs;
  prefs.begin(kPrefsNamespace, false);
  prefs.putString(kPrefsSinkName, sinkNames_[next]);
  prefs.end();
}

sinksearch::Setup BtSink::searchSetup() const {
  sinksearch::Setup s;
  s.name = scansByName() ? sinkName() : "";
  s.forgotForGood = forgotForGood_.load();
  s.bySignal = bySignal_.load();
  return s;
}

void BtSink::setBySignal(bool on) {
  bySignal_.store(on);
  Serial.printf("[bt] Bs: auto-pair by signal %s\n",
                on ? "armed for the next scan (RAM only): an audio device at -55 dBm or closer is taken, whatever "
                     "its name"
                   : "off");
}

void BtSink::armFreshBoot() {
  Preferences prefs;
  prefs.begin(kPrefsNamespace, false);
  prefs.putBool(kPrefsFresh, true);
  prefs.end();
}

void BtSink::setFreshSession(bool on) {
  // Ending it: what the test kept in RAM goes; the saved name and Forget
  // are read again (harmless if BtAppT refuses: they only take effect
  // outside the test).
  if (!on) reloadSaved();
  if (!a2dp.ready() || !a2dp.request(on ? PlayerA2dp::kFreshOn : PlayerA2dp::kFreshOff)) {
    Serial.println("[bt] fresh-unit test: the Bluetooth task isn't ready (or busy): try again");
  }
}

void BtSink::reloadSaved() {
  if (fresh() == Fresh::Boot) return;  // this boot's test keeps its RAM state until the next boot
  Preferences prefs;
  prefs.begin(kPrefsNamespace, true);
  const String saved = prefs.getString(kPrefsSinkName, sinkName());
  const bool forgot = prefs.getBool(kPrefsForgot, false);
  prefs.end();
  const uint8_t next = sinkNameIdx_.load() ^ 1;
  strlcpy(sinkNames_[next], saved.c_str(), sizeof(sinkNames_[next]));
  sinkNameIdx_.store(next);
  forgotForGood_.store(forgot);
}

BtSink::Event BtSink::takeEvent() {
  Event e = Event::None;
  if (events_ && xQueueReceive(events_, &e, 0) == pdTRUE) return e;
  return Event::None;
}

BtSink::Stats BtSink::stats() {
  Stats s;
  s.volume = volume();
  s.volumeControl = controlName(static_cast<AbsVolumePolicy::Mode>(control_.load()));
  s.headsetVolume = headsetVolume_.load();
  s.gainQ15 = gain_.currentQ15();
  s.headroomQ15 = headroom_.load();
  s.stream = streamName(streamState_.load());
  s.maxGapMs = maxGapUs_.exchange(0, std::memory_order_relaxed) / 1000;
  const int16_t rssi = rssiDelta_.load(std::memory_order_relaxed);
  s.rssiKnown = rssi != kRssiUnknown;
  s.rssiDelta = s.rssiKnown ? rssi : 0;
  s.linkMode = modeName(linkMode_.load(std::memory_order_relaxed));
  s.modeChanges = modeChanges_.load(std::memory_order_relaxed);
  s.eventsDropped = eventsDropped_.load(std::memory_order_relaxed);
  const TaskHandle_t task = a2dp.appTask();
  s.appTaskStackFree = task ? uxTaskGetStackHighWaterMark(task) : 0;
  const TaskHandle_t data = dataTask_.load(std::memory_order_relaxed);
  s.dataTaskStackFree = data ? uxTaskGetStackHighWaterMark(data) : 0;
  s.reconnect = reconnectPhase();
  s.radioBusyPercent = radioBusyPercent();
  s.eqOn = eq_.curveWord() != eqcurve::flatWord();  // (a flat curve has no precut: one word)
  s.eqEngaged = eq_.engaged();
  s.eqCycles = eqCycles_.exchange(0, std::memory_order_relaxed);
  s.eqFrames = eqFrames_.exchange(0, std::memory_order_relaxed);
  s.eqClipped = eq_.clipped();
  return s;
}

const char* BtSink::reconnectPhase() const {
  return ReconnectPlanner::phaseName(
      static_cast<ReconnectPlanner::Phase>(reconnectPhase_.load(std::memory_order_relaxed)));
}

const char* BtSink::streamState() const { return streamName(streamState_.load()); }

void BtSink::post(Event e) {
  if (!events_ || xQueueSend(events_, &e, 0) != pdTRUE) eventsDropped_.fetch_add(1, std::memory_order_relaxed);
}

void BtSink::setDeviceName(const char* name) {
  if (!name[0]) return;
  const uint8_t next = deviceNameIdx_.load() ^ 1;
  strlcpy(deviceNames_[next], name, sizeof(deviceNames_[next]));
  deviceNameIdx_.store(next);
}

// ---- BtSink: the Output screen ----

namespace {
// askPending_ bits, in the order they are handed over.
constexpr uint16_t kAskDisconnect = 1, kAskConnect = 2, kAskScanOff = 4, kAskScanOn = 8, kAskPair = 16;
constexpr uint16_t kAskBgPause = 32, kAskBgResume = 64;  // handed over first: a later ask resumes it
constexpr uint16_t kAskScanPause = 128;
constexpr uint16_t kAskRelease = 256;  // the sleep timer's: after a disconnect or connect asked before it
}  // namespace

void BtSink::flushAsks() {
  if (!askPending_ || !a2dp.ready()) return;
  static const struct {
    uint16_t bit;
    PlayerA2dp::Work work;
  } kOrder[] = {{kAskBgPause, PlayerA2dp::kBgPause},         {kAskBgResume, PlayerA2dp::kBgResume},
                {kAskDisconnect, PlayerA2dp::kDisconnect}, {kAskConnect, PlayerA2dp::kConnect},
                {kAskScanPause, PlayerA2dp::kPairScanPause}, {kAskScanOff, PlayerA2dp::kPairScanOff},
                {kAskScanOn, PlayerA2dp::kPairScanOn},
                {kAskPair, PlayerA2dp::kPairWith},         {kAskRelease, PlayerA2dp::kRelease}};
  for (const auto& o : kOrder) {
    if (!(askPending_ & o.bit)) continue;
    if (!a2dp.request(o.work)) return;  // its queue is full: the rest wait, in order
    askPending_ &= static_cast<uint16_t>(~o.bit);
  }
}

BtLink BtSink::link() const {
  BtLink l;
  l.phase = static_cast<BtLink::Phase>(linkPhase_.load(std::memory_order_relaxed));
  l.attempt = linkAttempt_.load(std::memory_order_relaxed);
  l.attempts = linkAttempts_.load(std::memory_order_relaxed);
  l.remembered = linkRemembered_.load(std::memory_order_relaxed);
  return l;
}

bool BtSink::setTxPower(uint8_t minLevel, uint8_t maxLevel) {
  txMin_ = static_cast<int8_t>(std::min<uint8_t>(minLevel, 7));
  txMax_ = static_cast<int8_t>(std::min<uint8_t>(std::max(minLevel, maxLevel), 7));
  // Before the controller is up: PlayerA2dp::bt_start() applies it.
  if (esp_bt_controller_get_status() != ESP_BT_CONTROLLER_STATUS_ENABLED) return true;
  return applyTxPower(connected() ? "from the next connection (the link that is up keeps its level)"
                                  : "from the next page, scan or connection");
}

bool BtSink::applyTxPower(const char* when) {
  if (txMin_ < 0) return true;  // never set: the controller's default
  const esp_err_t err =
      esp_bredr_tx_power_set(static_cast<esp_power_level_t>(txMin_), static_cast<esp_power_level_t>(txMax_));
  if (err != ESP_OK) {
    Serial.printf("[bt] tx power: levels %d..%d refused (%s)\n", txMin_, txMax_, esp_err_to_name(err));
    return false;
  }
  Serial.printf("[bt] tx power: %+d..%+d dBm (levels %d..%d), %s\n", -12 + 3 * txMin_, -12 + 3 * txMax_, txMin_,
                txMax_, when);
  return true;
}

void BtSink::setBackgroundReconnect(bool on) {
  askPending_ = static_cast<uint16_t>((askPending_ & ~(kAskBgPause | kAskBgResume)) | (on ? kAskBgResume : kAskBgPause));
  flushAsks();
}

// (A connect or a disconnect ends the Pair screen's scan too: on BtAppT,
// userConnect() and userDisconnect(). So does its log, here.)
void BtSink::connect() {
  closeFinds();
  askPending_ = static_cast<uint16_t>((askPending_ & ~(kAskDisconnect | kAskScanOn | kAskRelease)) | kAskConnect);
  flushAsks();
}

void BtSink::disconnect() {
  closeFinds();
  askPending_ = static_cast<uint16_t>((askPending_ & ~(kAskConnect | kAskPair | kAskScanOn | kAskRelease)) | kAskDisconnect);
  flushAsks();
}

void BtSink::releaseHeadphones() {
  askPending_ = static_cast<uint16_t>(askPending_ | kAskRelease);
  flushAsks();
}

void BtSink::startPairScan() {
  openFinds();
  askPending_ = static_cast<uint16_t>((askPending_ & ~(kAskScanOff | kAskScanPause)) | kAskScanOn);
  flushAsks();
}

void BtSink::stopPairScan() {
  closeFinds();
  askPending_ = static_cast<uint16_t>((askPending_ & ~(kAskScanOn | kAskScanPause)) | kAskScanOff);
  flushAsks();
}

void BtSink::pausePairScan() {
  closeFinds();
  askPending_ = static_cast<uint16_t>((askPending_ & ~kAskScanOn) | kAskScanPause);
  flushAsks();
}

void BtSink::pairWith(const uint8_t addr[6]) {
  closeFinds();
  std::memcpy(pairAddr_, addr, sizeof(pairAddr_));
  askPending_ = static_cast<uint16_t>((askPending_ & ~(kAskScanOn | kAskConnect | kAskDisconnect)) | kAskPair);
  flushAsks();
}

uint32_t BtSink::scanList(BtScanList& out) const {
  if (!scan_) {
    out.clear();
    return 0;
  }
  portENTER_CRITICAL(&scanLock_);
  out = *scan_;
  const uint32_t v = scanVersion_.load(std::memory_order_relaxed);
  portEXIT_CRITICAL(&scanLock_);
  return v;
}

void BtSink::noteScanResult(const uint8_t* addr, const char* name, int rssi, uint32_t cod) {
  if (!scan_) return;
  portENTER_CRITICAL(&scanLock_);
  // The version moves only when the list a page shows changed: every
  // result bumped it, and the Pair page drew its whole list again (50-78
  // ms) at each of the several a second the same devices send.
  if (scan_->note(addr, name, rssi, cod)) scanVersion_.fetch_add(1, std::memory_order_relaxed);
  portEXIT_CRITICAL(&scanLock_);
}

// ---- BtSink: the Pair screen's search in the log ----
//
// The BTC task never prints (it runs the audio too): it posts each result
// into the ring, one copy under the scan's lock; the loop prints. A
// search's log opens with startPairScan() and closes with whatever ends
// the scan (the 2 minutes or the screen off: pausePairScan(); the page
// closed: stopPairScan(); a device picked: pairWith(); a connect or a
// disconnect), so a search that saw nothing still says so.

namespace {
// The serial log only: no address goes into the repository.
const char* addrText(const uint8_t* a, char* buf, size_t size) {
  snprintf(buf, size, "%02x:%02x:%02x:%02x:%02x:%02x", a[0], a[1], a[2], a[3], a[4], a[5]);
  return buf;
}
}  // namespace

void BtSink::postFind(PairFind& f) {
  if (!findRing_) return;
  f.search = findSearch_.load();
  if (!(f.search & 1)) return;  // no search open (its log closed already): nobody's
  portENTER_CRITICAL(&scanLock_);
  findRing_->push(f);  // (full: dropped and counted; the summary says so)
  portEXIT_CRITICAL(&scanLock_);
}

void BtSink::openFinds() {
  if (!findRing_ || !finds_) return;
  closeFinds();  // (one still open: its summary first)
  portENTER_CRITICAL(&scanLock_);
  findRing_->clear();
  portEXIT_CRITICAL(&scanLock_);
  finds_->start(millis());
  findSearch_.fetch_add(1);  // odd: results are this search's from now
}

void BtSink::drainFinds() {
  if (!findRing_ || !finds_) return;
  const uint16_t search = findSearch_.load();
  if (!(search & 1)) return;
  for (;;) {
    PairFind f;
    portENTER_CRITICAL(&scanLock_);
    const bool got = findRing_->pop(f);
    portEXIT_CRITICAL(&scanLock_);
    if (!got) return;
    if (f.search != search) continue;  // an earlier search's, late
    const PairFinds::Say say = finds_->note(f);
    if (say == PairFinds::Say::Nothing) continue;
    // (The device as recorded: a name alone has no class or RSSI to print.)
    const PairFind& told = finds_->told();
    char line[160], addr[18];
    PairFinds::describe(told, say, line, sizeof(line));
    Serial.printf("[bt] pair: %s [%s]\n", line, addrText(told.addr, addr, sizeof(addr)));
  }
}

void BtSink::closeFinds() {
  if (!findRing_ || !finds_ || !(findSearch_.load() & 1)) return;
  drainFinds();
  portENTER_CRITICAL(&scanLock_);
  const uint32_t lost = findRing_->dropped();
  portEXIT_CRITICAL(&scanLock_);
  findSearch_.fetch_add(1);  // even: what the inquiry still finds before it stops is nobody's
  char line[256];  // (the names cut with ", ..." past it; the loop's stack had 4.3 KB spare at worst)
  finds_->summary(millis(), lost, line, sizeof(line));
  Serial.printf("[bt] pair: %s\n", line);
}

void BtSink::setCodec(const char* name, uint32_t hz) {
  const uint8_t next = codecIdx_.load() ^ 1;
  strlcpy(codecs_[next].name, name, sizeof(codecs_[next].name));
  codecs_[next].hz = hz;
  codecIdx_.store(next);
}

// Bluetooth data callback, on Bluedroid's BTC task (see the task note above
// PlayerA2dp), 128 frames at a time at 44.1 kHz, several times per ~30 ms
// tick. No blocking, no logging.
int32_t BtSink::onData(Frame* frames, int32_t count) {
  BtSink& s = *sink;
  const int64_t nowUs = esp_timer_get_time();
  // A new or resumed stream (StreamRestart): the listener heard silence, so
  // the audio fades in from 0 (the fader) back to the level heard before, or
  // the level a handover lifted it to (the gain stage). Detected here, on the
  // task that owns both. ESP-IDF's flush when the stream stops
  // (btc_a2dp_source_aa_tx_flush: data NULL, len -1) arrives here as 0
  // frames, on this same task.
  const bool restart =
      s.restart_.callback(nowUs, count, s.streamEpoch_.load(std::memory_order_acquire));
  if (count <= 0) return 0;
  // (This task, for the stats line's btc_stack_free: a load a call, a store once.)
  if (!s.dataTask_.load(std::memory_order_relaxed)) {
    s.dataTask_.store(xTaskGetCurrentTaskHandle(), std::memory_order_relaxed);
  }
  if (restart) {
    s.gain_.restart();
    s.reader_.reset();
    s.eq_.restart();  // its curve at once: there is no sound to ramp from
  }
  if (s.restart_.statGapUs() > s.maxGapUs_.load(std::memory_order_relaxed)) {
    s.maxGapUs_.store(s.restart_.statGapUs(), std::memory_order_relaxed);
  }

  auto* out = reinterpret_cast<int16_t*>(frames);
  const uint32_t want = static_cast<uint32_t>(count);
  const bool playing = !s.shared_->paused.load(std::memory_order_relaxed);
  // The only ring access. Reads only while Bluetooth is the ring's consumer
  // (one consumer at a time) and only what the fader wants: paused, the next
  // 64 frames fade out and the rest stay for resume. Always writes all `want`
  // frames: audio, then a fade to 0 if it ran short, then zeros.
  const DeclickReader::Result r = s.reader_.fill(out, want, playing);
  // A gap in audio that should be there. Not while paused (the fade-out may
  // find the ring empty) nor while the speaker has the ring (wanted is 0).
  // Counted, the first short callback of a run as a break too.
  s.shared_->noteRead(
      playing && r.read < r.wanted && s.shared_->expectingAudio.load(std::memory_order_relaxed), &s.wasShort_);
  // A copy for the beat tracker, before the volume: all `want` frames (the
  // tap marks which were real audio, and where in the track). Copy only,
  // and nothing while the Dance tab isn't up (the tap is switched off).
  if (s.tap_) s.tap_->write(out, want, r.read, r.epoch, r.position, static_cast<uint32_t>(nowUs));
  // Then the volume, over every frame so its ramps keep real time. The
  // stages only ever multiply by at most 1 (the equalizer at every frequency,
  // its response held under 0 dB by its precut): together they never add
  // level. (But for the ~93 ms of a change between two far-apart curves of
  // the listener's own, when a tone has come out up to 0.75 dB over: under
  // this stage's 2 dB of headroom. EQ.md section 5.)
  s.gain_.process(out, want);
  // The equalizer (docs/EQ.md), after the volume (more room for its peaks at
  // a low software volume) and before the sleep timer's fade. Flat, it is a
  // bypass: bit-exact, a few cycles.
  const uint32_t eqStart = esp_cpu_get_cycle_count();
  s.eq_.process(out, want);
  s.eqCycles_.fetch_add(esp_cpu_get_cycle_count() - eqStart, std::memory_order_relaxed);
  s.eqFrames_.fetch_add(want, std::memory_order_relaxed);
  // The sleep timer's fade, after our gain (never above 1, never sent to
  // the headphones as absolute volume). Moved only while Bluetooth is the
  // ring's consumer; otherwise (a fade-out after a handover) applied as it is.
  s.shared_->fade.process(out, want, s.ring_->consumer() == kConsumerId);
  s.framesPulled_.fetch_add(want, std::memory_order_relaxed);
  return count;
}

// BTC task, during ReconnectPlanner's scan by name (never the Pair
// screen's: app_gap_callback lists those). Only called for devices that
// advertise themselves as audio sinks. SinkSearch decides: by the name
// looked for, never by signal strength (but for one scan after Bs).
bool BtSink::onDeviceFound(const char* name, esp_bd_addr_t, int rssi) {
  BtSink& s = *sink;
  if (!name) name = "";
  const sinksearch::Verdict v = sinksearch::judge(s.searchSetup(), name, rssi);
  const bool wanted = sinksearch::taken(v);
  if (v == sinksearch::Verdict::BySignal) {
    s.bySignal_.store(false);  // used up
    s.setDeviceName(name);
    Serial.printf("[bt] Bs: connecting to \"%s\" by signal (rssi %d); auto-pair by signal is off again\n", name, rssi);
  } else if (wanted) {
    s.setDeviceName(name);
    Serial.printf("[bt] connecting to \"%s\" (rssi %d): the name looked for\n", name, rssi);
  } else if (std::strcmp(name, s.lastLogged_) != 0) {  // discovery repeats; log once
    Serial.printf("[bt] found \"%s\" (rssi %d), not using it: %s\n", name, rssi, sinksearch::whyNot(v));
  }
  strlcpy(s.lastLogged_, name, sizeof(s.lastLogged_));
  return wanted;
}

// BtAppT; a DISCONNECTED also comes from Bluedroid's BTC task when the ACL of
// the linked (or paged) device drops (BluetoothA2DPSource.cpp:465-471).
void BtSink::onConnectionChanged(esp_a2d_connection_state_t state, void*) {
  BtSink& s = *sink;
  if (state == ESP_A2D_CONNECTION_STATE_CONNECTED) {
    if (s.linked_.exchange(true)) return;
    s.linkEvents_.fetch_add(1);
    s.post(Event::Connected);
  } else if (state == ESP_A2D_CONNECTION_STATE_DISCONNECTED) {
    // Only a link that was up: a failed (re)connect attempt reports this too.
    if (!s.linked_.exchange(false)) return;
    s.linkEvents_.fetch_add(1);
    s.streaming_ = false;
    s.post(Event::Disconnected);
  }
}

// BtAppT: a headphone button (AVRCP passthrough). Acts on the press, so a held
// volume key repeats; the release that follows is ignored.
void BtSink::onKey(uint8_t key, bool released) {
  if (released) return;
  Event e = Event::None;
  switch (key) {
    case ESP_AVRC_PT_CMD_PLAY: e = Event::Play; break;
    case ESP_AVRC_PT_CMD_PAUSE:
    case ESP_AVRC_PT_CMD_STOP: e = Event::Pause; break;
    case ESP_AVRC_PT_CMD_FORWARD: e = Event::Next; break;
    case ESP_AVRC_PT_CMD_BACKWARD: e = Event::Prev; break;
    case ESP_AVRC_PT_CMD_VOL_UP: e = Event::VolumeUp; break;
    case ESP_AVRC_PT_CMD_VOL_DOWN: e = Event::VolumeDown; break;
    default: break;
  }
  Serial.printf("[bt] headphone key 0x%02x%s\n", key, e == Event::None ? " (not used)" : "");
  if (e != Event::None) sink->post(e);
}
