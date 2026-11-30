// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstdint>

#include "PixelZoom.h"

// A scrub's letter over a list (ui/ListView carries it out). While a finger
// scrubs the A-Z rail of a long list, the rows are off the glass: every
// place the rail asks for is a jump, a band of 168 lines that takes 55 ms
// to draw with nothing playing and 100 with an MP3, so rows drawn under the
// finger always trailed it. Instead the letter the finger is at stands in
// the middle of the band, on a card, and the thumb follows the finger; the
// rows of where the finger leaves the rail come back together at its lift,
// ready if it had paused there.
//
// The rules of it, which the list follows: where the card, the rows around
// it and the spinner lie; the letter's state from the finger's first move
// to the band's return, and what a loop pass does in each; what a new
// letter changes on the card; and where a lift lands whose fingertip
// rolled as it left the glass. No glass here: host-tested
// (test_scrub_letter).
namespace scrubletter {

// ---- the card, the letter on it, the spinner ----
// A card of kCardPx in the list's accent, its corners cut round at kCardR,
// in the middle of the band beside the rail. On it the letter: the 22 px
// Title glyph, drawn on a line of kGlyphLine and a window of kGlyphWin
// around its ink laid in at kZoom times its size (6 mm of capital on the
// Core2's panel where the thumb's is 1.5).
constexpr int kCardPx = 88;
constexpr int kCardR = 16;
constexpr int kGlyphLine = 40;
constexpr int kGlyphWin = 26;
constexpr int kZoom = 3;
constexpr int kInset = (kCardPx - kGlyphWin * kZoom) / 2;
// (The glyph's box lies inside the round corners.)
static_assert(2 * (kCardR - kInset) * (kCardR - kInset) <= kCardR * kCardR, "the letter's box would cut the card's corners");
// After the lift, under the card: a ring of dots, one lit, a step every
// kSpinMs. The rows' load is waited for kMaxSteps of them at the most, and
// the ring is drawn from step kSpinFirst on (a load of a step or less shows
// none: nothing flickers under the letter).
constexpr int kSpinBox = 26;
constexpr int kSpinGap = 4;
constexpr uint32_t kSpinMs = 125;
constexpr uint8_t kMaxSteps = 6;
constexpr uint8_t kSpinFirst = 2;
// The rows around the card are filled in this many pieces, one a pass,
// after the card is up (the band in one fill was 20 ms with no thumb and no
// letter in it: the first show took 31 ms, and takes 10).
constexpr uint8_t kPieces = 4;
// A finger that has asked for no other place this long rests there: its
// rows are rendered under the letter, one a pass (kRestMs: ScrubPacer's
// settle time). A little longer and the card worker may load their covers
// (kCoverRestMs: a card read holds the bus the thumb is drawn on, so not at
// every pause of a moving finger).
constexpr uint32_t kRestMs = 40;
constexpr uint32_t kCoverRestMs = 100;

struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
};

// The band (its rows' part, `width` wide beside the rail, `height` high)
// has room for the card with the spinner's box under it and as much above.
constexpr bool fits(int height) { return height >= kCardPx + 2 * (kSpinGap + kSpinBox); }
// The card's place in the band.
constexpr int cardLeft(int width) { return (width - kCardPx) / 2; }
constexpr int cardTop(int height) { return (height - kCardPx) / 2; }
// The spinner's box: under the card.
constexpr Rect spinner(int width, int height) {
  return Rect{(width - kSpinBox) / 2, cardTop(height) + kCardPx + kSpinGap, kSpinBox, kSpinBox};
}
// Piece `n` (0 .. kPieces - 1) of the rows around the card: above it, to its
// left, to its right, below it. With the card they are the band, each line
// of it once.
constexpr Rect piece(int n, int width, int height) {
  const int left = cardLeft(width), top = cardTop(height);
  switch (n) {
    case 0: return Rect{0, 0, width, top};
    case 1: return Rect{0, top, left, kCardPx};
    case 2: return Rect{left + kCardPx, top, width - left - kCardPx, kCardPx};
    default: return Rect{0, top + kCardPx, width, height - top - kCardPx};
  }
}

