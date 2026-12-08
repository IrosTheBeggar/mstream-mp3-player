// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once

// The ESP-NOW spike: what linking the WiFi driver and ESP-NOW costs, and what
// ESP-NOW carries between two Core2s (swap mode's link test: docs/SWAP-MODE.md
// sections 5 and 9). Only a build with -DMSTREAM_ESPNOW_SPIKE=1 has it
// ([env:core2-espnow], never released), and only the console's E reaches it:
// no boot starts WiFi. It calls the IDF directly (esp_wifi_init,
// esp_wifi_set_mode(WIFI_MODE_STA), esp_wifi_start, esp_now_init): WiFi.h's
// WiFi.mode() would bring esp_netif and lwIP, which ESP-NOW doesn't need.
// WiFi keeps nothing in NVS, and neither does the spike: every setting below
// is gone at the next restart.
//   E         status: up or not, this board's MAC, the channel, the peer with its rate,
//             its key and the frames in flight, what arrived, and the last run heard
//   Ei        up (Ei on both boards)
//   Ec<n>     the channel, 1 to 11 (1 if none is set; the same on both boards)
//   Ep<mac>   the peer to send to (aa:bb:cc:dd:ee:ff: the other board's E)
//   Ek<key>   the peer's key, 32 hex digits (ESP-NOW's LMK: CCMP, a key a peer), on both
//             boards alike; Ek- back to frames in clear. The PMK stays ESP-NOW's own.
//             A board with the key and one without is the test of whether a frame
//             from the peer's address without the key gets through
//   Er<rate>  the peer's PHY rate: 1 (ESP-NOW's own default, 11b), 11, 24, 54 (11g; the
//             default here) or m7 (HT20 MCS7, short GI)
//   Ew<n>     the frames Et keeps in flight, 1 (the default: each frame sent once the
//             last one's send callback came) to 8
//   Et<n>     a run: n frames (1000 if none) of 1470 B, ESP-NOW v2's largest, to the
//             peer, numbered from 0. This end says the time, the throughput, the frames
//             acknowledged and failed, the callbacks' latency and the rate sent at (the
//             loop waits meanwhile; a key on the console ends the run, and so does no
//             send callback for 2 s). Then it asks the far end what it heard of the
//             run, and says that too. To the broadcast peer (Ep ff:ff:ff:ff:ff:ff)
//             nothing acknowledges a frame or sends it again: this end's count is of
//             frames sent, and a far end's of those that got through at the one try
//   Ez        the receive counters and the last run heard, zeroed
//   Ex        ESP-NOW and WiFi down again
//   Eb        restarts into a boot that never starts Bluetooth, the card or the UI
//             (as swap mode's own image will be): setup() stops after the banner and
//             NVS, the screen says what the link test is doing, and only E commands
//             work (Enter after each). The restart after it boots the player (an RTC
//             flag, not NVS)
//   Eq        in that boot: restarts into the player
//
// The receiving end tallies each run by its frames' numbers (lib/core
// SeqTally): how many arrived, never arrived, arrived again or out of order.
// Its figures go back over the link when the sender asks at the end of its
// run, so one console tells both ends' side of it; the far end answers its
// own peer only (Ep there too), from its loop (poll()), so not while it sends
// a run itself.
//
// Ei, Et and Ex log the internal heap (free, largest block) and PSRAM at each
// step. While Bluetooth runs the IDF insists on WiFi's modem sleep (it aborts
// otherwise), so Ei leaves it on then and frames may be lost to it.
#ifndef MSTREAM_ESPNOW_SPIKE
#define MSTREAM_ESPNOW_SPIKE 0
#endif

#if MSTREAM_ESPNOW_SPIKE
namespace espnowspike {

// The console's E: the text after the letter (may be ""). Eb is main.cpp's:
// requestSwapBoot(), then its orderly restart.
void command(const char* arg);

// A pass of the loop: a far end's question about a run, answered.
void poll();

// Eb: the next boot is the link test's (setup() asks takeSwapBoot()).
void requestSwapBoot();
// True once after requestSwapBoot() and a restart (the flag cleared).
bool takeSwapBoot();
// That boot from setup(): E commands only, from Serial. Never returns.
[[noreturn]] void swapBoot();

}  // namespace espnowspike
#endif
