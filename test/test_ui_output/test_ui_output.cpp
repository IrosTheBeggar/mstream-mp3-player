// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// Host tests for the Output screen's decisions (OutputModel): the
// Bluetooth card for every link state and its connected line's detail,
// when a connection the listener asked for has failed, Forget's second
// tap, and the pairing scan's list.
// Run: pio test -e native
#include <unity.h>

#include <cstring>

#include <cstdio>
#include <initializer_list>
#include <string>

#include "EqView.h"
#include "OutputModel.h"
#include "RateConverter.h"
#include "UiStrings.h"
#include "UiText.h"

void setUp() {}
void tearDown() { uistr::setLang(uistr::Lang::En); }

namespace {

BtLink link(BtLink::Phase p, bool remembered = true, uint8_t attempt = 0, uint8_t attempts = 0) {
  BtLink l;
  l.phase = p;
  l.remembered = remembered;
  l.attempt = attempt;
  l.attempts = attempts;
  return l;
}

const uint8_t kA[6] = {1, 2, 3, 4, 5, 6};
const uint8_t kB[6] = {1, 2, 3, 4, 5, 7};

// Class of device: major Audio/Video (4), a minor.
uint32_t cod(uint32_t minor) { return (4u << 8) | (minor << 2); }

// A hint's two lines (the card draws them one over the other) as one.
std::string hintOf(uistr::S id) {
  std::string s = uistr::tr(id);
  for (char& c : s) {
    if (c == '\n') c = ' ';
  }
  return s;
}

}  // namespace

// ---- the card ----

void test_card_for_every_link_state() {
  using P = BtLink::Phase;
  BtSession s;
  char buf[64];

  BtCardView v = btCardView(link(P::Linked), s, false);
  TEST_ASSERT_EQUAL(BtCard::Connected, v.card);
  TEST_ASSERT_EQUAL(BtTone::Cyan, v.tone);
  TEST_ASSERT_EQUAL_INT(3, v.buttonCount);
  TEST_ASSERT_EQUAL(BtButton::Disconnect, v.buttons[0]);
  TEST_ASSERT_EQUAL(BtButton::More, v.buttons[1]);  // Forget is in its sheet
  TEST_ASSERT_EQUAL(BtButton::Volume, v.buttons[2]);
  TEST_ASSERT_EQUAL_STRING("Connected  SBC 44.1 kHz, 175 ms",
                           btStatusLine(v, link(P::Linked), "SPYDRONE", "SBC 44.1 kHz, 175 ms", buf, sizeof(buf)));

  v = btCardView(link(P::Paging, true, 2, 3), s, false);
  TEST_ASSERT_EQUAL(BtCard::Connecting, v.card);
  TEST_ASSERT_TRUE(v.spinner);
  TEST_ASSERT_EQUAL(BtButton::Cancel, v.buttons[0]);
  TEST_ASSERT_EQUAL_INT(1, v.buttonCount);
  TEST_ASSERT_EQUAL_STRING("Connecting...  try 2 of 3",
                           btStatusLine(v, link(P::Paging, true, 2, 3), "SPYDRONE", "", buf, sizeof(buf)));

  v = btCardView(link(P::Scanning), s, false);
  TEST_ASSERT_EQUAL(BtCard::Searching, v.card);
  TEST_ASSERT_EQUAL_STRING("Looking for SPYDRONE...", btStatusLine(v, link(P::Scanning), "SPYDRONE", "", buf, sizeof(buf)));

  v = btCardView(link(P::Off), s, false);
  TEST_ASSERT_EQUAL(BtCard::Off, v.card);
  TEST_ASSERT_EQUAL(BtButton::Connect, v.buttons[0]);
  TEST_ASSERT_EQUAL(BtButton::Forget, v.buttons[1]);

  v = btCardView(link(P::Off, false), s, false);
  TEST_ASSERT_EQUAL(BtCard::NotPaired, v.card);
  TEST_ASSERT_EQUAL(BtButton::Pair, v.buttons[0]);
  TEST_ASSERT_EQUAL_STRING("No headphones paired", btStatusLine(v, link(P::Off, false), "", "", buf, sizeof(buf)));

  v = btCardView(link(P::Pairing, true, 1, 3), s, false);
  TEST_ASSERT_EQUAL(BtCard::Pairing, v.card);
  TEST_ASSERT_EQUAL(BtButton::Cancel, v.buttons[0]);

  // Dropped while it was the output: Lost, whatever it's doing to come back.
  v = btCardView(link(P::Paging, true, 1, 3), s, true);
  TEST_ASSERT_EQUAL(BtCard::Lost, v.card);
  TEST_ASSERT_EQUAL(BtTone::Red, v.tone);
  TEST_ASSERT_EQUAL_STRING("Lost: reconnecting...  try 1 of 3",
                           btStatusLine(v, link(P::Paging, true, 1, 3), "SPYDRONE", "", buf, sizeof(buf)));
  // ... but not once the listener stopped it trying.
  TEST_ASSERT_EQUAL(BtCard::Off, btCardView(link(P::Off), s, true).card);
}

