// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#include "spike/EspNowSpike.h"

#if MSTREAM_ESPNOW_SPIKE

#include <Arduino.h>
#include <M5Unified.h>
#include <esp_attr.h>
#include <esp_bt.h>
#include <esp_event.h>
#include <esp_heap_caps.h>
#include <esp_mac.h>
#include <esp_now.h>
#include <esp_random.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "SeqTally.h"
#include "app/Version.h"

namespace espnowspike {
namespace {

constexpr uint8_t kDefaultChannel = 1;
constexpr uint8_t kMaxChannel = 11;                 // (12 and 13 aren't every country's)
constexpr size_t kFrame = ESP_NOW_MAX_DATA_LEN_V2;  // 1470 B
constexpr uint32_t kDefaultFrames = 1000;
constexpr uint32_t kMaxFrames = 1000000;            // (1.47 GB: more is a slip of the hand)
constexpr uint32_t kCallbackWaitMs = 2000;          // no send callback for this long ends a run
constexpr uint32_t kKeyCheckFrames = 64;            // ... and so does a key on the console, looked for this often
constexpr size_t kMaxWindow = 8;
constexpr int kAsks = 4;                            // the far end is asked for its report this often, at most
constexpr uint32_t kAskWaitMs = 250;                // ... this long apart
constexpr uint32_t kSwapBootMagic = 0x53574150;     // "SWAP"
constexpr uint32_t kMagic = 0x4B4E4C6D;             // the spike's own frames ("mLNK" as the bytes go out)

struct Rate {
  const char* name;
  wifi_phy_mode_t mode;
  wifi_phy_rate_t rate;
};
constexpr Rate kRates[] = {
    {"1", WIFI_PHY_MODE_11B, WIFI_PHY_RATE_1M_L},  // ESP-NOW's own default
    {"11", WIFI_PHY_MODE_11B, WIFI_PHY_RATE_11M_S},
    {"24", WIFI_PHY_MODE_11G, WIFI_PHY_RATE_24M},
    {"54", WIFI_PHY_MODE_11G, WIFI_PHY_RATE_54M},
    {"m7", WIFI_PHY_MODE_HT20, WIFI_PHY_RATE_MCS7_SGI},
};
constexpr size_t kDefaultRate = 3;  // 54 Mbps

// The spike's frames, as the compiler lays them out (both ends run the same
// build). A run's frames (Data) are kFrame long, a counting pattern behind
// the head; Ask is the head alone; Report carries a Report behind it.
enum : uint32_t { kData = 1, kAsk = 2, kReport = 3 };
struct Head {
  uint32_t magic;
  uint32_t kind;
  uint32_t run;    // the sender's number for a run (random: another number is another run)
  uint32_t seq;    // Data: the frame's number in its run, from 0
  uint32_t total;  // Data: the frames the run sends
};
// A run as a receiving end heard it.
struct Report {
  uint32_t total;        // as the run's frames said (0: nothing of the run arrived)
  uint32_t frames;       // the run's frames that arrived, of every kind
  uint32_t arrived;      // SeqTally's figures:
  uint32_t late;
  uint32_t repeats;
  uint32_t old;
  uint32_t jumps;
  uint32_t longestJump;
  uint32_t bytes;
  uint32_t spanUs;       // from the first arrival to the last
  int32_t rssiSum;       // over `frames`
  int32_t rssiMin;
  int32_t rssiMax;
};
struct ReportFrame {
  Head head;
  Report report;
};
static_assert(sizeof(Head) == 20 && sizeof(ReportFrame) == 72, "the spike's frames: no padding");

bool up = false;
uint8_t channel = kDefaultChannel;
bool hasPeer = false;
uint8_t peer[ESP_NOW_ETH_ALEN] = {};
bool keyOn = false;
uint8_t key[ESP_NOW_KEY_LEN] = {};
size_t rate = kDefaultRate;
size_t window = 1;

// The sends (the loop's side) and their callbacks (the WiFi task's): a Done
// a callback, in the order the frames went.
struct Done {
  uint32_t atUs;
  int16_t rate;  // the rate the driver says the frame went at
  bool ok;
};
QueueHandle_t done = nullptr;        // kMaxWindow of them: a run takes its own
uint32_t sendsStarted = 0;           // esp_now_send() calls that took a frame
std::atomic<uint32_t> sendsDone{0};  // ... and their callbacks

// What arrived, from anyone and of any kind (the WiFi task counts, the
// console reads).
std::atomic<uint32_t> rxFrames{0};
std::atomic<uint32_t> rxBytes{0};
std::atomic<uint32_t> rxFirstUs{0};
std::atomic<uint32_t> rxLastUs{0};
std::atomic<uint32_t> rxOther{0};  // ... of which not the spike's frames
std::atomic<int> rxRssi{0};

// A run as this end hears it, and the far end's word on one of ours: the
// WiFi task writes them, the loop reads them, each under `lock`.
struct Heard {
  bool any = false;
  uint32_t run = 0;
  uint32_t total = 0;
  SeqTally tally;
  uint32_t bytes = 0;
  uint32_t firstUs = 0;
  uint32_t lastUs = 0;
  int32_t rssiSum = 0;
  int32_t rssiMin = 0;
  int32_t rssiMax = 0;
};
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
Heard heard;
uint32_t runsHeard = 0;
Report farReport = {};
uint8_t askFrom[ESP_NOW_ETH_ALEN] = {};
uint32_t askRun = 0;
std::atomic<bool> askPending{false};   // a board asked for askRun's report: poll() answers
std::atomic<uint32_t> awaitedRun{0};   // the run Et waits for the far end's report of
SemaphoreHandle_t reportCame = nullptr;
uint32_t asksFromOthers = 0;
uint32_t reportsSent = 0;

// Survives esp_restart() (not a power cut): Eb's boot, without NVS.
RTC_NOINIT_ATTR uint32_t swapBootFlag;

unsigned long ul(uint32_t v) { return v; }

void onSent(const esp_now_send_info_t* info, esp_now_send_status_t status) {
  Done d;
  d.atUs = micros();
  d.rate = info ? static_cast<int16_t>(info->rate) : -1;
  d.ok = status == ESP_NOW_SEND_SUCCESS;
  xQueueSend(done, &d, 0);  // (full: nobody takes these, a report's or an ask's)
  sendsDone++;              // after it: settle() empties the queue once the two counts agree
}

void onReceived(const esp_now_recv_info_t* info, const uint8_t* data, int len) {
  const uint32_t now = micros();
  const int rssi = info->rx_ctrl ? info->rx_ctrl->rssi : 0;
  if (rxFrames.load() == 0) rxFirstUs = now;
  rxLastUs = now;
  rxBytes += static_cast<uint32_t>(len);
  rxFrames++;
  rxRssi = rssi;
  Head h;
  if (len < static_cast<int>(sizeof(h))) {
    rxOther++;
    return;
  }
  memcpy(&h, data, sizeof(h));
  if (h.magic != kMagic) {
    rxOther++;
    return;
  }
  switch (h.kind) {
    case kData:
      portENTER_CRITICAL(&lock);
      if (!heard.any || heard.run != h.run) {  // a new run: the one before is forgotten
        heard = Heard();
        heard.any = true;
        heard.run = h.run;
        heard.total = h.total;
        heard.firstUs = now;
        heard.rssiMin = heard.rssiMax = rssi;
        ++runsHeard;
      }
      heard.tally.note(h.seq);
      heard.bytes += static_cast<uint32_t>(len);
      heard.lastUs = now;
      heard.rssiSum += rssi;
      if (rssi < heard.rssiMin) heard.rssiMin = rssi;
      if (rssi > heard.rssiMax) heard.rssiMax = rssi;
      portEXIT_CRITICAL(&lock);
      break;
    case kAsk:
      // Answered from the loop (poll()): nothing is sent from this task.
      portENTER_CRITICAL(&lock);
      memcpy(askFrom, info->src_addr, sizeof(askFrom));
      askRun = h.run;
      portEXIT_CRITICAL(&lock);
      askPending = true;
      break;
    case kReport:
      if (len < static_cast<int>(sizeof(ReportFrame)) || h.run != awaitedRun.load()) break;
      portENTER_CRITICAL(&lock);
      memcpy(&farReport, data + sizeof(Head), sizeof(farReport));
      portEXIT_CRITICAL(&lock);
      xSemaphoreGive(reportCame);
      break;
    default:
      rxOther++;
      break;
  }
}

bool ok(esp_err_t err, const char* what) {
  if (err == ESP_OK) return true;
  Serial.printf("[espnow] %s: %s\n", what, esp_err_to_name(err));
  return false;
}

unsigned long internalFree() { return static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)); }

