// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// Now Playing (the tab bar spec §6.1, mockups 01-04, with the review's
// grafts): the cover, the title, the artist and the album as two plain
// rows, the progress and times, the transport, and under it the volume
// keys (the volume design's E1, 2026-11-29: the level between a - over the
// A button and a + over C, which step it; nothing there takes a touch).
// Two menus, one job each (docs/QUEUE-MODES.md): a tap anywhere on the
// cover or the text opens the navigation menu (Add to playlist…, the
// playlist picker for the track; Go to artist, album, folder), "..." the
// playback menu (Shuffle, Repeat, Sleep timer, Auto DJ: that row opens
// Auto DJ's page over this one); the transport's first
// zone, "DJ", switches Auto DJ (it was the volume button). While play
// waits for the headphones, a spinner for play and the
// waiting panel (PlayGate) in the title strip and the rows. The layout is
// in Pages.h. The "..." zone reaches the screen's edge.
//
// The progress line is a seek bar (docs/SEEK-BAR.md): SeekBar has the
// mapping and the touch, this page the drawing and the one call to the
// player at the end of a touch (ui_.player().seek(), as the Queue page
// edits: a seek never starts or raises sound, so neither PlayGate nor the
// pocket rule is asked). onEvent() only moves the model and plays the
// touch's ticks; update() draws, the pressed look and the end of a scrub at
// once, a scrub's frames only on the frame deadlines. One log line per
// touch on the bar, when it ends. The line is the track's waveform when the
// card has one (app/Waves): lib/core/WaveBar has its rows, its inks and which
// pass draws what, this page the drawing; the shape stays in Waves' record, so
// a repaint draws it with no card read.
#include <algorithm>
#include <cstdio>
#include <cstring>

#include "AutoDjJoin.h"
#include "AutoDjView.h"
#include "IdView.h"
#include "IdlePolicy.h"
#include "LibraryText.h"
#include "SheetLayout.h"
#include "TextFit.h"
#include "TitleLayout.h"
#include "TrackCatalog.h"
#include "UiStrings.h"
#include "UiText.h"
#include "WaveBar.h"
#include "app/Psram.h"
#include "ui/Fonts.h"
#include "ui/Gfx.h"
#include "ui/Icons.h"
#include "ui/Pages.h"
#include "ui/Theme.h"
#include "ui/Ui.h"

