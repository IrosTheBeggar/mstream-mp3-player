// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// The serial console's commands and benches that drive the player's own
// objects (main.cpp's: app/MainParts.h): the statistics line (s) and the
// queue as `l` lists it, the queue's commands (q...), the input layer's
// (a...), the spike's screens and the Library's synthetic browse (uil), the
// scripted finger (uit, uis, uid...), the rate converter's tests and bench
// (R...), gapless playback's (G...), Opus's knobs (O...) and Bluetooth's
// developer tests (B...). main.cpp's console (app/SerialConsole's table)
// hands each line here. They are in every build: the release's checks drive
// the device through them.
#include "app/MainParts.h"

#include <Arduino.h>
#include <M5Unified.h>
#include <esp_heap_caps.h>
#include <esp_random.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "LibraryText.h"
#include "PlaybackController.h"
#include "QueueModel.h"
#include "QueueView.h"
#include "RateConverter.h"
#include "RingCutStress.h"
#include "ToneTrack.h"
#include "TrackCatalog.h"
#include "app/DanceMode.h"
#include "app/Diagnostics.h"
#include "app/Haptics.h"
#include "app/Library.h"
#include "app/PowerSettings.h"
#include "app/Psram.h"
#include "app/QueueStore.h"
#include "audio/Core2AudioBackend.h"
#include "spike/Spike.h"
#include "ui/CalibrationScreen.h"
#include "ui/Input.h"
#include "ui/Ui.h"

using Output = Core2AudioBackend::Output;