// The internal heap as the [heap] lines read it (MALLOC_CAP_INTERNAL), and PSRAM.
void heapLine(const char* stage) {
  Serial.printf("[espnow] heap %-22s internal %6lu B free, largest block %6lu B; PSRAM %7lu B free\n", stage,
                internalFree(), static_cast<unsigned long>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)),
                static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
}

// What this end heard of `run`: all zeros if its last run is another.
Report reportOf(uint32_t run) {
  Report r = {};
  portENTER_CRITICAL(&lock);
  if (heard.any && heard.run == run) {
    r.total = heard.total;
    r.frames = heard.tally.frames();
    r.arrived = heard.tally.arrived();
    r.late = heard.tally.late();
    r.repeats = heard.tally.repeats();
    r.old = heard.tally.old();
    r.jumps = heard.tally.jumps();
    r.longestJump = heard.tally.longestJump();
    r.bytes = heard.bytes;
    r.spanUs = heard.lastUs - heard.firstUs;
    r.rssiSum = heard.rssiSum;
    r.rssiMin = heard.rssiMin;
    r.rssiMax = heard.rssiMax;
  }
  portEXIT_CRITICAL(&lock);
  return r;
}

// The last run this end heard, if any.
bool lastHeard(uint32_t& run, Report& r) {
  portENTER_CRITICAL(&lock);
  const bool any = heard.any;
  run = heard.run;
  portEXIT_CRITICAL(&lock);
  if (!any) return false;
  r = reportOf(run);
  return r.frames > 0;  // (a new run began in between: the next look has it)
}

