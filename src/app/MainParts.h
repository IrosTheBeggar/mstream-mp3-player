// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// What src/main.cpp and app/MainConsole.cpp share: the player's objects
// that the console's commands and benches drive (main.cpp defines them, in
// the order they are built in: a later one takes an earlier one in its
// constructor), a few of main.cpp's helpers those commands use, and the
// commands themselves, which main.cpp's console table calls. In a
// namespace: none of these names can meet a library's global of the same
// name (queue, input, screen).
#pragma once
#include <cstdint>

#include "PlaybackController.h"
#include "QueueModel.h"
#include "app/DanceMode.h"
#include "app/Haptics.h"
#include "app/Library.h"
#include "app/QueueStore.h"
#include "app/ScreenControl.h"
#include "audio/Core2AudioBackend.h"
#include "spike/Spike.h"
#include "ui/CalibrationScreen.h"
#include "ui/Input.h"
#include "ui/Ui.h"

namespace mainparts {

// ---- main.cpp's objects ----
extern Core2AudioBackend audio;
extern Library library;
extern QueueModel queue;
extern PlaybackController player;
extern QueueStore queueStore;
extern DanceMode danceMode;
extern Haptics haptics;
extern Input input;
extern ScreenControl screen;
extern CalibrationScreen* calibration;  // (made at its first use; nullptr until then)
extern Spike spike;
extern ui::Ui* userInterface;  // (nullptr with no PSRAM for it)
// Silent test mode (the console's z): muted, the headphones' holds refused.
extern bool silent;
// A restart asked for: when it is due (0: none).
extern uint32_t restartAtMs;
// A spike's screen has the display: the UI stays suspended until uiResume().
extern bool uiHeld;

// ---- main.cpp's helpers ----
bool calibrationUp();
void openCalibration(CalibrationScreen::Start how, int targets = CalibrationScreen::kMaxTargets);
void closeCalibration();
void uiResume();
// Where it plays, as the B hold chooses it: the speaker, or the headphones
// (connecting to them, or searching: a scan starts). False: refused.
bool selectOutput(bool bluetooth);
void applyShuffle(bool on);
void applyRepeat(PlaybackController::Repeat r);
// "playing", "paused", "waiting", "stopped"; "failed" when the backend has.
const char* stateName();
// The whole library from the first track: played now, or only queued.
bool queueEverything(bool start);

// ---- app/MainConsole.cpp: the console's commands ----
void printStats();                 // s
void listTracks();                 // l
void queueCommand(const char* a);  // q...
void touchCommand(const char* a);  // a...
// A spike's command, with the display handed to it and taken back.
void spikeCommand(void (Spike::*fn)(const char*), const char* a);
void browseCommand(const char* a);    // uil<n>
bool simulatedTouch(const char* a);   // uit, uih, uis, uid, uip: true, it was one
// The player stopped for a test that borrows the backend; logs the place kept.
void stopForTest(const char* what);
void rateCommand(const char* a);           // R...
void gaplessCommand(const char* a);        // G...
void opusCommand(const char* a);           // O...
void bluetoothTestCommand(const char* a);  // B...

}  // namespace mainparts
