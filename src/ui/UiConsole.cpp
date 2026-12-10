// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// The UI's console commands: the serial console's `ui...` lines, which
// main.cpp's console hands to Ui::command(). What the UI shows now
// (printState()), the tabs and pages without a finger, the languages
// (uiL), the mood filters (uiM), the text path's check (uiBv), the Output
// tab's pages (uiO), the Library's search (uiQ), and the listening stats'
// pages and made-up views (uiS, uiSx). Members of ui::Ui, in a file of
// their own beside ui/Ui.cpp (the display's owner at work); they are in
// every build: the release's checks drive the device through them.
#include "ui/Ui.h"
#include <M5Unified.h>
#include <Preferences.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "NvsLayout.h"
#include "RateConverter.h"
#include "SearchBoards.h"
#include "SearchLayout.h"
#include "SleepTimer.h"
#include "TagText.h"
#include "TextFit.h"
#include "TextFold.h"
#include "UiStrings.h"
#include "UiText.h"
#include "app/LoopStack.h"
#include "app/Psram.h"
#include "app/UiLang.h"
#include "ui/Fonts.h"
#include "ui/Gfx.h"
#include "ui/HotMem.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

namespace ui {

using uistr::S;

void Ui::printState() const {
  Serial.printf("[ui] %s; tab %s, page %s (depth %d)%s\n",
                !started_             ? "not started"
                : suspended_          ? "SUSPENDED (another screen has the display)"
                : dark_ && glancing_  ? "up, GLANCE (the track over the dark UI: nothing on it acts)"
                : dark_               ? "up, DARK (the screen is off: nothing drawn)"
                                      : "up",
                NavModel::name(nav_.tab()), pageKindName(nav_.top().kind), nav_.depth(),
                vscroll_.active() ? ", hardware scroll on" : "");
  for (int t = 0; t < NavModel::kTabs; ++t) {
    const auto tab = static_cast<NavModel::Tab>(t);
    char line[240];
    int n = snprintf(line, sizeof(line), "[ui]   %s%s:", tab == nav_.tab() ? "*" : " ", NavModel::name(tab));
    for (int l = 0; l < nav_.depth(tab) && n < static_cast<int>(sizeof(line)) - 48; ++l) {
      const NavModel::PageRef& p = nav_.at(tab, l);
      n += snprintf(line + n, sizeof(line) - n, "%s %s", l ? " >" : "", pageKindName(p.kind));
      if (p.id != NavModel::kNone) n += snprintf(line + n, sizeof(line) - n, "(%lu)", (unsigned long)p.id);
      if (p.scrollPx >= 0) n += snprintf(line + n, sizeof(line) - n, " @%ldpx", (long)p.scrollPx);
      if (p.expanded >= 0) n += snprintf(line + n, sizeof(line) - n, " open:%ld", (long)p.expanded);
    }
    Serial.println(line);
  }
  if (page_) {
    char desc[256];  // (Now Playing's with its seek bar: up to ~180)
    page_->describe(desc, sizeof(desc));
    Serial.printf("[ui] page: %s\n", desc);
  }
  if (glancing_) {
    char desc[320];  // (the glance's line too)
    glance_.describe(desc, sizeof(desc));
    Serial.printf("[ui] glance: %s\n", desc);
  }
  if (list_.attached()) {
    Serial.printf("[ui] list: %lu rows, %lu items, offset %ld px, open row %ld, %s, %lu frames, %lu rows rendered ahead\n",
                  (unsigned long)list_.layout().rows(), (unsigned long)list_.layout().itemCount(),
                  (long)list_.offset(), (long)list_.expanded(), KineticScroll::name(list_.scroll().phase()),
                  (unsigned long)list_.framesDrawn(), (unsigned long)list_.aheadRenders());
  }
  const SpiHoldStats& h = gfx::holds();
  Serial.printf("[ui] frames %lu (last busy second %.1f fps), cap %lu ms on deadlines, governor %s; bus holds %lu, "
                "mean %.2f ms, max %.2f ms\n",
                (unsigned long)frames_, fps_, (unsigned long)clock_.period(), ScrollGovernor::name(budget_.level),
                (unsigned long)h.count, h.meanUs() / 1000.0f, h.maxUs / 1000.0f);
  Serial.printf("[ui] overlays: toast %s%s%s, HUD %s, sheet %s, sleep timer sheet %s, filters %s, volume %s, "
                "jump grid %s, view tiles %s, dialog %s, coach %s, name pad %s\n",
                toast_.up() ? "\"" : "none", toast_.up() ? toast_.text() : "", toast_.up() ? "\"" : "",
                hud_.up() ? "up" : "no", sheet_.up() ? "open" : "no", sleepSheet_.up() ? "open" : "no",
                !filters_.up()                                                  ? "no"
                : filters_.owner()->filterScope() == filtergrid::Scope::Tracks ? "open (Auto DJ's)"
                                                                                 : "open (the albums')",
                volumeSheet_.up() ? (volumeSheetBt_ ? "open (headphones)" : "open (speaker)") : "no",
                jumpGrid_.up() ? "open" : "no", tiles_.up() ? "open" : "no", dialog_.up() ? "open" : "no",
                coach_.up() ? (coach_.card() == 0 ? "card 1" : "card 2") : "no",
                !names_                                      ? "no"
                : names_->what() == NamePad::For::FromPicker ? "open (the picker's item)"
                : names_->what() == NamePad::For::Rename     ? "open (a rename)"
                                                             : "open (a new playlist)");
  Serial.printf("[ui] bluetooth: link %s (try %u of %u, %s), session%s%s%s, play gate %s (%lu failed); queue marks: "
                "added since key %ld, %d failed\n",
                btPhaseName(state_.btLink.phase), (unsigned)state_.btLink.attempt, (unsigned)state_.btLink.attempts,
                state_.btLink.remembered ? "remembered" : "none remembered",
                state_.btSession.wanted() ? " wanted" : "", state_.btSession.failed() ? " failed" : "",
                state_.btSession.pairing() ? " pairing" : "", PlayGate::stateName(state_.gate),
                (unsigned long)state_.gateFailures,
                added_.pending() ? (long)added_.since() : -1L, failedKeys_.count());
  Serial.printf("[ui] language: %s (%s)%s%s\n", uistr::tag(uistr::lang()), uistr::autonym(uistr::lang()),
                uistr::hasCatalogue(uistr::lang()) ? "" : ", no catalogue yet: English's texts",
                pickerDue_ ? "; the first boot's picker is up" : "");
  if (browse_) {
    Serial.printf("[ui] the Library browses a SYNTHETIC library: %lu tracks, %lu artists, %lu albums (uil0: the card's)\n",
                  (unsigned long)browse_->trackCount(), (unsigned long)browse_->artistCount(),
                  (unsigned long)browse_->albumCount());
  }
  thumbs_.printState();
  // This runs on the loop task (the console): its stack's low-water mark
  // since the boot (the console paints the stack again before each command,
  // so FreeRTOS's own mark is the command's: app/LoopStack).
  Serial.printf("[ui] loop: %lu passes, mean %.2f ms, longest %.1f ms (snapshot %.1f, tab bar %.1f, page %.1f, "
                "status %.1f, covers %.1f at most); the longest event %s %.1f ms; counted again from now\n",
                (unsigned long)cost_.passes, cost_.passes ? cost_.passSumUs / 1000.0f / cost_.passes : 0.0f,
                cost_.passMaxUs / 1000.0f, cost_.snapshotMaxUs / 1000.0f, cost_.tabMaxUs / 1000.0f,
                cost_.pageMaxUs / 1000.0f, cost_.statusMaxUs / 1000.0f, cost_.thumbsMaxUs / 1000.0f,
                InputEvent::name(cost_.eventMaxType), cost_.eventMaxUs / 1000.0f);
  cost_ = PassCost{};
  Serial.printf("[ui] loop task stack: %lu B never used since the boot (of 8 KB)\n",
                static_cast<unsigned long>(loopstack::lowestLeft()));
}

// uiL: the languages; uiL<tag> one of them (as a tap on its row); uiL-
// the language and the tips forgotten (English now; the next boot is a
// fresh unit's: its picker, the touch check if due, the tips).
void Ui::languageCommand(const char* a) {
  if (a[0] == '-') {
    uilang::forget();
    coachSeen_ = false;
    languageChanged();
    return;
  }
  if (a[0]) {
    uistr::Lang l = uistr::Lang::En;
    if (!uistr::langOf(a, &l)) {
      Serial.printf("[ui] uiL%s: not one of the languages (uiL: the list)\n", a);
      return;
    }
    chooseLanguage(l);
    return;
  }
  for (unsigned i = 0; i < uistr::kLangs; ++i) {
    const auto l = static_cast<uistr::Lang>(i);
    Serial.printf("[ui] %s %-3s %s%s\n", l == uistr::lang() ? "*" : " ", uistr::tag(l), uistr::autonym(l),
                  uistr::hasCatalogue(l) ? "" : " (no catalogue yet: English)");
  }
}

// uiM: the Albums list's mood filter (what is set, what it holds, the last
// pass's time, the carve) and the editor; uiMa<hex> sets it (bare hex, as
// gm<hex>: an invalid q refused), uiMa0 clears it, its pass logged with its
// time as every pass is; uiMe opens the editor over the page shown, its
// taps then the scripted finger's (docs/MOOD-FILTERS.md 9.3): the Albums
// list's, or over Auto DJ's page, Auto DJ's (as Smart filters' tap: on
// a card with no mood data, its note instead). Behind the
// library update's fence the index is the build's: uiMa and uiMe say so
// and do nothing.
void Ui::filtersCommand(const char* a) {
  if ((a[0] == 'a' || a[0] == 'e') && state_.libraryFenced) {
    Serial.printf("[ui] filters: the library is updating: uiM%c does nothing (again once it's done)\n", a[0]);
    return;
  }
  if (a[0] == 'e' && !a[1]) {
    if (page_ == &autoDjPage_) {
      // Over Auto DJ's page: its editor, as Smart filters' tap opens it
      // (or its note: no mood data).
      autoDjPage_.editMoods();
      return;
    }
    libraryPage_.refreshFilter();  // (its albums, if the fence or a rebuild dropped them)
    openFilters(&libraryPage_);
    return;
  }
  if (a[0] == 'a') {
    // gm<hex>'s rules (tagtext::parse()): 1-4 hex digits, moodfilter::valid().
    tagtext::Parsed p;
    if (strlen(a + 1) <= 4) {
      char arg[8];
      snprintf(arg, sizeof(arg), "m%s", a + 1);
      p = tagtext::parse(arg);
    }
    if (p.command != tagtext::Command::Moods || p.n == tagtext::kMoodsReport) {
      Serial.printf("[ui] uiMa%s: not a filter (bare hex, the 11 bits of MOOD-FILTERS.md 5.4: uiMa127; uiMa0 "
                    "clears it)\n",
                    a + 1);
      return;
    }
    const uint16_t q = static_cast<uint16_t>(p.n);
    const bool changed = q != libraryPage_.filterWord();
    if (!libraryPage_.setFilterWord(q)) return;  // (no memory: said, and the filter as it was)
    if (filters_.up() && filters_.owner() == &libraryPage_) {
      filters_.sync();  // the editor shows it (its close reloads the list)
    } else {
      libraryPage_.onFiltersClosed(changed);  // as the editor's close: the list from its top
      // The pill's count with it, when the Albums root shows uncovered.
      if (changed && pageShowing() && page_ == &libraryPage_) libraryPage_.repaintHeader();
    }
    return;
  }
  if (a[0]) {
    Serial.println("[ui] uiM the Albums list's mood filter; uiMa<hex> set it (uiMa127), uiMa0 clear it; uiMe the "
                   "editor");
    return;
  }
  libraryPage_.printFilter();
  if (!filters_.up()) {
    Serial.println("[ui] filters: the editor is closed");
    return;
  }
  Serial.printf("[ui] filters: the editor is open (%s), filter 0x%03X%s\n",
                filters_.owner() == &libraryPage_ ? "the albums'" : "Auto DJ's",
                static_cast<unsigned>(filters_.word()), filters_.changed() ? ", changed since it opened" : "");
}

// uiBv: the sprites' fast text path (Fonts::drawFast()) against M5GFX's
// drawString(): lines drawn both ways into two sprites whose memory is then
// compared, byte for byte. The library's names (every `step`-th artist,
// album and track title; 0: every artist and album, every 8th track), each
// in a variant picked by its number (font, alignment, place, room,
// colours), and a few made-up lines in every font and alignment.
void Ui::verifyText(int step) {
  M5Canvas a, b;
  constexpr int kTw = 320, kTh = 40;
  a.setPsram(true);
  b.setPsram(true);
  a.setColorDepth(16);
  b.setColorDepth(16);
  if (!a.createSprite(kTw, kTh) || !b.createSprite(kTw, kTh)) {
    Serial.println("[ui] text check: no memory for two sprites");
    return;
  }
  const bool was = Fonts::fast();
  Fonts::setFast(true);
  Fonts& f = Fonts::instance();
  constexpr uint16_t kCanvas = 0x780F;
  a.fillSprite(kCanvas);
  b.fillSprite(kCanvas);
  struct Pair {
    uint16_t fg, bg;
  };
  static const Pair kPairs[] = {{col::TXT, col::BG},        {col::DIM, col::ROW_SEL},       {col::DARK, accent::Library},
                                {accent::Queue, col::CARD}, {col::FAINT, col::SELECTED},    {col::TXT, kCanvas}};
  static const Font kFonts[] = {Font::Body, Font::Small, Font::Bold, Font::Title};
  static const Fonts::Align kAligns[] = {Fonts::Align::Left, Fonts::Align::Centre, Fonts::Align::Right};
  // x, y, maxW: in a row; cut short; at the edges and past them.
  struct Place {
    int16_t x, y, maxW;
  };
  static const Place kPlaces[] = {{50, 13, 234},  {50, 31, 234}, {160, 20, 120}, {8, 20, 60},   {300, 20, 1000},
                                  {-9, 20, 400},  {160, 2, 300}, {160, 38, 300}, {318, 20, 90}, {1, 20, 319}};
  uint32_t lines = 0, bad = 0, fastUs = 0, slowUs = 0, notFast = 0;
  auto one = [&](const char* text, size_t len, unsigned variant, bool all) {
    const int nf = all ? 4 : 1, na = all ? 3 : 1;
    for (int fi = 0; fi < nf; ++fi) {
      for (int ai = 0; ai < na; ++ai) {
        const Font font = all ? kFonts[fi] : kFonts[variant % 4];
        const Fonts::Align align = all ? kAligns[ai] : kAligns[(variant / 4) % 3];
        const Place& pl = kPlaces[(variant / 12 + fi + ai) % (sizeof(kPlaces) / sizeof(kPlaces[0]))];
        const Pair& pr = kPairs[(variant / 5 + fi) % (sizeof(kPairs) / sizeof(kPairs[0]))];
        // A clip rectangle now and then: the keys page draws text into the
        // strip under one (SearchPage::drawHeader(x0, x1), drawRegion(),
        // drawFace()). (Both paths are compared: a fault they share, a glyph
        // wholly outside the clip leaving its cell unfilled, passes here.)
        const bool clip = variant % 7 == 3;
        if (clip) {
          a.setClipRect(40, 6, 200, 26);
          b.setClipRect(40, 6, 200, 26);
        }
        uint32_t t = micros();
        const int wa = f.draw(static_cast<lgfx::LovyanGFX&>(a), font, text, len, pl.x, pl.y, pl.maxW, pr.fg, pr.bg, align);
        slowUs += micros() - t;
        const uint32_t before = Fonts::fastLines();
        t = micros();
        const int wb = f.draw(b, font, text, len, pl.x, pl.y, pl.maxW, pr.fg, pr.bg, align);
        fastUs += micros() - t;
        if (Fonts::fastLines() == before) ++notFast;
        if (clip) {
          a.clearClipRect();
          b.clearClipRect();
        }
        ++lines;
        const auto* pa = static_cast<const uint16_t*>(a.getBuffer());
        const auto* pb = static_cast<const uint16_t*>(b.getBuffer());
        if (wa == wb && memcmp(pa, pb, kTw * kTh * 2) == 0) continue;
        ++bad;
        int at = 0;
        while (at < kTw * kTh && pa[at] == pb[at]) ++at;
        if (bad <= 12) {
          Serial.printf("[ui] text check: DIFFERENT: \"%.*s\" font %d align %d at %d,%d room %d%s: widths %d / %d, first "
                        "pixel %d,%d: %04X / %04X\n",
                        static_cast<int>(len), text, static_cast<int>(font), static_cast<int>(align), pl.x, pl.y,
                        pl.maxW, clip ? " clipped" : "", wa, wb, at % kTw, at / kTw, at < kTw * kTh ? pa[at] : 0,
                        at < kTw * kTh ? pb[at] : 0);
        }
        memcpy(b.getBuffer(), a.getBuffer(), kTw * kTh * 2);  // level again
      }
    }
  };
  static const char* const kMade[] = {
      "jam jar",          "The quick brown fox jumps over the lazy dog",
      "!\"#$%&'()*+,-./0123456789:;<=>?@",                 "ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_`",
      "abcdefghijklmnopqrstuvwxyz{|}~",                    "  two  spaces  ",
      "\xC3\x89milie Simon, V\xC3\xA9g\xC3\xA9tal",        "T\xE2\x80\x90Pain \xE2\x80\x99 \xE2\x80\xA6",
      "\xC3\x85\xC3\x84\xC3\x96\xC3\x9C\xC3\x91\xC3\x87 \xC3\xA5\xC3\xA4\xC3\xB6\xC3\xBC\xC3\xB1\xC3\xA7",
      "\xD0\x9C\xD1\x83\xD0\xB7\xD1\x8B\xD0\xBA\xD0\xB0",                                  // Cyrillic
      "\xCE\x91\xCE\xB8\xCE\xAE\xCE\xBD\xCE\xB1",                                           // Greek
      "f",                "W",              " ",              "06",          "3 albums \xC2\xB7 41 tracks",
      "jjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjj",
      "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E mixed",                                          // the store's (never fast)
  };
  unsigned v = 0;
  for (const char* m : kMade) {
    for (unsigned k = 0; k < 10; ++k) one(m, strlen(m), v++ * 12 + k * 12, true);
  }
  const uint32_t made = lines;
  if (const LibraryIndex* i = browseIndex(); i && i->ready()) {
    const uint32_t st = step > 0 ? static_cast<uint32_t>(step) : 1;
    for (uint32_t k = 0; k < i->artistCount(); k += st) {
      const char* n = i->artistName(k);
      one(n, strlen(n), v++, false);
      if ((k & 63) == 0) delay(1);
    }
    for (uint32_t k = 0; k < i->albumCount(); k += st) {
      const char* n = i->albumName(k);
      one(n, strlen(n), v++, false);
      if ((k & 63) == 0) delay(1);
    }
    for (uint32_t k = 0; k < i->trackCount(); k += step > 0 ? st : 8) {
      uint8_t len = 0;
      const char* n = i->trackTitle(k, &len);
      one(n, len, v++, false);
      if ((k & 63) == 0) delay(1);
    }
  }
  Fonts::setFast(was);
  Serial.printf("[ui] text check: %lu lines drawn both ways (%lu made up, the rest the library's names), %lu "
                "DIFFERENT; %lu not the fast path's (a glyph from the store); M5GFX %lu us a line, the fast path %lu "
                "us\n",
                (unsigned long)lines, (unsigned long)made, (unsigned long)bad, (unsigned long)notFast,
                lines ? (unsigned long)(slowUs / lines) : 0UL, lines ? (unsigned long)(fastUs / lines) : 0UL);
}

void Ui::command(const char* a) {
  if (!a || !a[0]) {
    printState();
    return;
  }
  // A bare uiS reads the stats pages as they are, a dark screen left dark
  // (D17: the dark's release and 0-row page are what the runs read), and
  // suspended or not started too (it says so); its other forms wake it.
  if (a[0] == 'S' && !a[1]) {
    statsPrint();
    return;
  }
  // So does a bare uiQ, the search's state, and a bare uiY, the playlists'.
  if (a[0] == 'Q' && !a[1]) {
    searchCommand("");
    return;
  }
  if (a[0] == 'Y' && !a[1]) {
    playlistsCommand("");
    return;
  }
  if (!started_ || suspended_) {
    Serial.println("[ui] not on screen now");
    return;
  }
  if (dark_) host_.wakeScreen("console ui");  // drawn again on the wake
  if (a[0] >= '0' && a[0] <= '4' && !a[1]) {
    tapTab(static_cast<NavModel::Tab>(a[0] - '0'));  // as a tap on that tab (again: to its root)
  } else if (a[0] == 'B') {
    // uiB: the list's bench (what a frame is made of); uiBv[step]: the
    // sprites' fast text against M5GFX's, pixel for pixel; uiBf0 / uiBf1:
    // that fast path off / on (uiB's rows and uiBv's times then compare).
    if (a[1] == 'f') {
      if (a[2] == '0' || a[2] == '1') Fonts::setFast(a[2] == '1');
      Serial.printf("[ui] sprites' text: %s\n", Fonts::fast() ? "straight into their memory (the fast path)"
                                                               : "by M5GFX (uiBf0: until uiBf1 or a restart)");
      list_.refreshAll();
    } else if (a[1] == 'v') {
      verifyText(atoi(a + 2));
    } else if (list_.attached()) {
      list_.bench();
    } else {
      Serial.println("[ui] bench: no list page up (ui1, ui2 or ui4 first)");
    }
    return;
  } else if (a[0] == 'v') {
    // uiv: the panel's scan; uiv0 / uiv1: a moving list's frames ignore /
    // follow it (to compare by eye); uiv!: timed again.
    if (a[1] == '0' || a[1] == '1') list_.setScanSync(a[1] == '1');
    if (a[1] == '!') scan_.calibrate();
    scan_.print();
    hotmem::print();
    Serial.printf("[ui] list frames: %s; a pushed line %lu us, a row %lu us (as the last ones took)\n",
                  !scan_.ok()          ? "on the frame clock (the scan can't be read)"
                  : list_.scanSync()   ? "on the panel's scan"
                                       : "on the frame clock (uiv0)",
                  (unsigned long)list_.lineUs(), (unsigned long)list_.rowUs());
    return;
  } else if (a[0] == 'w') {
    // uiw: the pictures put in place since the last uiw (ui/PanelScan's
    // Whole: a list row drawn again where it shows, Now Playing's seek bar
    // and cover); uiw0 / uiw1: put as before / whole, to compare the two.
    if (a[1] == '0' || a[1] == '1') scan_.setWhole(a[1] == '1');
    const PanelScan::WholeStats w = scan_.takeWhole();
    Serial.printf("[ui] pictures in place: %s; since the last uiw %u: %u at once under a list that moved; of the "
                  "other %u, the scan came on the line being written of %u (shown half written for a refresh); %u "
                  "of them all cut into (over twice their time on the bus)\n",
                  !scan_.ok()        ? "as they come (the scan can't be read)"
                  : scan_.wholeOn()  ? "whole (on the panel's scan, in one hold above the decoder)"
                                     : "as before (uiw0)",
                  (unsigned)w.pictures, (unsigned)w.atOnce, (unsigned)(w.pictures - w.atOnce), (unsigned)w.met,
                  (unsigned)w.cut);
    return;
  } else if (a[0] == 'k') {
    // uik0 / uik1: a list that moves, by itself or under a finger, as
    // before (its passes below the decoder between two holds) / away after
    // its hold and above the decoder from its waking to the next, for the
    // whole of a finger's gesture too (lib/core ListFrames, "between two
    // holds" and "the whole of a finger's gesture"), to compare the two.
    if (a[1] == '0' || a[1] == '1') scan_.setKeep(a[1] == '1');
    if (!scan_.ok()) {
      Serial.println("[ui] a moving list between two holds: as it comes (the scan can't be read)");
    } else if (scan_.keepOn()) {
      Serial.printf("[ui] a moving list between two holds: away after its hold, then above the decoder to the next, and for the "
                    "whole of a finger's gesture (while a track plays and its ring holds %lu ms or more)\n",
                    (unsigned long)listframes::kKeepRingMs);
    } else {
      Serial.println("[ui] a moving list between two holds: as before (uik0): its passes below the decoder");
    }
    return;
  } else if (a[0] == 'f') {
    // uif<ms>: the frame clock's period for a moving list (uif: as it is by itself).
    forcedFrameMs_ = static_cast<uint32_t>(atoi(a + 1));
    Serial.printf("[ui] frame clock: %lu ms a frame while a list moves%s\n", (unsigned long)listFrameMs(),
                  forcedFrameMs_ ? " (uif: as it is by itself)" : "");
    return;
  } else if (a[0] == 'b') {
    back();
  } else if (a[0] == 'c') {
    showCoach();
  } else if (a[0] == 'L') {
    languageCommand(a + 1);
    return;
  } else if (a[0] == 'P') {
    // The first boot's picker, now (no touch check or tips after it).
    closeModal(true);
    if (coach_.up()) coach_.close();
    if (page_) page_->leave();
    page_ = nullptr;
    pickerDue_ = true;
    pickerNav();
    showTop();
  } else if (a[0] == 'T') {
    thumbs_.redecode();
    list_.refreshAll();  // the rows on screen ask again
  } else if (a[0] == 'M') {
    filtersCommand(a + 1);
    return;
  } else if (a[0] == 'S') {
    statsCommand(a + 1);
    return;
  } else if (a[0] == 'O') {
    outputCommand(a[1]);
    return;
  } else if (a[0] == 'J') {
    // uiJ: Auto DJ's page over Now Playing, as the "..." menu's Auto DJ row
    // opens it (no finger on a sheet); the tab at its root first, so Back
    // goes where it does.
    showTab(NavModel::Tab::NowPlaying);
    toRoot();
    push(ref(PageKind::AutoDj));
    Serial.println("[ui] uiJ: Auto DJ's page shown over Now Playing");
    return;
  } else if (a[0] == 'Q') {
    searchCommand(a + 1);
    return;
  } else if (a[0] == 'Y') {
    // A playlist page's edit mode's forms first (uiYe…), then the playlist
    // picker's (uiYp…, uiYx, uiYu, uiYt), then the rest of the playlists'
    // (and their help).
    if (!playlistEditCommand(a + 1) && !playlistPickCommand(a + 1)) playlistsCommand(a + 1);
    return;
  } else {
    Serial.println("[ui] ui: the navigation state; ui0-ui4 tap a tab (0 Now Playing, 1 Library, 2 Queue, 3 Dance, "
                   "4 Output); uib back; uic the coach cards; uiL<tag> the language (uiL the list, uiL- forget it and "
                   "the tips: the next boot is a fresh unit's); uiP the first boot's language picker; uiT the covers "
                   "decoded again (timings); uil<n> the Library browses a synthetic library of n tracks (uil0: the "
                   "card's); uit/uih/uis/uid/uip a scripted finger; uiM the Albums list's mood filter (uiMa<hex> set "
                   "it, uiMa0 clear it, uiMe the editor); uiv the panel's scan and the list's frames (uiv0 / uiv1 "
                   "ignore / follow it, uiv! time it again), uif<ms> the frame clock's period; uiw the pictures put in "
                   "place (uiw0 / uiw1 as before / whole on the scan); uik0 / uik1 a moving list's passes below the decoder "
                   "as before / above it between two holds and under a finger; uiB the list's bench, "
                   "uiBv the sprites' text checked against M5GFX's, uiBf0 / uiBf1 their fast text off / on; uiS the "
                   "listening stats' pages (no wake: a dark screen stays dark), uiSh their hub (as the view tiles' "
                   "Stats; the push's ms), uiS<shelf>[w] a shelf over it (0-4: Most played, its window w 0-2, New "
                   "finds, Old favourites, Not played yet, Recently played), uiSw Last 7 days over it, uiSx<n> a "
                   "made-up stats view, look only (1-9; uiSx0 the card's own; uiSx the list); uiO<p/e/l/a/d> a page "
                   "of the Output tab over its root, as its row's tap opens it (p Pair: its search starts, e "
                   "Equalizer, l Language, a About, d About's Device info); uiJ Auto DJ's page over Now Playing, "
                   "as the \"...\" menu's row opens it; uiQ the Library's search (no wake), uiQk<keys> "
                   "its keys pressed as taps press them (a-z, the phone's 2-9 too, _ the space, < delete; each key's "
                   "work done at once), uiQr its results, uiQ- the query cleared, uiQb<query> a bench of each "
                   "prefix's work (nothing drawn), uiQm<0-3> the search keys (uiQm: which); uiY the playlists (no "
                   "wake), uiYv the Playlists view (as its tile), uiY<8 hex> a playlist's page, uiYn the name pad for "
                   "a new playlist, uiYq the playlist picker for the whole queue (as More... > Save as a "
                   "playlist...), uiYt the playing track to a playlist (as Now Playing's Add to playlist...), uiYp "
                   "the picker's rows, uiYp<8 hex> pick that one, uiYpn its New playlist (the name pad), uiYx its X, "
                   "uiYu the toast's Undo (a playlist change's), uiYk<keys> the name pad's keys (a-z, _ the space, < "
                   "delete, ! empties it: delete's hold), uiYs its Save, uiYc its back key; on a playlist's page: uiYe "
                   "the Edit pill (or edit mode's X), uiYe<a>[-<b>] tick rows, uiYea All/None, uiYer Remove, "
                   "uiYeu/uiYed up/down, uiYem the More sheet, uiYemr Rename... (the pad; uiYk, uiYk! empties it, "
                   "uiYs, uiYc), uiYemd Delete playlist... (the dialog), uiYemd1/uiYemd0 its Delete/Cancel");
    return;
  }
  printState();
}

// uiO<p|e|l|a|d>: a page of the Output tab over its root, as a tap on its
// row opens it (no finger on a list of settings): Pair (its search starts,
// as a tap's; leaving the page stops it), Equalizer, Language, About, and
// About's Device info (over About, so Back goes where it does). Auto DJ's
// page is uiJ's (over Now Playing; uiOj until 0.16.0).
void Ui::outputCommand(char which) {
  PageKind kinds[2] = {PageKind::None, PageKind::None};
  switch (which) {
    case 'p': kinds[0] = PageKind::Pair; break;
    case 'e': kinds[0] = PageKind::Eq; break;
    case 'l': kinds[0] = PageKind::Language; break;
    case 'a': kinds[0] = PageKind::About; break;
    case 'd':
      kinds[0] = PageKind::About;
      kinds[1] = PageKind::DeviceInfo;
      break;
    default:
      Serial.println("[ui] uiO<p|e|l|a|d>: a page of the Output tab over its root (Pair, Equalizer, Language, "
                     "About, Device info; uiJ Auto DJ's page, over Now Playing)");
      return;
  }
  showTab(NavModel::Tab::Output);
  toRoot();
  for (const PageKind k : kinds) {
    if (k != PageKind::None) push(ref(k));
  }
  Serial.printf("[ui] uiO%c: %s shown over the Output tab's root\n", which, pageKindName(nav_.top().kind));
}

// ---- the Library's search, on the console ----

bool Ui::searchKeysUp() {
  if (page_ == &searchPage_) {
    // (Under a dialog a finger's taps are the dialog's: the console's
    // too, and nothing is drawn over it. Closing it here would answer it.)
    if (modalUp()) {
      Serial.println("[ui] uiQ: refused: a dialog or a sheet is up over the keys");
      return false;
    }
    return true;
  }
  return openSearch() && page_ == &searchPage_;
}

// uiQ: the state; uiQk<keys>: each pressed as a tap presses it (a-z in any
// case, on the phone's keys the key of each letter, its digit too; '_' the
// space: the console's line loses a trailing space; '<' delete), its work
// done at once and logged ("[ui] search: "gla" 10 (2 artists, 3 albums, 5
// songs) live abcz_< in 3.2 ms"), a dead key refused and said; uiQr: the
// results (refused with no query); uiQ-: the query cleared; uiQb<query>:
// the bench; uiQm<n>: the search keys (Output > Search keys, saved: 0 the
// letters, 1 the phone's, 2 the smart keys, 3 QWERTY; an open search
// closes), uiQm alone says which. Each of k, r, - and b brings the keys up
// first (back to them, or pushed: openSearch()), and gives back first a
// boost a moving list kept for its next frame (ui/PanelScan: keep()):
// their work runs at once, in this pass, and runs below the decoder. In
// the dark (Ui::command() asked for the wake) nothing reaches the panel:
// the page is drawn at the wake.
void Ui::searchCommand(const char* a) {
  librarysearch::Search& s = searchPage_.engine();
  if (!a[0]) {
    const LibraryIndex* i = started_ ? browseIndex() : nullptr;
    Serial.printf("[ui] search: %s; over %s%s\n", s.isOpen() ? "open" : "closed",
                  browse_ ? "a SYNTHETIC library" : "the card's library",
                  !s.isOpen()          ? ""
                  : i && s.over(*i)    ? ""
                                       : " (NOT the index browsed now)");
    if (i && i->ready()) {
      Serial.printf("[ui] search:   the index: %lu artists, %lu albums, %lu tracks; search available: %s\n",
                    static_cast<unsigned long>(i->artistCount()), static_cast<unsigned long>(i->albumCount()),
                    static_cast<unsigned long>(i->trackCount()), searchAvailable() ? "yes" : "no (the fence)");
    }
    searchPage_.print();
    return;
  }
  // (A console line comes before the pass's Ui::loop, so a list that kept
  // the boost at the last pass's frame still holds it here: given back, the
  // decoder runs on beside this work, uiQb's 2 s and more; that list's next
  // hold raises it again.)
  if (a[0] == 'k' || a[0] == 'r' || a[0] == '-' || a[0] == 'b') scan_.lower();
  const char* drawn = dark_ ? " (in the dark: drawn at the wake)" : "";
  switch (a[0]) {
    case 'k': {
      if (!searchKeysUp()) return;
      searchPage_.finish(true);  // (the precompute, or what a tap left)
      const bool phone = s.phone();
      for (const char* p = a + 1; *p; ++p) {
        const char c = *p >= 'A' && *p <= 'Z' ? static_cast<char>(*p - 'A' + 'a') : *p == '_' ? ' ' : *p;
        const int key = c == '<'   ? searchlayout::kDeleteKey
                        : c == ' ' ? searchlayout::kSpaceKey
                        : phone && searchlayout::groupKey(c) >= 0 ? searchlayout::groupKey(c)
                                                                  : searchPage_.keyFor(c);
        if (key < 0) {
          Serial.printf("[ui] uiQk: '%c' is no key (a-z%s, _ the space, < delete)\n", *p,
                        phone ? ", 2-9 on the phone's keys" : "");
          continue;
        }
        if (!searchPage_.press(key)) continue;  // (a dead key: refused, said)
        // (A key's work done now, its line logged: the query, what it found,
        // its time; one with no work was applied, logged and drawn by press().)
        if (searchPage_.animating()) searchPage_.finish(true);
      }
      if (drawn[0]) Serial.printf("[ui] uiQk%s\n", drawn);
      return;
    }
    case 'r':
      if (!s.isOpen() || !s.length()) {
        Serial.println("[ui] uiQr: refused: no query (uiQk<keys> first)");
        return;
      }
      if (!searchKeysUp()) return;
      openSearchResults();
      if (drawn[0]) Serial.printf("[ui] uiQr%s\n", drawn);
      return;
    case '-':
      if (!searchKeysUp()) return;
      searchPage_.clearQuery(true);
      return;
    case 'b':
      searchBench(a + 1);
      return;
    case 'm': {
      const uint8_t was = searchKeys();
      if (a[1] >= '0' && a[1] < '0' + searchboards::kBoards && !a[2]) {
        setSearchKeys(static_cast<uint8_t>(a[1] - '0'), true);
      } else if (a[1]) {
        Serial.printf("[ui] uiQm: '%s' is no board (0-%d)\n", a + 1, searchboards::kBoards - 1);
      }
      Serial.printf("[ui] uiQm: the search keys: %s (uiQm0 Letters, uiQm1 Phone, uiQm2 Smart, uiQm3 QWERTY)%s\n",
                    searchboards::name(searchKeys()), searchKeys() != was ? drawn : "");
      return;
    }
    default:
      Serial.println("[ui] uiQ: the Library's search (no wake); uiQk<keys> its keys pressed as taps press them (a-z, "
                     "the phone's 2-9 too, _ the space, < delete); uiQr its results; uiQ- the query cleared; "
                     "uiQb<query> a bench of each prefix's work, nothing drawn; uiQm<0-3> the search keys");
      return;
  }
}

// uiQb<query>: for each prefix of the query, the work its last key costs,
// 5 times (the least, the mean and the most, in us; nothing drawn; the
// CPU's clock with them): the query typed once from "", a key at a time,
// and each key then erased (untimed) and typed again, which works from its
// prefix's own relaxed set as the tap after it does. It stops at a dead key,
// and before the next prefix once it has held the loop task 2 s, counted
// from the command (the way in and a fold still to finish with it; the
// prefix under way and the query typed back come on top). Said: the decoder
// runs on (searchCommand() gave a kept boost back), but the player's track
// ends, Bluetooth's and the card's servicing and the UI wait for it. The
// query the page had is typed back after.
void Ui::searchBench(const char* query) {
  const uint32_t startMs = millis();
  if (!searchKeysUp()) return;
  librarysearch::Search& s = searchPage_.engine();
  searchPage_.finish(true);
  // (On the phone's keys a letter is typed as its key's digit, a digit as
  // it is: the engine takes the keys it types with.)
  const bool phone = s.phone();
  char q[librarysearch::kMaxQuery + 1];
  int n = 0;
  for (const char* p = query; *p && n < librarysearch::kMaxQuery; ++p) {
    char c = *p >= 'A' && *p <= 'Z' ? static_cast<char>(*p - 'A' + 'a') : *p == '_' ? ' ' : *p;
    if (phone && c >= 'a' && c <= 'z') c = searchlayout::groupDigit(searchPage_.keyFor(c));
    if (phone ? (c < '2' || c > '9') && c != ' ' : (c < 'a' || c > 'z') && c != ' ') {
      Serial.printf("[ui] uiQb: '%c' is no key (a-z%s, _ the space)\n", *p, phone ? ", 2-9" : "");
      return;
    }
    q[n++] = c;
  }
  q[n] = 0;
  if (!n) {
    Serial.printf("[ui] uiQb<query>: a query to bench (a-z%s, _ the space)\n", phone ? ", 2-9" : "");
    return;
  }
  char was[librarysearch::kMaxQuery + 1];
  uistr::copy(was, sizeof(was), s.query());
  auto finishWork = [&s]() {
    while (s.busy()) s.step(4096);
  };
  constexpr int kRuns = 5;
  constexpr uint32_t kBenchMs = 2000;  // no prefix begun once the loop was held this long
  Serial.printf("[ui] uiQb \"%s\": each prefix's last key and its work, %d times (erased and typed again); the CPU at "
                "%u MHz\n",
                q, kRuns, static_cast<unsigned>(state_.cpuRunMhz));
  s.clear();
  finishWork();
  for (int len = 1; len <= n; ++len) {
    const char key = q[len - 1];
    if (!s.type(key)) {
      Serial.printf("[ui] uiQb: \"%.*s\": '%c' is dead there (nothing would be found): the bench stops\n", len - 1, q,
                    key == ' ' ? '_' : key);
      break;
    }
    finishWork();
    uint32_t least = UINT32_MAX, most = 0;
    uint64_t sum = 0;
    int runs = 0;
    for (; runs < kRuns; ++runs) {
      if (!s.erase()) break;
      finishWork();
      const uint32_t t0 = micros();
      if (!s.type(key)) break;  // (it was live there a moment ago: never)
      finishWork();
      const uint32_t us = micros() - t0;
      least = std::min(least, us);
      most = std::max(most, us);
      sum += us;
    }
    if (runs < kRuns || s.length() != len) {
      Serial.printf("[ui] uiQb: \"%.*s\": its key couldn't be typed again (run %d): the bench stops\n", len, q,
                    runs + 1);
      break;
    }
    Serial.printf("[ui] uiQb: \"%.*s\" %lu found (%lu items, %lu names): least %lu, mean %lu, most %lu us\n", len, q,
                  static_cast<unsigned long>(s.count()), static_cast<unsigned long>(s.lastItems()),
                  static_cast<unsigned long>(s.lastNames()), static_cast<unsigned long>(least),
                  static_cast<unsigned long>(sum / kRuns), static_cast<unsigned long>(most));
    if (len < n && millis() - startMs >= kBenchMs) {
      Serial.printf("[ui] uiQb: stopped after \"%.*s\": the loop held %lu ms (no prefix begun past %lu)\n", len, q,
                    static_cast<unsigned long>(millis() - startMs), static_cast<unsigned long>(kBenchMs));
      break;
    }
  }
  // The query as it was (its keys were live once: they are again): erased
  // back to what the two share, the rest typed; the page drawn as it now is.
  int common = 0;
  while (common < s.length() && was[common] && s.query()[common] == was[common]) ++common;
  while (s.length() > common && s.erase()) finishWork();
  if (s.length() == common) {
    for (const char* p = was + common; *p; ++p) {
      if (!s.type(*p)) break;
      finishWork();
    }
  }
  searchPage_.finish(true);
  Serial.printf("[ui] uiQb: the query back to \"%s\" (the bench held the loop %lu ms)\n", s.query(),
                static_cast<unsigned long>(millis() - startMs));
}

// ---- the listening stats' pages: uiS (docs/LISTENING-STATS.md 9.7) ----

void Ui::statsPrint() {
  statsview::Lifetime l;
  statsLifetime(l);
  statsview::PhaseInfo p;
  statsPhase(p);
  statsview::PhaseInfo hostPhase;
  host_.statsPhase(hostPhase);
  const statsvisit::Snapshot* s = statsSnapshot();
  const statsvisit::Snapshot* hs = host_.statsSnapshot();
  Serial.printf("[ui] stats: %s; the held condition %s (the edge as last evaluated: %s); state %s%s, counting days "
                "%lu; phase %s%s (why 0x%02X, outcome %s), version %u; snapshot %s%s\n",
                !started_ ? "the UI not started" : suspended_ ? "the UI SUSPENDED" : dark_ ? "DARK" : "lit",
                statsview::onStatsPages(nav_, dark_, suspended_, browse_ != nullptr) ? "true" : "false",
                statsHeld_ ? "held" : "not held", statsview::stateName(statsview::stateOf(l)),
                statsView_ ? " (a made-up view's)" : "", static_cast<unsigned long>(l.countingDays),
                statsvisit::phaseName(p.phase),
                statsView_                    ? " (the view's)"
                : hostPhase.phase != p.phase  ? " (the host's Idle: the held condition rose with the card out)"
                                              : "",
                static_cast<unsigned>(p.why),
                statsvisit::outcomeName(p.outcome), static_cast<unsigned>(p.version),
                s                                                     ? "served"
                : hs && statsView_ && !hs->madeUp()                   ? "held, a real one, not read under the view"
                : hs && !statsView_ && hs->madeUp()                   ? "held, a made-up one, not read with no view"
                : hs                                                  ? "served, not over the live index (D6: not read)"
                                                                      : "none served",
                s && s->madeUp() ? " (made up: look only)" : "");
  if (statsView_) {
    Serial.printf("[ui] stats:   made-up view %u (%s), look only (uiSx0 ends it): the host's own phase %s (outcome "
                  "%s), version %u\n",
                  static_cast<unsigned>(statsView_), statsview::madeUpName(statsView_),
                  statsvisit::phaseName(hostPhase.phase), statsvisit::outcomeName(hostPhase.outcome),
                  static_cast<unsigned>(hostPhase.version));
  }
  if (!started_ || suspended_) return;
  if (page_ == &statsPage_) {
    statsPage_.printStats();
    return;
  }
  if (page_ != &libraryPage_) {
    Serial.printf("[ui] stats: the page shown: %s (tab %s)\n", pageKindName(nav_.top().kind), NavModel::name(nav_.tab()));
    return;
  }
  libraryPage_.printStats();  // ("not a stats page", and whether the Stats tile opens the hub)
}

void Ui::statsCommand(const char* a) {
  // The console's wake (Ui::command()'s host_.wakeScreen()) only asks
  // ScreenControl, whose later step runs setDark(false): a push from here on
  // a dark screen draws nothing and makes no rise (the held condition needs
  // the light), so its line says so rather than timing a frame drawn. The
  // wake draws the page and its rise asks (S3b's review, finding 14).
  const bool inDark = dark_;
  const char* drawn = inDark ? "pushed in the dark: drawn and asked at the wake" : "its first frame drawn";
  if (a[0] == 'x') {
    uint8_t n = 0;
    if (statsview::madeUpArg(a, &n)) {
      statsMadeUpCommand(n);
      return;
    }
    Serial.printf("[ui] uiSx<n>: a made-up stats view, look only (9.3): 0 the card's own, 1 a full card, 2 nothing "
                  "played, 3 no clock, 4 day 5 of counting, 5 folding, 6 no card, 7 waiting, 8 no room, 9 unread; on "
                  "now: %u (%s)\n",
                  static_cast<unsigned>(statsView_), statsview::madeUpName(statsView_));
    return;
  }
  if (a[0] == 'h' && !a[1]) {
    // uiSh: the hub, as the view tiles' Stats pushes it (from the Library
    // root); from elsewhere the Library tab shown on the root's view with the
    // hub above it (Now Playing's jump's way: showLibrary()).
    statsview::Lifetime l;
    statsLifetime(l);
    const LibraryIndex* i = library_.index();
    if (!statsview::hubReachable(l, i && i->ready(), browse_ != nullptr)) {
      Serial.printf("[ui] uiSh: the hub isn't reachable now (%s)\n",
                    browse_                      ? "the Library browses a synthetic library: uil0 first"
                    : !i || !i->ready()          ? "no index: the library is updating"
                                                 : "the stats are off this session");
      return;
    }
    const NavModel::PageRef hub = ref(PageKind::StatsHub, 0);
    const bool atRoot = nav_.tab() == NavModel::Tab::Library && nav_.depth() == 1;
    // (The root's view kept: the stats aren't Artists' since the view tiles.)
    const LibrarySegment view = libraryRootView();
    const uint32_t t0 = micros();
    if (atRoot) {
      push(hub);
    } else {
      showLibrary(view, &hub, 1);
    }
    Serial.printf("[ui] uiSh: the hub %s in %.1f ms (%s)\n",
                  atRoot ? "pushed from the Library root" : "shown over the Library root",
                  (micros() - t0) / 1000.0f, drawn);
    return;
  }
  if (a[0] == 'w' && !a[1]) {
    // uiSw: Last 7 days, as the hub's row 1 pushes it (from the hub shown);
    // from elsewhere the Library tab on the root's view with the hub and Week
    // above it (showLibrary()), so Back reaches the hub. Refused as uiSh is. With
    // no clock the hub's row 1 is the status row, so no touch reaches Week:
    // pushed anyway, it shows its no-clock look ("Needs dates", as a shelf
    // reached shut does: S5's departure 7), and the line says so.
    statsview::Lifetime l;
    statsLifetime(l);
    const LibraryIndex* i = library_.index();
    if (!statsview::hubReachable(l, i && i->ready(), browse_ != nullptr)) {
      Serial.printf("[ui] uiSw: Last 7 days isn't reachable now (%s)\n",
                    browse_                      ? "the Library browses a synthetic library: uil0 first"
                    : !i || !i->ready()          ? "no index: the library is updating"
                                                 : "the stats are off this session");
      return;
    }
    const NavModel::PageRef pages[2] = {ref(PageKind::StatsHub, 0), ref(PageKind::StatsWeek, 0)};
    const bool atHub = nav_.tab() == NavModel::Tab::Library && nav_.depth() == 2 &&
                       nav_.top().kind == static_cast<uint8_t>(PageKind::StatsHub);
    const uint32_t t0 = micros();
    if (atHub) {
      push(pages[1]);
    } else {
      showLibrary(libraryRootView(), pages, 2);
    }
    Serial.printf("[ui] uiSw: Last 7 days %s in %.1f ms (%s)%s\n",
                  atHub ? "pushed from the hub" : "shown over the hub", (micros() - t0) / 1000.0f,
                  inDark ? drawn : "its header and body drawn",
                  l.dated ? "" : "; no clock: the hub's row 1 is the status row, so no touch reaches it");
    return;
  }
  statsview::Shelf shelf = statsview::Shelf::MostPlayed;
  uint8_t window = statsvisit::kAllTime;
  bool windowGiven = false;
  if (statsview::shelfArg(a, &shelf, &window, &windowGiven)) {
    // uiS<shelf>[w]: a shelf, as the hub's row pushes it (from the hub
    // shown); from elsewhere the Library tab on the root's view with the hub
    // and the shelf above it (showLibrary()), so Back reaches the hub. Most
    // played on its window, else the snapshot's (the hub's push: D7).
    statsview::Lifetime l;
    statsLifetime(l);
    const LibraryIndex* i = library_.index();
    if (!statsview::hubReachable(l, i && i->ready(), browse_ != nullptr)) {
      Serial.printf("[ui] uiS%s: the shelf isn't reachable now (%s)\n", a,
                    browse_                      ? "the Library browses a synthetic library: uil0 first"
                    : !i || !i->ready()          ? "no index: the library is updating"
                                                 : "the stats are off this session");
      return;
    }
    if (!windowGiven) {
      const statsvisit::Snapshot* s = statsSnapshot();
      window = s ? s->window() : statsvisit::kAllTime;
    }
    const NavModel::PageRef pages[2] = {ref(PageKind::StatsHub, 0),
                                        ref(PageKind::StatsShelf, statsview::shelfId(shelf, window))};
    const bool atHub = nav_.tab() == NavModel::Tab::Library && nav_.depth() == 2 &&
                       nav_.top().kind == static_cast<uint8_t>(PageKind::StatsHub);
    const uint32_t t0 = micros();
    if (atHub) {
      push(pages[1]);
    } else {
      showLibrary(libraryRootView(), pages, 2);
    }
    Serial.printf("[ui] uiS%s: %s %lu %s in %.1f ms (%s)\n", a, pageKindName(pages[1].kind),
                  static_cast<unsigned long>(pages[1].id), atHub ? "pushed from the hub" : "shown over the hub",
                  (micros() - t0) / 1000.0f, drawn);
    return;
  }
  Serial.println("[ui] uiS: the listening stats' pages (no wake: a dark screen stays dark); uiSh their hub (as the "
                 "view tiles' Stats, the push's ms); uiS<shelf>[w] a shelf over the hub (0 Most played, its window "
                 "w: 0 7 days, 1 30 days, 2 All time; 1 New finds, 2 Old favourites, 3 Not played yet, 4 Recently "
                 "played; the push's ms); uiSw Last 7 days over the hub (the push's ms); uiSx<n> a made-up view, "
                 "look only (1-9; uiSx0 the card's own; uiSx the list)");
}

void Ui::statsMadeUpCommand(uint8_t n) {
  const uint8_t was = statsView_;
  if (n != 0 && browse_) {
    Serial.printf("[ui] uiSx%u: the Library browses a synthetic library: uil0 first\n", static_cast<unsigned>(n));
    return;
  }
  // (statshold::borrow() lends nothing while the Dance tab is up: its
  // tracker reads into the block. Its leave() gives it back before the
  // Library's rise, so the view is written then; not set from here.)
  if (statsview::madeUpWrites(n) && dance_.active()) {
    Serial.printf("[ui] uiSx%u: the Dance tab is up: its block can't be lent for the view's snapshot (another tab "
                  "first, then uiSx%u)\n",
                  static_cast<unsigned>(n), static_cast<unsigned>(n));
    return;
  }
  if (n == 0 && was == 0) {
    Serial.println("[ui] uiSx0: no made-up view is on (the card's own)");
    return;
  }
  // The page that reads the stats left first (D1's order: its place saved
  // while its rows are there, before anything is released): a stats page,
  // what reads its snapshot closed. No edge: the held condition is as it
  // was.
  const bool shown = statsLeave();
  statsView_ = n;
  statsCardOut_ = false;
  const char* how = "";
  int folded = 0;
  if (!statsHeld_) {
    // (Nothing is held off the stats pages: the fall released it. A view's
    // snapshot is held exactly while the held condition is, as a visit's.)
    how = n == 0                          ? "ended: the card's own from the stats pages' next rise"
          : statsview::madeUpWrites(n)    ? "its snapshot written as the stats pages come up (uiSh)"
                                          : "its lifetime and phase from the stats pages' next draw (no snapshot)";
  } else {
    // Now, before the page is entered again (D1's order: written before its
    // first draw): views 1-9 release whatever was held first (a page's ask
    // cancelled, a console ask ended: StatsLists::madeUp()); 0 releases a
    // made-up snapshot alone. What the pages read changes under the shelves
    // left (another view's rows, or a real snapshot a console ask left, the
    // card's own and acted on once the view ends), so their bars are folded
    // before enter()'s attach() would put them back by index: 7.2's rule for
    // a new ask's landing (statsview::foldShelfBars()), the place kept.
    folded = statsview::foldShelfBars(nav_);
    const bool ok = host_.statsMadeUp(n);
    if (n == 0) {
      // Ended while the pages are up: as a rise with the card's own
      // lifetime. The card out marks it (Try again once it is back, nothing
      // asked by itself); else the page entered below makes its one ask
      // (D9 as replaced: Idle with nothing served), or reads a real
      // snapshot a console ask left (D6: none asked over it).
      statsview::Lifetime l;
      statsLifetime(l);
      statsCardOut_ = statsview::risesCardOut(l);
      how = statsCardOut_ ? "ended: the card's own (the card out: Try again once it is back)"
                          : "ended: the card's own (the page's ask, unless a real snapshot is held)";
    } else if (!statsview::madeUpWrites(n)) {
      how = "its lifetime and phase alone (no snapshot; whatever was held released)";
    } else {
      how = ok ? "its snapshot written into the Dance tab's block and served"
               : "its snapshot NOT written (the [listen] line says why): the pages read Pending, nothing due";
    }
  }
  Serial.printf("[ui] uiSx%u: made-up view %u (%s)%s: %s%s\n", static_cast<unsigned>(n), static_cast<unsigned>(n),
                statsview::madeUpName(n),
                n ? ", look only (nothing asks; Play, Auto DJ, Shuffle all and Try again refused; uiSx0 ends it)" : "",
                how, folded ? "; a shelf's open bar folded (7.2)" : "");
  // ... drawn in the view (or out of it): entered again at its look.
  if (shown) statsEnter();
}

}  // namespace ui
