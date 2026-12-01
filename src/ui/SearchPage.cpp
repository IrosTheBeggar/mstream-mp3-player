// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// The Library's search, its keys page (Pages.h has the page's shape;
// lib/core LibrarySearch is the engine, SearchLayout the numbers,
// SearchBoards the boards Output > Search keys picks): the header (‹, the
// field, the count pill), each board's keys and their touch (QWERTY's
// slide), the result rows over the phone's and the smart keys and QWERTY's
// line, the engine's work sliced over the loop's passes, the keys tapped
// while it runs. Its results are LibraryPage's (PageKind::SearchResults).
#include <algorithm>
#include <cstdio>
#include <cstring>

#include "QueueView.h"
#include "SearchBoards.h"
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
namespace qw = searchlayout::qwerty;
using Board = searchboards::Board;

namespace {
// A key as the console and the log name it: its letter, '_' the space, '<'
// delete, a phone key its digit (uiQk's), '-' Clear (uiQ-'s).
constexpr char keyName(int key) {
  return key >= 0 && key < 26       ? static_cast<char>('a' + key)
         : key == sl::kSpaceKey     ? '_'
         : key == sl::kDeleteKey    ? '<'
         : sl::groupDigit(key) != 0 ? sl::groupDigit(key)
         : key == sl::kClearKey     ? '-'
                                    : '?';
}
// What a key types into the engine: a letter, the space, a phone key's
// digit; 0 for delete and Clear.
constexpr char typed(int key) { return sl::groupDigit(key) ? sl::groupDigit(key) : sl::keyChar(key); }
// What QWERTY's key `key` covers as drawn: its box, and a letter's bubble
// and tip above it (0 wide: no key).
sl::Box slideBox(int key) {
  sl::Box b = key >= 0 ? qw::keyBox(key) : sl::Box{};
  if (b.w == 0 || key >= 26) return b;
  const qw::Bubble u = qw::bubbleFor(key);
  const int x0 = std::min({b.x, u.body.x, u.tip.x}), y0 = std::min({b.y, u.body.y, u.tip.y});
  const int x1 = std::max({b.x + b.w, u.body.x + u.body.w, u.tip.x + u.tip.w});
  const int y1 = std::max({b.y + b.h, u.body.y + u.body.h, u.tip.y + u.tip.h});
  return sl::Box{x0, y0, x1 - x0, y1 - y0};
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
  // (The phone's keys type their digits: the engine's mode is its block's,
  // set at every open, the precompute already under way.)
  search_.setPhone(kind() == Board::Phone);
  return r;
}

void SearchPage::close() {
  down_ = kDownNone;
  queuedN_ = 0;
  opening_ = false;
  search_.close();
}

Board SearchPage::kind() const { return static_cast<Board>(searchboards::clamp(board_)); }

int SearchPage::keyFor(char c) const {
  if (c < 'a' || c > 'z') return -1;
  if (kind() != Board::Phone) return c - 'a';
  for (char d = '2'; d <= '9'; ++d) {
    if (librarysearch::phoneLetters(d) & (1u << (c - 'a'))) return sl::groupKey(d);
  }
  return -1;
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
  drawnLive_ = shownLive();
  rankPreviews();  // (before the header: the phone's field spells its best match)
  drawHeader();
  drawBand();
}

void SearchPage::repaintHeader() { drawHeader(); }

bool SearchPage::animating() const { return search_.isOpen() && (search_.busy() || queuedN_ > 0); }

// The count is the last finished work's (count() while the engine works),
// and a query's first work has none yet: no pill until it has (a query
// always finds something: its keys are the live ones).
bool SearchPage::pillShown() const { return search_.length() > 0 && search_.count() > 0; }

// Its press and its end push the pill alone, the field left as it is (the
// phone's, while a work runs, would show its digits).
int SearchPage::pillLeft() const {
  if (!pillShown()) return kW;
  char count[24];
  uistr::copy(count, sizeof(count), uistr::grouped(search_.count()).str());
  return sl::pillX(sl::pillW(Fonts::instance().width(Font::Bold, count)));
}

// ‹, the field (the magnifier, the query or the placeholder, the caret),
// the count pill, the rule, QWERTY's bubble where it reaches: into the
// strip, pushed at y 36 under any toast (repaintHeader() draws it again
// when the toast goes).
void SearchPage::drawHeader(int x0, int x1) {
  x0 = std::max(x0, 0);
  x1 = std::min(x1, static_cast<int>(kW));
  if (x0 >= x1) return;
  M5Canvas& s = gfx::strip();
  Fonts& f = Fonts::instance();
  // (A few columns are painted alone, the strip clipped to them.)
  const bool part = x0 > 0 || x1 < kW;
  if (part) s.setClipRect(x0, 0, x1 - x0, kHeaderH);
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
  // "…" and the longest tail that fits with it. On the phone's keys the
  // letters its best match spells ("452": "gla"; a word for each typed
  // word, as many letters as it has keys): its digits until a work has
  // ranked it (Search::spell()).
  char spelled[librarysearch::kMaxQuery + 1];
  const char* q = search_.query();
  int n = search_.length();
  if (search_.phone()) {
    n = static_cast<int>(search_.spell(spelled, sizeof(spelled)));
    q = spelled;
  }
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
  paintBubble(s, kHeaderY);
  if (part) {
    s.clearClipRect();
    gfx::pushRect(s, x0, 0, x1 - x0, kHeaderH, x0, kHeaderY);
  } else {
    gfx::push(s, 0, kHeaderY, kW, kHeaderH);
  }
}

// The keys a finger can press as drawn: the engine's live ones; while the
// way in's fold runs (no answers yet: live() is 0), every letter, as the
// empty query's keys nearly always are, so the board doesn't come up faint
// for it (a letter no word starts goes faint (on Smart, goes) at its end,
// and one tapped meanwhile waits for it and is checked against the keys live
// then).
uint32_t SearchPage::shownLive() const {
  return opening_ && search_.busy() ? librarysearch::kKeyLetters : search_.live();
}

bool SearchPage::keyLive(int key, uint32_t live) {
  if (const char d = sl::groupDigit(key)) return (live & librarysearch::phoneLetters(d)) != 0;
  if (key == sl::kClearKey) return (live & librarysearch::kKeyDelete) != 0;
  return (live & sl::keyBit(key)) != 0;
}

// (The smart keys' rows of keys first, top-down, then the result rows
// over them: the keys, which the next tap needs, show the sooner.)
void SearchPage::drawBand() {
  if (kind() == Board::Letters) {
    drawGrid();
    return;
  }
  const sl::smart::Layout l = smartLayout();
  const int rows = kind() == Board::Smart ? sl::smart::resultRows(l) : 0;
  for (int k = rows; drawRegion(k, l, 0, kW); ++k) {
  }
  for (int k = 0; k < rows; ++k) drawRegion(k, l, 0, kW);
}

// ---- the letter grid ----

void SearchPage::paintCell(M5Canvas& s, int key, int x, int y) const {
  const char label[2] = {key < 26 ? static_cast<char>('A' + key) : '\0', '\0'};
  const icons::Icon* icon = key == sl::kSpaceKey    ? &icons::kSpace
                            : key == sl::kDeleteKey ? &icons::kBackspace
                                                    : nullptr;
  paintKey(s, x, y, label, icon, (drawnLive_ & sl::keyBit(key)) != 0, down_ == key, false, ui_.accent());
}

// The band whole (y 72-239: the keys and every margin), a key row a strip
// (41 rows; the last 45, to the screen's bottom), each pushed through the
// band's mapping.
void SearchPage::drawGrid() {
  M5Canvas& s = gfx::strip();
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

// ---- the other boards ----

sl::smart::Layout SearchPage::smartLayout() const {
  return sl::smart::layoutFor(drawnLive_, (drawnLive_ & librarysearch::kKeyDelete) != 0);
}

bool SearchPage::face(int i, const sl::smart::Layout& l, Face* f) const {
  if (i < 0) return false;
  switch (kind()) {
    case Board::Phone:
      if (i >= sl::phone::kCells) return false;
      f->key = sl::phone::cellKey(i);
      f->box = sl::Box{sl::phone::keyX(i), sl::phone::keyY(i), sl::phone::keyW(i), sl::phone::kKeyH};
      f->radius = sl::phone::kKeyR;
      return true;
    case Board::Smart:
      if (i >= l.rows * l.cols) return false;
      f->key = l.key[i];
      f->box = sl::smart::cellBox(l, i);
      f->radius = sl::smart::kKeyR;
      return true;
    case Board::Qwerty: {
      int row = 0, at = i;
      while (row < qw::kRows && at >= qw::rowKeys(row)) at -= qw::rowKeys(row++);
      if (row >= qw::kRows) return false;
      f->key = qw::rowKey(row, at);
      f->box = qw::keyBoxIn(row, at);
      f->radius = qw::kKeyR;
      return true;
    }
    default:
      return false;
  }
}

bool SearchPage::faceOf(int key, const sl::smart::Layout& l, Face* f) const {
  if (key < 0) return false;
  for (int i = 0; face(i, l, f); ++i) {
    if (f->key == key) return true;
  }
  return false;
}

// The phone's: its result row (y 72-113), then its three key rows, 42 rows
// each. The smart keys': their result rows, 42 rows each, then each row of
// cells (the 4-row layout's first from y 72, as the letter grid's; the last
// to the screen's bottom). QWERTY's: the line and its rule (y 72-95), then
// its four key rows, 36 rows each.
bool SearchPage::region(int k, const sl::smart::Layout& l, int* top, int* h) const {
  if (k < 0) return false;
  switch (kind()) {
    case Board::Phone:
      if (k > sl::phone::kRows) return false;
      *top = k == 0 ? sl::phone::kRowY : sl::phone::kKeysTop + sl::phone::kPitchY * (k - 1);
      *h = k == 0 ? sl::phone::kRowH : sl::phone::kPitchY;
      return true;
    case Board::Smart: {
      const int rows = sl::smart::resultRows(l);
      if (k < rows) {
        *top = sl::smart::rowY(k);
        *h = sl::smart::kRowH;
        return true;
      }
      const int j = k - rows;
      if (j >= l.rows) return false;
      *top = j == 0 ? sl::smart::keysTop(l) : sl::smart::rowSplit(l, j);
      *h = (j == l.rows - 1 ? kH : sl::smart::rowSplit(l, j + 1)) - *top;
      return true;
    }
    case Board::Qwerty:
      if (k > qw::kRows) return false;
      *top = k == 0 ? qw::kLineY : qw::kBoardY + qw::kRowH * (k - 1);
      *h = k == 0 ? qw::kBoardY - qw::kLineY : qw::kRowH;
      return true;
    default:
      return false;
  }
}

uint32_t SearchPage::previewRows(const sl::smart::Layout& l) const {
  switch (kind()) {
    case Board::Phone:
    case Board::Qwerty: return 1;
    case Board::Smart: return static_cast<uint32_t>(sl::smart::resultRows(l));
    default: return 0;
  }
}

// Rows already ranked for this query are its first rows whoever asked
// for them (a results page's whole rank among them: rank() replaces rows
// and leaves the generation), so only fewer than the previews need are
// ranked again: the keys page never cuts a results page's rows (one left
// under a new keys page, a full stack's oldest page dropped). A results
// page ranks for itself as it opens.
void SearchPage::rankPreviews() {
  if (!search_.isOpen() || search_.busy() || search_.length() == 0) return;
  const uint32_t n = previewRows(smartLayout());
  if (n > search_.ranked()) search_.rank(n);
}

// (QWERTY's line, y 72-94, is its row on a Down, as the canvas's button
// was; a slide already under way reads it as row 0's keys.)
int SearchPage::previewAt(int y, const sl::smart::Layout& l) const {
  int r = -1;
  if (kind() == Board::Phone && sl::phone::inRow(y)) r = 0;
  if (kind() == Board::Smart) r = sl::smart::rowAt(l, y);
  if (kind() == Board::Qwerty && qw::inLine(y)) r = 0;
  return r >= 0 && search_.length() > 0 && !search_.busy() && static_cast<uint32_t>(r) < search_.ranked() ? r : -1;
}

void SearchPage::paintRows(M5Canvas& s, int top, int h, const sl::smart::Layout& l) {
  s.fillRect(0, 0, kW, h, col::BG);
  paintPreview(s, top);
  Face f;
  for (int i = 0; face(i, l, &f); ++i) {
    if (f.key < 0 || f.box.w == 0 || f.box.y + f.box.h <= top || f.box.y >= top + h) continue;
    paintFace(s, f, top);
  }
  paintBubble(s, top);
}

// A key live stands on its plate (BTN; the accent under the finger), one
// dead is faint on the band (QWERTY's under the finger on a ROW_SEL plate:
// the touch shows, and lifting there types nothing). Its letter (Title;
// QWERTY's Bold, in its 28 px), the space's or delete's icon, Clear
// (Bold), a phone key's letters (Bold) under its digit (Small, DIM: the
// letters' line crosses the digit's, so its glyphs alone are drawn over
// them).
void SearchPage::paintFace(M5Canvas& s, const Face& f, int top) const {
  const bool live = keyLive(f.key, drawnLive_);
  const bool down = down_ == f.key;
  const int x = f.box.x, y = f.box.y - top, w = f.box.w, h = f.box.h;
  uint16_t plate = col::BG, ink = col::FAINT, digit = col::FAINT;
  if (live) {
    plate = down ? ui_.accent() : col::BTN;
    ink = down ? col::DARK : col::TXT;
    digit = down ? col::DARK : col::DIM;
  } else if (down) {
    plate = col::ROW_SEL;
  }
  if (plate != col::BG) s.fillRoundRect(x, y, w, h, f.radius, plate);
  Fonts& fo = Fonts::instance();
  const int cx = x + w / 2, cy = y + h / 2;
  if (f.key == sl::kSpaceKey || f.key == sl::kDeleteKey) {
    icons::drawCentred(s, f.key == sl::kSpaceKey ? icons::kSpace : icons::kBackspace, cx, cy, ink);
  } else if (f.key == sl::kClearKey) {
    fo.draw(s, Font::Bold, tr(S::search_phone_clear), cx, cy, uitext::kSearchClearW, ink, plate, Fonts::Align::Centre);
  } else if (const char d = sl::groupDigit(f.key)) {
    fo.draw(s, Font::Bold, sl::phone::letters(f.key), cx, y + sl::phone::kLettersY, w - 8, ink, plate,
            Fonts::Align::Centre);
    const char one[2] = {d, '\0'};
    fo.draw(s, Font::Small, one, x + sl::phone::kDigitX, y + sl::phone::kDigitY + fo.height(Font::Small) / 2, w,
            digit, digit);
  } else if (f.key >= 0 && f.key < 26) {
    const char one[2] = {static_cast<char>('A' + f.key), '\0'};
    fo.draw(s, kind() == Board::Qwerty ? Font::Bold : Font::Title, one, cx, cy, w - 2, ink, plate,
            Fonts::Align::Centre);
  }
}

// Over a letter under the finger on QWERTY (rows below `top` at its 0):
// the bubble (the accent, the letter DARK; dead, BTN and DIM) and its tip
// pointing down at the key.
void SearchPage::paintBubble(M5Canvas& s, int top) const {
  if (kind() != Board::Qwerty || down_ < 0 || down_ >= 26) return;
  const qw::Bubble b = qw::bubbleFor(down_);
  const bool live = keyLive(down_, drawnLive_);
  const uint16_t fill = live ? ui_.accent() : col::BTN;
  const uint16_t ink = live ? col::DARK : col::DIM;
  s.fillRoundRect(b.body.x, b.body.y - top, b.body.w, b.body.h, qw::kBubbleR, fill);
  const int ty = b.tip.y - top;
  s.fillTriangle(b.tip.x, ty, b.tip.x + b.tip.w - 1, ty, b.tip.x + b.tip.w / 2, ty + b.tip.h - 1, fill);
  const char one[2] = {static_cast<char>('A' + down_), '\0'};
  Fonts::instance().draw(s, Font::Title, one, b.body.x + b.body.w / 2, b.body.y + b.body.h / 2 - top, b.body.w - 8, ink,
                         fill, Fonts::Align::Centre);
}

// The phone's result row: the best match (empty, the hint over its
// example: ListView::lines()' two places); the smart keys' rows: the first
// results; QWERTY's line: the best match (empty, the hint), its rule under
// it. A row the work under way has dropped (no rank yet) stays empty.
void SearchPage::paintPreview(M5Canvas& s, int top) {
  Fonts& f = Fonts::instance();
  const bool empty = search_.length() == 0;
  int r = -1;
  switch (kind()) {
    case Board::Phone:
      if (top != sl::phone::kRowY) return;
      if (empty) {
        f.draw(s, Font::Body, tr(S::search_phone_hint), kW / 2, 13, uitext::kSearchHintW, col::SOFT, col::BG,
               Fonts::Align::Centre);
        f.draw(s, Font::Small, tr(S::search_phone_example), kW / 2, 31, uitext::kSearchHintW, col::DIM, col::BG,
               Fonts::Align::Centre);
        return;
      }
      r = 0;
      break;
    case Board::Smart: {
      const sl::smart::Layout l = smartLayout();
      for (int k = 0; k < sl::smart::resultRows(l) && r < 0; ++k) {
        if (top == sl::smart::rowY(k)) r = k;
      }
      if (r < 0) return;
      break;
    }
    case Board::Qwerty: {
      if (top != qw::kLineY) return;
      const int cy = qw::kLineH / 2;
      if (empty) {
        f.draw(s, Font::Small, tr(S::search_qwerty_hint), kW / 2, cy, uitext::kSearchHintW, col::DIM, col::BG,
               Fonts::Align::Centre);
      } else if (!search_.busy() && search_.ranked() > 0) {
        // (A tap on it opens it, as a result row: pressed, on ROW_SEL.)
        const bool pressed = down_ == sl::kRowKey0;
        const uint16_t bg = pressed ? col::ROW_SEL : col::BG;
        if (pressed) s.fillRect(0, 0, kW, qw::kLineH, bg);
        drawPreviewLine(ui_, s, cy, bg, search_.at(0));
      }
      s.fillRect(0, qw::kLineRuleY - top, kW, 1, col::ROW_DIV);
      return;
    }
    default:
      return;
  }
  if (empty || search_.busy() || static_cast<uint32_t>(r) >= search_.ranked()) return;
  const bool pressed = down_ == sl::kRowKey0 + r;
  const uint16_t bg = pressed ? col::ROW_SEL : col::BG;
  if (pressed) s.fillRect(0, 0, kW, kRowH, bg);
  ListView::Row row{s, static_cast<uint32_t>(r), 0, kW, bg, pressed, false, false, -1};
  drawPreviewRow(ui_, row, search_.at(static_cast<uint32_t>(r)));
  s.drawFastHLine(8, kRowH - 1, kW - 8, col::ROW_DIV);  // (the list's divider under it)
}

// A few columns are painted alone, the strip clipped to them (its fills,
// the faces, the fonts' fast path and M5GFX's all keep to the clip; text
// drawn in pieces needs 4 px more on the left, below).
bool SearchPage::drawRegion(int k, const sl::smart::Layout& l, int x0, int x1) {
  int top = 0, h = 0;
  if (!region(k, l, &top, &h)) return false;
  // (QWERTY's line has no best match to draw while a work runs: it then
  // goes whole, never in columns that leave the old one's beside them. The
  // hint, the precompute's, is drawn the same either way.)
  if (kind() == Board::Qwerty && top == qw::kLineY && search_.busy() && search_.length() > 0) {
    x0 = 0;
    x1 = kW;
  }
  x0 = std::max(x0, 0);
  x1 = std::min(x1, static_cast<int>(kW));
  if (x0 >= x1) return true;
  M5Canvas& s = gfx::strip();
  const bool part = x0 > 0 || x1 < kW;
  // (4 px more on the left: a glyph whose ink passes its advance, wholly
  // left of the columns, keeps it where a whole paint's next cell would
  // fill it, Title's ď the widest.)
  const int cx = std::max(0, x0 - 4);
  if (part) s.setClipRect(cx, 0, x1 - cx, h);
  paintRows(s, top, h, l);
  if (part) {
    s.clearClipRect();
    gfx::pushRect(s, x0, 0, x1 - x0, h, x0, top);
  } else {
    gfx::push(s, 0, top, kW, h);
  }
  return true;
}

// Its region painted (the bubble, a neighbour's plate, as they are), the
// face's box or the row pushed, as one picture.
void SearchPage::drawFace(int key) {
  if (kind() == Board::Letters) {
    if (key >= 0 && key < sl::kKeys) drawKey(key);
    return;
  }
  const sl::smart::Layout l = smartLayout();
  int top = 0, h = 0;
  sl::Box b;
  if (key >= sl::kRowKey0) {
    // (A result row is its region: the phone's and QWERTY's line, with its
    // rule, the first; the smart keys' the first ones.)
    if (!region(key - sl::kRowKey0, l, &top, &h)) return;
    b = sl::Box{0, top, kW, h};
  } else {
    Face f;
    if (!faceOf(key, l, &f)) return;
    b = f.box;
    int k = 0;
    while (region(k, l, &top, &h) && !(b.y >= top && b.y < top + h)) ++k;
    if (!(b.y >= top && b.y < top + h)) return;
  }
  M5Canvas& s = gfx::strip();
  const int bh = std::min(b.h, top + h - b.y);
  s.setClipRect(b.x, b.y - top, b.w, bh);  // (only what is pushed is painted)
  paintRows(s, top, h, l);
  s.clearClipRect();
  gfx::pushRectWhole(s, b.x, b.y - top, b.w, bh, b.x, b.y);
}

// (Each key row with one painted once, each such key pushed.)
void SearchPage::drawChanged(uint32_t was, uint32_t live) {
  const sl::smart::Layout l = smartLayout();
  int top = 0, h = 0;
  for (int k = 0; region(k, l, &top, &h); ++k) {
    bool painted = false;
    Face f;
    for (int i = 0; face(i, l, &f); ++i) {
      if (f.key < 0 || f.box.y < top || f.box.y >= top + h || keyLive(f.key, was) == keyLive(f.key, live)) continue;
      M5Canvas& s = gfx::strip();
      if (!painted) paintRows(s, top, h, l);
      painted = true;
      gfx::pushRect(s, f.box.x, f.box.y - top, f.box.w, f.box.h, f.box.x, f.box.y);
    }
  }
}

bool SearchPage::sliding() const {
  return kind() == Board::Qwerty && ((down_ >= 0 && down_ < sl::kKeys) || down_ == kDownSlide);
}

// Two boxes that share no row (a letter's and the space's, a row 0 or 1
// letter's and delete's, the space's and delete's) are drawn one after
// the other, the one under the finger first: their union would push each
// one's rows across both's columns, and any rows between them. Boxes that
// share rows (two letters, their bubbles meeting; a row 2 letter's and
// delete's, on one key row) as their union.
void SearchPage::slideTo(int key) {
  if (key == down_) return;
  const sl::Box a = slideBox(down_), b = slideBox(key);
  down_ = static_cast<int8_t>(key);
  if (a.w == 0 || b.w == 0 || a.y + a.h <= b.y || b.y + b.h <= a.y) {
    drawSpan(b);  // (a 0-wide box draws nothing)
    drawSpan(a);
    return;
  }
  const int x0 = std::min(a.x, b.x), y0 = std::min(a.y, b.y);
  drawSpan(sl::Box{x0, y0, std::max(a.x + a.w, b.x + b.w) - x0, std::max(a.y + a.h, b.y + b.h) - y0});
}

// (The rows a letter's bubble covers in row 0 reach the header: drawn
// again with it in those columns.)
void SearchPage::drawSpan(const sl::Box& b) {
  if (b.w <= 0 || b.h <= 0) return;
  const int x1 = b.x + b.w, y1 = b.y + b.h;
  if (b.y < kListY) drawHeader(b.x, x1);
  const sl::smart::Layout l{};  // (QWERTY's regions read none)
  int top = 0, h = 0;
  for (int k = 0; region(k, l, &top, &h); ++k) {
    if (top < y1 && top + h > b.y) drawRegion(k, l, b.x, x1);
  }
}

void SearchPage::unpress() {
  const int was = down_;
  if (sliding()) {
    slideTo(kDownNone);
    return;
  }
  down_ = kDownNone;
  if (was == kDownPill) {
    drawHeader(pillLeft(), kW);
  } else if (was >= 0 && was != kDownBack) {
    drawFace(was);
  }
}

void SearchPage::openRow(int r) {
  if (search_.busy() || r < 0 || static_cast<uint32_t>(r) >= search_.ranked()) return;
  const librarysearch::Search::Item it = search_.at(static_cast<uint32_t>(r));
  if (it.kind == librarysearch::Kind::Song) {
    // Its choices are its results row's (Play, Play next, + Queue): the
    // results, that row's bar open (the same row: the previews are the
    // results' first rows).
    ui_.openSearchResults(r);
    return;
  }
  NavModel::PageRef p;
  p.kind = static_cast<uint8_t>(it.kind == librarysearch::Kind::Artist ? PageKind::Artist : PageKind::Album);
  p.id = it.id;
  Serial.printf("[ui] search: result row %d of \"%s\": its %s opens\n", r, search_.query(),
                it.kind == librarysearch::Kind::Artist ? "artist" : "album");
  ui_.push(p);
}

// ---- touch ----

void SearchPage::onEvent(const InputEvent& e) {
  using T = InputEvent::Type;
  const Board b = kind();
  const bool skewed = !ui_.input().calibrated();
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
          drawHeader(pillLeft(), kW);
        }
        return;
      }
      if (b == Board::Qwerty && e.y < qw::kBoardY) {
        // Above the keys: the line, its best match a result row (a tap
        // opens it, as the canvas's button did); the hint, a work under
        // way, or the rule: nothing.
        const int row = previewAt(e.y, sl::smart::Layout{});
        if (row >= 0) {
          ui_.input().noHold();
          down_ = static_cast<int8_t>(sl::kRowKey0 + row);
          drawFace(down_);
        }
        return;
      }
      if (b == Board::Qwerty) {
        // The key under the finger, live or not (lifting on a dead one types
        // nothing). A slide: Input::grab()'s rule, a drag once it moves past
        // 2 px and never a hold, so the key under the finger follows it at
        // once; delete, live, keeps its hold, which clears the query.
        const int key = qw::keyAt(e.x, e.y, e.atRightEdge(), skewed);
        if (key != sl::kDeleteKey || !keyLive(key, drawnLive_)) ui_.input().grab();
        slideTo(key >= 0 ? key : kDownSlide);
        return;
      }
      const sl::smart::Layout l = smartLayout();
      const int row = previewAt(e.y, l);
      if (row >= 0) {
        ui_.input().noHold();
        down_ = static_cast<int8_t>(sl::kRowKey0 + row);
        drawFace(down_);
        return;
      }
      // A key as drawn: a dead one gets no press, no tick, nothing. (The
      // splits moved right on a panel with no correction saved, which may
      // read right; a calibrated one reads true: the gaps' middles.)
      const int key = b == Board::Phone   ? sl::phone::keyAt(e.x, e.y, e.atRightEdge(), skewed)
                      : b == Board::Smart ? sl::smart::keyAt(l, e.x, e.y, e.atRightEdge(), skewed)
                                          : sl::keyAt(e.x, e.y, e.atRightEdge(), skewed);
      if (key < 0 || !keyLive(key, drawnLive_)) return;
      if (key != sl::kDeleteKey) ui_.input().noHold();  // (delete's hold clears the query)
      down_ = static_cast<int8_t>(key);
      drawFace(key);
      return;
    }
    case T::Tap: {
      // (QWERTY's too: lifted where it landed, the key it showed.)
      const int d = down_;
      unpress();
      if (d == kDownBack) {
        ui_.tick();
        ui_.back();
      } else if (d == kDownPill) {
        ui_.tick();
        ui_.openSearchResults();
      } else if (d >= sl::kRowKey0) {
        ui_.tick();
        openRow(d - sl::kRowKey0);
      } else if (d >= 0 && keyLive(d, drawnLive_)) {
        ui_.tick();
        press(d);
      }
      return;
    }
    case T::LongPress:
      if (down_ == sl::kDeleteKey && keyLive(sl::kDeleteKey, drawnLive_)) {
        unpress();
        ui_.input().holdTick();  // (the lift is a Release: nothing more)
        clearQuery(true);
      }
      return;
    case T::DragStart:  // (a swipe up from the strip too: no Down, no slide)
    case T::DragMove:
      if (sliding()) {
        const int key = qw::keyAt(e.x, e.y, e.atRightEdge(), skewed);
        slideTo(key >= 0 ? key : kDownSlide);
      } else if (e.type == T::DragStart) {
        unpress();  // (no list here: a drag ends a press)
      }
      return;
    case T::DragEnd: {
      // QWERTY's lift after a slide: the key it showed last (DragEnd's
      // point is the last DragStart's or DragMove's), typed if live.
      if (!sliding()) return;
      const int d = down_;
      slideTo(kDownNone);
      if (d >= 0 && keyLive(d, drawnLive_)) {
        ui_.tick();
        press(d);
      }
      return;
    }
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
  const Board b = kind();
  const bool ours = b == Board::Phone ? (sl::groupDigit(key) != 0 || key == sl::kSpaceKey ||
                                         key == sl::kDeleteKey || key == sl::kClearKey)
                                      : key >= 0 && key < sl::kKeys;
  if (!ours || !keyLive(key, drawnLive_)) {
    Serial.printf("[ui] search: '%c' refused: %s after \"%s\"\n", keyName(key),
                  ours ? "dead (nothing would be found)" : "not a key of these keys", search_.query());
    return false;
  }
  if (key == sl::kClearKey) {
    clearQuery(true);  // (at once: the work under way and the keys waiting go with the query)
    return true;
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
  const bool ok = key == sl::kDeleteKey ? search_.erase() : search_.type(typed(key));
  if (!ok) {
    Serial.printf("[ui] search: '%c' refused by the engine after \"%s\"\n", keyName(key), search_.query());
    return false;
  }
  workUs_ = 0;
  opening_ = false;
  // The field at once; the keys and the pill when the work ends (the
  // phone's field then too: it spells what the work finds).
  if (draw && !search_.phone()) drawHeader();
  if (!search_.busy()) {
    // (Its answers at once, no work to slice: drawn now, as at a work's
    // end, the header above already as it ends; the phone's in workDone().)
    logWork();
    workDone(draw, false);
  }
  return true;
}