// A run as a receiving end heard it, in a line. `total`: the frames the run
// sent, or was to send.
void printReport(const char* who, uint32_t run, const Report& r, uint32_t total) {
  if (r.frames == 0) {
    Serial.printf("[espnow] %s heard nothing of run %08lx\n", who, ul(run));
    return;
  }
  const uint32_t missing = total > r.arrived ? total - r.arrived : 0;
  Serial.printf("[espnow] %s heard %lu of %lu frames of run %08lx (%.2f %%); %lu never arrived (%lu gaps, %lu "
                "the longest), %lu arrived again, %lu out of order, %lu too far back to tell; %lu B",
                who, ul(r.arrived), ul(total), ul(run), total ? 100.0 * r.arrived / total : 0.0, ul(missing),
                ul(r.jumps), ul(r.longestJump), ul(r.repeats), ul(r.late), ul(r.old), ul(r.bytes));
  if (r.frames > 1 && r.spanUs > 0) {
    Serial.printf(" over %lu ms (%.0f kbit/s)", ul(r.spanUs / 1000), r.bytes * 8000.0 / r.spanUs);
  }
  Serial.printf(", %.0f dBm on average (%ld to %ld)\n", static_cast<double>(r.rssiSum) / r.frames,
                static_cast<long>(r.rssiMin), static_cast<long>(r.rssiMax));
}

void status() {
  uint8_t mac[ESP_NOW_ETH_ALEN] = {};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  Serial.printf("[espnow] %s; this board %02x:%02x:%02x:%02x:%02x:%02x, channel %u", up ? "up" : "down (Ei)", mac[0],
                mac[1], mac[2], mac[3], mac[4], mac[5], channel);
  if (hasPeer) {
    Serial.printf("; peer %02x:%02x:%02x:%02x:%02x:%02x", peer[0], peer[1], peer[2], peer[3], peer[4], peer[5]);
  } else {
    Serial.print("; no peer (Ep)");
  }
  Serial.printf(" at %s, ", kRates[rate].name);
  if (keyOn) {
    Serial.printf("encrypted (key %02x..%02x)", key[0], key[ESP_NOW_KEY_LEN - 1]);
  } else {
    Serial.print("in clear");
  }
  Serial.printf(", %u in flight", static_cast<unsigned>(window));
  const uint32_t frames = rxFrames, bytes = rxBytes, us = rxLastUs - rxFirstUs;
  Serial.printf("; received %lu frames, %lu B", ul(frames), ul(bytes));
  if (frames > 1 && us > 0) {
    Serial.printf(" over %lu ms (%.0f kbit/s), the last at %d dBm", ul(us / 1000), bytes * 8000.0 / us,
                  rxRssi.load());
  }
  portENTER_CRITICAL(&lock);
  const uint32_t runs = runsHeard;
  portEXIT_CRITICAL(&lock);
  Serial.printf("; %lu not the spike's; %lu runs heard, %lu reports sent, %lu asked for by other boards\n",
                ul(rxOther), ul(runs), ul(reportsSent), ul(asksFromOthers));
  uint32_t run = 0;
  Report r = {};
  if (lastHeard(run, r)) printReport("this end", run, r, r.total);
}