// The connected line's detail, made from numbers each pass: the codec
// and its rate as the UI's language writes a rate, the delay.
void test_the_connected_detail() {
  char buf[40];
  TEST_ASSERT_EQUAL_STRING("SBC 44.1 kHz, 175 ms", btDetailText("SBC", 44100, 175, buf, sizeof(buf)));
  TEST_ASSERT_EQUAL_STRING("SBC 48 kHz", btDetailText("SBC", 48000, 0, buf, sizeof(buf)));
  TEST_ASSERT_EQUAL_STRING("SBC 16 kHz, 40 ms", btDetailText("SBC", 16000, 40, buf, sizeof(buf)));
  TEST_ASSERT_EQUAL_STRING("SBC ?", btDetailText("SBC", 0, 0, buf, sizeof(buf)));  // no rate named
  TEST_ASSERT_EQUAL_STRING("150 ms delay", btDetailText("", 0, 150, buf, sizeof(buf)));
  TEST_ASSERT_EQUAL_STRING("", btDetailText("", 44100, 0, buf, sizeof(buf)));
  TEST_ASSERT_EQUAL_STRING("", btDetailText(nullptr, 0, 0, buf, sizeof(buf)));
  // German (its catalogue's texts or English's): its decimal mark, as a
  // skipped track's rate has it (RateConverter::rateText()).
  uistr::setLang(uistr::Lang::De);
  TEST_ASSERT_EQUAL_STRING("SBC 44,1 kHz, 175 ms", btDetailText("SBC", 44100, 175, buf, sizeof(buf)));
  char rate[24];
  RateConverter::rateText(44100, rate, sizeof(rate));
  TEST_ASSERT_EQUAL_STRING("44,1 kHz", rate);
  uistr::setLang(uistr::Lang::En);
  // Cut short: at a character boundary.
  char six[6];
  TEST_ASSERT_EQUAL_STRING("SBC 4", btDetailText("SBC", 44100, 175, six, sizeof(six)));
}

// A connection the listener asked for: wanted until it links; failed when
// BtSink's tries run out (it goes on to scanning by name).
void test_a_connect_that_runs_out_of_tries_fails() {
  using P = BtLink::Phase;
  BtSession s;
  s.connect(0);
  TEST_ASSERT_TRUE(s.wanted());
  s.update(link(P::Off), 10);  // not started yet: not a failure
  TEST_ASSERT_TRUE(s.wanted());
  TEST_ASSERT_FALSE(s.failed());
  s.update(link(P::Paging, true, 1, 3), 100);
  s.update(link(P::Paging, true, 3, 3), 20000);
  TEST_ASSERT_TRUE(s.wanted());
  s.update(link(P::Scanning), 30000);
  TEST_ASSERT_FALSE(s.wanted());
  TEST_ASSERT_TRUE(s.failed());
  BtCardView v = btCardView(link(P::Scanning), s, false);
  TEST_ASSERT_EQUAL(BtCard::Failed, v.card);
  TEST_ASSERT_EQUAL(BtButton::TryAgain, v.buttons[0]);
  char buf[64];
  TEST_ASSERT_EQUAL_STRING("Couldn't connect. On and nearby?",
                           btStatusLine(v, link(P::Scanning), "", "", buf, sizeof(buf)));
  // They turn up by themselves later: connected, no longer failed.
  s.update(link(P::Linked), 60000);
  TEST_ASSERT_FALSE(s.failed());
  TEST_ASSERT_EQUAL(BtCard::Connected, btCardView(link(P::Linked), s, false).card);
}

void test_a_connect_that_links_is_satisfied() {
  using P = BtLink::Phase;
  BtSession s;
  s.connect(0);
  s.update(link(P::Paging, true, 1, 3), 100);
  s.update(link(P::Linked), 2000);
  TEST_ASSERT_FALSE(s.wanted());
  TEST_ASSERT_FALSE(s.failed());
  // Cancel before it links: neither wanted nor failed.
  s.connect(3000);
  s.update(link(P::Paging, true, 1, 3), 3100);
  s.cancel();
  s.update(link(P::Off), 3200);
  TEST_ASSERT_FALSE(s.wanted());
  TEST_ASSERT_FALSE(s.failed());
}

// A play that waited for the headphones ended without them (PlayGate): the
// ask is withdrawn, the link left paging. A link it brings answers nothing.
void test_a_withdrawn_connect_answers_nothing() {
  using P = BtLink::Phase;
  // Failed (the play's backstop, the third try still paging): the card is
  // red with the notice, and stays so while the tries go on.
  BtSession s;
  s.connect(0);
  s.update(link(P::Paging, true, 3, 3), 20000);
  s.withdraw(true);
  TEST_ASSERT_FALSE(s.wanted());
  TEST_ASSERT_TRUE(s.failed());
  s.update(link(P::Paging, true, 3, 3), 21000);
  s.update(link(P::Scanning), 30000);
  TEST_ASSERT_TRUE(s.failed());
  TEST_ASSERT_EQUAL(BtCard::Failed, btCardView(link(P::Scanning), s, false).card);
  // A link comes, phase first, then the event: not asked for.
  s.update(link(P::Linked), 40000);
  TEST_ASSERT_FALSE(s.failed());
  TEST_ASSERT_FALSE(s.onConnected().asked);
  // Cancelled: neither wanted nor failed; the card shows the page on its way.
  BtSession c;
  c.connect(0);
  c.update(link(P::Paging, true, 1, 3), 100);
  c.withdraw(false);
  TEST_ASSERT_FALSE(c.wanted());
  TEST_ASSERT_FALSE(c.failed());
  TEST_ASSERT_EQUAL(BtCard::Connecting, btCardView(link(P::Paging, true, 1, 3), c, false).card);
  c.update(link(P::Scanning), 30000);
  TEST_ASSERT_FALSE(c.failed());  // its tries running out isn't the listener's failure
  TEST_ASSERT_FALSE(c.onConnected().asked);
  // A pairing the listener started is theirs: kept.
  BtSession p;
  p.pairStarted(0);
  p.update(link(P::Pairing, true, 1, 3), 100);
  p.withdraw(false);
  TEST_ASSERT_TRUE(p.wanted());
  TEST_ASSERT_TRUE(p.pairing());
  const BtSession::Answer a = p.onConnected();
  TEST_ASSERT_TRUE(a.asked);
  TEST_ASSERT_TRUE(a.paired);
}