namespace mainparts {

void printStats() {
  const auto& s = audio.stats();
  const diag::Heap h = diag::heap();
  // The speaker's own count, which no underrun shows (SpeakerPace): its
  // buffers released later than the I2S holds, since the boot, and the
  // longest wait for one after another since the last line (23.2 ms is the
  // pace; 0.0: none timed, as on Bluetooth).
  const uint32_t spkLate = audio.speaker().lateBuffers();
  const SpeakerPace::Taken spk = audio.speaker().takePace(SpeakerPace::Window::Status);
  Serial.printf(
      "[stats] track=%d/%lu %s pos=%.1fs out=%s%s buf=%lums underruns=%lu breaks=%lu spk_late=%lu spk_wait=%.1fms "
      "bt=%lufps load=%.1f%% stack_free=%lu pass_max=%luus ram=%luK min=%luK psram=%luK pmin=%luK bat=%d%%\n",
      player.currentIndex() + 1, (unsigned long)queue.size(), stateName(), audio.positionMs() / 1000.0f,
      audio.output() == Output::Bluetooth ? "bt" : "speaker",
      audio.output() == Output::Bluetooth ? (audio.bluetooth().connected() ? "(connected)" : "(searching)")
      : silent                            ? "(silent test mode)"
                                          : "",
      (unsigned long)s.bufferedMs, (unsigned long)s.underruns, (unsigned long)s.breaks, (unsigned long)spkLate,
      spk.maxGapUs / 1000.0f, (unsigned long)s.btFramesPerSec,
      s.decodeLoad * 100.0f, (unsigned long)s.decodeStackFree, (unsigned long)s.maxPassUs,
      (unsigned long)(h.internalFree / 1024), (unsigned long)(h.internalMin / 1024),
      (unsigned long)(h.psramFree / 1024), (unsigned long)(h.psramMin / 1024), (int)M5.Power.getBatteryLevel());
  if (danceMode.active()) danceMode.printStats(millis());  // every 5 s while dancing

  BtSink& bt = audio.bluetooth();
  // Unlinked and not the output: only while the radio looks for them (a
  // burst, the back-off, a scan) or did in the last minute.
  const char* search = bt.reconnectPhase();
  const bool looking = strcmp(search, "idle") != 0 && strcmp(search, "resting") != 0;
  if (!bt.connected() && audio.output() != Output::Bluetooth && !looking && bt.radioBusyPercent() <= 0) return;
  // vol/control: the Bluetooth volume and who applies it (headphones = AVRCP
  // absolute volume, asking = waiting for them to accept it, software = the
  // Core2). headphones: their last reported volume. gain: the Core2's gain
  // stage (the headroom with absolute volume). headroom: its fixed
  // attenuation (-2.0dB unless set with h<n>). gap: longest wait between two
  // data callbacks of a running stream since the last line (~10-30 ms is
  // healthy; a stall of the Bluetooth task shows whole, a stream's stop and
  // restart doesn't). rssi: the link's signal against the controller's
  // golden receive range, read every 5 s (0dB: in it; -NdB: that much below
  // it; ?: none read on this link yet). mode: the link's power mode (active
  // while a stream plays; a sniff then would explain a stutter, and every
  // change is logged as "[bt] link mode:"). search: how
  // the Core2 looks for them while unlinked (burst, backoff, resting, scan,
  // idle); radio: the share of the last minute spent paging or scanning.
  // btc_stack_free: the same of the data callback's task (Bluedroid's
  // BTC_TASK, 8,192 B: SBC's encoder and the equalizer run on it; 0 before
  // the first callback).
  // eq: the equalizer (docs/EQ.md), by its setting: off (a flat curve: its
  // bypass, after any ramp back); with a curve, its share of a core in the
  // data callback since the last line and the samples it held at full scale
  // since boot (clip), or on/no-audio when no callback ran since the last
  // line (no stream: it applies at the next one).
  const BtSink::Stats b = bt.stats();
  char gain[12] = "mute";
  if (b.gainQ15 > 0) snprintf(gain, sizeof(gain), "%.1fdB", 20.0f * log10f(b.gainQ15 / 32768.0f));
  char headset[8] = "?";
  if (b.headsetVolume >= 0) snprintf(headset, sizeof(headset), "%d", b.headsetVolume);
  char rssi[12] = "?";
  if (b.rssiKnown && b.rssiDelta == 0) {
    strlcpy(rssi, "0dB", sizeof(rssi));
  } else if (b.rssiKnown) {
    snprintf(rssi, sizeof(rssi), "%+ddB", b.rssiDelta);
  }
  char eq[32] = "off";
  if (b.eqOn && b.eqFrames > 0) {
    const float load = 100.0f * static_cast<float>(b.eqCycles) * 44100.0f /
                       (static_cast<float>(b.eqFrames) * static_cast<float>(getCpuFrequencyMhz()) * 1e6f);
    snprintf(eq, sizeof(eq), "%.2f%%/clip=%lu", load, (unsigned long)b.eqClipped);
  } else if (b.eqOn) {
    strlcpy(eq, "on/no-audio", sizeof(eq));
  }
  Serial.printf("[stats] bt vol=%u%% control=%s headphones=%s/127 gain=%s headroom=%.1fdB stream=%s gap=%lums "
                "rssi=%s mode=%s events_dropped=%lu btapp_stack_free=%lu btc_stack_free=%lu search=%s "
                "radio=%d%%/min eq=%s\n",
                (unsigned)b.volume, b.volumeControl, headset, gain, 20.0f * log10f(b.headroomQ15 / 32768.0f),
                b.stream, (unsigned long)b.maxGapMs, rssi, b.linkMode, (unsigned long)b.eventsDropped,
                (unsigned long)b.appTaskStackFree, (unsigned long)b.dataTaskStackFree, b.reconnect,
                b.radioBusyPercent, eq);
}

void listTracks() {
  char path[TrackCatalog::kMaxPath];
  for (uint32_t i = 0; i < queue.size(); ++i) {
    library.catalog().path(queue.trackAt(i), path, sizeof(path));
    Serial.printf("  %u%s %s\n", (unsigned)i, (int)i == queue.current() ? "*" : " ",
                  path[0] ? path : "(not in the library)");
  }
  queueStore.printStatus();
}

// q...: the queue from the console, until the Queue and Library screens
// exist. Positions are the ones `l` lists (0-based); albums are numbered by
// `ql` (A-Z).
void queueCommand(const char* a) {
  const LibraryIndex* index = library.index();
  const bool haveLibrary = index && index->ready();
  const char c = a[0];
  const bool number = c && a[1] >= '0' && a[1] <= '9';
  const long n = number ? atol(a + 1) : -1;
  switch (c) {
    case 0:
      break;
    case 'a':
      queueEverything(true);
      break;
    case 'b': {
      const LibraryIndex::Span b = TrackCatalog::builtins();
      player.playNow(b.ids, b.count, 0);
      break;
    }
    case 'l':
      // The names the Library shows (librarytext): an artist folder's own
      // tracks are "(loose tracks)" and the files right under /music "(no
      // artist folder)", as its rows call them (their index names are "").
      if (!haveLibrary) break;
      for (uint32_t i = 0; i < index->albumCount(); ++i) {
        const uint32_t album = index->albumsAZ()[i];
        Serial.printf("  %lu  %s - %s (%lu)\n", (unsigned long)i,
                      librarytext::artistShown(*index, index->album(album).artist),
                      librarytext::albumShown(*index, album), (unsigned long)index->album(album).trackCount);
      }
      break;
    case 'p':
    case 'n':
    case '+': {
      if (!haveLibrary || n < 0 || static_cast<uint32_t>(n) >= index->albumCount()) {
        Serial.println("[queue] no such album (ql lists them)");
        break;
      }
      const LibraryIndex::Span t = index->tracksOfAlbum(index->albumsAZ()[n]);
      // An add takes as many as fit under the queue's cap, pushing out what
      // already played to make room (the heard entries before the current
      // one, oldest first), none when it is full and no played track can
      // go (docs/QUEUE-MODES.md sections 15 and 15.8). Read off the queue
      // after the call (queueview::addOutcome()): it takes a heard join
      // first, which moves what an add can push out.
      const uint32_t sizeBefore = queue.size();
      const bool ok = c == 'p' ? player.playNow(t.ids, t.count, 0)
                      : c == 'n' ? player.playNext(t.ids, t.count)
                                 : player.addToQueue(t.ids, t.count);
      const queueview::AddOutcome added =
          c == 'p' ? queueview::AddOutcome{} : queueview::addOutcome(queue, sizeBefore, t.count, c == 'n', ok);
      char why[160] = "";
      if (added.refused) {
        snprintf(why, sizeof(why), " (REFUSED: the queue is full, %lu, and no played track can make way)",
                 (unsigned long)QueueModel::kMaxEntries);
      } else if (!ok) {
        snprintf(why, sizeof(why), " (NO MEMORY)");
      } else if (c != 'p' && (added.took < t.count || added.pushed > 0)) {
        char took[80] = "";
        if (added.took < t.count) {
          snprintf(took, sizeof(took), "%lu of them: the queue holds %lu%s", (unsigned long)added.took,
                   (unsigned long)QueueModel::kMaxEntries, added.pushed ? "; " : "");
        }
        char went[64] = "";
        if (added.pushed) {
          snprintf(went, sizeof(went), "%lu played pushed out to make room", (unsigned long)added.pushed);
        }
        snprintf(why, sizeof(why), " (%s%s)", took, went);
      }
      Serial.printf("[queue] %s %s: %lu tracks%s\n", c == 'p' ? "playing" : c == 'n' ? "plays next:" : "added",
                    librarytext::albumShown(*index, index->albumsAZ()[n]), (unsigned long)t.count, why);
      break;
    }
    case 'r': {
      if (n < 0) {
        Serial.println("[queue] qr<n>: remove entry n (l lists them)");
        break;
      }
      const uint32_t pos = static_cast<uint32_t>(n);
      const QueueModel::Removed r = player.remove(&pos, 1);
      Serial.printf("[queue] removed %lu%s\n", (unsigned long)r.count, r.current ? " (it was the current one)" : "");
      break;
    }
    case 'c':
      player.clearUpNext();
      break;
    case 'x':
      player.clearQueue();
      break;
    case 'u': {
      const bool shuffled = player.shuffle();
      const uint32_t pushed = queue.undoPushed();  // (an add's: back where they were)
      const bool undone = player.undo();
      // (Shuffle all's: the mode it found comes back with the queue.)
      char back[48] = "";
      if (undone && pushed) {
        snprintf(back, sizeof(back), " (%lu played track%s back)", (unsigned long)pushed, pushed == 1 ? "" : "s");
      }
      Serial.printf("[queue] undo: %s%s%s\n", undone ? "done" : "nothing to undo",
                    player.shuffle() == shuffled ? "" : shuffled ? " (shuffle off again)" : " (shuffle on again)",
                    back);
      // An Undo toast still up has nothing left to offer: Ui takes it away.
      if (undone && userInterface) userInterface->queueUndone();
      break;
    }
    case 'S':
      // qS toggles shuffle; qS0 / qS1 set it.
      applyShuffle(n < 0 ? !player.shuffle() : n != 0);
      break;
    case 'R': {
      // qR steps repeat (Off, All, One); qR0 / qR1 / qR2 set it.
      const int mode = n < 0 ? (static_cast<int>(player.repeat()) + 1) % 3 : static_cast<int>(n);
      if (mode > 2) {
        Serial.println("[queue] qR<n>: 0 off, 1 all, 2 one (qR alone steps it)");
        break;
      }
      applyRepeat(static_cast<PlaybackController::Repeat>(mode));
      break;
    }
    case 's': {
      // A test of the resume point without a restart: the current entry
      // starts n s in at its next play, as after a boot with that second
      // saved (playing: now; paused: the held track is let go), with the
      // length as known (the held track's, else the catalog's). qs0 (or
      // qs) clears it. The backend logs where it really landed.
      if (queue.current() < 0) {
        Serial.println("[queue] qs<sec>: nothing is current");
        break;
      }
      const uint32_t ms = n > 0 ? static_cast<uint32_t>(n) * 1000u : 0;
      player.setStartPoint(ms, 0);
      Serial.printf("[queue] start point: %s (%s)\n", ms ? (String(n) + " s into the current entry").c_str() : "none",
                    stateName());
      break;
    }
    default:
      Serial.println("[queue] q status, qa play all, qb built-ins, ql albums, qp<n>/qn<n>/q+<n> album n: play / "
                     "play next / add, qr<pos> remove, qc clear up next, qx clear, qu undo, qs<sec> start the "
                     "current entry that far in (as a resume point; qs0 none), qS shuffle on/off (qS0/qS1), qR "
                     "repeat off/all/one in turn (qR0/qR1/qR2)");
      return;
  }
  queueStore.printStatus();
}

// a...: the input layer: touch calibration, haptics.
void touchCommand(const char* a) {
  const char c = a[0];
  const bool on = a[1] == '1';
  const bool flag = a[1] == '0' || a[1] == '1';
  if (c == 0) {
    if (calibrationUp()) {
      closeCalibration();
    } else {
      openCalibration(CalibrationScreen::Start::Crosses);
    }
    return;
  }
  if (c >= '0' && c <= '9') {
    const int n = atoi(a);
    if (n < CalibrationScreen::kMinTargets || n > CalibrationScreen::kMaxTargets) {
      Serial.println("[input] a<n>: 5-9 crosshairs");
      return;
    }
    openCalibration(CalibrationScreen::Start::Crosses, n);
    return;
  }
  if (c == 'q') {
    closeCalibration();
    return;
  }
  if (c == 'c') {
    openCalibration(CalibrationScreen::Start::Check);
    return;
  }
  if (c == 'b') {
    if (a[1] == '0') {
      // The next boot asks again (if nothing is calibrated then).
      input.setTouchCheckAnswered(false);
      Serial.println("[input] the first-boot touch check: not answered (it shows at the next boot with no "
                     "calibration saved)");
    } else {
      openCalibration(CalibrationScreen::Start::FirstBoot);
      return;
    }
  } else if (c == 'd') {
    input.resetCalibration();
    Serial.println("[input] touch: calibration removed: no correction (saved)");
  } else if (c == 'h' && flag) {
    input.setHapticsOn(on);
  } else if (c == 'r' && flag) {
    input.setRailTicksOn(on);
  } else if (c != 's') {
    Serial.println("[input] a calibrate (9 crosses; a5-a9: fewer), ac test taps, ab the first-boot touch "
                   "check (ab0: ask again at the next boot), as status, ad remove the calibration (no correction), "
                   "ah0/ah1 haptics off/on, ar0/ar1 rail ticks off/on, aq close");
    return;
  }
  input.printStatus();
}

// A spike command may bring its screen up: the UI lets go of the display
// (and the LCD's hardware scroll, which the scroll lab needs) first, and
// takes it back if nothing took it.
// The touch calibration closes first: two screens drawing (and the scroll
// lab moving the LCD's scroll under the crosshairs) would pair taps with the
// wrong targets.
void spikeCommand(void (Spike::*fn)(const char*), const char* a) {
  uiHeld = true;
  if (userInterface) userInterface->suspend();
  if (calibrationUp()) {
    Serial.println("[cal] closed: a spike command takes the screen");
    closeCalibration();
  }
  (spike.*fn)(a);
  // g<n> rebuilt the synthetic library, or g0 dropped it: the Library tab,
  // if it browses it, follows before it draws again.
  if (userInterface && userInterface->browsingSynthetic()) userInterface->browse(spike.synthetic());
  uiHeld = false;
  uiResume();
}

// uil<n>: the Library tab browses a synthetic library of n tracks (the
// spike's g<n>: 6 artists and 15 albums per 100 tracks), to see the lists,
// the A-Z rail and the jump grid at the scale of thousands (the card has 6
// artists). Look only: its ids aren't the player's. uil0 (or uil): the
// card's library again.
void browseCommand(const char* a) {
  if (!userInterface) return;
  const long n = atol(a);
  if (n <= 0) {
    userInterface->browse(nullptr);
    return;
  }
  char num[16];
  snprintf(num, sizeof(num), "%ld", n);
  spikeCommand(&Spike::index, num);  // builds it (and reports it) while the UI is held
  if (!spike.synthetic()) {
    Serial.println("[ui] no synthetic library was made");
    return;
  }
  userInterface->browse(spike.synthetic());
}

// uit/uih/uis/uid/uip: a scripted finger (Input::simulate), for tests
// without a hand on the device: t<x>,<y> tap; h<x>,<y> long press
// (800 ms); s<x0>,<y0>,<x1>,<y1>,<ms> swipe and lift (a fling when fast);
// d<...> the same but resting 150 ms before the lift (a drag, no fling);
// p<x>,<ms> a press on the button strip (y 260) for ms (a click, or from
// 500 ms a hold). Screen pixels, as the corrected touch reports them; y
// from 240 is the button strip, which takes the same path as a finger's
// (StripButtons): uit160,260 clicks B, uis160,200,160,264,80 is a swipe
// that ends there (no button), uis160,265,160,100,120 a swipe up from it
// (it flings the list).
bool simulatedTouch(const char* a) {
  const char c = a[0];
  if (c != 't' && c != 'h' && c != 's' && c != 'd' && c != 'p') return false;
  int v[5] = {0, 0, 0, 0, 0};
  const int n = sscanf(a + 1, "%d,%d,%d,%d,%d", &v[0], &v[1], &v[2], &v[3], &v[4]);
  if ((c == 't' || c == 'h') && n >= 2) {
    input.simulate(v[0], v[1], v[0], v[1], c == 't' ? 60 : 800, 0, 0);
  } else if ((c == 's' || c == 'd') && n == 5 && v[4] > 0) {
    input.simulate(v[0], v[1], v[2], v[3], 30, static_cast<uint32_t>(v[4]), c == 'd' ? 150 : 0);
  } else if (c == 'p' && n == 2 && v[1] > 0) {
    input.simulate(v[0], 260, v[0], 260, static_cast<uint32_t>(v[1]), 0, 0);
  } else {
    Serial.println("[input] uit<x>,<y> tap, uih<x>,<y> long press, uis<x0>,<y0>,<x1>,<y1>,<ms> swipe, uid... drag, "
                   "uip<x>,<ms> a press on the button strip (y >= 240 is the strip in all of them)");
    return true;
  }
  Serial.printf("[input] scripted finger: %s\n", a);
  return true;
}

// B...: Bluetooth tests for developers that leave the listener's pairing
// alone (BtSink's developer tests):
//   B    what the Core2 may look for now
//   Bs   auto-pair by signal for the next scan (RAM only, off at boot,
//        logged), and that scan starts now (none may be remembered); Bs0 off
//   Bf   the next boot is a fresh unit (a flag in NVS that boot clears: as
//        if nothing were remembered and there were no BT_SINK_NAME; the
//        stored address and the bond are left alone): restarts now
//   Bn   the same for this session (RAM only; not while linked or
//        pairing); Bn0 ends it (so does any restart)
// R...: the rate converter (docs/RESAMPLER.md section 6; every track goes
// to the ring at 44.1 kHz):
//   R      the current track's conversion (its exact ratio, source frames
//          taken against ring frames made, clamped samples), and the help
//   Rt     the test tracks (a 1 kHz tone and silence made at other rates:
//          TrackCatalog::rateTests()); Rt<n> plays one, Rt<tone:...> any
//          built-in path ("tone:silence@37800" shows a refusal). It plays on
//          its own: the player is stopped first, so when it ends or fails
//          nothing follows it (the queue's music never starts by itself).
//          On Bluetooth only silence (headphones may be on someone's ears);
//          a tone only in silent mode (z: the speaker at volume 0).
//   Rf</music/...>  a file on its own, the same way (silent mode z only:
//          it may be music); for the converter's measurements on real tracks.
//          Rf48000</music/...> converts it as if it were 48 kHz: a 44.1 kHz
//          MP3 then costs what a 48 kHz one would (the pitch is wrong)
//   Rx     stops what Rt or Rf started (the player is stopped already)
//   Rb     the converter's bench: playback stopped, ~10 s of audio per rate
// Rt, Rb (and b<n>) stop the player keeping the listener's place: the
// paused or playing track's second waits as a start point (and stays the
// saved resume point), so a play afterwards picks up there.

// The player stopped for a test that borrows the backend; logs the place kept.
void stopForTest(const char* what) {
  const bool kept = player.stopKeepingPlace();
  uint32_t ms = 0, dur = 0;
  if (kept && player.startPoint(&ms, &dur)) {
    Serial.printf("[%s] playback stopped; the current entry picks up %.1f s in at its next play\n", what, ms / 1000.0);
  } else {
    Serial.printf("[%s] playback stopped\n", what);
  }
}

void rateCommand(const char* a) {
  const char c = a[0];
  if (c == 'b') {
    stopForTest("rate");
    Serial.println("[rate] bench: 10 s of audio per rate (about half a minute in all)");
    audio.rateBench();
    return;
  }
  if (c == 'f') {
    // A file on its own, for the converter's measurements on real tracks
    // (a 44.1 kHz MP3's load against the old path, a 48 kHz file's). Only
    // in silent mode: it may be music.
    if (!silent) {
      Serial.println("[rate] Rf: only in silent mode (z: the speaker at volume 0)");
      return;
    }
    // Rf<hz></music/...>: converted as if it were at that rate (a 44.1 kHz
    // MP3 as a 48 kHz one: the decoder's and the converter's work of a
    // 48 kHz track, where the card has none; the pitch is wrong).
    const char* path = a + 1;
    uint32_t asHz = 0;
    while (isDigit(*path)) asHz = asHz * 10 + static_cast<uint32_t>(*path++ - '0');
    if (*path != '/') {
      Serial.println("[rate] Rf</music/...>: plays that file on its own (silent mode only); Rf48000</music/...> "
                     "converts it as if it were 48 kHz (a load test); Rx stops it");
      return;
    }
    stopForTest("rate");
    if (asHz != 0) {
      audio.playAsRate(path, asHz);
    } else {
      audio.play(path, 0, 0);
    }
    Serial.printf("[rate] playing %s on its own%s (the speaker, silent test mode; the player is stopped: nothing "
                  "follows it)\n",
                  path, asHz ? ", converted as if at the rate asked" : "");
    return;
  }
  if (c == 'x') {
    // Whatever Rt or Rf started (the player is stopped already: nothing to keep).
    if (player.state() != PlayState::Stopped) {
      Serial.println("[rate] Rx: the player isn't stopped: its own controls stop it");
      return;
    }
    audio.stop();
    Serial.println("[rate] stopped");
    return;
  }
  if (c == 't') {
    const LibraryIndex::Span tests = TrackCatalog::rateTests();
    const TrackCatalog& catalog = library.catalog();
    char path[TrackCatalog::kMaxPath] = "";
    if (!a[1]) {
      for (uint32_t i = 0; i < tests.count; ++i) {
        catalog.path(tests[i], path, sizeof(path));
        Serial.printf("  Rt%lu  %s\n", (unsigned long)i, path);
      }
      Serial.println("[rate] Rt<n> plays one on its own (the player stopped: nothing follows it); Rt<tone:...@<rate>> "
                     "any built-in path; silence only on Bluetooth, a tone only in silent mode (z)");
      return;
    }
    if (isDigit(a[1])) {
      const long n = atol(a + 1);
      if (n < 0 || static_cast<uint32_t>(n) >= tests.count) {
        Serial.println("[rate] Rt: no such test track (Rt lists them)");
        return;
      }
      catalog.path(tests[n], path, sizeof(path));
    } else {
      snprintf(path, sizeof(path), "%s", a + 1);
    }
    ToneTrack t;
    if (!ToneTrack::parse(path, &t)) {
      Serial.printf("[rate] Rt: \"%s\" isn't a built-in track (tone:1000@48000, tone:silence@96000, ...)\n", path);
      return;
    }
    const bool quiet = t.kind == ToneTrack::Kind::Silence;
    if (!quiet && audio.output() == Output::Bluetooth) {
      Serial.println("[rate] Rt: only silence on Bluetooth (headphones may be on someone's ears): tone:silence@<rate>");
      return;
    }
    if (!quiet && !silent) {
      Serial.println("[rate] Rt: a tone only in silent mode (z: the speaker at volume 0); silence plays anywhere");
      return;
    }
    // On its own: the player stopped, so PlaybackController::update() has
    // nothing to advance when it ends or fails (Pz's way would queue it
    // ahead of the listener's music). The listener's place is kept.
    stopForTest("rate");
    audio.play(path, 0, 0);
    Serial.printf("[rate] playing %s on its own (%s; the player is stopped: nothing follows it)\n", path,
                  audio.output() == Output::Bluetooth ? "bluetooth"
                  : silent                            ? "the speaker, silent test mode"
                                                      : "the speaker");
    return;
  }
  const Core2AudioBackend::RateStatus r = audio.rateStatus();
  if (r.rate == 0) {
    Serial.println("[rate] no track at a known rate");
  } else if (!r.route[0]) {
    Serial.printf("[rate] %lu Hz: refused (%s)\n", (unsigned long)r.rate, audio.note().c_str());
  } else {
    const uint64_t want = (static_cast<uint64_t>(r.taken) * r.num + r.den - 1) / r.den;
    Serial.printf("[rate] %lu Hz -> %d Hz (%s): %lu/%lu ring frames per source frame; %lu source frames taken, %lu ring "
                  "frames made, ceil(taken x %lu/%lu) = %lu (%ld still in the filter: 0 once the track has ended); "
                  "%lu samples clamped; position %.3f s\n",
                  (unsigned long)r.rate, audio.sampleRate(), r.route, (unsigned long)r.num, (unsigned long)r.den,
                  (unsigned long)r.taken, (unsigned long)r.made, (unsigned long)r.num, (unsigned long)r.den,
                  (unsigned long)want, (long)(static_cast<int64_t>(want) - r.made), (unsigned long)r.clamped,
                  audio.positionMs() / 1000.0);
  }
  const Core2AudioBackend::TableStatus t = Core2AudioBackend::tableStatus();
  Serial.printf("[rate] filter tables: %s; %lu copies found no room since boot; internal free %u B, largest block "
                "%u B\n",
                t.inRam     ? "the internal-RAM copy"
                : t.inPsram ? "the pinned PSRAM block's copy (Ot1)"
                            : "flash (no copy now)",
                (unsigned long)t.noRoom,
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
  Serial.printf("[rate] CPU set at boot: %u MHz; 88.2/96 kHz %s; R status, Rt the test tracks (Rt<n> plays one "
                "on its own), Rb the converter's bench (stops playback, keeps your place)\n",
                (unsigned)PowerSettings::cpuBootMhz(),
                RateConverter::kHiResOn ? "need 240 MHz" : "off in this build (MSTREAM_HIRES_RATES=1 turns them on)");
}

// Gx<tracks>: PcmRing::cutBack() against a reader on the other core
// (lib/core RingCutStress; docs/GAPLESS.md section 11.3): the fence and the
// reading mark are a Dekker pair, and the ESP32's memory model is the one
// that matters. A test ring of its own (16 KB of PSRAM), the player stopped
// first: the producer on the loop task (core 1, as the decode task), the
// reader in a task on core 0 (as the Bluetooth callback). Both sleep a tick
// now and then (the idle tasks' watchdog).
struct CutStressRun {
  PcmRing ring;
  RingCutStress stress;
  std::atomic<bool> stop{false};
  std::atomic<bool> done{false};
  CutStressRun(int16_t* buf, uint32_t frames, uint32_t seed, uint32_t tracks)
      : ring(buf, frames), stress(ring, 1, seed, tracks) {}
};

static void gaplessCutStress(uint32_t tracks) {
  stopForTest("gapless");
  constexpr uint32_t kFrames = 4096;
  auto* buf = static_cast<int16_t*>(psramAlloc(kFrames * 2 * sizeof(int16_t)));
  CutStressRun* run = buf ? psramNew<CutStressRun>(buf, kFrames, esp_random(), tracks) : nullptr;
  if (!run) {
    Serial.println("[gapless] Gx: no PSRAM for the test ring");
    psramFree(buf);
    return;
  }
  run->ring.setConsumer(1);
  Serial.printf("[gapless] Gx: %lu tracks through a test ring, the reader on core 0...\n", (unsigned long)tracks);
  const uint32_t t0 = millis();
  TaskHandle_t reader = nullptr;
  xTaskCreatePinnedToCore(
      [](void* p) {
        auto* r = static_cast<CutStressRun*>(p);
        uint32_t reads = 0;
        while (!r->stop.load()) {
          r->stress.consume(400);
          if (++reads % 64 == 0) vTaskDelay(1);
        }
        r->done = true;
        vTaskDelete(nullptr);
      },
      "gx-read", 4096, run, 2, &reader, PRO_CPU_NUM);
  if (!reader) {
    Serial.println("[gapless] Gx: no reader task");
    psramDelete(run);
    psramFree(buf);
    return;
  }
  uint32_t steps = 0;
  while (run->stress.produce()) {
    if (++steps % 256 == 0) vTaskDelay(1);
  }
  while (run->ring.size() > 0) vTaskDelay(1);
  run->stop = true;
  while (!run->done.load()) vTaskDelay(1);
  const RingCutStress::Result r = run->stress.result();
  Serial.printf("[gapless] Gx: %s in %lu ms: %lu tracks, %llu frames read; cuts %lu, too late %lu, retried %lu; "
                "errors %lu (a gap, a repeat, out of order), cut tracks heard %lu\n",
                r.ok() ? "PASSED" : "FAILED", (unsigned long)(millis() - t0), (unsigned long)r.tracks,
                (unsigned long long)r.frames, (unsigned long)r.cuts, (unsigned long)r.tooLate,
                (unsigned long)r.retries, (unsigned long)r.errors, (unsigned long)r.cutHeard);
  psramDelete(run);
  psramFree(buf);
}

// G...: gapless playback (docs/GAPLESS.md section 9):
//   G        the status: the word on what follows, the boundary, the joins,
//            cuts and failed opens since boot, the decoding track's trim
//   G0/G1    off (v0.5.0's ends: nothing named, a track decoded ahead taken
//            back out, from the next open no trimming, no header-frame skip,
//            no guard bytes) / on; RAM only, for the A/B and as a safety valve
//   Gt0/Gt1  trimming by the LAME tag off / on, from the next open (the
//            joins stay): the trimming's share of a join
//   Gx<n>    the cut's stress test on the two cores (n tracks, 20000 if
//            not said): stops the player
void gaplessCommand(const char* a) {
  if (a[0] == 'x') {
    const long n = a[1] ? atol(a + 1) : 20000;
    gaplessCutStress(n > 0 ? static_cast<uint32_t>(n) : 20000);
    return;
  }
  if (a[0] == '0' || a[0] == '1') {
    const bool on = a[0] == '1';
    audio.setGapless(on);
    player.setGapless(on);
    Serial.printf("[gapless] %s\n",
                  on ? "on" : "off: tracks end as in v0.5.0 (a track decoded ahead is taken back out)");
    return;
  }
  if (a[0] == 't' && (a[1] == '0' || a[1] == '1')) {
    audio.setGaplessTrim(a[1] == '1');
    Serial.printf("[gapless] trimming by the LAME tag %s from the next track opened\n", a[1] == '1' ? "on" : "off");
    return;
  }
  if (a[0]) Serial.println("[gapless] G status, G0/G1 off/on, Gt0/Gt1 trimming by the LAME tag off/on, Gx<n> the cut's stress test");
  audio.printGapless();
  const PlaybackController::GaplessStats& g = player.gaplessStats();
  Serial.printf("[gapless] player: %s; words sent %lu (now: %s), joins taken as the next entry %lu, started again "
                "(no longer next) %lu, paused at the boundary %lu, repeat-one loops %lu\n",
                player.gapless() ? "on" : "off", (unsigned long)g.offers,
                player.offeredToken() ? "a track follows" : "nothing follows", (unsigned long)g.adopted,
                (unsigned long)g.restarted, (unsigned long)g.paused, (unsigned long)player.repeats());
}

// O...: Opus (docs/OPUS.md): the device checks' knobs. An .opus file in
// the library plays as any track; one the library doesn't list (the card
// set under /bench/opus/) plays by its path, Rf</bench/opus/x.opus> in
// silent mode, or benches by it, b</bench/opus/x.opus> (into nothing).
//   O        the knobs' state
//   Ol/Oi/Oh the decoder's state (and the frame's PCM) in the pinned block
//            (PSRAM, its lower 2 MB: the default) / internal RAM / PSRAM
//            above 0x3FA00000 from the next open (gate G1's A/B; a
//            placement with no room falls back to the block, logged)
//   Ot1/Ot0  the converter's 7,776 B table copy in a PSRAM block pinned
//            next to the decoder's (the default since M2's device check:
//            its internal RAM stays free, gate G5) / in internal RAM from
//            the next converted track (a copy in the other place is
//            dropped at the next request's start); `b` with each measures
//            what the PSRAM copy costs the converter (the cache: +2.8
//            points of a core measured, docs/OPUS.md 8.11)
void opusCommand(const char* a) {
  static const char* const kWhere[] = {"the pinned block (PSRAM, its lower 2 MB)", "internal RAM",
                                       "PSRAM above 0x3FA00000"};
  if (a[0] == 'l' || a[0] == 'i' || a[0] == 'h') {
    audio.setOpusPlacement(a[0] == 'l' ? 0 : a[0] == 'i' ? 1 : 2);
  } else if (a[0] == 't') {
    audio.setOpusTablesPinned(a[1] != '0');
  } else if (a[0]) {
    Serial.println("[opus] O status; Ol/Oi/Oh the decoder's state in the pinned block / internal RAM / high PSRAM "
                   "from the next open; Ot1/Ot0 the converter's table copy in the pinned PSRAM block (the default) / "
                   "internal RAM from the next converted track");
  }
  char block[96];
  audio.opusTablesBlock(block, sizeof(block));
  Serial.printf("[opus] the decoder's state goes to %s from the next open; the converter's table copy goes to %s "
                "from the next converted track (the pinned block: %s); b</bench/opus/x.opus> benches a file (no "
                "sound), Rf</bench/opus/x.opus> plays one on its own (silent mode z only)\n",
                kWhere[audio.opusPlacement() < 3 ? audio.opusPlacement() : 0],
                audio.opusTablesPinned() ? "the pinned PSRAM block (Ot1, the default)" : "internal RAM (Ot0)", block);
}

void bluetoothTestCommand(const char* a) {
  BtSink& bt = audio.bluetooth();
  const BtLink l = bt.link();
  switch (a[0]) {
    case 's':
      if (a[1] == '0') {
        bt.setBySignal(false);
        return;
      }
      if (l.remembered || bt.connected()) {
        Serial.println("[bt] Bs: headphones are remembered: they are paged, never scanned for (Bn first: a "
                       "fresh-unit session, the pairing left alone)");
        return;
      }
      if (silent) {
        Serial.println("[test] silent mode: bluetooth stays off");
        return;
      }
      bt.setBySignal(true);
      // The scan, as a connect asks for it (the audio moves once linked).
      (void)selectOutput(true);
      return;
    case 'f':
      BtSink::armFreshBoot();
      Serial.println("[bt] Bf: the next boot is a fresh unit (that boot only; the stored pairing is left alone): "
                     "restarting");
      restartAtMs = millis() + 500;
      return;
    case 'n':
      bt.setFreshSession(a[1] != '0');
      return;
    default:
      break;
  }
  const char* fresh = bt.fresh() == BtSink::Fresh::Boot      ? "this boot (Bf)"
                      : bt.fresh() == BtSink::Fresh::Session ? "this session (Bn)"
                                                             : "off";
  Serial.printf("[bt] headphones %s; scan by name: %s; auto-pair by signal (Bs): %s; fresh-unit test: %s%s\n",
                l.remembered ? "remembered" : "none remembered",
                bt.scansByName() ? bt.sinkName() : "no (no BT_SINK_NAME in this build, or the fresh-unit test)",
                bt.bySignal() ? "armed" : "off", fresh,
                bt.nothingToFind() ? "; nothing is scanned for: pairing is Output > Pair new headphones" : "");
  Serial.println("[bt] B status, Bs / Bs0 auto-pair by signal for the next scan (starts it) / off, Bf the next boot "
                 "as a fresh unit (restarts), Bn / Bn0 this session as one / back");
}

}  // namespace mainparts
