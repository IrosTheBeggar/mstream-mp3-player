// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#include "app/EqSettings.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_cpu.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <cstdio>
#include <cstring>
#include <new>

#include "EqStage.h"
#include "NvsLayout.h"
#include "app/NvsLater.h"
#include "audio/BtSink.h"

namespace {

// The log's names (English, as every log line).
const char* presetName(eqcurve::Preset p) {
  switch (p) {
    case eqcurve::Preset::Off: return "off";
    case eqcurve::Preset::Bass: return "Bass boost";
    case eqcurve::Preset::Treble: return "Treble boost";
    case eqcurve::Preset::Vocal: return "Vocal";
    case eqcurve::Preset::Loudness: return "Loudness";
    case eqcurve::Preset::LessBass: return "Less bass";
    case eqcurve::Preset::Custom: return "Custom";
    case eqcurve::Preset::Count: break;
  }
  return "?";
}

constexpr size_t kCurveText = 32;  // "+12 +12 +12 +12 +12 dB" and its NUL, with room

}  // namespace

void EqSettings::begin(BtSink& bt) {
  bt_ = &bt;
  Preferences p;
  bool have = false;
  uint32_t word = 0;
  // (Read-write, though it only reads: a read-only open of a namespace not
  // made yet fails with an [E] line at every boot, as AutoDjStore's would.)
  if (p.begin(nvslayout::kEqNamespace, false)) {
    have = p.isKey(nvslayout::kEqSettingKey);
    if (have) word = p.getULong(nvslayout::kEqSettingKey, 0);
    p.end();
  }
  setting_ = nvslayout::eqFrom(have, word);
  const bool unreadable = have && eqcurve::packSetting(setting_) != word;
  apply(!have ? "none saved: off" : unreadable ? "the saved one is unreadable: off" : "saved");
}

bool EqSettings::set(const eqcurve::EqSetting& in, const char* why) {
  eqcurve::EqSetting s = in;
  s.custom = eqcurve::clamp(s.custom);
  if (s == setting_) return false;
  setting_ = s;
  // Queued: written once the taps rest (app/NvsLater), not under the finger.
  nvslater::putU32(nvslayout::kEqNamespace, nvslayout::kEqSettingKey, eqcurve::packSetting(setting_));
  apply(why);
  return true;
}

void EqSettings::apply(const char* why) {
  const eqcurve::Gains g = setting_.gains();
  // The curve's word, its precut in it: worked out here, once a change (the
  // peak's sweep), and handed on as it is.
  curve_ = eqcurve::pack(g);
  if (bt_) bt_->setEqWord(curve_);
  if (g.flat()) {
    Serial.printf("[eq] %s: flat, the audio as it is (%s)\n", presetName(setting_.preset), why);
    return;
  }
  char curve[kCurveText];
  eqcurve::curveText(g, curve, sizeof(curve));
  Serial.printf("[eq] %s: %s, precut %.2f dB (%s)\n", presetName(setting_.preset), curve, eqcurve::precutDbOf(curve_),
                why);
}

// Q: the equalizer. Q its status; Q<preset> a preset by its word (off, bass,
// treble, vocal, loudness, lessbass, custom); Q<5 gains> their own curve in
// whole dB from 60 Hz up (Q6,3,0,0,0 or Q-2 0 3 3 0; -12..+12); Qb the
// filters' bench on this core; Q? the list. A change is the Output tab's:
// applied at once, saved once the taps rest.
void EqSettings::command(const char* a) {
  if (!*a) {
    printStatus();
    return;
  }
  if (strcmp(a, "?") == 0) {
    Serial.println("[eq] Q status; Q<preset>: off, bass, treble, vocal, loudness, lessbass, custom; Q<5 gains>: "
                   "their own curve in dB from 60 Hz up (Q6,3,0,0,0; -12..+12); Qb the bench");
    return;
  }
  if (strcmp(a, "b") == 0) {
    bench();
    return;
  }
  eqcurve::EqSetting next = setting_;
  eqcurve::Preset p;
  eqcurve::Gains g;
  if (eqcurve::presetByWord(a, p)) {
    next.preset = p;
  } else if (eqcurve::parseGains(a, g)) {
    next.preset = eqcurve::Preset::Custom;
    next.custom = g;
  } else {
    Serial.printf("[eq] \"%s\": not a preset or five gains from -12 to +12 (Q? lists the commands)\n", a);
    return;
  }
  if (!set(next, "console")) Serial.println("[eq] unchanged");
}