void test_a_pairing_fails_when_it_stops_or_takes_too_long() {
  using P = BtLink::Phase;
  BtSession s;
  s.pairStarted(0);
  TEST_ASSERT_TRUE(s.pairing());
  TEST_ASSERT_TRUE(s.pairingUnderWay());  // (keeps the screen lit)
  s.update(link(P::Pairing, true, 1, 3), 100);
  TEST_ASSERT_TRUE(s.pairingUnderWay());
  s.update(link(P::Off), 30000);  // BtSink gave up
  TEST_ASSERT_TRUE(s.failed());
  // The card still says it was a pairing, but none is under way: the screen
  // may dim and go off (main.cpp's keepLit), however long the card is up.
  TEST_ASSERT_TRUE(s.pairing());
  TEST_ASSERT_FALSE(s.pairingUnderWay());
  s.update(link(P::Off), 3600000);
  TEST_ASSERT_FALSE(s.pairingUnderWay());
  BtCardView v = btCardView(link(P::Off), s, false);
  TEST_ASSERT_TRUE(v.pairFailed);
  // Try again (pick them again), or Connect: the old ones, still remembered.
  TEST_ASSERT_EQUAL(BtButton::TryAgain, v.buttons[0]);
  TEST_ASSERT_EQUAL(BtButton::Connect, v.buttons[1]);
  char buf[64];
  TEST_ASSERT_EQUAL_STRING("Couldn't pair. In pairing mode?", btStatusLine(v, link(P::Off), "", "", buf, sizeof(buf)));

  BtSession t;
  t.pairStarted(1000);
  t.update(link(P::Pairing, true, 1, 3), 1100);
  t.update(link(P::Pairing, true, 1, 3), 1000 + BtSession::kPairTimeoutMs - 1);
  TEST_ASSERT_FALSE(t.failed());
  t.update(link(P::Pairing, true, 1, 3), 1000 + BtSession::kPairTimeoutMs);
  TEST_ASSERT_TRUE(t.failed());
  TEST_ASSERT_FALSE(t.pairingUnderWay());  // (the 45 s backstop: not under way any more)
}

// A link let go on purpose (Disconnect, a new pairing): its drop is no
// "lost" dialog, and a new link ends the expectation.
void test_an_expected_drop_is_forgotten_by_the_next_link() {
  using P = BtLink::Phase;
  BtSession s;
  s.update(link(P::Linked), 0);
  s.expectDrop(0);
  TEST_ASSERT_TRUE(s.dropExpected());
  s.update(link(P::Pairing, true, 1, 3), 100);
  TEST_ASSERT_TRUE(s.dropExpected());
  s.update(link(P::Linked), 5000);
  TEST_ASSERT_FALSE(s.dropExpected());
}

// BtSink's Disconnected: a drop not expected on Bluetooth is lost (pause,
// the dialog); an expected one never shows the dialog, and pauses only a
// play that started between the release and the drop (the sleep timer's
// or the idle power-off's release keeps the output Bluetooth: that play
// would otherwise "play" with no link, and start in the listener's ears
// when the headphones came back). Either way the expectation is used up.
void test_a_drop_pauses_a_play_that_has_no_link() {
  using P = BtLink::Phase;
  BtSession s;
  s.update(link(P::Linked), 0);
  // Lost while playing on Bluetooth, or while paused there.
  BtSession::Drop d = s.onDisconnected(true, true);
  TEST_ASSERT_TRUE(d.lost);
  TEST_ASSERT_TRUE(d.pause);
  d = s.onDisconnected(true, false);
  TEST_ASSERT_TRUE(d.lost);
  // On the speaker: not ours to pause.
  d = s.onDisconnected(false, true);
  TEST_ASSERT_FALSE(d.lost);
  TEST_ASSERT_FALSE(d.pause);
  // Released (the output stays Bluetooth), and a play came before the drop.
  s.expectDrop(100);
  d = s.onDisconnected(true, true);
  TEST_ASSERT_FALSE(d.lost);
  TEST_ASSERT_TRUE(d.pause);
  TEST_ASSERT_FALSE(s.dropExpected());
  // Released while paused (the usual case), or let go to the speaker.
  s.expectDrop(200);
  d = s.onDisconnected(true, false);
  TEST_ASSERT_FALSE(d.lost);
  TEST_ASSERT_FALSE(d.pause);
  s.expectDrop(300);
  d = s.onDisconnected(false, true);
  TEST_ASSERT_FALSE(d.lost);
  TEST_ASSERT_FALSE(d.pause);  // the speaker plays on (the listener's choice)
}

// A drop expected of a link that never goes (the headphones picked on the
// Pair screen were the linked ones): not expected for ever, or a real drop
// much later would be taken for it (no pause, no dialog).
void test_a_drop_that_never_comes_is_no_longer_expected() {
  using P = BtLink::Phase;
  BtSession s;
  s.update(link(P::Linked), 0);
  s.expectDrop(1000);
  s.update(link(P::Linked), 1000 + BtSession::kDropWaitMs - 1);
  TEST_ASSERT_TRUE(s.dropExpected());
  s.update(link(P::Linked), 1000 + BtSession::kDropWaitMs);
  TEST_ASSERT_FALSE(s.dropExpected());
}