// ---- the letter's state: a byte of the list's ----
constexpr uint8_t kOn = 0x01;       // the letter is this list's way with a scrub (console uirl0: the rows, as before it)
constexpr uint8_t kUp = 0x02;       // the letter has the band: no row is drawn
constexpr uint8_t kLoading = 0x04;  // the finger lifted, and the rows wait for their load under the letter
constexpr uint8_t kPhase = 0x08;    // the finger on the rail: the card is on the glass; kLoading: the spinner's
                                    // clock as last seen (a step each change)
constexpr uint8_t kSteps = 0x70;    // the finger on the rail: the pieces filled around the card; kLoading: the
                                    // wait's steps so far
constexpr uint8_t kSwallow = 0x80;  // a finger landed on the rows under the letter: its touch is nobody's

constexpr uint8_t steps(uint8_t bits) { return static_cast<uint8_t>((bits & kSteps) >> 4); }
constexpr uint8_t withSteps(uint8_t bits, uint8_t n) {
  return static_cast<uint8_t>((bits & ~kSteps) | ((n << 4) & kSteps));
}
// The card is on the glass (the finger on the rail and its card drawn, or
// the rows awaited under it).
constexpr bool carded(uint8_t bits) { return (bits & kUp) && (bits & (kLoading | kPhase)); }

// The scrub's event: the finger's first move on the rail, or one back on it
// while the rows of its last lift were awaited.
struct Take {
  uint8_t bits = 0;
  bool took = false;         // the letter takes the band now: nothing is drawn under it from here
  bool spinnerGoes = false;  // the wait's spinner is on the glass: its box is filled
};
constexpr Take take(uint8_t bits) {
  if (!(bits & kUp)) return Take{static_cast<uint8_t>((bits & (kOn | kSwallow)) | kUp), true, false};
  if (bits & kLoading) {
    // (The card is up and the band around it clear: the wait saw to both.)
    return Take{static_cast<uint8_t>((bits & (kOn | kSwallow)) | kUp | kPhase | (kPieces << 4)), false,
                steps(bits) >= kSpinFirst};
  }
  return Take{bits, false, false};
}
// The card was put on the glass under the finger.
constexpr uint8_t cardDrawn(uint8_t bits) { return static_cast<uint8_t>(bits | kPhase); }
// The next piece of the rows around the card to fill, the finger on the
// rail; -1: none (the card isn't up yet, all are filled, or the finger has
// lifted).
constexpr int nextPiece(uint8_t bits) {
  if (!(bits & kUp) || (bits & kLoading) || !(bits & kPhase) || steps(bits) >= kPieces) return -1;
  return steps(bits);
}
constexpr uint8_t pieceFilled(uint8_t bits) { return withSteps(bits, static_cast<uint8_t>(steps(bits) + 1)); }

// A touch's first event on the list (its Down, or the DragStart of a swipe
// up from the button strip, which has none): with the letter over the rows
// it is swallowed whole unless it lands on the rail. And its last.
constexpr uint8_t touchBegins(uint8_t bits, bool onRail, bool fromStrip) {
  const uint8_t b = static_cast<uint8_t>(bits & ~kSwallow);
  return (b & kUp) && (fromStrip || !onRail) ? static_cast<uint8_t>(b | kSwallow) : b;
}
constexpr uint8_t touchEnds(uint8_t bits) { return static_cast<uint8_t>(bits & ~kSwallow); }

// The rows under the letter may load now (their covers: the card worker
// isn't held for them): the finger has lifted and the letter waits for
// them, or it rests on the rail (`restedForCovers`: kCoverRestMs).
constexpr bool waits(uint8_t bits, bool moving, bool onRail, bool restedForCovers) {
  if (!(bits & kUp) || moving) return false;
  return (bits & kLoading) || (onRail && restedForCovers);
}

