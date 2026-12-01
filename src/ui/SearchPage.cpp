// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// The Library's search, its letter grid (Pages.h has the page's shape;
// lib/core LibrarySearch is the engine, SearchLayout the numbers): the
// header (‹, the field, the count pill), the keys and their touch, the
// engine's work sliced over the loop's passes, the keys tapped while it
// runs. Its results are LibraryPage's (PageKind::SearchResults).
#include <algorithm>
#include <cstdio>
#include <cstring>

#include "QueueView.h"
#include "SearchLayout.h"
#include "UiStrings.h"
#include "UiText.h"
#include "app/Psram.h"
#include "ui/Fonts.h"
#include "ui/Gfx.h"
#include "ui/Icons.h"
#include "ui/Overlays.h"
#include "ui/Pages.h"
#include "ui/Theme.h"
#include "ui/Ui.h"

namespace ui {

using uistr::S;
namespace sl = searchlayout;

namespace {
// A key as the console and the log name it: its letter, '_' the space, '<'
// delete (uiQk's).
constexpr char keyName(int key) {
  return key >= 0 && key < 26 ? static_cast<char>('a' + key) : key == sl::kSpaceKey ? '_' : '<';
}
}  // namespace

SearchPage::SearchPage(Ui& ui) : Page(ui), search_(psramAlloc, psramFree) {}

librarysearch::Search::Open SearchPage::open(const LibraryIndex& index) {
  down_ = kDownNone;
  queuedN_ = 0;
  workUs_ = 0;
  drawnLive_ = 0;
  const librarysearch::Search::Open r = search_.open(index);
  opening_ = r == librarysearch::Search::Open::Ok;
  return r;
}

void SearchPage::close() {
  down_ = kDownNone;
  queuedN_ = 0;
  opening_ = false;
  search_.close();
}

// ---- the page ----

void SearchPage::enter(NavModel::PageRef& ref) {
  (void)ref;  // (the query is the engine's: a ref has no room for it)
  enteredMs_ = millis();
  down_ = kDownNone;
  repaint();
}

void SearchPage::leave() { down_ = kDownNone; }  // (the keys waiting wait: the work goes on when it shows again)

void SearchPage::repaint() {
  drawHeader();
  drawGrid();
}

void SearchPage::repaintHeader() { drawHeader(); }

bool SearchPage::animating() const { return search_.isOpen() && (search_.busy() || queuedN_ > 0); }

// The count is the last finished work's (count() while the engine works),
// and a query's first work has none yet: no pill until it has (a query
// always finds something: its keys are the live ones).
bool SearchPage::pillShown() const { return search_.length() > 0 && search_.count() > 0; }

// ‹, the field (the magnifier, the query or the placeholder, the caret),
// the count pill, the rule: into the strip, pushed at y 36 under any toast
// (repaintHeader() draws it again when the toast goes).
void SearchPage::drawHeader() {
  M5Canvas& s = gfx::strip();
  Fonts& f = Fonts::instance();
  const uint16_t acc = ui_.accent();
  s.fillRect(0, 0, kW, kHeaderH, col::HEAD);
  icons::drawCentred(s, icons::kChevronLeft, sl::kBackX, sl::kBackY, acc);
  int pw = 0, cw = 0;
  char count[24] = "";
  if (pillShown()) {
    uistr::copy(count, sizeof(count), uistr::grouped(search_.count()).str());
    cw = f.width(Font::Bold, count);
    pw = sl::pillW(cw);
  }
  const int fw = sl::fieldW(pw);
  s.fillRoundRect(sl::kFieldX, sl::kFieldY, fw, sl::kFieldH, sl::kFieldR, col::CARD);
  icons::draw(s, icons::kSearch, sl::kFieldX + sl::kFieldPad, sl::kFieldIconY - icons::kSearch.h / 2, col::DIM);
  // The query (ASCII: a byte a character), its end when it is too long:
  // "…" and the longest tail that fits with it.
  const char* q = search_.query();
  const int n = search_.length();
  const int room = sl::textRoom(fw);
  int tw = 0;
  if (n > 0) {
    char tail[librarysearch::kMaxQuery + 4];
    const char* shown = q;
    if (f.width(Font::Bold, q) > room) {
      for (int from = 1; from < n; ++from) {
        snprintf(tail, sizeof(tail), "\xE2\x80\xA6%s", q + from);
        if (f.width(Font::Bold, tail) <= room) break;
      }
      shown = tail;
    }
    tw = f.draw(s, Font::Bold, shown, sl::kFieldTextX, sl::kFieldTextY, room, col::TXT, col::CARD);
  }
  s.fillRect(sl::caretX(tw), sl::kCaretY, sl::kCaretW, sl::kCaretH, acc);
  if (n == 0) {
    f.draw(s, Font::Body, tr(S::search_placeholder), sl::kPlaceholderX, sl::kFieldTextY, sl::kPlaceholderW, col::DIM,
           col::CARD);
  }
  if (pw > 0) {
    const bool down = down_ == kDownPill;
    const int px = sl::pillX(pw);
    const uint16_t fill = down ? col::BTN_HI : acc;
    const uint16_t ink = down ? col::TXT : col::DARK;
    s.fillRoundRect(px, sl::kPillY, pw, sl::kPillH, sl::kPillR, fill);
    f.draw(s, Font::Bold, count, px + sl::kPillTextPad, sl::kFieldTextY, cw, ink, fill);
    icons::drawCentred(s, icons::kChevronRight, sl::pillChevronX(px, cw), 18, ink);
  }
  s.fillRect(0, sl::kRuleY, kW, 2, acc);
  gfx::push(s, 0, kHeaderY, kW, kHeaderH);
}

void SearchPage::paintCell(M5Canvas& s, int key, int x, int y) const {
  const char label[2] = {key < 26 ? static_cast<char>('A' + key) : '\0', '\0'};
  const icons::Icon* icon = key == sl::kSpaceKey    ? &icons::kSpace
                            : key == sl::kDeleteKey ? &icons::kBackspace
                                                    : nullptr;
  paintKey(s, x, y, label, icon, (drawnLive_ & sl::keyBit(key)) != 0, down_ == key, false, ui_.accent());
}

// The keys a finger can press as drawn: the engine's live ones; while the
// way in's fold runs (no answers yet: live() is 0), every letter, as the
// empty query's keys nearly always are, so the grid doesn't come up faint
// for it (a letter no word starts goes faint at its end, and one tapped
// meanwhile waits for it and is checked against the keys live then).
uint32_t SearchPage::shownLive() const {
  return opening_ && search_.busy() ? librarysearch::kKeyLetters : search_.live();
}

// The band whole (y 72-239: the keys and every margin), a key row a strip
// (41 rows; the last 45, to the screen's bottom), each pushed through the
// band's mapping.
void SearchPage::drawGrid() {
  M5Canvas& s = gfx::strip();
  drawnLive_ = shownLive();
  for (int row = 0; row < sl::kRows; ++row) {
    const int top = sl::kGridTop + row * sl::kPitchY;
    const int h = row < sl::kRows - 1 ? sl::kPitchY : kH - top;
    s.fillRect(0, 0, kW, h, col::BG);
    for (int k = 0; k < sl::kCols; ++k) {
      const int key = row * sl::kCols + k;
      paintCell(s, key, sl::keyX(key), sl::keyY(key) - top);
    }
    gfx::push(s, 0, top, kW, h);
  }
}

// The keys in `which`: in each row that has one, from its first to its last
// (the keys between them drawn too, as they are), one push a row.
void SearchPage::drawKeys(uint32_t which) {
  for (int row = 0; row < sl::kRows; ++row) {
    const uint32_t bits = (which >> (row * sl::kCols)) & ((1u << sl::kCols) - 1);
    if (!bits) continue;
    int first = 0, last = sl::kCols - 1;
    while (!((bits >> first) & 1u)) ++first;
    while (!((bits >> last) & 1u)) --last;
    M5Canvas& s = gfx::strip();
    const int x0 = sl::keyX(row * sl::kCols + first), x1 = sl::keyX(row * sl::kCols + last) + sl::kKeyW;
    s.fillRect(x0, 0, x1 - x0, sl::kKeyH, col::BG);
    for (int k = first; k <= last; ++k) {
      const int key = row * sl::kCols + k;
      paintCell(s, key, sl::keyX(key), 0);
    }
    gfx::pushRect(s, x0, 0, x1 - x0, sl::kKeyH, x0, sl::keyY(row * sl::kCols));
  }
}

void SearchPage::drawKey(int key) {
  M5Canvas& s = gfx::strip();
  const int x = sl::keyX(key);
  paintCell(s, key, x, 0);
  gfx::pushRectWhole(s, x, 0, sl::kKeyW, sl::kKeyH, x, sl::keyY(key));
}

void SearchPage::unpress() {
  const int was = down_;
  down_ = kDownNone;
  if (was >= 0 && was < sl::kKeys) {
    drawKey(was);
  } else if (was == kDownPill) {
    drawHeader();
  }
}

// ---- touch ----

void SearchPage::onEvent(const InputEvent& e) {
  using T = InputEvent::Type;
  switch (e.type) {
    case T::Down: {
      unpress();
      // The tap that opened the page, landing again (a double tap on the
      // Library's button would land on ‹): its whole touch goes nowhere.
      if (static_cast<int32_t>(e.ms - enteredMs_) < static_cast<int32_t>(Sheet::kSettleMs)) {
        Serial.println("[ui] search: a touch right after the page came up, ignored");
        return;
      }
      if (e.y < sl::kGridTop) {
        const int hit = sl::headerHit(e.x, e.atRightEdge(), pillShown());
        if (hit == sl::kHitBack) down_ = kDownBack;  // (no press look: as every page's ‹)
        if (hit == sl::kHitPill) {
          down_ = kDownPill;
          drawHeader();
        }
        return;
      }
      // A key as drawn: a dead one gets no press, no tick, nothing. (The
      // splits moved right on a panel with no correction saved, which may
      // read right; a calibrated one reads true: the gaps' middles.)
      const int key = sl::keyAt(e.x, e.y, e.atRightEdge(), !ui_.input().calibrated());
      if (key < 0 || !(drawnLive_ & sl::keyBit(key))) return;
      if (key != sl::kDeleteKey) ui_.input().noHold();  // (delete's hold clears the query)
      down_ = static_cast<int8_t>(key);
      drawKey(key);
      return;
    }
    case T::Tap: {
      const int d = down_;
      unpress();
      if (d == kDownBack) {
        ui_.tick();
        ui_.back();
      } else if (d == kDownPill) {
        ui_.tick();
        ui_.openSearchResults();
      } else if (d >= 0 && (drawnLive_ & sl::keyBit(d))) {
        ui_.tick();
        press(d);
      }
      return;
    }
    case T::LongPress:
      if (down_ == sl::kDeleteKey) {
        unpress();
        ui_.input().holdTick();  // (the lift is a Release: nothing more)
        clearQuery(true);
      }
      return;
    case T::DragStart:  // (a swipe up from the strip too: there is no list here)
    case T::Release:
    case T::Cancel:
      unpress();
      return;
    default:
      return;
  }
}

// ---- the work ----

bool SearchPage::press(int key) {
  if (key < 0 || key >= sl::kKeys || !(drawnLive_ & sl::keyBit(key))) {
    Serial.printf("[ui] search: '%c' refused: dead after \"%s\" (nothing would be found)\n", keyName(key),
                  search_.query());
    return false;
  }
  if (search_.busy() || queuedN_ > 0) {
    // Behind the work (and the keys already waiting): applied when it ends.
    if (queuedN_ >= kQueueMax) {
      Serial.printf("[ui] search: '%c' dropped: %d keys already wait for the work\n", keyName(key), kQueueMax);
      return false;
    }
    queued_[queuedN_++] = static_cast<uint8_t>(key);
    return true;
  }
  return apply(key, true);
}

bool SearchPage::apply(int key, bool draw) {
  const bool ok = key == sl::kDeleteKey ? search_.erase() : search_.type(sl::keyChar(key));
  if (!ok) {
    Serial.printf("[ui] search: '%c' refused by the engine after \"%s\"\n", keyName(key), search_.query());
    return false;
  }
  workUs_ = 0;
  opening_ = false;
  if (draw) drawHeader();  // the field at once; the keys and the pill when the work ends
  if (!search_.busy()) {
    // (Its answers at once, no work to slice: drawn now, as at a work's end.)
    logWork();
    workDone(draw);
  }
  return true;
}

bool SearchPage::applyQueued(bool draw) {
  while (queuedN_ > 0) {
    const int key = queued_[0];
    --queuedN_;
    for (int k = 0; k < queuedN_; ++k) queued_[k] = queued_[k + 1];
    if (search_.live() & sl::keyBit(key)) return apply(key, draw);
    Serial.printf("[ui] search: '%c', tapped while it worked, is dead after \"%s\": dropped\n", keyName(key),
                  search_.query());
  }
  return false;
}

void SearchPage::step(uint32_t items) {
  const uint32_t t0 = micros();
  search_.step(items);
  workUs_ += micros() - t0;
}

void SearchPage::logWork() {
  char line[128];
  summary(line, sizeof(line));
  if (opening_) {
    opening_ = false;
    Serial.printf("[ui] search: ready, the precompute in %.1f ms (%lu items): %s\n", workUs_ / 1000.0f,
                  static_cast<unsigned long>(search_.lastItems()), line);
    return;
  }
  Serial.printf("[ui] search: %s in %.1f ms\n", line, workUs_ / 1000.0f);
}

void SearchPage::workDone(bool draw) {
  if (!draw) return;
  const uint32_t live = search_.live();
  const uint32_t changed = live ^ drawnLive_;
  drawnLive_ = live;
  if (changed) drawKeys(changed);
  drawHeader();  // (the pill: the count now)
}

// A pass's slice: steps until the work ends or about 8 ms went; then the
// keys that waited, one after another (each one's work in what is left of
// the slice), and the drawing once nothing is left.
bool SearchPage::update(uint32_t nowMs, bool frameDue, bool wholeRows) {
  (void)nowMs;
  (void)frameDue;
  (void)wholeRows;
  if (!search_.isOpen() || (!search_.busy() && queuedN_ == 0)) return false;
  const uint32_t t0 = micros();
  for (;;) {
    if (search_.busy()) {
      while (search_.busy() && micros() - t0 < kSliceUs) step(kStepItems);
      if (search_.busy()) return false;  // (the rest in the next pass)
      logWork();
    }
    if (!applyQueued(true)) break;
  }
  workDone(true);
  return false;  // (no animation frame: what changed, drawn once)
}

void SearchPage::finish(bool draw) {
  if (!search_.isOpen()) return;
  for (;;) {
    if (search_.busy()) {
      while (search_.busy()) step(4096);
      logWork();
    }
    if (!applyQueued(draw)) break;
  }
  workDone(draw);
}

void SearchPage::clearQuery(bool draw) {
  queuedN_ = 0;
  search_.clear();
  workUs_ = 0;
  Serial.printf("[ui] search: the query cleared%s\n", search_.busy() ? " (the precompute still runs)" : "");
  if (search_.busy()) {
    if (draw) drawHeader();  // (the keys at the precompute's end)
    return;
  }
  workDone(draw);
}

// ---- the console ----

size_t SearchPage::summary(char* buf, size_t size) const {
  using K = librarysearch::Kind;
  char live[sl::kKeys + 1];
  int n = 0;
  const uint32_t bits = search_.live();
  for (int c = 0; c < sl::kKeys; ++c) {
    if (bits & sl::keyBit(c)) live[n++] = keyName(c);
  }
  live[n] = 0;
  const int w = snprintf(buf, size, "\"%s\" %lu (%lu artists, %lu albums, %lu songs) live %s", search_.query(),
                         static_cast<unsigned long>(search_.count()),
                         static_cast<unsigned long>(search_.count(K::Artist)),
                         static_cast<unsigned long>(search_.count(K::Album)),
                         static_cast<unsigned long>(search_.count(K::Song)), n ? live : "(none)");
  return w < 0 ? 0 : std::min(static_cast<size_t>(w), size - 1);
}

void SearchPage::describe(char* buf, size_t size) const {
  if (!search_.isOpen()) {
    snprintf(buf, size, "Search: closed (no block held)");
    return;
  }
  char line[128];
  summary(line, sizeof(line));
  snprintf(buf, size, "Search: %s, %s, %u key%s waiting, its block %lu B", line,
           search_.busy() ? (opening_ ? "the precompute runs" : "WORKING") : "idle", static_cast<unsigned>(queuedN_),
           queuedN_ == 1 ? "" : "s", static_cast<unsigned long>(search_.bytes()));
}

void SearchPage::print() const {
  if (!search_.isOpen()) {
    Serial.println("[ui] search: closed (no block held)");
    return;
  }
  char line[128], b[16];
  summary(line, sizeof(line));
  Serial.printf("[ui] search: %s; %s, %u key%s waiting; the last work %lu items, %lu names, %lu us; its block %s B; "
                "%lu ranked (generation %lu)\n",
                line, search_.busy() ? (opening_ ? "the precompute runs" : "WORKING") : "idle",
                static_cast<unsigned>(queuedN_), queuedN_ == 1 ? "" : "s",
                static_cast<unsigned long>(search_.lastItems()), static_cast<unsigned long>(search_.lastNames()),
                static_cast<unsigned long>(workUs_),
                queueview::grouped(static_cast<uint32_t>(search_.bytes()), b, sizeof(b)),
                static_cast<unsigned long>(search_.ranked()), static_cast<unsigned long>(search_.generation()));
}

}  // namespace ui