void bringUp() {
  if (up) {
    Serial.println("[espnow] already up");
    return;
  }
  const bool bt = esp_bt_controller_get_status() == ESP_BT_CONTROLLER_STATUS_ENABLED;
  Serial.printf("[espnow] Bluetooth controller %s\n", bt ? "enabled" : "not enabled");
  heapLine("before:");
  const uint32_t t0 = millis();
  // The driver posts its events to the default loop (nothing here listens).
  const esp_err_t loop = esp_event_loop_create_default();
  if (loop != ESP_ERR_INVALID_STATE && !ok(loop, "esp_event_loop_create_default")) return;
  heapLine("after the event loop:");
  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  cfg.nvs_enable = 0;  // nothing of WiFi's in NVS
  if (!ok(esp_wifi_init(&cfg), "esp_wifi_init")) return;
  heapLine("after esp_wifi_init:");
  if (!ok(esp_wifi_set_mode(WIFI_MODE_STA), "esp_wifi_set_mode") || !ok(esp_wifi_start(), "esp_wifi_start")) {
    esp_wifi_deinit();
    return;
  }
  heapLine("after esp_wifi_start:");
  if ((!bt && !ok(esp_wifi_set_ps(WIFI_PS_NONE), "esp_wifi_set_ps")) ||
      !ok(esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE), "esp_wifi_set_channel") ||
      !ok(esp_now_init(), "esp_now_init")) {
    esp_wifi_stop();
    esp_wifi_deinit();
    return;
  }
  heapLine("after esp_now_init:");
  // (After the heap lines: 200 B or so, and kept through Ex.)
  if (!done) done = xQueueCreate(kMaxWindow, sizeof(Done));
  if (!reportCame) reportCame = xSemaphoreCreateBinary();
  if (!done || !reportCame) {
    Serial.println("[espnow] no internal RAM for the send queue");
    esp_now_deinit();
    esp_wifi_stop();
    esp_wifi_deinit();
    return;
  }
  esp_now_register_send_cb(onSent);
  esp_now_register_recv_cb(onReceived);
  uint32_t version = 0;
  esp_now_get_version(&version);
  up = true;
  Serial.printf("[espnow] up in %lu ms: ESP-NOW v%lu on channel %u, %s\n", ul(millis() - t0), ul(version), channel,
                bt ? "modem sleep on (Bluetooth runs)" : "no power save");
}

bool applyRate() {
  esp_now_rate_config_t cfg = {};
  cfg.phymode = kRates[rate].mode;
  cfg.rate = kRates[rate].rate;
  return ok(esp_now_set_peer_rate_config(peer, &cfg), "esp_now_set_peer_rate_config");
}

// The peer as `peer`, `keyOn` and `key` say, added anew (Ep, and Ek's change
// of an existing one: the path Ep's own takes), at its rate.
bool addPeer() {
  if (hasPeer) esp_now_del_peer(peer);
  hasPeer = false;
  esp_now_peer_info_t info = {};
  memcpy(info.peer_addr, peer, sizeof(info.peer_addr));
  info.channel = 0;  // the channel the radio is on (Ec moves both)
  info.ifidx = WIFI_IF_STA;
  info.encrypt = keyOn;
  if (keyOn) memcpy(info.lmk, key, sizeof(info.lmk));
  if (!ok(esp_now_add_peer(&info), "esp_now_add_peer")) return false;
  hasPeer = true;
  return applyRate();
}