// ---- a pass after the lift ----
// The rows of where the finger left the rail are rendered into their
// sprites first (the caller's: their covers are asked for by it), so
// `loading` says whether any of them still waits for something.
enum class Lift : uint8_t {
  Drop,    // the card never came up (a flick shorter than a frame, or no frame allowed): no letter to wait
           // under; the band is owed as after any jump, the next frame's
  Hold,    // nothing in this pass: no frame may be drawn, or the wait's clock hasn't stepped
  Reveal,  // the letter gives the band back: drawn whole in this pass, its rows together
  Begin,   // the rows wait for their load: what is left of the rows around the card is filled, then the wait's
           // clock starts
  Step,    // a step of the wait, nothing drawn (too early for the spinner, or no frame may be drawn)
  Spin,    // a step of the wait, the spinner drawn at `spin`
};
struct LiftIn {
  uint8_t bits = 0;
  bool loading = false;   // a row on screen waits for its cover
  bool frameDue = false;  // a frame may be drawn in this pass (the frame clock's word, and the scroll governor's)
  bool phase = false;     // the spinner's clock now: (ms / kSpinMs) & 1
};
struct LiftOut {
  Lift act = Lift::Hold;
  uint8_t bits = 0;  // the state after it (Begin: once the pieces are filled)
  uint8_t spin = 0;  // Spin: which dot is lit
};
constexpr LiftOut lift(const LiftIn& in) {
  const bool first = !(in.bits & kLoading);
  if (first && !(in.bits & kPhase)) return LiftOut{Lift::Drop, static_cast<uint8_t>(in.bits & kOn), 0};
  const uint8_t n = first ? 0 : steps(in.bits);
  if (!in.loading || n >= kMaxSteps) {
    // (The band when a frame may be drawn: a list's frame as any other.)
    if (!in.frameDue) return LiftOut{Lift::Hold, in.bits, 0};
    return LiftOut{Lift::Reveal, static_cast<uint8_t>(in.bits & kOn), 0};
  }
  if (first) {
    // (A lift within the first passes: the rows around the card go at once,
    // when a frame may be drawn.)
    if (steps(in.bits) < kPieces && !in.frameDue) return LiftOut{Lift::Hold, in.bits, 0};
    return LiftOut{Lift::Begin,
                   static_cast<uint8_t>((in.bits & ~(kSteps | kPhase)) | kLoading | (in.phase ? kPhase : 0)), 0};
  }
  if (in.phase == static_cast<bool>(in.bits & kPhase)) return LiftOut{Lift::Hold, in.bits, 0};
  const uint8_t bits = static_cast<uint8_t>((withSteps(in.bits, static_cast<uint8_t>(n + 1)) & ~kPhase) |
                                            (in.phase ? kPhase : 0));
  if (n + 1 < kSpinFirst || !in.frameDue) return LiftOut{Lift::Step, bits, 0};
  return LiftOut{Lift::Spin, bits, static_cast<uint8_t>(n + 1 - kSpinFirst)};
}

