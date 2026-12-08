// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#include "app/NvsSchema.h"

#include <Arduino.h>
#include <Preferences.h>

#include "NvsLayout.h"

namespace nvsschema {
namespace {

using Action = nvslayout::SchemaStep::Action;

nvslayout::SchemaStep step;
bool opened = false;
bool migrated = true;
bool written = false;
bool langWritten = false;  // migrate()'s step to 3 wrote "ui"/"lang" "en"

// One step per schema bump, from `from` up to `to` (each step the next
// number's changes: a key moved, a blob rewritten). Schema 1 is the first.
// The step from 1 to 2 is nothing: schema 2 only adds "queue"/"repeat",
// and an absent key reads as Off (QueueStore::loadRepeat()). The step from
// 2 to 3 writes "ui"/"lang" "en" when there is none: a unit that ran an
// older firmware keeps English, with no first-boot language picker (a
// fresh NVS has no "schema" and takes no step: the picker is its). The
// step from 3 to 4 is nothing: schema 4 only adds the "autodj" namespace,
// whose absent keys read as Auto DJ's defaults (app/AutoDjStore). The step
// from 4 to 5 is nothing too: schema 5 only adds "autodj"/"moods", and no
// key is no mood filter. So is the step from 5 to 6: schema 6 only adds
// "screen"/"touch_off", where no key is Nothing ("Touch when off": the
// update's new default, a touch on the off screen does nothing), the
// "plays" namespace, the play log's ids, where no epoch has the first boot
// draw one (app/PlayHistory), and the "clock" namespace, where no phase is
// none until a @time (app/BoardClock). A unit that ran PR #27's builds
// before it took schema 6 has "plays" and "clock" under the number 5
// (nvslayout's comment): the same step, its keys read as they are. The
// step from 6 to 7 is nothing too: schema 7 only adds "ui"/"search_keys",
// where no key is Letters (the letter grid: main.cpp's boot read), and
// "eq"/"setting", where no key is the equalizer off (app/EqSettings). So
// is the step from 7 to 8: schema 8 only adds "ui"/"lib_view", where no
// key is Artists (the Library's view: Ui::begin()'s read).
// False: a step failed; the number then stays where it was, so the next
// boot tries again.
bool migrate(uint16_t from, uint16_t to) {
  if (to < 3 || from >= 3) return true;
  Preferences ui;
  if (!ui.begin(nvslayout::kUiNamespace, false)) return false;
  bool ok = true;
  if (nvslayout::migrateWritesLang(from, ui.isKey(nvslayout::kLangKey))) {
    ok = ui.putString(nvslayout::kLangKey, "en") == 2;
    langWritten = ok;
  }
  ui.end();
  return ok;
}

}  // namespace

void check() {
  Preferences p;
  opened = p.begin(nvslayout::kMetaNamespace, false);
  if (!opened) return;  // (NVS failed: logNvs() says so)
  const bool have = p.isKey(nvslayout::kSchemaKey);
  step = nvslayout::schemaStep(have, have ? p.getUShort(nvslayout::kSchemaKey, 0) : 0);
  if (step.action == Action::Migrate) migrated = migrate(step.from, nvslayout::kCurrent);
  if ((step.action == Action::Write || step.action == Action::Migrate) && migrated) {
    written = p.putUShort(nvslayout::kSchemaKey, nvslayout::kCurrent) == sizeof(uint16_t);
  }
  p.end();
}

void log() {
  if (!opened) {
    Serial.println("[nvs] schema: \"meta\" can't be opened: not checked");
    return;
  }
  const unsigned cur = nvslayout::kCurrent, from = step.from;
  switch (step.action) {
    case Action::None:
      Serial.printf("[nvs] schema %u\n", cur);
      break;
    case Action::Write:
      Serial.printf("[nvs] schema: none yet (a fresh NVS, or v0.5.0-beta.1's): %u %s\n", cur,
                    written ? "written" : "NOT written");
      break;
    case Action::Migrate:
      Serial.printf("[nvs] schema %u -> %u: %s%s\n", from, cur,
                    !migrated ? "a migration step FAILED (tried again at the next boot)"
                    : written ? "migrated"
                              : "migrated, the number NOT written",
                    langWritten ? " (the UI's language: English, as before)" : "");
      break;
    case Action::Newer:
      Serial.printf("[nvs] schema %u, newer than this firmware's %u (a downgrade): left as it is; "
                    "settings it doesn't know are ignored\n",
                    from, cur);
      break;
  }
}

}  // namespace nvsschema