void EqSettings::printStatus() const {
  char curve[kCurveText], custom[kCurveText];
  eqcurve::curveText(setting_.gains(), curve, sizeof(curve));
  eqcurve::curveText(setting_.custom, custom, sizeof(custom));
  // The stage as of the last data callback: on the setting, or not yet (no
  // stream since the change: it applies at the next one).
  const bool on = !setting_.gains().flat();
  const bool engaged = bt_ && bt_->eqEngaged();
  const char* stage = engaged != on ? "not on it yet (no audio since the change)" : on ? "filtering" : "in its bypass";
  Serial.printf("[eq] %s: %s, precut %.2f dB; the stage %s, %lu samples held at full scale since boot; their "
                "own curve (Custom) %s. Bluetooth only. Q? for the commands\n",
                presetName(setting_.preset), curve, eqcurve::precutDbOf(curve_), stage,
                static_cast<unsigned long>(bt_ ? bt_->eqClipped() : 0), custom);
}

// Qb: the filters on this core (the loop's), in 128-frame calls on a block
// in internal RAM, as the data callback runs them: steady on Loudness (every
// band moving), always ramping (a new curve every kRampFrames: the design
// per block, the moving coefficients), and the bypass. The scheduler is
// held through each call (interrupts still run), so the cycles are the
// stage's own.
void EqSettings::bench() {
  // Both in internal RAM, as BtSink's stage and the callback's block are:
  // a plain new (1.3 KB) only prefers it, and with no block that big free
  // it would time a stage in PSRAM. 8BIT too: INTERNAL alone may hand back
  // the free IRAM, which takes only 32-bit loads and stores (an int16 store
  // there is a LoadStoreError panic: it was, the first time Qb ran on a
  // Core2; the stage stores bytes too).
  void* mem = heap_caps_malloc(sizeof(EqStage), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  EqStage* eq = mem ? new (mem) EqStage() : nullptr;
  auto* buf = static_cast<int16_t*>(
      heap_caps_malloc(EqStage::kBlock * 2 * sizeof(int16_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  if (!eq || !buf) {
    Serial.println("[eq] bench: no internal RAM for it");
    if (eq) eq->~EqStage();
    heap_caps_free(mem);
    heap_caps_free(buf);
    return;
  }
  const uint32_t cpuMhz = getCpuFrequencyMhz();
  uint32_t seed = 12345;
  const uint32_t loud = eqcurve::pack(eqcurve::presetGains(eqcurve::Preset::Loudness));
  const uint32_t bass = eqcurve::pack(eqcurve::presetGains(eqcurve::Preset::Bass));
  struct Run {
    const char* name;
    int kind;  // 0 steady, 1 ramping, 2 bypass
  };
  const Run runs[] = {{"steady (Loudness)", 0}, {"ramping", 1}, {"bypass (flat)", 2}};
  constexpr uint32_t kCalls = 1036;  // 3 s of audio
  constexpr uint32_t kRampCalls = EqStage::kRampFrames / EqStage::kBlock;
  for (const Run& run : runs) {
    eq->setWord(run.kind == 2 ? eqcurve::flatWord() : loud);
    eq->restart();
    uint64_t total = 0;
    uint32_t least = UINT32_MAX, most = 0;
    for (uint32_t i = 0; i < kCalls; ++i) {
      // Ramping: a new curve every kRampFrames, the first at call 0 (away
      // from restart()'s Loudness), so every call ramps.
      if (run.kind == 1 && i % kRampCalls == 0) eq->setWord((i / kRampCalls) & 1 ? loud : bass);
      for (uint32_t k = 0; k < EqStage::kBlock * 2; ++k) {  // noise at about -12 dBFS
        seed = seed * 1664525u + 1013904223u;
        buf[k] = static_cast<int16_t>(static_cast<int32_t>(seed >> 16) / 4 - 8192);
      }
      vTaskSuspendAll();
      const uint32_t c0 = esp_cpu_get_cycle_count();
      eq->process(buf, EqStage::kBlock);
      const uint32_t c = esp_cpu_get_cycle_count() - c0;
      xTaskResumeAll();
      total += c;
      if (c < least) least = c;
      if (c > most) most = c;
    }
    const float perFrame = static_cast<float>(total) / static_cast<float>(kCalls * EqStage::kBlock);
    Serial.printf("[eq] bench %s: %.1f cycles a frame (a call %lu..%lu) = %.2f %% of a core at %lu MHz\n", run.name,
                  perFrame, static_cast<unsigned long>(least), static_cast<unsigned long>(most),
                  100.0f * perFrame * eqcurve::kRate / (static_cast<float>(cpuMhz) * 1e6f),
                  static_cast<unsigned long>(cpuMhz));
    delay(1);  // (the loop's other work, and the idle task, between runs)
  }
  eq->~EqStage();
  heap_caps_free(mem);
  heap_caps_free(buf);
}