// ---- a letter on the card ----
// The glyph is drawn on its line (a square of kGlyphLine) at the font's
// size; `ink` is where its ink lies there. Of the window around the ink's
// middle (kGlyphWin, held inside the line), the ink's box and a pixel more
// each way is laid in at kZoom (a pixel of the result takes from the two of
// the source it lies between, so the ink reaches one further than its own
// pixels): `sx, sy, sw, sh` on the line, onto `on` on the card. The rest of
// the window is the card's colour already.
struct Zoom {
  int sx = 0, sy = 0, sw = 0, sh = 0;
  pixelzoom::Box on;
};
constexpr int held(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
constexpr Zoom zoom(const pixelzoom::Box& ink) {
  const int wx = held((ink.x0 + ink.x1 - kGlyphWin) / 2, 0, kGlyphLine - kGlyphWin);
  const int wy = held((ink.y0 + ink.y1 - kGlyphWin) / 2, 0, kGlyphLine - kGlyphWin);
  const int x0 = held(ink.x0 - 1, wx, wx + kGlyphWin), y0 = held(ink.y0 - 1, wy, wy + kGlyphWin);
  const int x1 = held(ink.x1 + 1, wx, wx + kGlyphWin), y1 = held(ink.y1 + 1, wy, wy + kGlyphWin);
  Zoom z;
  z.sx = x0;
  z.sy = y0;
  z.sw = x1 > x0 ? x1 - x0 : 0;
  z.sh = y1 > y0 ? y1 - y0 : 0;
  z.on = pixelzoom::Box{kInset + (x0 - wx) * kZoom, kInset + (y0 - wy) * kZoom, kInset + (x1 - wx) * kZoom,
                        kInset + (y1 - wy) * kZoom};
  return z;
}
// The whole card, and the letter's whole box on it.
constexpr pixelzoom::Box kCard{0, 0, kCardPx, kCardPx};
constexpr pixelzoom::Box kGlyphBox{kInset, kInset, kInset + kGlyphWin * kZoom, kInset + kGlyphWin * kZoom};
// A box is one of a letter's on the card (what the list kept of the last
// one: anything else means nothing is known of it).
constexpr bool onCard(const pixelzoom::Box& b) {
  return b.x0 >= 0 && b.y0 >= 0 && b.x1 > b.x0 && b.y1 > b.y0 && b.x1 <= kCardPx && b.y1 <= kCardPx;
}
// What a new letter changes on the card: what the one before it and it
// inked between them.
constexpr pixelzoom::Box joined(const pixelzoom::Box& a, const pixelzoom::Box& b) {
  return pixelzoom::Box{a.x0 < b.x0 ? a.x0 : b.x0, a.y0 < b.y0 ? a.y0 : b.y0, a.x1 > b.x1 ? a.x1 : b.x1,
                        a.y1 > b.y1 ? a.y1 : b.y1};
}

// ---- a lift's smear ----
// A fingertip rolls as it leaves the glass: the panel reads it a little off
// where it rested, for a sample or two (on the Core2, 9 to 18 ms before the
// lift in half the lifts of a hand that had paused; a px of the rail is a
// dozen albums of a large library, so the list came back a screen or more
// from the letter paused on). ScrubPacer::smeared() says when a lift
// follows such a move (at most kSmearMoves changes since the rest whose
// rows were kept, the last within kSmearMs); here, where the list goes
// then: back to where the finger rested, if the lift's place is no
// further from it than kSmearPx of the rail's travel.
constexpr uint8_t kSmearMoves = 2;
constexpr uint32_t kSmearMs = 30;
constexpr int kSmearPx = 5;
// Where the finger rested: the first of the rows kept for it (a scrub asks
// for whole rows: ListLayout::scrubOffset()); at the list's end, the end.
constexpr int32_t restedOffset(uint32_t keptFirst, int32_t maxOffset, int pitch) {
  const int32_t at = static_cast<int32_t>(keptFirst) * pitch;
  return maxOffset - at < pitch ? maxOffset : at;
}
// How far a smear reaches: kSmearPx of the rail's `travelPx` (its track
// less its thumb) in the list's lines, and a row for the rounding.
constexpr int32_t smearReach(int32_t maxOffset, int travelPx, int pitch) {
  return kSmearPx * (maxOffset / (travelPx > 0 ? travelPx : 1)) + pitch;
}
// The lift at `offset` is the smear of a finger that rested at `rested`.
constexpr bool smearBack(int32_t offset, int32_t rested, int32_t reach) {
  const int32_t far = offset > rested ? offset - rested : rested - offset;
  return far != 0 && far <= reach;
}

}  // namespace scrubletter