// Pairing new headphones while others are linked: the old link is still
// up for a while (BtSink lets it go first). That Linked isn't the answer.
void test_pairing_while_linked_waits_for_the_new_link() {
  using P = BtLink::Phase;
  BtSession s;
  s.update(link(P::Linked), 0);
  s.expectDrop(100);
  s.pairStarted(100);
  s.update(link(P::Linked), 105);  // the old headphones, not gone yet
  TEST_ASSERT_TRUE(s.pairing());
  TEST_ASSERT_TRUE(s.wanted());
  s.update(link(P::Linked), 900);
  TEST_ASSERT_TRUE(s.pairing());
  s.update(link(P::Pairing, true, 1, 3), 1000);  // gone; paging the new ones
  TEST_ASSERT_TRUE(s.pairing());
  s.update(link(P::Off), 20000);  // BtSink gave up
  TEST_ASSERT_TRUE(s.failed());
  const BtCardView v = btCardView(link(P::Off), s, false);
  TEST_ASSERT_EQUAL(BtCard::Failed, v.card);
  TEST_ASSERT_TRUE(v.pairFailed);
  TEST_ASSERT_EQUAL(BtButton::Connect, v.buttons[1]);  // the old ones, still remembered

  // The same, and the new ones link: a pairing that was asked for.
  BtSession t;
  t.update(link(P::Linked), 0);
  t.pairStarted(100);
  t.update(link(P::Linked), 105);
  t.update(link(P::Pairing, true, 1, 3), 1000);
  t.update(link(P::Linked), 3000);
  TEST_ASSERT_FALSE(t.wanted());
  const BtSession::Answer a = t.onConnected();
  TEST_ASSERT_TRUE(a.asked);
  TEST_ASSERT_TRUE(a.paired);
  // Once: a later reconnect by themselves wasn't asked for.
  TEST_ASSERT_FALSE(t.onConnected().asked);
}

// The Connected event and the Linked phase come from different tasks:
// the loop may see either first. The answer is the same.
void test_the_connected_event_answers_whichever_comes_first() {
  using P = BtLink::Phase;
  // The event first.
  BtSession s;
  s.pairStarted(0);
  s.update(link(P::Pairing, true, 1, 3), 10);
  BtSession::Answer a = s.onConnected();
  TEST_ASSERT_TRUE(a.asked);
  TEST_ASSERT_TRUE(a.paired);
  s.update(link(P::Linked), 20);
  TEST_ASSERT_FALSE(s.onConnected().asked);  // nothing left over
  // The phase first.
  BtSession t;
  t.connect(0);
  t.update(link(P::Paging, true, 1, 3), 10);
  t.update(link(P::Linked), 20);
  a = t.onConnected();
  TEST_ASSERT_TRUE(a.asked);
  TEST_ASSERT_FALSE(a.paired);
  // Not asked for (they came back by themselves).
  BtSession u;
  u.update(link(P::Scanning), 0);
  u.update(link(P::Linked), 10);
  TEST_ASSERT_FALSE(u.onConnected().asked);
  // Cancelled before it linked: not asked for any more.
  BtSession w;
  w.connect(0);
  w.cancel();
  w.update(link(P::Linked), 10);
  TEST_ASSERT_FALSE(w.onConnected().asked);
}

// A connect with no headphones remembered is a scan by name: the card
// says so (with Cancel), and it fails after a while instead of waiting
// for ever.
void test_a_connect_with_none_remembered_searches_then_fails() {
  using P = BtLink::Phase;
  BtSession s;
  TEST_ASSERT_EQUAL(BtCard::NotPaired, btCardView(link(P::Scanning, false), s, false).card);
  s.connect(1000);
  BtCardView v = btCardView(link(P::Scanning, false), s, false);
  TEST_ASSERT_EQUAL(BtCard::Searching, v.card);
  TEST_ASSERT_TRUE(v.spinner);
  TEST_ASSERT_EQUAL(BtButton::Cancel, v.buttons[0]);
  s.update(link(P::Scanning, false), 1000 + BtSession::kFindTimeoutMs - 1);
  TEST_ASSERT_TRUE(s.wanted());
  s.update(link(P::Scanning, false), 1000 + BtSession::kFindTimeoutMs);
  TEST_ASSERT_FALSE(s.wanted());
  TEST_ASSERT_TRUE(s.failed());
  v = btCardView(link(P::Scanning, false), s, false);
  TEST_ASSERT_EQUAL(BtCard::Failed, v.card);
  // Nothing to forget: try again, or pair.
  TEST_ASSERT_EQUAL(BtButton::TryAgain, v.buttons[0]);
  TEST_ASSERT_EQUAL(BtButton::Pair, v.buttons[1]);
  // A connect with them remembered has its tries: no timeout of this kind.
  BtSession t;
  t.connect(0);
  t.update(link(P::Paging, true, 1, 3), BtSession::kFindTimeoutMs + 5);
  TEST_ASSERT_TRUE(t.wanted());
}

// ---- Forget's second tap ----

void test_forget_needs_a_second_tap_within_3_s() {
  ConfirmTap c;
  TEST_ASSERT_FALSE(c.tap(1000));
  TEST_ASSERT_TRUE(c.armed(1000));
  TEST_ASSERT_TRUE(c.armed(3999));
  TEST_ASSERT_TRUE(c.tap(3999));  // confirmed
  TEST_ASSERT_FALSE(c.armed(4000));
  // Too late: the second tap arms it again.
  TEST_ASSERT_FALSE(c.tap(10000));
  TEST_ASSERT_TRUE(c.expired(13000));
  TEST_ASSERT_FALSE(c.tap(13000));
  TEST_ASSERT_TRUE(c.tap(13500));
}

// ---- the pairing scan's list ----

void test_scan_list_keeps_each_device_once_in_the_order_found() {
  BtScanList l;
  l.note(kA, "WH-1000XM4", -70, cod(6));
  l.note(kB, "JBL Flip 5", -50, cod(7));
  TEST_ASSERT_EQUAL_INT(2, l.count());
  // Seen again, stronger: updated in place, not moved.
  l.note(kA, "", -48, 0);
  TEST_ASSERT_EQUAL_INT(2, l.count());
  TEST_ASSERT_EQUAL_STRING("WH-1000XM4", l.at(0).name);  // the name kept
  TEST_ASSERT_EQUAL_INT(-48, l.at(0).rssi);
  TEST_ASSERT_EQUAL(BtDevice::Kind::Headphones, l.at(0).kind);  // cod 0 keeps the kind
  TEST_ASSERT_EQUAL(BtDevice::Kind::Speaker, l.at(1).kind);
  TEST_ASSERT_EQUAL_STRING("speaker", BtScanList::kindName(l.at(1).kind));
}