bool SearchPage::applyQueued(bool draw) {
  while (queuedN_ > 0) {
    const int key = queued_[0];
    --queuedN_;
    for (int k = 0; k < queuedN_; ++k) queued_[k] = queued_[k + 1];
    if (keyLive(key, search_.live())) return apply(key, draw);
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

// The letter grid: the keys whose look changed. The phone's and QWERTY:
// the best match (the hint when the query is empty), then the keys whose
// look changed (on QWERTY, a finger's letter whose look changed with its
// bubble). The smart keys: the band whole (the keys' places move with
// what is live). Then the header (the phone's before all of it).
void SearchPage::workDone(bool draw, bool header) {
  if (!draw) return;
  const uint32_t live = search_.live();
  const uint32_t was = drawnLive_;
  drawnLive_ = live;
  rankPreviews();
  if (search_.phone()) drawHeader();  // (first: the letters spelled are the keys' echo)
  switch (kind()) {
    case Board::Letters:
      if (live ^ was) drawKeys(live ^ was);
      break;
    case Board::Smart:
      drawBand();
      break;
    default: {
      const sl::smart::Layout l{};  // (the phone's and QWERTY's regions read none)
      drawRegion(0, l, 0, kW);
      drawChanged(was, live);
      if (sliding() && down_ >= 0 && down_ < 26 && keyLive(down_, was) != keyLive(down_, live)) {
        drawSpan(slideBox(down_));
      }
      break;
    }
  }
  if (header && !search_.phone()) drawHeader();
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
  const bool folding = opening_;  // (the way in's fold under way)
  bool typed = false, owed = false;
  for (;;) {
    if (search_.busy()) {
      while (search_.busy() && micros() - t0 < kSliceUs) step(kStepItems);
      if (search_.busy()) return false;  // (the rest in the next pass)
      logWork();
      owed = true;
    }
    if (!applyQueued(true)) break;
    typed = true;
    owed = search_.busy();  // (a key with no work was drawn by apply())
  }
  // (Nothing owed; or the fold ended, no key applied, and it left every
  // letter live, as drawn: the page is as it shows, the empty query's.)
  if (!owed || (folding && !typed && search_.live() == drawnLive_)) return false;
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

// The keys live: the letters (the phone's: its keys' digits), '_' the
// space, '<' delete.
size_t SearchPage::summary(char* buf, size_t size) const {
  using K = librarysearch::Kind;
  char live[sl::kKeys + 1];
  int n = 0;
  const uint32_t bits = search_.live();
  for (int c = 0; c < sl::kKeys; ++c) {
    const int key = search_.phone() && c < sl::kGroups ? sl::kGroupKey0 + c : c;
    if (search_.phone() && c >= sl::kGroups && c < 26) continue;
    if (keyLive(key, bits)) live[n++] = keyName(key);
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
    snprintf(buf, size, "Search (%s): closed (no block held)", searchboards::name(board_));
    return;
  }
  char line[128];
  summary(line, sizeof(line));
  snprintf(buf, size, "Search (%s): %s, %s, %u key%s waiting, its block %lu B", searchboards::name(board_), line,
           search_.busy() ? (opening_ ? "the precompute runs" : "WORKING") : "idle", static_cast<unsigned>(queuedN_),
           queuedN_ == 1 ? "" : "s", static_cast<unsigned long>(search_.bytes()));
}

void SearchPage::print() const {
  if (!search_.isOpen()) {
    Serial.printf("[ui] search: closed (no block held); the keys %s\n", searchboards::name(board_));
    return;
  }
  char line[128], b[16], spelled[librarysearch::kMaxQuery + 1];
  summary(line, sizeof(line));
  search_.spell(spelled, sizeof(spelled));
  Serial.printf("[ui] search: %s; %s, %u key%s waiting; the last work %lu items, %lu names, %lu us; its block %s B; "
                "%lu ranked (generation %lu); the keys %s%s%s%s\n",
                line, search_.busy() ? (opening_ ? "the precompute runs" : "WORKING") : "idle",
                static_cast<unsigned>(queuedN_), queuedN_ == 1 ? "" : "s",
                static_cast<unsigned long>(search_.lastItems()), static_cast<unsigned long>(search_.lastNames()),
                static_cast<unsigned long>(workUs_),
                queueview::grouped(static_cast<uint32_t>(search_.bytes()), b, sizeof(b)),
                static_cast<unsigned long>(search_.ranked()), static_cast<unsigned long>(search_.generation()),
                searchboards::name(board_), search_.phone() ? " (it spells \"" : "", search_.phone() ? spelled : "",
                search_.phone() ? "\")" : "");
}

}  // namespace ui