void setPeer(const char* text) {
  unsigned v[ESP_NOW_ETH_ALEN];
  if (!up || sscanf(text, "%2x:%2x:%2x:%2x:%2x:%2x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6) {
    Serial.println(up ? "[espnow] Ep<aa:bb:cc:dd:ee:ff>: the other board's MAC (its E)" : "[espnow] down: Ei first");
    return;
  }
  if (hasPeer) esp_now_del_peer(peer);
  hasPeer = false;
  for (size_t i = 0; i < ESP_NOW_ETH_ALEN; ++i) peer[i] = static_cast<uint8_t>(v[i]);
  if (addPeer()) status();
}

int hexDigit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// Ek<32 hex> the peer's key (its LMK), Ek- none: for the peer there is, and
// for Ep's next.
void setKey(const char* text) {
  if (strcmp(text, "-") == 0) {
    keyOn = false;
    memset(key, 0, sizeof(key));
  } else {
    uint8_t next[ESP_NOW_KEY_LEN];
    bool good = strlen(text) == 2 * ESP_NOW_KEY_LEN;
    for (size_t i = 0; good && i < ESP_NOW_KEY_LEN; ++i) {
      const int hi = hexDigit(text[2 * i]), lo = hexDigit(text[2 * i + 1]);
      good = hi >= 0 && lo >= 0;
      if (good) next[i] = static_cast<uint8_t>(hi << 4 | lo);
    }
    if (!good) {
      Serial.println("[espnow] Ek<32 hex digits>: the peer's key, the same on both boards; Ek- frames in clear");
      return;
    }
    memcpy(key, next, sizeof(key));
    keyOn = true;
  }
  if (hasPeer && !addPeer()) return;
  if (keyOn) {
    Serial.printf("[espnow] key %02x..%02x: frames to and from the peer encrypted%s\n", key[0],
                  key[ESP_NOW_KEY_LEN - 1], hasPeer ? "" : " (for Ep)");
  } else {
    Serial.printf("[espnow] no key: frames in clear%s\n", hasPeer ? "" : " (for Ep)");
  }
}

void setRate(const char* text) {
  for (size_t i = 0; i < sizeof(kRates) / sizeof(kRates[0]); ++i) {
    if (strcmp(text, kRates[i].name) != 0) continue;
    rate = i;
    if (!hasPeer || applyRate()) Serial.printf("[espnow] rate %s%s\n", kRates[i].name, hasPeer ? "" : " (for Ep)");
    return;
  }
  Serial.println("[espnow] Er<rate>: 1, 11, 24, 54 or m7");
}

void setWindow(const char* text) {
  const long n = atol(text);
  if (n < 1 || n > static_cast<long>(kMaxWindow)) {
    Serial.printf("[espnow] Ew<n>: the frames Et keeps in flight, 1 to %u\n", static_cast<unsigned>(kMaxWindow));
    return;
  }
  window = static_cast<size_t>(n);
  Serial.printf("[espnow] %u in flight\n", static_cast<unsigned>(window));
}

void setChannel(const char* text) {
  const long n = atol(text);
  if (n < 1 || n > kMaxChannel) {
    Serial.printf("[espnow] Ec<n>: the channel, 1 to %u (the same on both boards)\n", kMaxChannel);
    return;
  }
  if (up && !ok(esp_wifi_set_channel(static_cast<uint8_t>(n), WIFI_SECOND_CHAN_NONE), "esp_wifi_set_channel")) return;
  channel = static_cast<uint8_t>(n);
  Serial.printf("[espnow] channel %u%s\n", channel, up ? "" : " (for Ei)");
}

// Every earlier send's callback in (a report's, an ask's, a run cut short):
// from here the queue's entries are the next run's.
void settle() {
  const uint32_t t0 = millis();
  while (sendsDone.load() != sendsStarted) {
    if (millis() - t0 > kCallbackWaitMs) {
      Serial.printf("[espnow] %lu earlier sends never had their callback\n", ul(sendsStarted - sendsDone.load()));
      sendsStarted = sendsDone.load();
      break;
    }
    vTaskDelay(1);
  }
  xQueueReset(done);
}

// The far end's word on `run`, asked for over the link (its poll() answers
// its own peer): what arrived there, as against what was acknowledged here.
void askFar(uint32_t run, uint32_t total) {
  const Head h = {kMagic, kAsk, run, 0, 0};
  xSemaphoreTake(reportCame, 0);  // (an answer that came after its question was given up)
  awaitedRun = run;
  for (int i = 0; i < kAsks; ++i) {
    if (esp_now_send(peer, reinterpret_cast<const uint8_t*>(&h), sizeof(h)) == ESP_OK) ++sendsStarted;
    if (xSemaphoreTake(reportCame, pdMS_TO_TICKS(kAskWaitMs)) != pdTRUE) continue;
    portENTER_CRITICAL(&lock);
    const Report r = farReport;
    portEXIT_CRITICAL(&lock);
    awaitedRun = 0;
    printReport("the far end", run, r, total);
    return;
  }
  awaitedRun = 0;
  Serial.printf("[espnow] no report from the far end in %lu ms (it answers its own peer, Ep there, from its loop; "
                "its own E has its side)\n",
                ul(kAsks * kAskWaitMs));
}

// A key on the console ends a run (the 1 Mbps ones take minutes). Not the
// end of the line that started it, which may still be on its way in.
bool keyWaits() {
  while (Serial.available() > 0) {
    const int c = Serial.peek();
    if (c != '\r' && c != '\n') return true;
    Serial.read();
  }
  return false;
}

void sendTest(const char* text) {
  if (!up || !hasPeer) {
    Serial.println(up ? "[espnow] no peer: Ep<mac> first" : "[espnow] down: Ei first");
    return;
  }
  // (Digits only: strtoul() would take "-5" for four thousand million.)
  uint32_t n = text[0] >= '0' && text[0] <= '9' ? static_cast<uint32_t>(strtoul(text, nullptr, 10)) : 0;
  if (n == 0) n = kDefaultFrames;
  if (n > kMaxFrames) n = kMaxFrames;
  uint8_t* frame = static_cast<uint8_t*>(heap_caps_malloc(kFrame, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  if (!frame) {
    Serial.println("[espnow] no internal RAM for the frame");
    return;
  }
  for (size_t i = 0; i < kFrame; ++i) frame[i] = static_cast<uint8_t>(i);
  settle();
  Head h = {kMagic, kData, esp_random() | 1u, 0, n};  // (never 0: no run is awaited then)
  heapLine("before Et:");
  uint32_t acked = 0, failed = 0, noRoom = 0, most = 0;
  uint32_t cbMin = UINT32_MAX, cbMax = 0, callMax = 0;
  uint64_t cbSum = 0, callSum = 0;
  int lastRate = -1;
  uint32_t sentAt[kMaxWindow] = {};
  uint32_t sent = 0, back = 0;  // frames the driver took, and callbacks taken: sent - back are in flight
  uint32_t starvedMs = 0;
  const char* stopped = nullptr;
  const uint32_t t0 = micros();
  while (!stopped && back < n) {
    // The window filled. (esp_now_send() copies the frame: the one buffer
    // serves them all.)
    while (sent < n && sent - back < window) {
      h.seq = sent;
      memcpy(frame, &h, sizeof(h));
      const uint32_t before = micros();
      const esp_err_t err = esp_now_send(peer, frame, kFrame);
      const uint32_t call = micros() - before;
      if (err == ESP_ERR_ESPNOW_NO_MEM) {  // the driver's own queue is full: a callback makes room
        ++noRoom;
        break;
      }
      if (err != ESP_OK) {
        stopped = esp_err_to_name(err);
        break;
      }
      ++sendsStarted;
      sentAt[sent % kMaxWindow] = before;
      ++sent;
      starvedMs = 0;
      callSum += call;
      if (call > callMax) callMax = call;
      if (sent - back > most) most = sent - back;
    }
    if (stopped) break;
    if (sent == back) {
      // No room, and nothing in flight whose callback would make some: time, then.
      if (++starvedMs > kCallbackWaitMs) stopped = "the driver had no room for a frame for 2 s";
      vTaskDelay(1);
      continue;
    }
    if (back % kKeyCheckFrames == kKeyCheckFrames - 1 && keyWaits()) {
      while (Serial.available() > 0) Serial.read();  // (the key and its line: not a command)
      stopped = "a key on the console";
      break;
    }
    Done d;
    if (xQueueReceive(done, &d, pdMS_TO_TICKS(kCallbackWaitMs)) != pdTRUE) {
      stopped = "no send callback for 2 s";
      break;
    }
    const uint32_t cb = d.atUs - sentAt[back % kMaxWindow];  // (the callbacks come in the frames' order)
    ++back;
    cbMin = cb < cbMin ? cb : cbMin;
    cbMax = cb > cbMax ? cb : cbMax;
    cbSum += cb;
    lastRate = d.rate;
    if (d.ok) {
      ++acked;
    } else {
      ++failed;
    }
  }
  const uint32_t us = micros() - t0;
  heapLine("after Et:");
  heap_caps_free(frame);
  if (stopped) {
    Serial.printf("[espnow] the run stopped at frame %lu of %lu, %lu still in flight: %s\n", ul(sent), ul(n),
                  ul(sent - back), stopped);
  }
  Serial.printf("[espnow] run %08lx: %lu frames of %u B at %s, %s, %u in flight (%lu at most): %lu ms; %lu "
                "acknowledged (%.0f kbit/s of payload), %lu failed; the driver had no room %lu times\n",
                ul(h.run), ul(sent), static_cast<unsigned>(kFrame), kRates[rate].name,
                keyOn ? "encrypted" : "in clear", static_cast<unsigned>(window), ul(most), ul(us / 1000), ul(acked),
                us ? acked * (kFrame * 8000.0) / us : 0.0, ul(failed), ul(noRoom));
  if (back > 0) {
    Serial.printf("[espnow] send to callback: %lu us on average, %lu-%lu us; the call itself %lu us on average, "
                  "%lu at most; the driver's rate code for the last: 0x%02x\n",
                  ul(static_cast<uint32_t>(cbSum / back)), ul(cbMin), ul(cbMax),
                  ul(static_cast<uint32_t>(callSum / sent)), ul(callMax), static_cast<unsigned>(lastRate & 0xff));
  }
  askFar(h.run, n);
}

void bringDown() {
  if (!up) {
    Serial.println("[espnow] already down");
    return;
  }
  esp_now_deinit();  // (drops the peer)
  esp_wifi_stop();
  esp_wifi_deinit();
  up = hasPeer = false;
  askPending = false;
  sendsStarted = sendsDone.load();  // (no callback comes any more)
  heapLine("after Ex:");
}

// ---- Eb's boot: the screen ----
// The board across the room has no console: what the link test is doing, in
// the default font at twice its size (12 x 16 px a character), each line
// drawn again only when its text changed.
constexpr int kRows = 10;
constexpr int kCols = 26;
char shown[kRows][kCols + 1];

__attribute__((format(printf, 3, 4))) void screenLine(int row, uint16_t colour, const char* format, ...) {
  char text[kCols + 1];
  va_list args;
  va_start(args, format);
  int n = vsnprintf(text, sizeof(text), format, args);
  va_end(args);
  if (n < 0) n = 0;
  if (n > kCols) n = kCols;
  memset(text + n, ' ', static_cast<size_t>(kCols - n));  // (over the line before)
  text[kCols] = '\0';
  if (strcmp(text, shown[row]) == 0) return;
  memcpy(shown[row], text, sizeof(text));
  M5.Display.setTextColor(colour, TFT_BLACK);
  M5.Display.setCursor(4, 8 + row * 23);
  M5.Display.print(text);
}

void drawScreen() {
  uint8_t mac[ESP_NOW_ETH_ALEN] = {};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  screenLine(0, TFT_YELLOW, "LINK TEST (Eb's boot)");
  screenLine(1, TFT_DARKGREY, "%s", version::player());
  screenLine(2, TFT_WHITE, "Board %02X:%02X:%02X, ch %u", mac[3], mac[4], mac[5], channel);
  if (up) {
    screenLine(3, TFT_GREEN, "Radio up");
  } else {
    screenLine(3, TFT_ORANGE, "Radio down: Ei");
  }
  if (hasPeer) {
    screenLine(4, TFT_WHITE, "Peer %02X:%02X:%02X at %s", peer[3], peer[4], peer[5], kRates[rate].name);
  } else {
    screenLine(4, TFT_ORANGE, "No peer: Ep<mac>");
  }
  screenLine(5, TFT_WHITE, "%s, %u in flight", keyOn ? "Key on" : "In clear", static_cast<unsigned>(window));
  screenLine(6, TFT_WHITE, "Heard %lu frames", ul(rxFrames));
  uint32_t run = 0;
  Report r = {};
  if (lastHeard(run, r)) {
    screenLine(7, TFT_CYAN, "Run: %lu of %lu", ul(r.arrived), ul(r.total));
    screenLine(8, TFT_CYAN, "%lu again, %lu late", ul(r.repeats), ul(r.late));
  } else {
    screenLine(7, TFT_DARKGREY, "No run heard yet");
    screenLine(8, TFT_DARKGREY, " ");
  }
  screenLine(9, TFT_DARKGREY, "Console: E.., Eq leaves");
}

}  // namespace

void command(const char* arg) {
  switch (arg[0]) {
    case '\0': status(); break;
    case 'i': bringUp(); break;
    case 'c': setChannel(arg + 1); break;
    case 'p': setPeer(arg + 1); break;
    case 'k': setKey(arg + 1); break;
    case 'r': setRate(arg + 1); break;
    case 'w': setWindow(arg + 1); break;
    case 't': sendTest(arg + 1); break;
    case 'z':
      rxFrames = 0;
      rxBytes = 0;
      rxOther = 0;
      portENTER_CRITICAL(&lock);
      heard = Heard();
      runsHeard = 0;
      portEXIT_CRITICAL(&lock);
      Serial.println("[espnow] receive counters and the last run heard zeroed");
      break;
    case 'x': bringDown(); break;
    // (Each is the other boot's: main.cpp takes Eb in the player's, swapBoot() Eq in its own.)
    case 'b': Serial.println("[espnow] this is Eb's boot already (Eq leaves it)"); break;
    case 'q': Serial.println("[espnow] Eq leaves Eb's boot: this is the player's"); break;
    default:
      Serial.println("[espnow] E status, Ei up, Ec<n> the channel, Ep<mac> the peer, Ek<32 hex> its key (Ek- none), "
                     "Er<1|11|24|54|m7> its rate, Ew<n> frames in flight, Et<n> a run of n frames to it, Ez the "
                     "counters zeroed, Ex down, Eb a boot without Bluetooth (Eq leaves it)");
      break;
  }
}

void poll() {
  if (!askPending.exchange(false) || !up) return;
  uint8_t from[ESP_NOW_ETH_ALEN];
  portENTER_CRITICAL(&lock);
  memcpy(from, askFrom, sizeof(from));
  const uint32_t run = askRun;
  portEXIT_CRITICAL(&lock);
  // ESP-NOW sends to a peer only, and with its key: the board that asks is
  // answered if it is this end's.
  if (!hasPeer || memcmp(from, peer, sizeof(from)) != 0) {
    if (asksFromOthers++ == 0) {
      Serial.println("[espnow] asked for a run's report by a board that isn't the peer here: not answered (Ep)");
    }
    return;
  }
  const ReportFrame out = {{kMagic, kReport, run, 0, 0}, reportOf(run)};
  const esp_err_t err = esp_now_send(peer, reinterpret_cast<const uint8_t*>(&out), sizeof(out));
  if (err != ESP_OK) {
    Serial.printf("[espnow] run %08lx: its report to the peer: esp_now_send: %s\n", ul(run), esp_err_to_name(err));
    return;
  }
  ++sendsStarted;
  ++reportsSent;
  Serial.printf("[espnow] run %08lx: its report sent to the peer (%lu of %lu arrived here)\n", ul(run),
                ul(out.report.arrived), ul(out.report.total));
}

void requestSwapBoot() { swapBootFlag = kSwapBootMagic; }

bool takeSwapBoot() {
  const bool asked = swapBootFlag == kSwapBootMagic;
  swapBootFlag = 0;
  return asked;
}

void swapBoot() {
  Serial.println("[espnow] Eb's boot: no Bluetooth, card or UI; E commands only (Enter after each), and Eq or any "
                 "restart boots the player");
  heapLine("at the boot:");
  M5.Display.setBrightness(80);
  M5.Display.fillScreen(TFT_BLACK);
  M5.Display.setTextSize(2);
  drawScreen();
  char line[64];
  size_t n = 0;
  uint32_t drawnMs = millis();
  for (;;) {
    while (Serial.available() > 0) {
      const char c = static_cast<char>(Serial.read());
      if (c != '\r' && c != '\n') {
        if (n + 1 < sizeof(line)) line[n++] = c;
        continue;
      }
      line[n] = '\0';
      if (n > 0 && line[0] == 'E') {
        Serial.printf("> esp-now \"%s\"\n", line + 1);
        if (strcmp(line + 1, "q") == 0) {
          Serial.println("[espnow] restarting into the player");
          Serial.flush();
          esp_restart();
        }
        command(line + 1);
      } else if (n > 0) {
        Serial.printf("[espnow] \"%s\": E commands only in this boot\n", line);
      }
      n = 0;
    }
    poll();
    if (millis() - drawnMs >= 500) {
      drawnMs = millis();
      drawScreen();
    }
    delay(5);
  }
}

}  // namespace espnowspike

#endif  // MSTREAM_ESPNOW_SPIKE