// note() says whether a list of the devices would show something new (the
// scan's version moves only then: the Pair page used to draw its whole
// list at every result, several a second from the same devices).
void test_scan_list_says_when_what_it_shows_changed() {
  BtScanList l;
  TEST_ASSERT_TRUE(l.note(kA, "WH-1000XM4", -70, cod(6)));  // a device came
  TEST_ASSERT_FALSE(l.note(kA, "WH-1000XM4", -72, cod(6)));  // the same, the same bars (-67..-78: 2)
  TEST_ASSERT_FALSE(l.note(kA, "", -75, 0));                 // no name, no class: nothing shown changes
  TEST_ASSERT_TRUE(l.note(kA, "", -50, 0));                  // 4 bars now
  TEST_ASSERT_FALSE(l.note(kA, "WH-1000XM4", -52, cod(6)));  // the name it has
  TEST_ASSERT_TRUE(l.note(kA, "Sony WH-1000XM4", -52, cod(6)));  // another name
  TEST_ASSERT_TRUE(l.note(kA, "", -52, cod(7)));             // another kind
  TEST_ASSERT_TRUE(l.note(kB, "", -90, 0));                  // a second device, unnamed
  TEST_ASSERT_TRUE(l.note(kB, "JBL Flip 5", -90, 0));        // its name came
  uint8_t a[6] = {9, 9, 9, 9, 9, 0};
  for (int i = 2; i < BtScanList::kMax; ++i) {
    a[5] = static_cast<uint8_t>(i);
    TEST_ASSERT_TRUE(l.note(a, "x", -60, cod(6)));
  }
  a[5] = 200;
  TEST_ASSERT_FALSE(l.note(a, "weak", -100, cod(6)));  // full, weaker than all: not kept, nothing shown
  a[5] = 201;
  TEST_ASSERT_TRUE(l.note(a, "strong", -40, cod(6)));  // took the weakest's place
}

void test_scan_list_full_drops_the_weakest_for_a_stronger_one() {
  BtScanList l;
  uint8_t a[6] = {9, 9, 9, 9, 9, 0};
  for (int i = 0; i < BtScanList::kMax; ++i) {
    a[5] = static_cast<uint8_t>(i);
    l.note(a, "x", -60 - i, cod(6));
  }
  TEST_ASSERT_EQUAL_INT(BtScanList::kMax, l.count());
  a[5] = 200;
  l.note(a, "weak", -95, cod(6));  // weaker than all: not kept
  TEST_ASSERT_EQUAL_INT(BtScanList::kMax, l.count());
  for (int i = 0; i < l.count(); ++i) TEST_ASSERT_NOT_EQUAL(200, l.at(i).addr[5]);
  a[5] = 201;
  l.note(a, "strong", -40, cod(6));  // takes the weakest's place (-71)
  bool found = false;
  for (int i = 0; i < l.count(); ++i) {
    TEST_ASSERT_NOT_EQUAL(BtScanList::kMax - 1, l.at(i).addr[5]);
    if (l.at(i).addr[5] == 201) found = true;
  }
  TEST_ASSERT_TRUE(found);
}

void test_signal_bars_and_device_kinds() {
  TEST_ASSERT_EQUAL_INT(4, BtScanList::bars(-40));
  TEST_ASSERT_EQUAL_INT(3, BtScanList::bars(-60));
  TEST_ASSERT_EQUAL_INT(2, BtScanList::bars(-75));
  TEST_ASSERT_EQUAL_INT(1, BtScanList::bars(-88));
  TEST_ASSERT_EQUAL_INT(0, BtScanList::bars(-100));
  TEST_ASSERT_EQUAL(BtDevice::Kind::Headphones, BtScanList::kindOf(cod(1)));
  TEST_ASSERT_EQUAL(BtDevice::Kind::Headphones, BtScanList::kindOf(cod(2)));
  TEST_ASSERT_EQUAL(BtDevice::Kind::Speaker, BtScanList::kindOf(cod(5)));
  TEST_ASSERT_EQUAL(BtDevice::Kind::Speaker, BtScanList::kindOf(cod(10)));
  TEST_ASSERT_EQUAL(BtDevice::Kind::Car, BtScanList::kindOf(cod(8)));
  TEST_ASSERT_EQUAL(BtDevice::Kind::Other, BtScanList::kindOf(cod(9)));
  TEST_ASSERT_EQUAL(BtDevice::Kind::Other, BtScanList::kindOf((1u << 8) | (6u << 2)));  // a computer
  // A real headphones' class of device (0x240404: rendering + audio, headset).
  TEST_ASSERT_EQUAL(BtDevice::Kind::Headphones, BtScanList::kindOf(0x240404));
}