namespace ui {

using uistr::S;
using uitext::repeatMode;

namespace {

constexpr int kCoverX = 12, kCoverY = 40, kCoverPx = 96;
constexpr int kTextX = 120;       // the title's and the rows' text
constexpr int kColumnX = 112;     // what's right of the cover (drawn and hit)
constexpr int kTextW = 190;       // the title's and the rows' text: x 120-310
constexpr int kTitleY = 38, kTitleH = 52;
// The artist and the album: plain rows of a Body line and 4 px, the
// artist's from where the title strip ends, the album's ending on the
// cover's last row (the room the old 40 px bands gave up went to the
// transport).
constexpr int kArtistY = 90, kArtistH = 23;
constexpr int kAlbumY = 113, kAlbumH = 23;
// The seek bar's strip (y 137-157), its text row (y 158-173) and the readout row
// over the rows above (y 110-136) are WaveBar's.
using wave::kReadoutH;
using wave::kReadoutY;
constexpr int kTextCellY = wave::kTextRowY - 1;  // y 157: the text row's Small line starts on the strip's last row
// The transport takes touches on y 168-217 (five zones of 64 x 50) and is
// drawn as 44 rows from y 174 (the text row's last 6 rows in its touch:
// drawn there, and the transport's to touch), down to the volume keys. A
// zone's pressed circle and the play button are r 21 (y 175-217); the "..."
// dots and the shuffle and repeat indicator under them are kModesDy above
// and below the middle row.
constexpr int kTransportY = 168, kTransportH = 50;
constexpr int kTransportDrawY = 174, kTransportDrawH = 44;
constexpr int kZoneW = 64;
constexpr int kPressR = 21, kPlayR = 21, kModesDy = 8;
// Auto DJ's plate (the active tab's, while it is on, waiting or paused).
constexpr int kPlateW = 52, kPlateH = 42;
// The volume keys (the volume design's E1, 2026-11-29): y 218-239. A and C,
// the buttons right under them (StripButtons' thirds: x 0-106 and 214-319),
// step the volume (ButtonPolicy), and a touch that lands on these rows over
// A or C presses that button too (Input::setKeyRows(): the user's taps went
// to the drawn - and +). The page itself takes no touch here: over B the
// rows are the glass's, and do nothing. Over each a half disc
// rises from the screen's bottom edge (the rest of it is the dot under the
// glass), ringed in the accent, with - or + in it; between them the level.
// While a finger is on A or C its key is lit, and for kValueMs after a step
// (theirs, the headphones', the Output tab's) the level shows its value.
constexpr int kLegendY = 218, kLegendH = 22;
constexpr int kKeyAX = 53, kKeyCX = 266, kKeyR = 15, kKeyRing = 2;
constexpr int kKeyGlyphY = 233;  // - and + (12 x 12) centred on it
constexpr int kLevelX = 76, kLevelW = 168, kLevelY = 230, kLevelH = 4;
constexpr int kValueY = 224, kValueW = 44, kValueH = 16;
constexpr uint32_t kValueMs = 1500;
constexpr uint32_t kSpinMs = 125;  // the waiting spinner: 8 steps a second
// The navigation area (the menu's touch, and its press look): everything
// above the seek bar's touch; lit on x 0-319, y 36-136.
constexpr int kNavBottom = kCoverY + kCoverPx + 1;  // 137: under the cover's frame
// The seek bar's touch: from the row under the navigation area down to the
// transport's (y 138-167), the full width, whether or not a play waits (the
// waiting buttons' touch ends at y 137). It stays where the band's was: only
// what is drawn in it moved.
constexpr int kBarTouchY = 138;
// The indicator's glyphs under the "..." dots, 4 px apart when both show.
constexpr int kModesGap = 4;
// The glance (Mode::Glance): its empty states end where the transport's
// strip starts (y 36-173), which has its one line as when a track plays.
constexpr int kGlanceEmptyH = kTransportDrawY - kContentY;  // 140

static_assert(SeekBar::kLineX + SeekBar::kLineW == kW - 12, "the seek bar's line is drawBar()'s");
static_assert(kTitleH == titlelayout::kStripH, "the title's lines are TitleLayout's");
static_assert(kArtistY == kTitleY + kTitleH, "the artist row starts where the title strip ends");
static_assert(kAlbumY == kArtistY + kArtistH, "the album row follows the artist's");
static_assert(kAlbumY + kAlbumH == kCoverY + kCoverPx, "the album row ends on the cover's last row");
static_assert(wave::kScreenW == kW, "the strip is the screen's width");
static_assert(wave::kStripY == kNavBottom, "the strip starts under the navigation area's lit rows");
static_assert(kReadoutY + kReadoutH == wave::kStripY, "the readout row ends where the strip starts");
static_assert(wave::kTextRowY == wave::kStripY + wave::kStripH, "the text row starts under the strip");
static_assert(wave::kTextRowY + wave::kTextRowH <= kTransportDrawY, "the text row ends above what the transport draws");
static_assert(wave::kTextRowY + wave::kTextRowH > kTransportY,
              "the text row's last rows are in the transport's touch, drawing only");
static_assert(wave::kStripAndTextH <= gfx::kStripH && kReadoutH <= gfx::kStripH,
              "each is drawn in the strip sprite, the strip and the text row both at once");
static_assert(wave::kStripAndTextH <= gfx::kBand, "the strip and the text row in one push are one bus hold");
static_assert(kTransportY + kTransportH == kLegendY, "the transport's touch ends on the volume keys");
static_assert(kLegendY + kLegendH == kH, "the volume keys reach the button strip");
static_assert(NowPlayingPage::kVolumeKeysY == kLegendY, "the rows that press A and C are the volume keys'");
static_assert(kTransportDrawH <= gfx::kStripH && kLegendH <= gfx::kStripH, "each is drawn in the strip sprite");
static_assert(kTransportDrawY + kTransportDrawH == kLegendY, "the drawn transport ends on the volume keys");
static_assert(kTransportDrawH / 2 - kPressR >= 1 && kTransportDrawH / 2 + kPressR < kTransportDrawH &&
                  kTransportDrawH / 2 - kPlayR >= 1,
              "the pressed circle and the play button are inside the transport's rows");
static_assert(kTransportDrawH / 2 - kPlateH / 2 >= 0 && kTransportDrawH / 2 + kPlateH / 2 <= kTransportDrawH,
              "Auto DJ's plate is inside the transport's rows");
static_assert(kKeyAX - kKeyR > 0 && kKeyCX + kKeyR < kW, "the keys are on the screen");
static_assert(kLevelX > kKeyAX + kKeyR && kLevelX + kLevelW < kKeyCX - kKeyR, "the level runs between the keys");
static_assert(kH - kKeyR > kLegendY && kKeyGlyphY - 6 > kH - kKeyR && kKeyGlyphY + 6 < kH,
              "the keys and their - and + are inside the volume keys' rows");
static_assert(kValueY >= kLegendY && kValueY + kValueH <= kH, "the value is inside the volume keys' rows");
static_assert(kBarTouchY == kNavBottom + 1, "the seek bar's touch starts under the navigation area");
static_assert(kBarTouchY < kTransportY, "the transport's touch starts under the seek bar's");
// The seek bar's off and back rows (SeekBar.h) follow the layout: back on
// the bar from the readout's second row, off 7 rows above the readout
// (onto the artist row).
static_assert(SeekBar::kBackAboveY == kReadoutY + 1, "back on the bar from the readout's second row");
static_assert(SeekBar::kOffAboveY == kReadoutY - 7, "off the bar onto the artist row");
static_assert(SeekBar::kLineX + uitext::kSeekReadoutW < SeekBar::kReadoutLeftX &&
                  SeekBar::kLineX + SeekBar::kLineW - uitext::kSeekReadoutW > SeekBar::kReadoutRightX,
              "the readout at its widest ends short of where the knob sends it across");

// m:ss, as the seek bar's readout has it (what the finger read is what the
// text row shows after the lift).
void mmss(uint32_t ms, char* buf, size_t size) { SeekBar::timeText(ms, buf, size); }

const char* repeatName(uint8_t mode) { return mode == 2 ? "one" : mode == 1 ? "all" : "off"; }

// A waveform's ink in the palette (Theme.h; WaveBar only names them).
uint16_t colourOf(wave::Ink ink) {
  switch (ink) {
    case wave::Ink::Accent: return accent::NowPlaying;
    case wave::Ink::Txt: return col::TXT;
    case wave::Ink::Soft: return col::SOFT;
    case wave::Ink::Dim: return col::DIM;
    case wave::Ink::Faint: return col::FAINT;
    case wave::Ink::BtnHi: return col::BTN_HI;
    case wave::Ink::Btn: return col::BTN;
    case wave::Ink::None: break;
  }
  return col::BG;
}

}  // namespace

uint32_t NowPlayingPage::playingAlbum() const {
  const AppState& s = ui_.state();
  const LibraryIndex* index = const_cast<Ui&>(ui_).library().index();
  if (s.current < 0 || !index || !index->ready() || s.trackId >= index->trackCount()) return LibraryIndex::kNone;
  return index->track(s.trackId).album;
}

void NowPlayingPage::enter(NavModel::PageRef& ref) {
  (void)ref;
  pressed_ = None;
  emptyPressed_ = -1;
  bar_.cancel();
  if (!cover_) {
    cover_ = psramNew<M5Canvas>();
    if (cover_) {
      cover_->setPsram(true);  // before createSprite(): otherwise internal RAM
      cover_->setColorDepth(16);
      if (!cover_->createSprite(kCoverPx + 2, kCoverPx + 2)) {
        psramDelete(cover_);
        cover_ = nullptr;
      }
    }
  }
  repaint();
}

void NowPlayingPage::leave() {
  // (The page went, or another screen took the display: a scrub ends with
  // nothing, unlogged. The next enter() paints it all.)
  bar_.cancel();
  pressed_ = None;
}

uint16_t NowPlayingPage::navBg() const {
  // The press look (a Down highlights): not while a play waits for the
  // headphones (the cover alone takes the touch then, and isn't lit).
  return pressed_ == Nav && !ui_.state().headphonesWait() ? col::ROW_SEL : col::BG;
}

void NowPlayingPage::fillNav() {
  // What the navigation area's pieces don't cover, in its look: the rows
  // above the title, row 38 left of the column, beside the cover's frame,
  // and the row under the album row right of it.
  const uint16_t bg = navBg();
  gfx::fill(0, kContentY, kW, kTitleY - kContentY, bg);
  gfx::fill(0, kTitleY, kColumnX, kCoverY - 1 - kTitleY, bg);
  gfx::fill(0, kCoverY - 1, kCoverX - 1, kCoverPx + 2, bg);
  gfx::fill(kCoverX + kCoverPx + 1, kCoverY - 1, kColumnX - (kCoverX + kCoverPx + 1), kCoverPx + 2, bg);
  gfx::fill(kColumnX, kAlbumY + kAlbumH, kW - kColumnX, kNavBottom - (kAlbumY + kAlbumH), bg);
}

void NowPlayingPage::drawNav() {
  // The press look on or off: the cover is left as it is (no fill overlaps
  // its frame). A scrub's readout still up (its lift not drawn yet) goes
  // first.
  if (drawn_.scrubUp) endScrub();
  fillNav();
  drawTitle();
  drawMiddle();
}

void NowPlayingPage::repaint() {
  if (ui_.state().current < 0) {
    drawn_ = Drawn{};  // the empty state, all of it
    update(0, false, false);
    return;
  }
  // What the pieces don't cover: the navigation area's gaps (in its look),
  // the rows between the text row and the transport, and the transport's
  // lower margin.
  fillNav();
  gfx::fill(0, wave::kTextRowY + wave::kTextRowH, kW, kTransportDrawY - (wave::kTextRowY + wave::kTextRowH), col::BG);
  gfx::fill(0, kTransportDrawY + kTransportDrawH, kW, kH - (kTransportDrawY + kTransportDrawH), col::BG);
  drawn_ = Drawn{};
  update(0, false, false);
}

bool NowPlayingPage::showsCover(uint32_t album) const { return album == playingAlbum(); }

void NowPlayingPage::thumbReady(uint32_t album) {
  if (album == playingAlbum() && !drawn_.coverShown) drawCover();
}

void NowPlayingPage::put(M5Canvas& c, int x, int y, int w, int h) {
  if (drawn_.valid) {
    gfx::pushWhole(c, x, y, w, h);
  } else {
    gfx::push(c, x, y, w, h);
  }
}

void NowPlayingPage::putRows(M5Canvas& c, int x, int y, int w, int sy0, int sy1) {
  if (drawn_.valid) {
    gfx::pushRowsWhole(c, x, y, w, sy0, sy1);
  } else {
    gfx::pushRows(c, x, y, w, sy0, sy1);
  }
}

void NowPlayingPage::drawCover() {
  const uint32_t album = playingAlbum();
  const uint16_t* px = album != LibraryIndex::kNone ? ui_.thumbs().get(album, ThumbCache::Size::Large) : nullptr;
  drawn_.coverAlbum = album;
  drawn_.coverShown = px != nullptr;
  // While a finger scrubs, the readout row covers the cover's lowest rows:
  // only what is above it goes to the screen now, the rest at the lift
  // (endScrub()). A thumbnail that arrives mid-scrub can't cut the readout.
  const int shownRows = drawn_.scrubUp ? kReadoutY - (kCoverY - 1) : kCoverPx + 2;
  if (!cover_) {
    gfx::fill(kCoverX, kCoverY, kCoverPx, drawn_.scrubUp ? kReadoutY - kCoverY : kCoverPx, col::CARD);
    return;
  }
  M5Canvas& c = *cover_;
  c.fillSprite(col::DIV);  // the frame
  if (px) {
    c.pushImage(1, 1, kCoverPx, kCoverPx, reinterpret_cast<const lgfx::swap565_t*>(px));
  } else {
    // The placeholder: no cover, or not made yet.
    c.fillRect(1, 1, kCoverPx, kCoverPx, col::CARD);
    c.fillCircle(1 + kCoverPx / 2, 1 + kCoverPx / 2, 28, col::BTN);
    icons::drawCentred(c, icons::kNote, 1 + kCoverPx / 2, 1 + kCoverPx / 2, ui_.state().current >= 0 ? col::DIM : col::FAINT);
  }
  putRows(c, kCoverX - 1, kCoverY - 1, kCoverPx + 2, 0, shownRows);
}

void NowPlayingPage::drawTitle(int rows) {
  using namespace uitext;
  const AppState& s = ui_.state();
  M5Canvas& c = gfx::strip();
  Fonts& f = Fonts::instance();
  const int w = kW - kColumnX;
  const int h = rows > 0 && rows < kTitleH ? rows : kTitleH;
  const uint16_t bg = navBg();
  // The strip is filled here, so its lines are drawn with no background
  // (the ink as both colours: blended over the strip, Fonts::draw()). A
  // line's row is taller than the pitch (Bold's 19 rows 17 apart, Title's
  // 27 rows 26 apart: TitleLayout), so a line drawn with its background
  // would erase the ink of the line above in the rows they share: a
  // descender's or a CJK glyph's lowest row.
  c.fillRect(0, 0, w, kTitleH, bg);
  char title[160];
  snprintf(title, sizeof(title), "%s", tr(S::now_playing_title_none));
  if (s.current >= 0) ui_.player().catalog().title(s.trackId, title, sizeof(title));
  const uint16_t ink = s.current >= 0 ? col::TXT : col::DIM;
  const int x = kTextX - kColumnX;
  if (s.headphonesWait()) {
    // The wait's status takes the strip's lower lines: the title on one
    // line over "Waiting for SPYDRONE…" (amber) and "try 2 of 3".
    f.draw(c, Font::Bold, title, x, 9, kTextW, ink, ink);
    char line[96];
    if (s.btName[0]) {
      trf(line, sizeof(line), S::now_playing_waiting_for, s.btName);
    } else {
      trf(line, sizeof(line), S::now_playing_waiting_for_headphones);
    }
    f.draw(c, Font::Small, line, kWaitTextX, 26, kWaitTextW, col::AMBER, col::AMBER);
    const BtLink& l = s.btLink;
    if (l.phase == BtLink::Phase::Paging && l.attempt > 0) {
      trf(line, sizeof(line), S::now_playing_wait_try, l.attempt, l.attempts > l.attempt ? l.attempts : l.attempt);
    } else if (l.phase == BtLink::Phase::Scanning || l.phase == BtLink::Phase::Backoff) {
      trf(line, sizeof(line), S::now_playing_wait_looking);
    } else {
      trf(line, sizeof(line), S::now_playing_wait_connecting);
    }
    f.draw(c, Font::Small, line, kWaitTextX, 43, kWaitTextW, col::DIM, col::DIM);
    put(c, kColumnX, kTitleY, w, h);
    return;
  }
  // Two big lines (Title), else up to three smaller ones (Bold): too long
  // for two, or with a glyph from the store in it (Chinese, Japanese,
  // Korean, or a symbol only the store has, such as ☆ or ♪), whose 16 px
  // glyphs are then drawn bold beside Latin of their size (TitleLayout).
  char lines[titlelayout::kMaxLines][titlelayout::kLineSize];
  const titlelayout::Lines l =
      titlelayout::wrap(f.fit(Font::Title), f.fit(Font::Bold), f.fromStore(Font::Title, title), title, kTextW, lines);
  for (int i = 0; i < l.count; ++i) {
    f.draw(c, l.bold ? Font::Bold : Font::Title, lines[i], x, titlelayout::lineY(l, i), kTextW, ink, ink);
  }
  put(c, kColumnX, kTitleY, w, h);
}

void NowPlayingPage::repaintHeader() {
  // The states with a layout of their own (nothing loaded, no card, a play
  // that waits): all of it, as before.
  const AppState& s = ui_.state();
  if (s.current < 0 || drawn_.empty || drawn_.noCard || drawn_.waiting || s.headphonesWait()) {
    repaint();
    return;
  }
  constexpr int kRowEnd = kContentY + Toast::kH;  // 72: the row a toast covers ends here
  const uint16_t bg = navBg();
  // The navigation area's fills in the row (fillNav()'s, cut at its end).
  gfx::fill(0, kContentY, kW, kTitleY - kContentY, bg);
  gfx::fill(0, kTitleY, kColumnX, kCoverY - 1 - kTitleY, bg);
  gfx::fill(0, kCoverY - 1, kCoverX - 1, kRowEnd - (kCoverY - 1), bg);
  gfx::fill(kCoverX + kCoverPx + 1, kCoverY - 1, kColumnX - (kCoverX + kCoverPx + 1), kRowEnd - (kCoverY - 1), bg);
  // The cover's rows in it, from its sprite as drawn (none: the card's
  // colour, as drawCover() has it then); the title strip's.
  const int coverRows = kRowEnd - (kCoverY - 1);
  if (cover_) {
    putRows(*cover_, kCoverX - 1, kCoverY - 1, kCoverPx + 2, 0, coverRows);
  } else {
    gfx::fill(kCoverX, kCoverY, kCoverPx, kRowEnd - kCoverY, col::CARD);
  }
  drawTitle(kRowEnd - kTitleY);
}

void NowPlayingPage::drawArtistAlbum() {
  const AppState& s = ui_.state();
  M5Canvas& c = gfx::strip();
  Fonts& f = Fonts::instance();
  const TrackCatalog& cat = ui_.player().catalog();
  const bool lib = s.current >= 0 && !TrackCatalog::isBuiltin(s.trackId);
  const int w = kW - kColumnX;
  const int x = kTextX - kColumnX;
  const uint16_t bg = navBg();
  // Both rows in one push: plain text, no "›" (neither is a control of its
  // own: the whole area opens the navigation menu).
  c.fillRect(0, 0, w, kArtistH + kAlbumH, bg);
  // The track's artist (its tag's, else its album's line, else its artist
  // folder); its album's name, and its year when the whole fits.
  const char* artist = lib ? cat.artist(s.trackId) : s.current >= 0 ? tr(S::now_playing_builtin_artist) : "";
  if (lib && !artist[0]) artist = tr(S::now_playing_unknown_artist);
  f.draw(c, Font::Body, artist, x, kArtistH / 2, kTextW, col::SOFT, bg);
  if (lib) {
    const char* album = cat.album(s.trackId);
    if (!album[0]) album = tr(S::library_loose_tracks);
    const uint16_t year = cat.year(s.trackId);
    char line[300];
    if (year) {
      snprintf(line, sizeof(line), "%s%s%u", album, librarytext::kDot, static_cast<unsigned>(year));
      if (f.width(Font::Body, line) <= kTextW) album = line;
    }
    f.draw(c, Font::Body, album, x, kArtistH + kAlbumH / 2, kTextW, col::DIM, bg);
  }
  put(c, kColumnX, kArtistY, w, kArtistH + kAlbumH);
}

bool NowPlayingPage::seekable() const {
  const AppState& s = ui_.state();
  return s.current >= 0 && !s.failed && s.seekable && SeekBar::seekable(s.durationMs);
}

wave::Strip NowPlayingPage::stripNow(bool shapeComing) const {
  const AppState& s = ui_.state();
  return wave::stripOf(bar_, seekable(), s.play == PlayState::Playing, s.positionMs, s.durationMs, ui_.waves().shape(),
                       s.trackId, ui_.waves().version(), s.durationKnown, drawn_.strip, shapeComing);
}

// The strip's x rx..rx + rw - 1, all of it or the part a moved playhead needs, into
// `c`'s rows 0-20, the columns that overlap it: everything is drawn at x - rx, what
// falls left of the part is the sprite's to clip, and what falls right of it isn't
// pushed.
void NowPlayingPage::drawBar(M5Canvas& c, const wave::Strip& now, int rx, int rw) {
  c.fillRect(0, 0, rw, wave::kStripH, col::BG);
  // (Its background alone while the track's shape is on its way: wave::stripOf().)
  if (now.fill == wave::Fill::Blank) return;
  const wave::Inks in = wave::inksOf(now.look);
  if (now.fill == wave::Fill::Bars) {
    // (A Bars strip has the record: fillOf().)
    const wave::Shape& shape = *ui_.waves().shape();
    const int reach = wave::reachX(bar_.lengthMs());  // (only a scrub's inks ask: the rest have no reach)
    const wave::ColumnRange columns = wave::columnsIn(rx, rw);
    for (int i = columns.first; i <= columns.last; ++i) {
      const int h = shape.heights[i];
      c.fillRect(wave::columnX(i) - rx, wave::barTop(h) - wave::kStripY, wave::kColumnW, wave::barRows(h),
                 colourOf(wave::barInk(now.look, i, now.playheadX, reach)));
    }
    if (in.marker != wave::Ink::None && !bar_.staying()) {
      c.fillRect(now.markerX - 1 - rx, 0, wave::kPlayheadW, wave::kStripH, colourOf(in.marker));
    }
    c.fillRect(now.playheadX - 1 - rx, 0, wave::kPlayheadW, wave::kStripH, colourOf(in.playhead));
  } else {
    drawLine(c, now, rx);
  }
  // The knob last.
  if (in.knob != wave::Ink::None) {
    c.fillCircle(now.playheadX - rx, wave::kCentreRow, wave::kKnobR, colourOf(in.knob));
    if (in.knobDot != wave::Ink::None) {
      c.fillCircle(now.playheadX - rx, wave::kCentreRow, wave::kKnobDotR, colourOf(in.knobDot));
    }
  }
}

void NowPlayingPage::drawLine(M5Canvas& c, const wave::Strip& now, int rx) {
  using namespace wave;
  const int x0 = SeekBar::kLineX - rx, w = SeekBar::kLineW;
  const int fill = now.playheadX - SeekBar::kLineX;  // the fill's width
  if (now.look == Look::Inert || now.look == Look::RestPlaying || now.look == Look::RestPaused) {
    if (now.fill == Fill::Dots) {
      for (int x = x0; x < x0 + w; x += kDotStep) c.fillRect(x, kDotsRow, kDotW, kDotsH, col::DIV);  // unknown length
      return;
    }
    const uint16_t ink = now.playing ? accent::NowPlaying : col::DIM;
    c.fillRoundRect(x0, kThinRow, w, kThinH, kThinR, col::DIV);
    if (fill > 0) c.fillRoundRect(x0, kThinRow, fill, kThinH, kThinR, ink);
    // (It can be moved: not on the glance, where nothing can.)
    if (now.look != Look::Inert && !readOnly_) c.fillCircle(x0 + fill, kCentreRow, kRestKnobR, ink);
    return;
  }
  // A finger on it (pressed, scrubbing, off): the line thickens to 6 px.
  if (now.look == Look::Scrubbing) {
    // To the reach (the length less 6 s); past it, faint dots: the knob
    // stops there, and the dots say why. The marker shows where it plays
    // (hidden while the knob is on it).
    const int reach = reachX(bar_.lengthMs()) - SeekBar::kLineX;
    c.fillRoundRect(x0, kThickRow, reach, kThickH, kThickR, col::DIV);
    for (int x = x0 + reach + kDotW; x + kDotW <= x0 + w; x += kDotStep) {
      c.fillRect(x, kDotsRow, kDotW, kDotsH, col::FAINT);
    }
    if (fill > 0) c.fillRoundRect(x0, kThickRow, fill, kThickH, kThickR, accent::NowPlaying);
    if (!bar_.staying()) c.fillRect(now.markerX - 1 - rx, kLineMarkerRow, kPlayheadW, kLineMarkerH, col::DIM);
  } else {
    // Pressed: the accent, even paused (it is the active control); off:
    // dim, to where it plays.
    c.fillRoundRect(x0, kThickRow, w, kThickH, kThickR, col::DIV);
    if (fill > 0) c.fillRoundRect(x0, kThickRow, fill, kThickH, kThickR, colourOf(inksOf(now.look).played));
  }
}

// The text row: the elapsed time, "Paused, 4 of 16 · SPYDRONE" and the sleep
// timer's moon, the length. A draw of its own, y 158-173, into `c` with the Small
// line's first row on its row `top`: that row, y 157, is the strip's, and isn't
// pushed as the text row's.
void NowPlayingPage::drawProgressText(M5Canvas& c, int top) {
  const AppState& s = ui_.state();
  Fonts& f = Fonts::instance();
  const bool paused = s.play != PlayState::Playing;
  const int x0 = SeekBar::kLineX, w = SeekBar::kLineW;
  c.fillRect(0, top, kW, 1 + wave::kTextRowH, col::BG);
  char mid[128];
  char base[64] = "";  // "Paused, 4 of 16": the line without its output
  char warn[96] = "";  // "WH-1000XM4 (not connected)": never dropped for the timer
  uint16_t mc = col::DIM;
  int midW = kMidW;  // the warning drawn alone has a little more (kNowPlayingWarnW)
  if (s.failed) {
    trf(mid, sizeof(mid), S::now_playing_cant_play);
    mc = col::RED;
  } else if (s.current < 0) {
    trf(mid, sizeof(mid), S::now_playing_queue_empty);
  } else {
    const S where = s.play == PlayState::Paused    ? S::now_playing_position_paused
                    : s.play == PlayState::Stopped ? S::now_playing_position_stopped
                    : s.play == PlayState::Waiting ? S::now_playing_position_waiting
                                                   : S::now_playing_position;
    trf(mid, sizeof(mid), where, s.current + 1, s.queueSize);
    snprintf(base, sizeof(base), "%s", mid);
    if (s.play != PlayState::Playing) mc = col::AMBER;
    // Where it plays (mockup 01's output line): "4 of 16 · SPYDRONE", when
    // it fits between the times. The headphones not connected (and no
    // wait saying so above): that alone, if both don't fit.
    char name[96], withOutput[192];
    const char* out = outputName(name, sizeof(name));
    if (s.onBluetooth && !s.btConnected && s.play != PlayState::Waiting) snprintf(warn, sizeof(warn), "%s", out);
    snprintf(withOutput, sizeof(withOutput), "%s%s%s", mid, librarytext::kDot, out);
    if (f.width(Font::Small, withOutput) <= kMidW) {
      snprintf(mid, sizeof(mid), "%s", withOutput);
    } else if (s.onBluetooth && !s.btConnected && s.play != PlayState::Waiting) {
      snprintf(mid, sizeof(mid), "%s", out);
      mc = col::AMBER;
      midW = uitext::kNowPlayingWarnW;
    }
  }
  // A line with a glyph from the store goes a row lower, the times with it: the
  // store's em box takes a Small line's rows 0-15, and row 0 isn't pushed. So
  // it shows the rows it did before the strip took y 157 (test_ui_library).
  const bool low = f.fromStore(Font::Small, mid) || f.fromStore(Font::Small, s.sleepShort);
  const int textY = top + wave::kTextCentreY - kTextCellY + (low ? 1 : 0);
  char t[24];
  if (s.current >= 0) {
    mmss(s.positionMs, t, sizeof(t));
    f.draw(c, Font::Small, t, x0, textY, 60, paused ? col::AMBER : col::SOFT, col::BG);
    if (s.durationMs > 0) {
      mmss(s.durationMs, t, sizeof(t));
    } else {
      snprintf(t, sizeof(t), "--:--");
    }
    f.draw(c, Font::Small, t, x0 + w, textY, 60, col::SOFT, col::BG, Fonts::Align::Right);
  }
  // The sleep timer: a moon and "23 min" ("track", "45 s", "fading") after
  // the line; what gives way when both don't fit is uitext::sleepLineFit()'s
  // (the output's name first; never the headphones' not-connected warning).
  if (s.sleepShort[0] && s.current >= 0 && !s.failed) {
    using namespace uitext;
    using Text = SleepLine::Text;
    const int sw = kSleepMoonW + f.width(Font::Small, s.sleepShort);
    // (The warning in its room at most: a longer name is cut, as without
    // the timer.)
    const int warnW = warn[0] ? std::min(f.width(Font::Small, warn), kNowPlayingWarnW) : -1;
    const SleepLine fit = sleepLineFit(f.width(Font::Small, mid), f.width(Font::Small, base), warnW, sw, kMidW);
    const char* text = fit.text == Text::Full ? mid : fit.text == Text::Base ? base : fit.text == Text::Warn ? warn : "";
    const uint16_t tc = fit.text == Text::Warn ? col::AMBER : mc;
    const int tw = !text[0] ? 0 : fit.text == Text::Warn ? warnW : f.width(Font::Small, text);
    const int lineX = kW / 2 - fit.width / 2;
    if (text[0]) f.draw(c, Font::Small, text, lineX, textY, tw, tc, col::BG);
    const int sx = text[0] ? lineX + tw + kSleepGap : lineX;
    const uint16_t sc = s.sleepFading ? col::AMBER : col::SOFT;
    if (fit.moon) icons::drawMoon(c, sx, textY - 6, 11, sc);
    if (fit.moonText) f.draw(c, Font::Small, s.sleepShort, sx + kSleepMoonW, textY, sw - kSleepMoonW, sc, col::BG);
  } else {
    f.draw(c, Font::Small, mid, kW / 2, textY, midW, mc, col::BG, Fonts::Align::Centre);
  }
}

// What a pass draws of the seek bar: the strip's x rx..rx + rw - 1, all of it, a
// part, or none with no width, and what `text` says of the text row. A whole strip
// with the text row due is one push, y 137-173: the same px, in one bus hold. The
// text row goes into the sprite first: its Small line's first row is the strip's
// last, which the strip's fill takes back. (A blank only comes with a whole strip:
// only a finger's scrub has a look without text, and its frames are whole.)
void NowPlayingPage::drawSeekBar(const wave::Strip& now, int rx, int rw, wave::TextDraw text) {
  using wave::TextDraw;
  M5Canvas& c = gfx::strip();
  if (wave::pushedAsOne(wave::Region{rx, rw}, text)) {
    if (text == TextDraw::Draw) {
      drawProgressText(c, wave::kStripH - 1);
    } else {
      c.fillRect(0, wave::kStripH, kW, wave::kTextRowH, col::BG);
    }
    drawBar(c, now, 0, kW);
    put(c, 0, wave::kStripY, kW, wave::kStripAndTextH);
  } else {
    if (rw > 0) {
      drawBar(c, now, rx, rw);
      put(c, rx, wave::kStripY, rw, wave::kStripH);
    }
    if (text == TextDraw::Draw) {
      drawProgressText(c, 0);
      putRows(c, 0, kTextCellY, kW, 1, 1 + wave::kTextRowH);
    }
  }
  if (rw > 0) drawn_.strip = now;
  if (text != TextDraw::None) drawn_.textRow = text == TextDraw::Draw ? wave::TextRow::Shown : wave::TextRow::Blank;
}

void NowPlayingPage::drawReadout() {
  using namespace uitext;
  M5Canvas& c = gfx::strip();
  Fonts& f = Fonts::instance();
  c.fillRect(0, 0, kW, kReadoutH, col::BG);
  // Title (and the cancel's Bold) centred on the row's row 13, Small on row
  // 16: their baselines agree.
  constexpr int kBigY = wave::kReadoutBigRow, kSmallY = wave::kReadoutSmallRow;
  if (bar_.phase() == SeekBar::Phase::Off) {
    f.draw(c, Font::Bold, tr(S::now_playing_seek_cancel), kW / 2, kBigY, SeekBar::kLineW, col::AMBER, col::BG,
           Fonts::Align::Centre);
  } else {
    // The finger's second and the change; back where it plays, that second
    // and "no change". On the side away from the knob (a finger on the bar
    // covers what is above it).
    char big[16], small[48];
    if (bar_.staying()) {
      mmss(bar_.liveMs(), big, sizeof(big));
      snprintf(small, sizeof(small), "%s", tr(S::now_playing_seek_stay));
    } else {
      mmss(bar_.targetMs(), big, sizeof(big));
      SeekBar::changeText(bar_.targetMs(), bar_.liveMs(), small, sizeof(small));
    }
    const int bw = std::min(f.width(Font::Title, big), kSeekReadoutW);
    const int sw = std::max(0, std::min(f.width(Font::Small, small), kSeekReadoutW - bw - kSeekReadoutGap));
    const int x = bar_.readoutLeft() ? SeekBar::kLineX
                                     : SeekBar::kLineX + SeekBar::kLineW - (bw + kSeekReadoutGap + sw);
    f.draw(c, Font::Title, big, x, kBigY, bw, col::TXT, col::BG);
    if (sw > 0) f.draw(c, Font::Small, small, x + bw + kSeekReadoutGap, kSmallY, sw, col::DIM, col::BG);
  }
  // Entering the scrub's look (or after the middle was drawn again) while
  // a play waits: the buttons' upper halves (y 94-109) would stick out
  // above the readout, so the artist row goes too.
  if (!drawn_.scrubUp && ui_.state().headphonesWait()) {
    gfx::fill(kColumnX, kArtistY, kW - kColumnX, kArtistH, col::BG);
  }
  put(c, 0, kReadoutY, kW, kReadoutH);
  drawn_.scrubUp = true;
  drawn_.readout = bar_.readout();
}

void NowPlayingPage::endScrub() {
  // The rows the readout took back: their background, the cover's lowest
  // rows from its sprite (no re-render, no thumbnail lookup), then the
  // rows (or the waiting panel); the strip and the text row follow in their
  // rest look (update()).
  gfx::fill(0, kReadoutY, kW, kReadoutH, col::BG);
  drawn_.scrubUp = false;
  const int from = kReadoutY - (kCoverY - 1);  // the sprite's row on the readout's first
  if (cover_) {
    putRows(*cover_, kCoverX - 1, kCoverY - 1, kCoverPx + 2, from, kCoverPx + 2);
  } else {
    gfx::fill(kCoverX, kReadoutY, kCoverPx, kCoverY + kCoverPx - kReadoutY, col::CARD);
  }
  drawMiddle();
  drawn_.readout = SeekBar::Readout{};
}

const char* NowPlayingPage::outputName(char* buf, size_t size) const {
  const AppState& s = ui_.state();
  if (!s.onBluetooth) return tr(S::now_playing_output_speaker);
  if (s.btConnected) return s.btName[0] ? s.btName : tr(S::now_playing_output_headphones);
  // Not "connecting...": after a night they may only be looked for now
  // and then, and a play would wait for them.
  if (s.btName[0]) {
    trf(buf, size, S::now_playing_not_connected, s.btName);
  } else {
    trf(buf, size, S::now_playing_headphones_not_connected);
  }
  return buf;
}

uint32_t NowPlayingPage::outputSig() const {
  const AppState& s = ui_.state();
  const bool red = s.btLost || s.btSession.failed();
  uint32_t h = (s.onBluetooth ? 1u : 0u) | (s.btConnected ? 2u : 0u) | (red ? 4u : 0u);
  for (const char* p = s.btName; *p; ++p) h = h * 31u + static_cast<unsigned char>(*p);
  return h;
}

// What the waiting panel shows: the name, and how the connection goes.
uint32_t NowPlayingPage::waitSig() const {
  const AppState& s = ui_.state();
  uint32_t h = static_cast<uint32_t>(s.btLink.phase) * 131u + s.btLink.attempt * 7u + s.btLink.attempts;
  h = h * 31u + static_cast<uint32_t>(pressed_ + 1);
  for (const char* p = s.btName; *p; ++p) h = h * 31u + static_cast<unsigned char>(*p);
  return h;
}

void NowPlayingPage::drawMiddle() {
  // (The glance: the rows while a play waits too; its buttons can't be
  // pressed there, and the title strip says it waits.)
  if (ui_.state().headphonesWait() && !readOnly_) {
    drawWaiting();
  } else {
    drawArtistAlbum();
  }
}

// While a play waits for the headphones: [Play on speaker] and [Cancel] in
// the artist and album rows (Cancel reaches the screen's edge; the status is the title
// strip's, drawTitle()).
void NowPlayingPage::drawWaiting() {
  using namespace uitext;
  M5Canvas& c = gfx::strip();
  Fonts& f = Fonts::instance();
  const int w = kW - kColumnX;
  const int h = kArtistH + kAlbumH;
  // Neither is the accent: out loud is a choice, not the way on. Drawn
  // y 94-129, each taking y 90-137 (zoneAt()).
  c.fillRect(0, 0, w, h, col::BG);
  const uint16_t sp = pressed_ == WaitSpeaker ? col::BTN_HI : col::BTN;
  c.fillRoundRect(kWaitSpeakerX, 4, kWaitSpeakerW, 36, 8, sp);
  f.draw(c, Font::Body, tr(S::now_playing_play_on_speaker), kWaitSpeakerX + kWaitSpeakerW / 2, 22,
         kWaitSpeakerW - kWaitButtonPad, col::TXT, sp, Fonts::Align::Centre);
  const uint16_t cn = pressed_ == WaitCancel ? col::BTN_HI : col::BTN;
  c.fillRoundRect(kWaitCancelX, 4, kWaitCancelW, 36, 8, cn);
  f.draw(c, Font::Body, tr(S::now_playing_wait_cancel), kWaitCancelX + kWaitCancelW / 2, 22,
         kWaitCancelW - kWaitButtonPad, col::TXT, cn, Fonts::Align::Centre);
  put(c, kColumnX, kArtistY, w, h);
}

void NowPlayingPage::drawTransport() {
  const AppState& s = ui_.state();
  M5Canvas& c = gfx::strip();
  c.fillRect(0, 0, kW, kTransportDrawH, col::BG);
  const int cy = kTransportDrawH / 2;  // y 196
  if (readOnly_) {
    // The glance: nothing to press, so one line where the buttons are: what
    // opens them, the power button (dim). While the idle power-off counts
    // down its last 30 s, that countdown instead, in amber: its toast is
    // drawn nowhere in the dark, a touch on the glance isn't input, and the
    // glance isn't held lit, so this line is the listener's only warning
    // (the power button keeps the player on).
    char idle[128];  // (the toast's size: en.json's "bytes" for the message)
    const char* line = tr(S::glance_hint);
    uint16_t ink = col::DIM;
    if (s.idleWarnS) {
      IdlePolicy::warnText(s.idleWarnS, idle, sizeof(idle));
      line = idle;
      ink = col::AMBER;
    }
    Fonts::instance().draw(c, Font::Small, line, kW / 2, cy, uitext::kGlanceHintW, ink, col::BG, Fonts::Align::Centre);
    drawn_.idleWarnS = s.idleWarnS;
  } else {
    for (int z = 0; z < 5; ++z) {
      drawZoneInto(c, z, z * kZoneW + kZoneW / 2, cy, pressed_ == static_cast<Zone>(AutoDj + z));
    }
  }
  put(c, 0, kTransportDrawY, kW, kTransportDrawH);
  drawn_.shuffle = s.shuffle;
  drawn_.repeat = s.repeat;
  drawn_.autoDj = static_cast<uint8_t>(autodjview::rowState(s.autoDj));
}

void NowPlayingPage::drawZoneInto(M5Canvas& c, int z, int cx, int cy, bool down) {
  if (z == 0) {
    drawAutoDj(c, cx, cy, down);
    return;
  }
  if (down && z != 2) c.fillCircle(cx, cy, kPressR, col::BTN_HI);
  switch (z) {
    case 1: icons::drawCentred(c, icons::kPrev, cx, cy, col::TXT); break;
    case 2: drawPlayButton(c, cx, cy, down); break;
    case 3: icons::drawCentred(c, icons::kNext, cx, cy, col::TXT); break;
    default:
      // The dots always at the same height (they don't jump when the
      // indicator comes or goes); the indicator under them, on the
      // control that changes it.
      icons::drawCentred(c, icons::kMore, cx, cy - kModesDy, col::SOFT);
      drawModes(c, cx, cy + kModesDy);
      break;
  }
}

// Auto DJ's zone (the volume design's E1: the volume button's, before the
// volume went to A and C): "DJ", in the Title font. On: the active tab's
// plate behind it and the accent; on but adding nothing for now (waiting,
// paused: autodjview::rowState(), the "..." menu's row's words): the plate
// and amber; off: soft, no plate. A tap switches it, as that row does.
void NowPlayingPage::drawAutoDj(M5Canvas& c, int cx, int cy, bool down) {
  using autodjview::RowState;
  const RowState st = autodjview::rowState(ui_.state().autoDj);
  const bool lit = st != RowState::Off;
  uint16_t bg = col::BG;
  if (lit) {
    c.fillRoundRect(cx - kPlateW / 2, cy - kPlateH / 2, kPlateW, kPlateH, 8, col::ACT_BG);
    bg = col::ACT_BG;
  }
  if (down) {
    c.fillCircle(cx, cy, kPressR, col::BTN_HI);
    bg = col::BTN_HI;
  }
  const uint16_t ink = st == RowState::On ? accent::NowPlaying : lit ? col::AMBER : col::SOFT;
  Fonts::instance().draw(c, Font::Title, tr(S::now_playing_dj), cx, cy, kZoneW, ink, bg, Fonts::Align::Centre);
}

// One zone alone (64 x 44, 5.5 KB): its press look on a Down and off at the
// lift, the spinner's next step. The whole strip (28 KB) drew for each of
// those before: 12 ms a press, MEASURED (when it was 56 rows).
void NowPlayingPage::drawZone(int z) {
  M5Canvas& c = gfx::strip();
  c.fillRect(0, 0, kZoneW, kTransportDrawH, col::BG);
  drawZoneInto(c, z, kZoneW / 2, kTransportDrawH / 2, pressed_ == static_cast<Zone>(AutoDj + z));
  put(c, z * kZoneW, kTransportDrawY, kZoneW, kTransportDrawH);
}

// The volume keys and the level (y 218-239; kLegendY's note). `held`: the
// key a finger is on (0 A, 2 C; -1 none); `value`: the level's value shows.
// The glance's row is blank: nothing on it acts, A and C only wake it.
void NowPlayingPage::drawLegend(int held, bool value) {
  const AppState& s = ui_.state();
  M5Canvas& c = gfx::strip();
  c.fillRect(0, 0, kW, kLegendH, col::BG);
  const int volume = std::min<int>(s.volume, 100);
  const int fill = volume * kLevelW / 100;
  if (!readOnly_) {
    // The level, in the accent while it moves (as the seek bar's line under a
    // finger), then the keys: discs centred on the screen's bottom edge, so
    // only their top halves show.
    const int y = kLevelY - kLegendY;
    c.fillRoundRect(kLevelX, y, kLevelW, kLevelH, kLevelH / 2, col::DIV);
    if (fill > 0) {
      c.fillRoundRect(kLevelX, y, fill, kLevelH, kLevelH / 2, held >= 0 || value ? accent::NowPlaying : col::SOFT);
    }
    for (int k = 0; k < 2; ++k) {
      const int cx = k == 0 ? kKeyAX : kKeyCX;
      const bool lit = held == (k == 0 ? 0 : 2);
      c.fillCircle(cx, kLegendH, kKeyR, accent::NowPlaying);
      c.fillCircle(cx, kLegendH, kKeyR - kKeyRing, lit ? accent::NowPlaying : col::BTN);
      icons::drawCentred(c, k == 0 ? icons::kMinus : icons::kPlus, cx, kKeyGlyphY - kLegendY, lit ? col::DARK : col::TXT);
    }
    if (value) {
      // The value on the level's end, kept clear of the keys.
      char v[16];
      trf(v, sizeof(v), S::format_percent, volume);
      const int px = std::max(kLevelX + kValueW / 2, std::min(kLevelX + kLevelW - kValueW / 2, kLevelX + fill));
      const int top = kValueY - kLegendY;
      c.fillRoundRect(px - kValueW / 2, top, kValueW, kValueH, kValueH / 2, col::BTN_HI);
      Fonts::instance().draw(c, Font::Small, v, px, top + kValueH / 2, kValueW - 4, col::TXT, col::BTN_HI,
                             Fonts::Align::Centre);
    }
  }
  put(c, 0, kLegendY, kW, kLegendH);
  drawn_.volume = static_cast<uint8_t>(volume);
  drawn_.legendHeld = static_cast<int8_t>(held);
  drawn_.legendValue = value;
}

void NowPlayingPage::drawModes(M5Canvas& c, int cx, int cy) {
  // Shuffle then repeat (the loop; One's has a bold "1" beside it), centred
  // as a group, in the accent; bitmaps, so a pressed zone's circle shows
  // through. The widest group, shuffle and One, is 38 x 11 at x 269-306,
  // y 199-209: the pressed circle's width at its middle row
  // (tools/ui_icons.py checks it).
  const AppState& s = ui_.state();
  const icons::Icon* glyphs[2] = {};
  int n = 0;
  if (s.shuffle) glyphs[n++] = &icons::kShuffleSmall;
  if (s.repeat == 1) glyphs[n++] = &icons::kRepeatSmall;
  if (s.repeat == 2) glyphs[n++] = &icons::kRepeatOneSmall;
  if (n == 0) return;
  int width = (n - 1) * kModesGap;
  for (int i = 0; i < n; ++i) width += glyphs[i]->w;
  int x = cx - width / 2;
  for (int i = 0; i < n; ++i) {
    icons::draw(c, *glyphs[i], x, cy - glyphs[i]->h / 2, accent::NowPlaying);
    x += glyphs[i]->w + kModesGap;
  }
}

void NowPlayingPage::drawPlayButton(M5Canvas& c, int cx, int cy, bool down) {
  const PlayState play = ui_.state().play;
  const uint16_t disc = down ? col::SOFT : accent::NowPlaying;
  c.fillCircle(cx, cy, kPlayR, disc);  // y 175-217: above the volume keys
  if (play == PlayState::Waiting) {
    // A ring of 8 dots, one big (the step): waiting; a tap cancels.
    static const int8_t kDx[8] = {0, 8, 11, 8, 0, -8, -11, -8};
    static const int8_t kDy[8] = {-11, -8, 0, 8, 11, 8, 0, -8};
    for (int i = 0; i < 8; ++i) {
      const int age = (spin_ - i + 8) % 8;
      c.fillCircle(cx + kDx[i], cy + kDy[i], age == 0 ? 3 : age < 3 ? 2 : 1, col::DARK);
    }
    return;
  }
  icons::drawCentred(c, play == PlayState::Playing ? icons::kPause : icons::kPlay, cx + (play == PlayState::Playing ? 0 : 2),
                     cy, col::DARK);
}


void NowPlayingPage::emptyState(EmptyState& e) const {
  const AppState& s = ui_.state();
  if (!s.card && s.libraryTracks == 0) {
    noCardState(e, s.cardKind);
    return;
  }
  e.icon = &icons::kNote;
  e.title = tr(S::empty_nothing_playing_title);
  // (Fits: the longer one didn't. Unread: what plays next replaces the file, and a restart may bring it back.
  // Auto DJ's mood filter fitting no track: said, with no second button: frame dj-empty.)
  const bool noFit = autodjview::emptyNoFit(s.autoDj);
  e.lines = tr(s.queueUnread ? S::library_row_rescan_unread : noFit ? S::empty_no_track_fits : S::empty_pick_in_library);
  e.buttons[0] = tr(S::empty_open_library);
  e.buttonIcons[0] = &icons::kLibrary;
  if (autodjview::emptyButton(s.autoDj, s.libraryTracks)) {
    // A usable Auto DJ index: Auto DJ in Shuffle all's place (D4).
    e.buttons[1] = tr(S::empty_autodj);
    e.buttonIcons[1] = &icons::kAutoDj;
  } else if (s.libraryTracks > 0 && !noFit) {
    e.buttons[1] = tr(S::empty_shuffle_all);
    e.buttonIcons[1] = &icons::kShuffle;
  }
}

void NowPlayingPage::onEmptyEvent(const InputEvent& e) {
  using T = InputEvent::Type;
  EmptyState es;
  emptyState(es);
  const int b = emptyStateButtonAt(es, kContentY, kH - kContentY, e);
  if (e.type == T::Down) {
    emptyPressed_ = b;
    if (b >= 0) drawEmptyState(es, kContentY, kH - kContentY, accent::NowPlaying, emptyPressed_);
    return;
  }
  if (e.type != T::Tap && e.type != T::DragStart && e.type != T::Release && e.type != T::Cancel) return;
  const int was = emptyPressed_;
  emptyPressed_ = -1;
  if (was >= 0) drawEmptyState(es, kContentY, kH - kContentY, accent::NowPlaying, -1);
  if (e.type != T::Tap || was < 0) return;
  ui_.tick();
  const AppState& s = ui_.state();
  if (!s.card && s.libraryTracks == 0) {
    if (was == 1) {
      ui_.askFormat(false);  // (Format...: a card that is in, not FAT32 or unreadable)
    } else {
      ui_.retryCard();
    }
  } else if (was == 0) {
    ui_.showTab(NavModel::Tab::Library);
  } else if (es.buttonIcons[1] == &icons::kAutoDj) {
    ui_.autoDjStart();  // (the button this pass's emptyState() has: the one drawn)
  } else {
    ui_.shuffleAll();
  }
}

// What the waveform index is asked for (Waves reads nothing for the hash it
// holds, so a repaint and a library update's new ids cost this walk of the
// path in PSRAM, no card read). Behind the library update's fence there is no
// index and the player can't change track: the last want stays, and the update's
// end repaints. (Not inlined: the path's 512 B stay off update()'s frame.)
__attribute__((noinline)) void NowPlayingPage::wantWave() {
  const AppState& s = ui_.state();
  uint64_t hash = 0;  // (a built-in tone has none)
  if (!TrackCatalog::isBuiltin(s.trackId)) {
    const LibraryIndex* index = ui_.library().index();
    if (!index || !index->ready()) return;
    char path[autodj::Join::kPathBytes];
    if (!autodj::trackPathHash(*index, s.trackId, path, sizeof(path), &hash)) hash = 0;
  }
  ui_.waves().want(hash);
}

bool NowPlayingPage::update(uint32_t nowMs, bool frameDue, bool wholeRows) {
  (void)wholeRows;
  const AppState& s = ui_.state();
  // The seek bar's touch, on an entry that isn't current any more (a join
  // heard, a natural end, a skip from the headphones or the console, an
  // edit): it ends with nothing, and the rest of the touch goes nowhere (a
  // lift before this sees it is seek()'s Moved).
  if (bar_.active() && (s.current < 0 || s.currentKey != bar_.key())) {
    bar_.cancel();
    pressed_ = None;
    ui_.input().cancelTouch(nowMs);
    Serial.println("[ui] now playing: no seek (the track changed under the finger)");
  }
  if (bar_.active()) bar_.live(s.positionMs);  // the marker follows where it plays
  // Nothing queued: the empty state, drawn when it (or the card) changes.
  // The test compares this pass's values with drawn_'s, the last draw's,
  // so each is stored as tested (noCard: the card's, two lines down). In
  // 0.14.0 a second noCard, emptyState()'s result, always true, hid it
  // inside: with a card in, every pass redrew the whole state, about 38 ms.
  // Two of emptyState()'s inputs aren't in the test: queueUnread (the
  // lines) and libraryTracks > 0 (Shuffle all). Once the UI is up, and
  // while nothing is queued, each changes only with a library rebuild or
  // update (an unread queue.txt isn't written for an empty queue:
  // QueueStore::keepUnread()), whose libraryChanged() or libraryUpdating()
  // repaints this page or the glance. Changed anywhere else, either would
  // need to be in the test: onEmptyEvent() takes this pass's emptyState()
  // as the one drawn.
  const bool empty = s.current < 0;
  const bool noCard = !s.card && s.libraryTracks == 0;
  if (empty) {
    const bool dj = autodjview::emptyButton(s.autoDj, s.libraryTracks);
    const bool noFit = autodjview::emptyNoFit(s.autoDj);
    if (!drawn_.valid || !drawn_.empty || drawn_.noCard != noCard || drawn_.cardKind != s.cardKind ||
        drawn_.autoDjButton != dj || drawn_.noFit != noFit) {
      EmptyState es;
      emptyState(es);
      // The glance: no Open Library, Shuffle all, Auto DJ or Try again
      // (nothing on it can be pressed), and the state over y 36-175 only,
      // its line under it in the transport's strip. A card in the slot that
      // doesn't mount (exFAT, NTFS, GPT, another): its lines end "tap Try
      // again", a button the glance hasn't, so they go too; its icon and
      // title say what is wrong, and the power button opens the whole
      // message with its button. (No card at all: its lines name no button.)
      if (readOnly_) {
        es.buttons[0] = es.buttons[1] = nullptr;
        if (noCard && s.cardKind != cardformat::Kind::Unreadable) es.lines = "";
      }
      drawEmptyState(es, kContentY, readOnly_ ? kGlanceEmptyH : kH - kContentY, accent::NowPlaying, emptyPressed_);
      drawn_ = Drawn{};
      drawn_.valid = true;
      drawn_.empty = true;
      drawn_.noCard = noCard;
      drawn_.cardKind = s.cardKind;
      drawn_.autoDjButton = dj;
      drawn_.noFit = noFit;
      if (readOnly_) {
        // (After the reset: drawTransport() notes what it drew in drawn_.)
        drawTransport();
        gfx::fill(0, kTransportDrawY + kTransportDrawH, kW, kH - (kTransportDrawY + kTransportDrawH), col::BG);
      }
    } else if (readOnly_ && s.idleWarnS != drawn_.idleWarnS) {
      drawTransport();  // the idle countdown's next second (this branch returns before the line's own trigger)
    }
    return false;
  }
  if (drawn_.empty) {
    repaint();  // a track: the player again, all of it
    return false;
  }
  const bool all = !drawn_.valid;
  // A track's names may also change under it: the scan read the playing
  // track's tags (TrackCatalog's overlay, 3.3.3).
  const uint32_t names = ui_.player().catalog().namesVersion();
  const bool newTrack =
      all || s.trackId != drawn_.track || (s.current < 0) != (drawn_.current < 0) || names != drawn_.names;
  const bool waiting = s.headphonesWait();  // (the stats' moment: the play button's spinner alone)
  const uint32_t wsig = waiting ? waitSig() : 0;
  if (!waiting && (pressed_ == WaitSpeaker || pressed_ == WaitCancel)) pressed_ = None;
  const bool scrub = bar_.scrubbing();
  // The title strip with the rows under it: it holds the wait's status
  // while a play waits, so it follows the wait too.
  if (newTrack || waiting != drawn_.waiting || wsig != drawn_.waitSig) {
    if (waiting != drawn_.waiting) fillNav();  // (the press look can't outlive a wait's start)
    drawTitle();
    drawMiddle();
    if (scrub) {
      // (A repaint after a toast, the waiting panel's "try 2 of 3"): the
      // readout goes back over the album row in the same pass.
      drawn_.scrubUp = false;
      drawReadout();
    }
  }
  // A scrub ended (a lift, a cancel): the rows and the cover's lowest rows
  // back at once; the strip and the text row below, in their rest look.
  if (drawn_.scrubUp && !scrub) endScrub();
  // The cover: when the album changes (a track of the same album keeps it).
  if (all || (newTrack && playingAlbum() != drawn_.coverAlbum)) drawCover();
  // The waveform: asked for when the track changes, seen by its version().
  if (all || s.trackId != drawn_.track) wantWave();
  const uint32_t second = s.positionMs / 1000;
  const uint32_t durS = s.durationMs / 1000;
  const uint32_t output = outputSig();
  uint32_t sleep = s.sleepFading ? 1u : 0u;
  for (const char* p = s.sleepShort; *p; ++p) sleep = sleep * 31u + static_cast<unsigned char>(*p);
  // The seek bar is two draws on two triggers (docs/SEEK-BAR.md 4.5). The strip
  // when what it shows changed (while a new track's shape is still being read,
  // never the plain line first: bars up stay until it lands, wave::
  // heldForShape(), and a strip not on the screen yet is its background alone,
  // wave::stripOf()); the text row when what it says did.
  const bool shapeComing = ui_.waves().coming();
  const wave::Strip strip = stripNow(shapeComing);
  const wave::Region region = wave::regionToDraw(drawn_.strip, strip, shapeComing);
  const wave::TextDraw text = wave::textDraw(strip.look, drawn_.textRow,
                                             second != drawn_.second || durS != drawn_.durationS || s.play != drawn_.play ||
                                                 s.failed != drawn_.failed || s.current != drawn_.current ||
                                                 s.queueSize != drawn_.size || output != drawn_.output ||
                                                 sleep != drawn_.sleep);
  bool frame = false;
  if (scrub) {
    // A finger scrubs: a frame (the whole strip, and the readout when its text
    // or side changed) only on the frame deadlines, when the strip or the
    // readout moved. The text row goes with the first frame, once.
    const bool readout = !drawn_.scrubUp || bar_.readout() != drawn_.readout;
    if (all || ((readout || region.w > 0) && frameDue)) {
      if (readout) drawReadout();
      drawSeekBar(strip, 0, kW, text);
      frame = !all;
    }
  } else {
    // (A new look at once: the pressed one on a Down, the rest after a touch.)
    drawSeekBar(strip, region.x, region.w, text);
  }
  const uint8_t dj = static_cast<uint8_t>(autodjview::rowState(s.autoDj));
  if (readOnly_) {
    // The glance's line: drawn whole once, and again only for the idle
    // countdown's second (no zones: the play state, Auto DJ and the modes
    // aren't in it, and the spinner's step below never runs).
    if (all || s.idleWarnS != drawn_.idleWarnS) drawTransport();
  } else if (all || s.play != drawn_.play || dj != drawn_.autoDj || s.shuffle != drawn_.shuffle ||
             s.repeat != drawn_.repeat) {
    drawTransport();
    nextSpinMs_ = nowMs + kSpinMs;
  } else if (waiting && static_cast<int32_t>(nowMs - nextSpinMs_) >= 0) {
    // The spinner's next step: only its zone.
    nextSpinMs_ = nowMs + kSpinMs;
    spin_ = static_cast<uint8_t>((spin_ + 1) % 8);
    drawZone(2);
  }
  // The volume keys: the level as it changes, a key lit while a finger is on
  // A or C (the input layer's strip, read each pass: the click comes at the
  // lift), the value from a press or a step on for kValueMs. The glance's
  // row: blank, once.
  if (readOnly_) {
    if (all) drawLegend(-1, false);
  } else {
    const int volume = std::min<int>(s.volume, 100);
    const int under = ui_.input().stripPressed();
    const int held = under == 0 || under == 2 ? under : -1;
    if (held >= 0 || (!all && volume != drawn_.volume)) valueUntilMs_ = nowMs + kValueMs;
    const bool value = static_cast<int32_t>(valueUntilMs_ - nowMs) > 0;
    if (all || volume != drawn_.volume || held != drawn_.legendHeld || value != drawn_.legendValue) {
      drawLegend(held, value);
    }
  }
  drawn_.valid = true;
  drawn_.waiting = waiting;
  drawn_.waitSig = wsig;
  drawn_.track = s.trackId;
  drawn_.names = names;
  drawn_.play = s.play;
  drawn_.failed = s.failed;
  drawn_.second = second;
  drawn_.durationS = durS;
  drawn_.current = s.current;
  drawn_.size = s.queueSize;
  drawn_.output = output;
  drawn_.sleep = sleep;
  return frame;
}

NowPlayingPage::Zone NowPlayingPage::zoneAt(const InputEvent& e) const {
  // The volume keys: not the page's to touch (over A and C a touch that
  // lands here is that button's press and never comes here; over B it does
  // nothing).
  if (e.y >= kLegendY) return None;
  // The transport: five zones of 64 x 50 ("..." reaches the edge).
  if (e.y >= kTransportY) {
    if (e.atRightEdge()) return More;
    const int z = e.x / kZoneW;
    return static_cast<Zone>(AutoDj + (z < 0 ? 0 : z > 4 ? 4 : z));
  }
  // The seek bar: the full width, from under the navigation area, whether or
  // not a play waits.
  if (e.y >= kBarTouchY) return Bar;
  // The cover's column: the navigation menu, waiting or not.
  if (e.x < kColumnX) return Nav;
  if (ui_.state().headphonesWait()) {
    // The title strip holds the wait's status (inert); the rows under it
    // the buttons, which take y 90-137. Cancel reaches the edge.
    if (e.y < kArtistY) return None;
    const bool cancel = e.atRightEdge() || e.x - kColumnX >= uitext::kWaitCancelX - 3;
    return cancel ? WaitCancel : WaitSpeaker;
  }
  // Everything else above the bar, its margins too: no dead pixels, and no
  // x test for the panel's skew to fool.
  return Nav;
}

namespace {

// The menu's track still one it can act on (it may have changed while the
// sheet was up: a rebuild): a library track of the card's index, not a
// built-in, not uil's library. Else its toast.
bool menuTrack(Ui& ui, uint32_t track) {
  if (TrackCatalog::isBuiltin(track)) {
    ui.toast(tr(S::now_playing_builtin_not_in_library), false);
    return false;
  }
  const LibraryIndex* index = ui.library().index();
  if (!index || !index->ready() || track >= index->trackCount()) {
    ui.toast(tr(S::now_playing_library_not_ready), false);
    return false;
  }
  if (ui.browsingSynthetic()) {
    ui.toast(tr(S::now_playing_synthetic_library), false);
    return false;
  }
  return true;
}

// "Add to playlist…": the track to the playlist picker (Ui::pickPlaylist():
// pushed once the sheet's answer is done), called by its title and count
// ("<title>, 1 track"). A frame of its own: its title's 96 B stay out of
// onSheet()'s, under which the Go to rows enter the Library's pages.
__attribute__((noinline)) void addToPlaylist(Ui& ui, uint32_t track) {
  if (!menuTrack(ui, track)) return;
  char t[96];
  ui.player().catalog().title(track, t, sizeof(t));
  Serial.printf("[ui] now playing: add to a playlist: \"%s\" (track %lu)\n", t, static_cast<unsigned long>(track));
  const uint32_t one = track;
  ui.pickPlaylist(IdView::of(&one, 1), t);  // (its line: "<title>, 1 track")
}

}  // namespace

void NowPlayingPage::openNavMenu() {
  using namespace uitext;
  const AppState& s = ui_.state();
  navTrack_ = s.current >= 0 ? s.trackId : TrackCatalog::kNone;
  const LibraryIndex* index = ui_.library().index();
  // No sheet when nothing in it could act: a toast says why.
  if (TrackCatalog::isBuiltin(navTrack_)) {
    Serial.println("[ui] now playing: no navigation menu (a built-in track)");
    ui_.toast(tr(S::now_playing_builtin_not_in_library), false);
    return;
  }
  if (!index || !index->ready() || navTrack_ >= index->trackCount()) {
    Serial.println("[ui] now playing: no navigation menu (the Library isn't ready)");
    ui_.toast(tr(S::now_playing_library_not_ready), false);
    return;
  }
  if (ui_.browsingSynthetic()) {
    Serial.println("[ui] now playing: no navigation menu (a synthetic library)");
    ui_.toast(tr(S::now_playing_synthetic_library), false);
    return;
  }
  const TrackCatalog& cat = ui_.player().catalog();
  // The folder, cut from the left by whole folders to Go to folder's room
  // ("…/Daft Punk/Discovery"); "" if its path can't be had.
  navFolder_[0] = 0;
  char path[256];
  if (index->folderPath(index->track(navTrack_).folder, path, sizeof(path))) {
    Fonts& f = Fonts::instance();
    const int room = sheet::detailRoom(f.width(Font::Body, tr(S::now_playing_go_to_folder)));
    textfit::cutPathLeft(f.fit(Font::Small), path, room, navFolder_, sizeof(navFolder_));
  }
  // Go to artist and Go to album open the folder entities (Stage A keeps
  // them, 5.4): their details name those, not the track's own tags. A name
  // is cut with "…" to its row's room here (as the sheet cut it before), so
  // it stays beside its label; the entities with no name are phrases
  // (library.no_artist_folder, library.loose_tracks), drawn whole: under
  // the label where they don't fit beside it (Sheet::render(): Polish's
  // "(bez wykonawcy)" under "Przejdź do wykonawcy").
  const LibraryIndex::Track& t = index->track(navTrack_);
  const char* go[3] = {librarytext::artistShown(*index, t.artist), librarytext::albumShown(*index, t.album),
                       navFolder_};
  const S labels[2] = {S::now_playing_go_to_artist, S::now_playing_go_to_album};
  const S phrases[2] = {S::library_no_artist_folder, S::library_loose_tracks};
  for (int k = 0; k < 2; ++k) {
    if (go[k] == tr(phrases[k])) continue;
    Fonts& f = Fonts::instance();
    const int room = sheet::detailRoom(f.width(Font::Body, tr(labels[k])));
    if (room <= sheet::kMinDetailRoom) continue;
    textfit::fit(f.fit(Font::Small), go[k], std::strlen(go[k]), navNames_[k], sizeof(navNames_[k]), room);
    go[k] = navNames_[k];
  }
  char title[128];
  cat.title(navTrack_, title, sizeof(title));
  Serial.println("[ui] now playing: the navigation menu");
  // "Add to playlist…" first: the sheet rises to y 40 (SheetLayout.h), so
  // the Go to rows stay where a 3-row sheet had them (as the Library's
  // Auto DJ row on a track's sheet).
  const char* const rows[4] = {tr(S::now_playing_add_to_playlist), tr(S::now_playing_go_to_artist),
                               tr(S::now_playing_go_to_album), tr(S::now_playing_go_to_folder)};
  const char* const details[4] = {nullptr, go[0], go[1], go[2]};
  ui_.openSheet(this, title, rows, 4, details);
  // Each row leaves this page: Add to playlist… for the playlist picker
  // (pushed over the sheet once the answer is done), a Go to row for the
  // Library's (goToLibrary()), each drawn over the sheet, this page not
  // again under it first (Ui::sheetLeaves(): it flashed between the two).
  // A refusal there (the index gone while the sheet was up, the fence, no
  // store) stays: this page then, under its toast.
  for (int row = 0; row < 4; ++row) ui_.sheetLeaves(row);
  ask_ = Ask::Nav;
}

void NowPlayingPage::openPlaybackMenu() {
  using namespace uitext;
  const AppState& s = ui_.state();
  // Auto DJ the 4th row (the user's D6): the sheet rises into the header
  // row (SheetLayout.h), its rows 40 px as ever.
  const char* const rows[4] = {tr(S::now_playing_shuffle), tr(S::now_playing_repeat), tr(S::now_playing_sleep_timer),
                               tr(S::now_playing_autodj)};
  const uint8_t repeat = s.repeat < 3 ? s.repeat : 0;
  // Auto DJ's: its state, or with a mood filter on, what is set (the
  // accent), or waiting for a track that fits it (amber): Ui::autoDjDetail().
  char dj[96];
  const uint16_t djInk = ui_.autoDjDetail(dj, sizeof(dj));
  const char* details[4] = {tr(s.shuffle ? S::now_playing_on : S::now_playing_off), tr(repeatMode(repeat)),
                            s.sleepRow, dj};
  const uint16_t inks[4] = {col::DIM, col::DIM, col::DIM, djInk};
  Serial.printf("[ui] now playing: the playback menu (shuffle %s, repeat %s, sleep timer %s, Auto DJ %s)\n",
                s.shuffle ? "on" : "off", repeatName(repeat), s.sleepRow, dj);
  ui_.openSheet(this, tr(S::now_playing_playback_title), rows, 4, details, -1, -1, inks);
  // Each row's state follows while it is up (a change from the console
  // shows too); Shuffle and Repeat change in place, the sheet staying.
  // Sleep timer and Auto DJ close it for their own: the Sleep timer sheet,
  // Auto DJ's page. That page is drawn over the sheet, this one not drawn
  // again under it first (Ui::sheetLeaves(): it flashed between the two).
  ui_.sheetFollows(0, Ui::SheetFollow::Shuffle);
  ui_.sheetFollows(1, Ui::SheetFollow::Repeat);
  ui_.sheetFollows(2, Ui::SheetFollow::Sleep);
  ui_.sheetFollows(3, Ui::SheetFollow::AutoDj);
  ui_.sheetStays(0);
  ui_.sheetStays(1);
  ui_.sheetLeaves(3);
  ask_ = Ask::Playback;
}

void NowPlayingPage::goToLibrary(Go where, uint32_t track) {
  // The track the menu was opened for (it acts on that one, even if
  // another plays now), with the menu's checks again: the index may have
  // gone while the sheet was up (a rebuild).
  if (track == TrackCatalog::kNone) return;
  if (!menuTrack(ui_, track)) return;
  const LibraryIndex* index = ui_.library().index();  // (ready, the track in it: menuTrack())
  const LibraryIndex::Track& t = index->track(track);
  NavModel::PageRef pages[NavModel::kMaxDepth];
  int n = 0;
  auto page = [&](PageKind kind, uint32_t id) {
    NavModel::PageRef p;
    p.kind = static_cast<uint8_t>(kind);
    p.id = id;
    p.scrollPx = kShowPlaying;  // opened at the playing track (or what holds it)
    pages[n++] = p;
  };
  switch (where) {
    case Go::Artist:
      page(PageKind::Artist, t.artist);
      Serial.printf("[ui] now playing: go to the artist %lu\n", (unsigned long)t.artist);
      ui_.showLibrary(LibrarySegment::Artists, pages, n);
      break;
    case Go::Album:
      // The album one Back from its artist.
      page(PageKind::Artist, t.artist);
      page(PageKind::Album, t.album);
      Serial.printf("[ui] now playing: go to the album %lu\n", (unsigned long)t.album);
      ui_.showLibrary(LibrarySegment::Artists, pages, n);
      break;
    case Go::Folders: {
      // Every folder from /music down to the track's, each a Back from the next.
      uint32_t chain[32];
      int depth = 0;
      for (uint32_t f = t.folder; f != LibraryIndex::rootFolder() && f != LibraryIndex::kNone && depth < 32;
           f = index->folder(f).parent) {
        chain[depth++] = f;
      }
      const int keep = std::min(depth, NavModel::kMaxDepth - 1);
      for (int i = keep - 1; i >= 0; --i) page(PageKind::Folder, chain[i]);
      Serial.printf("[ui] now playing: go to the folder (%d deep)\n", depth);
      ui_.showLibrary(LibrarySegment::Folders, pages, n);
      break;
    }
  }
}

void NowPlayingPage::seekTo(const SeekBar::Out& o, uint32_t nowMs) {
  using S = PlaybackController::Seek;
  PlaybackController& player = ui_.player();
  // The entry the finger landed on, at the length the bar showed then.
  const S r = player.seek(bar_.key(), o.ms, bar_.lengthMs());
  if (r == S::Moved) {
    Serial.println("[ui] now playing: no seek (the track changed under the finger)");
    return;
  }
  if (r == S::NoPlace) {
    Serial.println("[ui] now playing: no seek (nothing to seek in)");
    return;
  }
  // A tap that acted ticks (a drag's lift doesn't: the audio's jump says it).
  if (o.tap) ui_.tick();
  char from[16], to[16], of[16], how[48];
  mmss(bar_.liveMs(), from, sizeof(from));
  mmss(o.ms, to, sizeof(to));
  mmss(bar_.lengthMs(), of, sizeof(of));
  if (o.tap) {
    snprintf(how, sizeof(how), "tap");
  } else {
    // How long the last second had been shown before the lift: the measure
    // for a lift guard (docs/SEEK-BAR.md section 13).
    snprintf(how, sizeof(how), "%s, held %lu ms", bar_.knobGrab() ? "drag from the knob" : "drag",
             static_cast<unsigned long>(bar_.heldMs(nowMs)));
  }
  const PlayState st = player.state();
  const char* then = r == S::Started              ? "plays from there"
                     : st == PlayState::Waiting ? "waiting, it starts there when the wait ends"
                     : st == PlayState::Stopped ? "stopped, the next play starts there"
                                                : "paused, the next play starts there";
  Serial.printf("[ui] now playing: seek %s -> %s of %s (%s): %s\n", from, to, of, how, then);
}

void NowPlayingPage::onEvent(const InputEvent& e) {
  using T = InputEvent::Type;
  // A swipe up from the button strip: nothing here scrolls, and it presses
  // nothing (the transport is right above the strip).
  if (e.fromStrip) return;
  if (drawn_.empty) {
    onEmptyEvent(e);
    return;
  }
  const AppState& s = ui_.state();
  // A touch the seek bar took is all its own until it ends (a thumb that
  // dips into the transport presses nothing there). update() draws.
  if (bar_.active() && e.type != T::Down) {
    const SeekBar::Out o = bar_.onEvent(e, s.positionMs);
    if (o.tick) ui_.tick();  // the scrub began, into the detent, off or back
    switch (o.end) {
      case SeekBar::End::Seek: seekTo(o, e.ms); break;
      case SeekBar::End::Stay: Serial.println("[ui] now playing: no seek (back where it plays)"); break;
      case SeekBar::End::Off: Serial.println("[ui] now playing: no seek (slid off the bar)"); break;
      case SeekBar::End::Cancel: Serial.println("[ui] now playing: no seek (cancelled)"); break;
      default: break;  // still on it; or a drag that wasn't sideways, let go
    }
    if (!bar_.active()) pressed_ = None;
    return;
  }
  bar_.cancel();  // (a Down: a touch whose end never came is over)
  const Zone z = zoneAt(e);
  const bool waiting = s.headphonesWait();
  if (e.type == T::Down) {
    pressed_ = z;
    if (z == Bar) {
      // Taken only when it can seek (no tick either way: a Down only
      // highlights); a finger that rests on it, then slides, still scrubs,
      // and one that rests, then lifts, is a tap: never a long press.
      if (seekable() && bar_.down(e, s.currentKey, s.positionMs, s.durationMs)) {
        ui_.input().noHold();
      } else {
        pressed_ = None;
      }
      return;
    }
    // The navigation area lights (not while a play waits). No hold here: a
    // long press ends as a slow tap (Ui), the menu with the tap's tick.
    if (z == Nav && !waiting) drawNav();
    if (z == WaitSpeaker || z == WaitCancel) drawWaiting();
    if (z >= AutoDj) drawZone(z - AutoDj);
    return;
  }
  if (e.type != T::Tap && e.type != T::DragStart && e.type != T::Release && e.type != T::Cancel) return;
  const Zone was = pressed_;
  pressed_ = None;
  // The press look off first: before any sheet opens (it leaves y 36-79 in
  // view), and for a drag or a lift that does nothing.
  if (was == Nav && !waiting) drawNav();
  if (was == WaitSpeaker || was == WaitCancel) drawMiddle();  // (the wait may have ended meanwhile)
  if (was >= AutoDj) drawZone(was - AutoDj);
  if (e.type != T::Tap || was == None) return;
  ui_.tick();
  switch (was) {
    case WaitSpeaker:
      Serial.println("[ui] now playing: play on the speaker (the wait for the headphones)");
      ui_.host().playOnSpeaker();
      break;
    case WaitCancel:
      Serial.println("[ui] now playing: cancel the wait for the headphones");
      if (ui_.state().play == PlayState::Waiting) ui_.host().playPause();
      break;
    case Nav: openNavMenu(); break;
    case AutoDj:
      // In place (the "..." menu's row opens Auto DJ's page: onSheet()):
      // on, it adds a track as the queue's last one starts; with no usable
      // index its picks are random, and its toast says so. The zone
      // follows (update()).
      Serial.printf("[ui] now playing: Auto DJ %s (its button)\n", s.autoDj.on ? "off" : "on");
      ui_.host().autoDjSetOn(!s.autoDj.on);
      break;
    case Prev:
      Serial.println("[ui] now playing: previous");
      ui_.host().prev();
      break;
    case PlayPause:
      Serial.println(ui_.state().play == PlayState::Waiting ? "[ui] now playing: cancel the wait"
                                                            : "[ui] now playing: play/pause");
      ui_.host().playPause();
      break;
    case Next:
      Serial.println("[ui] now playing: next");
      ui_.host().next();
      break;
    case More: openPlaybackMenu(); break;
    default: break;
  }
}

void NowPlayingPage::onSheet(int choice) {
  const AppState& s = ui_.state();
  if (choice < 0) {
    ask_ = Ask::None;  // ✕, a tap outside, or a modal that closed it
    return;
  }
  if (ask_ == Ask::Nav) {
    ask_ = Ask::None;
    // Add to playlist… (row 0), then Go to artist, album, folder.
    if (choice == 0) {
      addToPlaylist(ui_, navTrack_);
    } else if (choice <= 3) {
      goToLibrary(static_cast<Go>(choice - 1), navTrack_);
    }
    return;
  }
  if (ask_ != Ask::Playback) return;
  switch (choice) {
    case 0:
      // In place: the sheet stays up (Ui::sheetStays()), its row follows.
      Serial.printf("[ui] now playing: shuffle %s\n", s.shuffle ? "off" : "on");
      ui_.host().setShuffle(!s.shuffle);
      break;
    case 1: {
      const uint8_t next = static_cast<uint8_t>(((s.repeat < 3 ? s.repeat : 0) + 1) % 3);  // Off, All, One, Off
      Serial.printf("[ui] now playing: repeat %s\n", repeatName(next));
      ui_.host().setRepeat(next);
      break;
    }
    case 2:
      ask_ = Ask::None;
      ui_.openSleepSheet();
      break;
    case 3: {
      // Auto DJ's page over Now Playing (AutoDjPage: its switch, settings
      // and status), its Back coming here. The transport's "DJ" switches
      // it in place. (A leaving row, Ui::sheetLeaves(): the push is this
      // row's whole answer, so the page is what replaces the sheet.)
      ask_ = Ask::None;
      Serial.println("[ui] now playing: Auto DJ's page");
      NavModel::PageRef p;
      p.kind = static_cast<uint8_t>(PageKind::AutoDj);
      ui_.push(p);
      break;
    }
    default: break;
  }
}

void NowPlayingPage::describe(char* buf, size_t size) const {
  const AppState& s = ui_.state();
  const int n = snprintf(buf, size,
                         "Now Playing%s: track id %lu, entry %ld of %lu, %lu / %lu ms, cover of album %ld %s",
                         readOnly_ ? " (the glance: read-only)" : "", static_cast<unsigned long>(s.trackId),
                         static_cast<long>(s.current),
                         static_cast<unsigned long>(s.queueSize), static_cast<unsigned long>(s.positionMs),
                         static_cast<unsigned long>(s.durationMs),
                         static_cast<long>(drawn_.coverAlbum == LibraryIndex::kNone ? -1
                                                                                    : static_cast<long>(drawn_.coverAlbum)),
                         drawn_.coverShown ? "(its thumbnail)" : "(the placeholder)");
  if (n < 0 || static_cast<size_t>(n) >= size) return;
  // The seek bar (docs/SEEK-BAR.md section 8).
  char* rest = buf + n;
  size_t room = size - static_cast<size_t>(n);
  int m = 0;
  const wave::Strip strip = stripNow(ui_.waves().coming());
  const bool bars = strip.fill == wave::Fill::Bars;
  if (strip.fill == wave::Fill::Blank) {
    // (A repaint with the track's shape still on its way: wave::stripOf().)
    m = snprintf(rest, room, "; the bar: blank (its shape is being read)");
  } else {
    switch (strip.look) {
      case wave::Look::Inert: m = snprintf(rest, room, "; the bar: inert"); break;
      case wave::Look::RestPlaying:
      case wave::Look::RestPaused:
        // (The live x, where a touch finds the knob: what is drawn stands on the
        // whole second, up to a second's px behind it. The glance's plain line
        // has no knob: its fill ends there.)
        m = snprintf(rest, room, "; the bar: rest, %s at x %d",
                     bars        ? "the playhead"
                     : readOnly_ ? "the fill's end (no knob on the glance)"
                                 : "the knob",
                     wave::playheadX(s.positionMs, s.durationMs));
        break;
      case wave::Look::Pressed: m = snprintf(rest, room, "; the bar: pressed"); break;
      case wave::Look::Off: m = snprintf(rest, room, "; the bar: off"); break;
      case wave::Look::Scrubbing: {
        if (bar_.staying()) {
          m = snprintf(rest, room, "; the bar: staying");
          break;
        }
        char to[16], live[16];
        mmss(bar_.targetMs(), to, sizeof(to));
        mmss(bar_.liveMs(), live, sizeof(live));
        m = snprintf(rest, room, "; the bar: scrubbing to %s (%s; readout %s; %s plays)", to,
                     bar_.knobGrab() ? "drag from the knob" : "drag", bar_.readoutLeft() ? "left" : "right", live);
        break;
      }
    }
  }
  if (m < 0 || static_cast<size_t>(m) >= room) return;
  if (readOnly_) {
    // The glance has no indicator: what its line in the transport's place says.
    if (drawn_.idleWarnS) {
      snprintf(rest + m, room - static_cast<size_t>(m), "%s; the line: the idle power-off's countdown (%u s)",
               bars ? ", bars" : "", static_cast<unsigned>(drawn_.idleWarnS));
    } else {
      snprintf(rest + m, room - static_cast<size_t>(m), "%s; the line: the power button's", bars ? ", bars" : "");
    }
    return;
  }
  // The playback modes (docs/QUEUE-MODES.md), as the indicator shows them.
  snprintf(rest + m, room - static_cast<size_t>(m), "%s; shuffle %s, repeat %s", bars ? ", bars" : "",
           s.shuffle ? "on" : "off", repeatName(s.repeat));
}

}  // namespace ui