// The background search rests (15 min, or nobody around): the card says
// they'll come back by themselves, offers Connect, spins nothing, and
// isn't amber; "lost" doesn't claim it is still looking.
void test_the_resting_card() {
  using P = BtLink::Phase;
  BtSession s;
  char buf[64];
  BtCardView v = btCardView(link(P::Resting), s, false);
  TEST_ASSERT_EQUAL(BtCard::Resting, v.card);
  TEST_ASSERT_EQUAL(BtTone::Dim, v.tone);
  TEST_ASSERT_FALSE(v.spinner);
  TEST_ASSERT_TRUE(v.hint);
  TEST_ASSERT_EQUAL_INT(1, v.buttonCount);
  TEST_ASSERT_EQUAL(BtButton::Connect, v.buttons[0]);
  TEST_ASSERT_EQUAL_STRING("Not connected", btStatusLine(v, link(P::Resting), "SPYDRONE", "", buf, sizeof(buf)));
  // With the hint: "Not connected. They'll reconnect when switched on."
  char whole[96];
  snprintf(whole, sizeof(whole), "%s. %s", buf, hintOf(uistr::S::bt_hint).c_str());
  TEST_ASSERT_EQUAL_STRING("Not connected. They'll reconnect when switched on.", whole);
  // Dropped while the output: still the resting card (not "Lost: looking
  // for them", a spinner and Cancel), red as the tab bar is.
  TEST_ASSERT_FALSE(v.lostHint);
  v = btCardView(link(P::Resting), s, true);
  TEST_ASSERT_EQUAL(BtCard::Resting, v.card);
  TEST_ASSERT_EQUAL(BtTone::Red, v.tone);
  TEST_ASSERT_FALSE(v.spinner);
  // ... resting only after the whole back-off (the quiet rule doesn't count
  // the drop's pause): maybe back in range, their own reconnect given up.
  TEST_ASSERT_TRUE(v.hint);
  TEST_ASSERT_TRUE(v.lostHint);
  snprintf(whole, sizeof(whole), "%s. %s", buf, hintOf(uistr::S::bt_lost_hint).c_str());
  TEST_ASSERT_EQUAL_STRING("Not connected. Back in range? Tap Connect.", whole);
  // Nothing remembered: nothing to rest for, the pairing card.
  TEST_ASSERT_EQUAL(BtCard::NotPaired, btCardView(link(P::Resting, false), s, false).card);
  // The back-off pages now and then: still looking.
  v = btCardView(link(P::Backoff), s, false);
  TEST_ASSERT_EQUAL(BtCard::Searching, v.card);
  TEST_ASSERT_TRUE(v.spinner);
  TEST_ASSERT_EQUAL_STRING("Looking for SPYDRONE...", btStatusLine(v, link(P::Backoff), "SPYDRONE", "", buf, sizeof(buf)));
  v = btCardView(link(P::Backoff), s, true);
  TEST_ASSERT_EQUAL(BtCard::Lost, v.card);
  TEST_ASSERT_EQUAL_STRING("Lost: looking for SPYDRONE...",
                           btStatusLine(v, link(P::Backoff), "SPYDRONE", "", buf, sizeof(buf)));
}

// A connect's burst that ends in the back-off (or resting) has failed, as
// one that ended in a scan did.
void test_a_burst_that_backs_off_has_failed() {
  using P = BtLink::Phase;
  for (P after : {P::Backoff, P::Resting}) {
    BtSession s;
    s.connect(0);
    s.update(link(P::Paging, true, 1, 3), 100);
    s.update(link(P::Paging, true, 3, 3), 20000);
    TEST_ASSERT_TRUE(s.wanted());
    s.update(link(after), 26000);
    TEST_ASSERT_FALSE(s.wanted());
    TEST_ASSERT_TRUE(s.failed());
    TEST_ASSERT_EQUAL(BtCard::Failed, btCardView(link(after), s, false).card);
  }
  // Asked while resting, before the burst shows: not a failure yet.
  BtSession r;
  r.connect(0);
  r.update(link(P::Resting), 10);
  TEST_ASSERT_TRUE(r.wanted());
  TEST_ASSERT_FALSE(r.failed());
}

// The Pair screen's scan stops by itself after 2 minutes, once.
void test_the_pair_search_stops_after_2_minutes() {
  PairSearch p;
  TEST_ASSERT_FALSE(p.searching());
  TEST_ASSERT_FALSE(p.due(5000));
  p.start(1000);
  TEST_ASSERT_TRUE(p.searching());
  TEST_ASSERT_FALSE(p.due(1000 + PairSearch::kForMs - 1));
  TEST_ASSERT_TRUE(p.due(1000 + PairSearch::kForMs));
  TEST_ASSERT_FALSE(p.searching());
  TEST_ASSERT_FALSE(p.due(1000 + 2 * PairSearch::kForMs));  // once
  p.start(500000);  // Search again: another 2 minutes
  TEST_ASSERT_FALSE(p.due(500000 + PairSearch::kForMs - 1));
  p.stop();  // the page left
  TEST_ASSERT_FALSE(p.due(500000 + PairSearch::kForMs));
}

// Output > Equalizer's model (lib/core EqView; docs/EQ.md section 8): its
// rows, where a touch on a band's stepper lands, and the texts' numbers (the
// language's decimal mark).
void test_eq_page() {
  namespace ev = eqview;
  TEST_ASSERT_EQUAL_INT(7, ev::kPageRows);
  TEST_ASSERT_EQUAL_INT(-1, ev::bandOf(ev::PresetRow));
  TEST_ASSERT_EQUAL_INT(0, ev::bandOf(ev::Band0Row));
  TEST_ASSERT_EQUAL_INT(4, ev::bandOf(ev::Band4Row));
  TEST_ASSERT_EQUAL_INT(-1, ev::bandOf(ev::LevelRow));
  // The stepper at the row's right (312: the list's bar after it), 8 px in;
  // the gain's halves go to the pills beside them.
  const int sx = ev::stepperX(312);
  TEST_ASSERT_EQUAL_INT(312 - 8 - uitext::kEqStepperW, sx);
  TEST_ASSERT_TRUE(ev::stepHit(20, 312, false) == ev::Hit::None);  // the band's name
  TEST_ASSERT_TRUE(ev::stepHit(sx - 7, 312, false) == ev::Hit::None);
  TEST_ASSERT_TRUE(ev::stepHit(sx - 6, 312, false) == ev::Hit::Minus);  // a little off the pill
  TEST_ASSERT_TRUE(ev::stepHit(sx + 20, 312, false) == ev::Hit::Minus);
  const int middle = sx + uitext::kEqStepW + uitext::kEqValueW / 2;
  TEST_ASSERT_TRUE(ev::stepHit(middle - 1, 312, false) == ev::Hit::Minus);
  TEST_ASSERT_TRUE(ev::stepHit(middle, 312, false) == ev::Hit::Plus);
  TEST_ASSERT_TRUE(ev::stepHit(311, 312, false) == ev::Hit::Plus);
  TEST_ASSERT_TRUE(ev::stepHit(5, 312, true) == ev::Hit::Plus);  // the screen's right edge
  char buf[48];
  ev::gainText(6, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("+6 dB", buf);
  ev::gainText(0, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("0 dB", buf);
  ev::gainText(-12, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("-12 dB", buf);
  // The level, from the precut's quarter dB.
  struct Level {
    int quarters;
    const char* en;
    const char* de;
  };
  const Level levels[] = {{0, "0 dB", "0 dB"},           {24, "-6 dB", "-6 dB"},
                          {25, "-6.25 dB", "-6,25 dB"},  {26, "-6.5 dB", "-6,5 dB"},
                          {1, "-0.25 dB", "-0,25 dB"},   {63, "-15.75 dB", "-15,75 dB"},
                          {127, "-31.75 dB", "-31,75 dB"}};
  for (const Level& l : levels) {
    ev::levelText(l.quarters, buf, sizeof(buf));
    TEST_ASSERT_EQUAL_STRING(l.en, buf);
  }
  TEST_ASSERT_TRUE(ev::levelLine(0) == uistr::S::eq_level_full);
  TEST_ASSERT_TRUE(ev::levelLine(1) == uistr::S::eq_level_cut);
  const char* labels[] = {"60 Hz", "230 Hz", "910 Hz", "3.6 kHz", "14 kHz"};
  for (int b = 0; b < eqcurve::kBands; ++b) {
    ev::bandLabel(b, buf, sizeof(buf));
    TEST_ASSERT_EQUAL_STRING(labels[b], buf);
  }
  // Every preset and band has its own text.
  for (int p = 0; p < eqcurve::kPresets; ++p) {
    const uistr::S text = ev::presetText(static_cast<eqcurve::Preset>(p));
    for (int o = 0; o < p; ++o) TEST_ASSERT_TRUE(text != ev::presetText(static_cast<eqcurve::Preset>(o)));
  }
  for (int b = 0; b < eqcurve::kBands; ++b)
    for (int o = 0; o < b; ++o) TEST_ASSERT_TRUE(ev::bandText(b) != ev::bandText(o));
  // In German: the decimal comma.
  uistr::setLang(uistr::Lang::De);
  ev::bandLabel(3, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("3,6 kHz", buf);
  for (const Level& l : levels) {
    ev::levelText(l.quarters, buf, sizeof(buf));
    TEST_ASSERT_EQUAL_STRING(l.de, buf);
  }
  uistr::setLang(uistr::Lang::En);
}

// A tap on a row of Output > Equalizer (eqview::tap()), and where a row is
// a control at all (eqview::pressable(): the list lights and ticks only
// there): the Preset row anywhere, a band's row on its stepper while the
// band has somewhere to go, the Level row nowhere.
void test_eq_taps() {
  namespace ev = eqview;
  using eqcurve::EqSetting;
  using eqcurve::Preset;
  constexpr int kRight = 312;
  const int sx = ev::stepperX(kRight);
  const int minusX = sx + 10, plusX = kRight - 10, nameX = 40;
  EqSetting s;  // Off, a flat curve of their own
  EqSetting next;
  // The Preset row: the next preset, wherever the finger is; their own
  // curve stays as it was.
  s.custom.db[2] = 5;
  for (int x : {nameX, minusX, plusX}) {
    TEST_ASSERT_TRUE(ev::pressable(s, ev::PresetRow, x, kRight, false));
    TEST_ASSERT_TRUE(ev::tap(s, ev::PresetRow, x, kRight, false, next));
    TEST_ASSERT_TRUE(next.preset == Preset::Bass);
    TEST_ASSERT_TRUE(next.custom == s.custom);
  }
  // Round: seven taps from Off are Off again.
  next = s;
  for (int i = 0; i < eqcurve::kPresets; ++i) {
    const EqSetting from = next;
    TEST_ASSERT_TRUE(ev::tap(from, ev::PresetRow, plusX, kRight, false, next));
  }
  TEST_ASSERT_TRUE(next == s);
  // A band's stepper, from a preset: Custom from the preset's curve, a dB.
  s.preset = Preset::Bass;  // +6 +3 0 0 0
  TEST_ASSERT_TRUE(ev::tap(s, ev::Band1Row, plusX, kRight, false, next));
  TEST_ASSERT_TRUE(next.preset == Preset::Custom);
  const eqcurve::Gains up = next.gains();
  TEST_ASSERT_EQUAL_INT8(6, up.db[0]);
  TEST_ASSERT_EQUAL_INT8(4, up.db[1]);
  TEST_ASSERT_EQUAL_INT8(0, up.db[2]);
  TEST_ASSERT_TRUE(ev::tap(s, ev::Band4Row, minusX, kRight, false, next));
  TEST_ASSERT_EQUAL_INT8(-1, next.gains().db[4]);
  TEST_ASSERT_EQUAL_INT8(6, next.gains().db[0]);
  // The screen's edge is the +, whatever x the panel read.
  TEST_ASSERT_TRUE(ev::tap(s, ev::Band0Row, 3, kRight, true, next));
  TEST_ASSERT_EQUAL_INT8(7, next.gains().db[0]);
  // The band's name is no control: nothing, and `next` untouched.
  const EqSetting before = next;
  TEST_ASSERT_FALSE(ev::pressable(s, ev::Band0Row, nameX, kRight, false));
  TEST_ASSERT_FALSE(ev::tap(s, ev::Band0Row, nameX, kRight, false, next));
  TEST_ASSERT_TRUE(next == before);
  // A band at its end: that sign is none, the other still is.
  EqSetting top;
  top.preset = Preset::Custom;
  top.custom.db[3] = eqcurve::kMaxDb;
  top.custom.db[0] = eqcurve::kMinDb;
  TEST_ASSERT_FALSE(ev::pressable(top, ev::Band3Row, plusX, kRight, false));
  TEST_ASSERT_FALSE(ev::tap(top, ev::Band3Row, plusX, kRight, false, next));
  TEST_ASSERT_FALSE(ev::pressable(top, ev::Band3Row, 0, kRight, true));  // (the edge: the + too)
  TEST_ASSERT_TRUE(ev::pressable(top, ev::Band3Row, minusX, kRight, false));
  TEST_ASSERT_TRUE(ev::tap(top, ev::Band3Row, minusX, kRight, false, next));
  TEST_ASSERT_EQUAL_INT8(11, next.custom.db[3]);
  TEST_ASSERT_FALSE(ev::pressable(top, ev::Band0Row, minusX, kRight, false));
  TEST_ASSERT_TRUE(ev::pressable(top, ev::Band0Row, plusX, kRight, false));
  TEST_ASSERT_TRUE(next == [&] {
    EqSetting want = top;
    want.custom.db[3] = 11;
    return want;
  }());
  // The Level row, and a row there isn't: no control.
  for (uint32_t row : {static_cast<uint32_t>(ev::LevelRow), static_cast<uint32_t>(ev::kPageRows), 99u}) {
    TEST_ASSERT_FALSE(ev::pressable(s, row, plusX, kRight, false));
    TEST_ASSERT_FALSE(ev::tap(s, row, plusX, kRight, false, next));
  }
}

// The rows a change draws again (eqview::changedRows()): each row whose
// text is another, and no other.
void test_eq_rows_drawn_again() {
  namespace ev = eqview;
  using eqcurve::EqSetting;
  using eqcurve::Preset;
  auto bit = [](uint32_t row) { return 1u << row; };
  EqSetting off;
  TEST_ASSERT_EQUAL_HEX32(0, ev::changedRows(off, 0, off, 0));
  // Off to Bass boost (+6 +3 0 0 0, its precut 6.25 dB): the preset's row,
  // the two bands that moved, the level.
  EqSetting bass = off;
  bass.preset = Preset::Bass;
  TEST_ASSERT_EQUAL_HEX32(bit(ev::PresetRow) | bit(ev::Band0Row) | bit(ev::Band1Row) | bit(ev::LevelRow),
                          ev::changedRows(off, 0, bass, 25));
  // A band's step: its row, the Preset row (the curve under its title, and
  // the preset's name when it was a preset), the level when it moved.
  EqSetting stepped = eqcurve::stepBand(bass, 2, 1);
  TEST_ASSERT_EQUAL_HEX32(bit(ev::PresetRow) | bit(ev::Band2Row), ev::changedRows(bass, 25, stepped, 25));
  TEST_ASSERT_EQUAL_HEX32(bit(ev::PresetRow) | bit(ev::Band2Row) | bit(ev::LevelRow),
                          ev::changedRows(bass, 25, stepped, 26));
  // Custom with a preset's own curve: only the name in the Preset row's pill.
  EqSetting same = bass;
  same.preset = Preset::Custom;
  same.custom = bass.gains();
  TEST_ASSERT_EQUAL_HEX32(bit(ev::PresetRow), ev::changedRows(bass, 25, same, 25));
  // Their own curve changed while a preset plays (the console's Q can't,
  // but a setting read back might): it shows nowhere.
  EqSetting kept = bass;
  kept.custom.db[4] = -7;
  TEST_ASSERT_EQUAL_HEX32(0, ev::changedRows(bass, 25, kept, 25));
  // Back to Off from all five at +12: every row.
  EqSetting all;
  all.preset = Preset::Custom;
  for (int8_t& d : all.custom.db) d = 12;
  TEST_ASSERT_EQUAL_HEX32((1u << ev::kPageRows) - 1, ev::changedRows(all, 63, off, 0));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_card_for_every_link_state);
  RUN_TEST(test_the_connected_detail);
  RUN_TEST(test_a_connect_that_runs_out_of_tries_fails);
  RUN_TEST(test_a_connect_that_links_is_satisfied);
  RUN_TEST(test_a_withdrawn_connect_answers_nothing);
  RUN_TEST(test_a_pairing_fails_when_it_stops_or_takes_too_long);
  RUN_TEST(test_an_expected_drop_is_forgotten_by_the_next_link);
  RUN_TEST(test_a_drop_that_never_comes_is_no_longer_expected);
  RUN_TEST(test_a_drop_pauses_a_play_that_has_no_link);
  RUN_TEST(test_pairing_while_linked_waits_for_the_new_link);
  RUN_TEST(test_the_connected_event_answers_whichever_comes_first);
  RUN_TEST(test_a_connect_with_none_remembered_searches_then_fails);
  RUN_TEST(test_forget_needs_a_second_tap_within_3_s);
  RUN_TEST(test_scan_list_keeps_each_device_once_in_the_order_found);
  RUN_TEST(test_scan_list_says_when_what_it_shows_changed);
  RUN_TEST(test_scan_list_full_drops_the_weakest_for_a_stronger_one);
  RUN_TEST(test_signal_bars_and_device_kinds);
  RUN_TEST(test_the_resting_card);
  RUN_TEST(test_a_burst_that_backs_off_has_failed);
  RUN_TEST(test_the_pair_search_stops_after_2_minutes);
  RUN_TEST(test_eq_page);
  RUN_TEST(test_eq_taps);
  RUN_TEST(test_eq_rows_drawn_again);
  return UNITY_END();
}
