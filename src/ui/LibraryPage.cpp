// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// The Library's own lists (the tab bar spec §6.2, mockups 07-15, with the
// review's grafts; the page's shape is in Pages.h): the root's three
// segments and its header's search button, an artist, an album, all an
// artist's tracks, a folder; the search's results, and the keys page's
// previews of them (drawPreviewRow(), drawPreviewLine(); the keys are
// SearchPage.cpp's); the Albums list's mood filter; and, last in this
// file, the Artists root's first row, the way in to the listening stats.
// What it shares with the stats' pages (the place shown, what plays, a
// row's actions and their toasts, a held row's sheet) is
// LibraryTabPage.cpp.
#include <algorithm>
#include <cstdio>
#include <cstring>

#include "LibraryText.h"
#include "SearchLayout.h"
#include "StatsView.h"
#include "TagText.h"
#include "TextFold.h"
#include "UiStrings.h"
#include "UiText.h"
#include "app/Psram.h"
#include "ui/Fonts.h"
#include "ui/Gfx.h"
#include "ui/Icons.h"
#include "ui/LibraryParts.h"
#include "ui/Pages.h"
#include "ui/Theme.h"
#include "ui/Thumbs.h"
#include "ui/Ui.h"

namespace ui {

using libraryparts::kActions;
using libraryparts::kTextX;
using libraryparts::page;
using uistr::S;
namespace sv = statsview;

namespace {

const uint16_t kDiscColours[] = {0xFB49, 0x3EBE, 0xFE07, 0x4ECF, 0xA45F, 0xF396};
const S kSegments[3] = {S::library_segment_artists, S::library_segment_albums, S::library_segment_folders};
// headerPressed_ for the root's search button (the segments are 10 + k).
constexpr int kSearchHit = 9;
// The console's names for them (it speaks English, whatever the UI's language).
const char* const kSegmentNames[3] = {"Artists", "Albums", "Folders"};

uint16_t discColour(const char* name) {
  uint32_t h = 2166136261u;
  while (*name) h = (h ^ static_cast<unsigned char>(*name++)) * 16777619u;
  return kDiscColours[h % 6];
}

// The search's last row's line ("19,248 more: add a letter to narrow them")
// into `buf`, in a frame of its own: trnf() is inlined, and in
// drawLibraryRow(), which every Library row is drawn through, format()'s
// arguments made that frame 32 B larger.
__attribute__((noinline)) void moreText(uint32_t n, char* buf, size_t size) {
  trnf(buf, size, S::search_more, n, uistr::grouped(n));
}

// A found song's second line, its artist and its album ("Artist · Album",
// the parts it has), into `sub`; returns its bytes. Joined by copies, and
// in a frame of its own too: in drawLibraryRow(), the join made that frame
// 16 B larger. As format() does, a part cut short ends the line. (The keys
// page's previews join it here too: foundText().)
__attribute__((noinline)) size_t foundSub(const LibraryIndex& i, uint32_t track, char* sub, size_t size) {
  const char* artist = librarytext::trackArtist(i, track);
  const char* album = librarytext::albumShown(i, i.track(track).album);
  size_t subLen = uistr::copy(sub, size, artist);
  bool whole = artist[subLen] == 0;
  if (whole && artist[0] && album[0]) {
    const size_t dot = uistr::copy(sub + subLen, size - subLen, librarytext::kDot);
    whole = librarytext::kDot[dot] == 0;
    subLen += dot;
  }
  if (whole) subLen += uistr::copy(sub + subLen, size - subLen, album);
  return subLen;
}

// A text's width in Small (statsview's entry line measures by it).
int smallWidth(const char* text, void*) { return Fonts::instance().width(Font::Small, text); }

}  // namespace

LibraryPage::LibraryPage(Ui& ui, LibraryTexts& texts) : LibraryTabPage(ui, texts), albums_(psramAlloc, psramFree) {}

// ---- where things are ----

LibraryPage::RowRef LibraryPage::rowAt(uint32_t row) const {
  RowRef r;
  const LibraryIndex* i = index();
  if (!i) return r;
  auto folderRow = [&](uint32_t f) {
    const LibraryIndex::Span subs = i->subfolders(f);
    if (row < subs.count) {
      r.kind = RowKind::Folder;
      r.id = subs[row];
      return;
    }
    const LibraryIndex::Span files = i->filesIn(f);
    const uint32_t k = row - subs.count;
    if (k < files.count) {
      r.kind = RowKind::File;
      r.id = files[k];
      r.index = k;
    }
  };
  switch (kind_) {
    case PageKind::Library:
      if (segment() == LibrarySegment::Artists && row < i->artistCount()) {
        r.kind = RowKind::Artist;
        r.id = i->artistsAZ()[row];
      } else if (segment() == LibrarySegment::Albums) {
        // Under a mood filter, the albums that fit (4.2): the rail, the
        // jump grid, the covers and playingRow() follow from here.
        const LibraryIndex::Span albums = albumsShown(*i);
        if (row < albums.count) {
          r.kind = RowKind::Album;
          r.id = albums[row];
        }
      } else if (segment() == LibrarySegment::Folders) {
        folderRow(LibraryIndex::rootFolder());
      }
      break;
    case PageKind::Artist: {
      if (row == 0) {
        r.kind = RowKind::AllTracks;
        r.id = id_;
        break;
      }
      const LibraryIndex::Span albums = i->albumsOf(id_);
      if (row - 1 < albums.count) {
        r.kind = RowKind::Album;
        r.id = albums[row - 1];
      }
      break;
    }
    case PageKind::Album: {
      // Its tracks, with a "Disc 2" row before each disc's first track
      // when it has more than one (5.4).
      const LibraryIndex::Span t = pageTracks();
      if (row >= discs_.rows(t.count)) break;
      const librarytext::Discs::Row d = discs_.at(row);
      if (d.divider) {
        r.kind = RowKind::Disc;
        r.id = d.disc;
        r.index = d.track;
      } else if (d.track < t.count) {
        r.kind = RowKind::Track;
        r.id = t[d.track];
        r.index = d.track;
      }
      break;
    }
    case PageKind::ArtistTracks: {
      const LibraryIndex::Span t = pageTracks();
      if (row < t.count) {
        r.kind = RowKind::Track;
        r.id = t[row];
        r.index = row;
      }
      break;
    }
    case PageKind::Folder:
      folderRow(id_);
      break;
    case PageKind::SearchResults: {
      // The engine's ranked rows (an array read: no search here), then the
      // line saying how many more were found.
      if (searchStale(i)) break;
      const librarysearch::Search& s = ui_.search();
      if (row < s.ranked()) {
        const librarysearch::Search::Item it = s.at(row);
        r.kind = it.kind == librarysearch::Kind::Artist  ? RowKind::Artist
                 : it.kind == librarysearch::Kind::Album ? RowKind::Album
                                                         : RowKind::Track;
        r.id = it.id;
        r.index = row;
      } else if (row == s.ranked() && s.count() > s.ranked()) {
        r.kind = RowKind::SearchMore;
        r.id = s.count() - s.ranked();
      }
      break;
    }
    default:
      break;
  }
  return r;
}

LibraryIndex::Span LibraryPage::pageTracks() const {
  const LibraryIndex* i = index();
  if (!i) return {};
  switch (kind_) {
    case PageKind::Album: return i->tracksOfAlbum(id_);
    case PageKind::Artist:
    case PageKind::ArtistTracks: return i->tracksOfArtist(id_);
    case PageKind::Folder: return i->filesIn(id_);
    case PageKind::Library:
      return segment() == LibrarySegment::Folders ? i->filesIn(LibraryIndex::rootFolder()) : LibraryIndex::Span{};
    default: return {};
  }
}

// ---- what plays now ----

void LibraryPage::notePlaying() {
  LibraryTabPage::notePlaying();
  // The folders on its path: their rows are tinted too.
  playDepth_ = 0;
  const LibraryIndex* i = index();
  if (!i || playTrack_ == LibraryIndex::kNone) return;
  for (uint32_t f = i->track(playTrack_).folder;
       f != LibraryIndex::kNone && playDepth_ < static_cast<int>(sizeof(playFolders_) / 4); f = i->folder(f).parent) {
    playFolders_[playDepth_++] = f;
  }
}

bool LibraryPage::playing(const RowRef& r) const {
  if (r.kind != RowKind::Folder) return LibraryTabPage::playing(r);
  for (int k = 0; k < playDepth_; ++k) {
    if (playFolders_[k] == r.id) return true;
  }
  return false;
}

// The row that holds what plays now; -1 if none here. A search through
// the page's rows: at most the list's length, once, when a page opens.
int32_t LibraryPage::playingRow() const {
  if (playTrack_ == LibraryIndex::kNone) return -1;
  const uint32_t n = const_cast<LibraryPage*>(this)->rows();
  for (uint32_t r = 0; r < n; ++r) {
    if (playing(rowAt(r))) return static_cast<int32_t>(r);
  }
  return -1;
}

// ---- the page ----

void LibraryPage::enter(NavModel::PageRef& ref) {
  enterPlace(ref);
  if (kind_ == PageKind::Library && id_ > 2) id_ = ref.id = 0;
  discs_.clear();
  if (kind_ == PageKind::Album && index()) discs_.set(*index(), id_);
  notePlaying();
  if (root() && segment() == LibrarySegment::Folders && index()) {
    const uint32_t n = index()->treeTracks(LibraryIndex::rootFolder()).count;
    trnf(playAll_, sizeof(playAll_), S::library_play_all, n, n);
  }
  enterFilter(ref);
  // The Artists root's entry row, decided now for this visit (7.3).
  latchEntry();
  // The search's results of another query than the engine's now (or of an
  // engine let go): no rows, said once, here.
  if (kind_ == PageKind::SearchResults && searchStale(index())) {
    const librarysearch::Search& s = ui_.search();
    Serial.printf("[ui] search: the results of generation %lu show nothing (%s)\n", static_cast<unsigned long>(id_),
                  !s.isOpen()             ? "the search is closed"
                  : s.generation() != id_ ? "the query changed since"
                                          : "another index");
  }
  enterList(ref);
}

void LibraryPage::leave() {
  ui_.list().detach();
  if (root() && ref_) segScroll_[static_cast<int>(segment())] = ref_->scrollPx;
}

void LibraryPage::repaintHeader() {
  if (root()) {
    drawSegments();
  } else {
    ui_.drawHeader(header());
  }
}

// The search button, then Artists | Albums | Folders: the root's header
// (mockups 07, 13, 14; the search canvas's Main frame), its numbers
// lib/core/SearchLayout's (with the hits onEvent() uses).
void LibraryPage::drawSegments() {
  namespace sl = searchlayout;
  M5Canvas& s = gfx::strip();
  Fonts& f = Fonts::instance();
  s.fillRect(0, 0, kW, kHeaderH, col::HEAD);
  s.fillRoundRect(sl::kPlateX, sl::kPlateY, sl::kPlateW, sl::kPlateH, sl::kPlateR, col::CARD);
  // The button: the magnifier on the plate; under a finger, a pressed
  // segment's plate.
  if (headerPressed_ == kSearchHit) {
    s.fillRoundRect(sl::kButtonX, sl::kSegmentY, sl::kButtonW, sl::kSegmentH, sl::kSegmentR, col::ROW_SEL);
  }
  icons::drawCentred(s, icons::kSearch, sl::kButtonCentre, sl::kLabelY, col::TXT);
  for (int k = 0; k < 3; ++k) {
    const int x = sl::segmentX(k), w = sl::segmentW(k);
    const bool active = static_cast<int>(segment()) == k;
    const bool down = headerPressed_ == 10 + k;
    uint16_t bg = col::CARD;
    if (active || down) {
      bg = down ? col::ROW_SEL : col::BTN_HI;
      s.fillRoundRect(x, sl::kSegmentY, w, sl::kSegmentH, sl::kSegmentR, bg);
    }
    // Bold, or Small when it doesn't fit (Japanese's アーティスト, Spanish's
    // "Carpetas" in the narrower Folders).
    const char* label = tr(kSegments[k]);
    const int room = sl::segmentRoom(k);
    f.draw(s, f.fitting(Font::Bold, label, room), label, sl::segmentCentre(k), sl::kLabelY, room,
           active ? col::TXT : col::DIM, bg, Fonts::Align::Centre);
  }
  // The dot on Albums: a filter on, its first row scrolled away (7.2, frame
  // inA-scrolled); a tap on the segment goes back to it (switchSegment()).
  drawnDot_ = dotDue();
  if (drawnDot_) {
    s.fillRoundRect(sl::kDotX, filtergrid::kDotY, filtergrid::kDotD, filtergrid::kDotD, filtergrid::kDotD / 2,
                    accent::Library);
  }
  s.fillRect(0, kHeaderH - 2, kW, 2, accent::Library);
  gfx::push(s, 0, kHeaderY, kW, kHeaderH);
}

void LibraryPage::switchSegment(LibrarySegment seg) {
  ListView& list = ui_.list();
  if (seg == segment()) {
    list.scrollTo(0);  // the segment you're on: its top
    return;
  }
  list.detach();  // its place into the ref
  segScroll_[static_cast<int>(segment())] = ref_->scrollPx;
  id_ = ref_->id = static_cast<uint32_t>(seg);
  ref_->scrollPx = segScroll_[static_cast<int>(seg)];
  ref_->expanded = -1;
  if (seg == LibrarySegment::Folders && index()) {
    const uint32_t n = index()->treeTracks(LibraryIndex::rootFolder()).count;
    trnf(playAll_, sizeof(playAll_), S::library_play_all, n, n);
  }
  if (seg == LibrarySegment::Albums) albumsShowing(*ref_);
  latchEntry();  // (Artists' first row: decided as the segment comes up, as at enter())
  drawSegments();
  list.attach(this, ref_, 0);
  Serial.printf("[ui] library: %s\n", kSegmentNames[static_cast<int>(seg)]);
}

Header LibraryPage::header() const {
  char* sub = texts_.sub;
  char* path = texts_.path;
  const size_t subSize = sizeof(texts_.sub), pathSize = sizeof(texts_.path);
  Header h;
  h.sub = sub;
  sub[0] = 0;
  h.back = true;
  const LibraryIndex* i = index();
  // The counts and the artist's name beside the title when they fit whole
  // there (what the name and the crumb leave), else under it: never cut
  // beside it, nor left out (French's "Tous les morceaux" leaves the name
  // 16 px), and a long name's counts are on the second line.
  h.subBelow = true;
  // The header's second line: from x 28 to 8 px before the crumb, or to x 310.
  auto lineW = [this]() {
    return uitext::headerRight(crumb() ? Header::pillW(tr(S::library_crumb), uitext::kCrumbTextW, true) : 0) - 28;
  };
  switch (kind_) {
    case PageKind::Artist:
      h.title = i ? librarytext::artistShown(*i, id_) : tr(S::library_header_artist);
      if (i) librarytext::artistCounts(*i, id_, sub, subSize);
      break;
    case PageKind::Album:
      // Its name, then "Artist · 2001 · 14 tracks" (the elected line and
      // year), made for the second line's room: the year gives way, then a
      // long artist is cut, never the count ("Daft Punk · 14 tracks" beside
      // English's crumb).
      h.title = i ? librarytext::albumShown(*i, id_) : tr(S::library_header_album);
      if (i) librarytext::albumHeader(Fonts::instance().fit(Font::Small), lineW(), *i, id_, sub, subSize);
      break;
    case PageKind::ArtistTracks:
      h.title = tr(S::library_all_tracks);
      if (i) snprintf(sub, subSize, "%s", librarytext::artistShown(*i, id_));
      break;
    case PageKind::Folder:
      h.title = i ? i->folderName(id_) : tr(S::library_header_folder);
      if (i) {
        // The one thin line: where it is, and what's in it: the counts in
        // the first form that fits whole beside the crumb (the language's),
        // never one cut ("14 Audiodateien, 1 sonst…").
        const LibraryIndex::Folder& d = i->folder(id_);
        if (!i->folderPath(d.parent, path, pathSize)) snprintf(path, pathSize, "…");
        librarytext::folderHeaderCounts(Fonts::instance().fit(Font::Small), lineW(), d.folderCount, d.fileCount,
                                        d.otherCount, sub, subSize);
        h.path = path;
        h.counts = sub;
        h.sub = "";
      }
      break;
    case PageKind::SearchResults: {
      // “gla”, and how many it found beside it (under it when that doesn't
      // fit whole): the engine's, read now. Its query as typed (on the
      // phone's keys as its first row spells it: "452" is “gla”) less a
      // space at its end.
      const librarysearch::Search& s = ui_.search();
      char q[librarysearch::kMaxQuery + 1];
      const size_t n = s.spell(q, sizeof(q));
      if (n > 0 && q[n - 1] == ' ') q[n - 1] = 0;
      trf(path, pathSize, S::search_quoted, q);
      h.title = path;
      const uint32_t found = searchStale(i) ? 0 : s.count();
      trnf(sub, subSize, S::search_results, found, uistr::grouped(found));
      break;
    }
    default:
      break;
  }
  if (crumb()) {
    h.right = tr(S::library_crumb);
    h.rightMaxW = uitext::kCrumbTextW;  // Small past it ("Bibliothek"): the title keeps its room
    h.rightBack = true;
    h.pressed = headerPressed_ == 2;
  }
  return h;
}

bool LibraryPage::update(uint32_t nowMs, bool frameDue, bool wholeRows) {
  marksFollow();
  // The entry row's fold (RAM, us).
  if (entry_ == EntryRow::Counting) entryUpdate();
  const bool frame = ui_.list().update(nowMs, frameDue, wholeRows);
  // The Albums segment's dot comes and goes once the list rests, never a
  // header push in the middle of a fling (7.5).
  if (root() && !ui_.list().animating() && dotDue() != drawnDot_) drawSegments();
  return frame;
}

void LibraryPage::onEvent(const InputEvent& e) {
  using T = InputEvent::Type;
  if (e.type == T::Down) {
    touchInList_ = e.y >= ListView::kTop;
    if (!touchInList_) {
      if (root()) {
        // The search button (from the left edge), or a segment (Folders to
        // the right edge): searchlayout's splits, at the gaps' middles on a
        // calibrated panel, right of them on one with no correction saved
        // (it may read right).
        const int zone = searchlayout::rootHit(e.x, e.atRightEdge(), !ui_.input().calibrated());
        headerPressed_ = zone == 0 ? kSearchHit : 10 + zone - 1;
        drawSegments();
      } else {
        headerPressed_ = header().hit(e);
        if (headerPressed_ == 2) repaintHeader();
      }
    }
  } else if (e.type == T::DragStart && e.fromStrip) {
    touchInList_ = true;  // a swipe up from the strip: it scrolls the list
  }
  if (touchInList_) {
    ui_.list().onEvent(e);
    return;
  }
  if (e.type == T::Tap) {
    const int hit = headerPressed_;
    headerPressed_ = 0;
    if (hit == kSearchHit) {
      // The keys (refused: a toast over the header, which draws it again,
      // the press gone, when it goes).
      ui_.tick();
      ui_.openSearch();
    } else if (hit >= 10) {
      ui_.tick();
      switchSegment(static_cast<LibrarySegment>(hit - 10));
      drawSegments();
    } else if (hit == 1 && !root()) {
      ui_.tick();
      ui_.back();
    } else if (hit == 2 && crumb()) {
      ui_.tick();
      ui_.toRoot();
    } else if (hit == 2) {
      repaintHeader();
    }
  } else if (e.type == T::DragStart || e.type == T::Release || e.type == T::Cancel) {
    const int was = headerPressed_;
    headerPressed_ = 0;
    if (was == 2 || was >= 10 || was == kSearchHit) repaintHeader();
  }
}

void LibraryPage::describe(char* buf, size_t size) const {
  const int n = snprintf(buf, size, "Library%s: %s %lu%s%s, %lu rows, what plays: track %ld",
                         real() ? "" : " (SYNTHETIC)", pageKindName(static_cast<uint8_t>(kind_)),
                         static_cast<unsigned long>(id_), root() ? " " : "",
                         root() ? kSegmentNames[static_cast<int>(segment())] : "",
                         static_cast<unsigned long>(const_cast<LibraryPage*>(this)->rows()),
                         playTrack_ == LibraryIndex::kNone ? -1L : static_cast<long>(playTrack_));
  if (n < 0 || static_cast<size_t>(n) >= size) return;
  // The search's results: the query they are of (uiQ says more).
  if (kind_ == PageKind::SearchResults) {
    const librarysearch::Search& s = ui_.search();
    snprintf(buf + n, size - n, ", the search \"%s\" (%lu found, %lu ranked)%s", s.query(),
             static_cast<unsigned long>(s.count()), static_cast<unsigned long>(s.ranked()),
             searchStale(index()) ? ": STALE, no rows (another query, or the search closed)" : "");
    return;
  }
  // Artists' entry row (uiS says more).
  if (entry_ != EntryRow::None) {
    snprintf(buf + n, size - n, ", the listening stats' row first (%s)", texts_.sub);
    return;
  }
  if (!moodRow()) return;
  // The Albums list's first row: its filter and what it holds (uiM says more).
  if (!filter_.active()) {
    snprintf(buf + n, size - n, ", the filters row (no filter)");
  } else {
    snprintf(buf + n, size - n, ", the filters row (0x%03X: %lu of %lu albums)%s",
             static_cast<unsigned>(filter_.pack()), static_cast<unsigned long>(albums_.count()),
             static_cast<unsigned long>(albums_.total()), drawnDot_ ? ", the dot on Albums" : "");
  }
}

// ---- the list ----

uint32_t LibraryPage::rows() {
  const LibraryIndex* i = index();
  if (!i) return 0;
  switch (kind_) {
    case PageKind::Library:
      switch (segment()) {
        case LibrarySegment::Artists: return i->artistCount();
        case LibrarySegment::Albums: return albumsShown(*i).count;
        default: {
          const uint32_t f = LibraryIndex::rootFolder();
          return i->subfolders(f).count + i->filesIn(f).count;
        }
      }
    case PageKind::Artist: return i->albumsOf(id_).count + 1;
    case PageKind::Album: return discs_.rows(pageTracks().count);
    case PageKind::ArtistTracks: return pageTracks().count;
    case PageKind::Folder: return i->subfolders(id_).count + i->filesIn(id_).count;
    case PageKind::SearchResults: {
      // The ranked rows, and one more saying how many weren't ranked.
      if (searchStale(i)) return 0;
      const librarysearch::Search& s = ui_.search();
      return s.ranked() + (s.count() > s.ranked() ? 1 : 0);
    }
    default: return 0;
  }
}

bool LibraryPage::topBar() {
  if (!index()) return false;
  // Albums: the mood filters' first row, on a card with mood data (4.2).
  if (root() && segment() == LibrarySegment::Albums) return moodRow();
  // Artists: the listening stats' row while latched (7.3: reload() asks
  // again, and gets the same).
  if (root() && segment() == LibrarySegment::Artists) return entry_ != EntryRow::None;
  // The search's results: a mixed list, no container to play.
  if (kind_ == PageKind::SearchResults) return false;
  return !root() || segment() == LibrarySegment::Folders;
}

bool LibraryPage::topBarIsRow() {
  return root() && (segment() == LibrarySegment::Albums || segment() == LibrarySegment::Artists);
}

uint32_t LibraryPage::railRows() {
  const LibraryIndex* i = index();
  if (!i) return 0;
  if (root() && segment() == LibrarySegment::Artists) return i->artistCount();
  if (root() && segment() == LibrarySegment::Albums) return albumsShown(*i).count;  // (30 or under: no rail)
  if (folderList()) return i->subfolders(folderId()).count;  // its files after them aren't in the grid
  return 0;
}

const char* LibraryPage::jumpTitle() {
  if (root()) return tr(kSegments[static_cast<int>(segment())]);
  const LibraryIndex* i = index();
  return i && kind_ == PageKind::Folder ? i->folderName(id_) : "";
}

const char* LibraryPage::emptyText() {
  if (real() && ui_.state().libraryFenced) return tr(S::library_updating_list);  // (the status line says it too)
  const LibraryIndex* i = const_cast<Ui&>(ui_).browseIndex();
  if (!i || !i->ready()) return tr(S::library_empty_no_music);
  // No album fits the filter: the line under the first row (4.2, D12).
  if (moodRow() && filter_.active() && albums_.held()) return tr(S::mood_no_albums);
  return tr(folderList() ? S::library_empty_no_audio : S::library_empty_nothing);
}

// The root with nothing to show (spec §7): no card, or a card without
// music; both with Try again.
bool LibraryPage::emptyState(EmptyState& e) {
  if (!root() || !real()) return false;
  const AppState& s = ui_.state();
  if (s.libraryFenced) return false;  // the library update's fence: emptyText()'s line, not "No music"
  if (!s.card && s.libraryTracks == 0) {
    noCardState(e, s.cardKind);
    return true;
  }
  if (s.libraryTracks == 0) {
    e.icon = &icons::kFolder;
    e.iconColour = col::AMBER;
    e.title = tr(S::empty_no_music_title);
    // (Held: the card failed a read at the boot, and the music may all be there.)
    e.lines = tr(s.libraryHeld ? S::library_row_rescan_unread : S::empty_no_music_lines);
    e.buttons[0] = tr(S::empty_try_again);
    return true;
  }
  return false;
}

void LibraryPage::onEmptyAction(int i) {
  // The root's: the card's (Try again, Format...) or the music's (Try
  // again).
  const AppState& s = ui_.state();
  if (!s.card && s.libraryTracks == 0) {
    if (i == 1) {
      ui_.askFormat(false);  // (Format...: a card that is in, not FAT32 or unreadable)
    } else {
      ui_.retryCard();
    }
    return;
  }
  ui_.toast(tr(ui_.host().rescanRestarts() ? S::toast_card_found : S::library_looking_again), false);
  ui_.host().rescanLibrary();  // the Library starts over (libraryChanged)
}

// (The rows in a frame of their own under this one, as they were when the
// stats pages' rows were drawn from here too: StatsPage::drawRow().)
void LibraryPage::drawRow(ListView::Row& r) { drawLibraryRow(r); }

void LibraryPage::drawLibraryRow(ListView::Row& r) {
  const LibraryIndex* i = index();
  if (!i) return;
  const RowRef rr = rowAt(r.row);
  const bool now = playing(rr);
  const uint16_t titleInk = now ? accent::Library : col::TXT;
  const Font titleFont = now ? Font::Bold : Font::Body;
  // A search's result: the part of its title the query found in the
  // accent (not on the row that plays: the Library's look, whole).
  const bool found = kind_ == PageKind::SearchResults && !now;
  char sub[160];
  switch (rr.kind) {
    case RowKind::Artist: {
      const char* name = i->artistName(rr.id);
      // The initial is the row's rail letter ("The Lantern Choir": L, among the L's).
      const int x = ListView::disc(
          r, textfold::railKey(librarytext::railName(*i, LibraryIndex::View::Artists, rr.id)), discColour(name));
      const int right = ListView::chevron(r);
      librarytext::artistCounts(*i, rr.id, sub, sizeof(sub));
      const char* shown = librarytext::artistShown(*i, rr.id);
      if (found) {
        drawFound(r, ui_.search(), x, right, shown, strlen(shown), sub, strlen(sub));
      } else {
        ListView::lines(r, x, right, shown, strlen(shown), sub, strlen(sub), titleInk, titleFont);
      }
      break;
    }
    case RowKind::Album: {
      // The root's A-Z (and the search's results, from every artist): its
      // artist line and year; an artist's (newest first): its year and its
      // tracks.
      const librarytext::AlbumPlace place =
          root() || kind_ == PageKind::SearchResults ? librarytext::AlbumPlace::AZ : librarytext::AlbumPlace::OfArtist;
      if (found) {
        // (libraryparts::albumRow()'s row, its name through drawFound().)
        Thumbs& thumbs = ui_.thumbs();
        const uint16_t* px = real() && thumbs.hasCover(rr.id) ? thumbs.get(rr.id, ThumbCache::Size::Small) : nullptr;
        const int x = ListView::thumb(r, px);
        const int right = ListView::chevron(r);
        librarytext::albumSub(*i, rr.id, place, sub, sizeof(sub));
        const char* shown = librarytext::albumShown(*i, rr.id);
        drawFound(r, ui_.search(), x, right, shown, strlen(shown), sub, strlen(sub));
      } else {
        libraryparts::albumRow(r, *i, rr.id, real() ? &ui_.thumbs() : nullptr, now, place, sub, sizeof(sub));
      }
      break;
    }
    case RowKind::AllTracks: {
      const int right = ListView::chevron(r);
      r.c.fillRoundRect(r.x + 6, 1, 40, 40, 4, col::BTN);
      icons::drawCentred(r.c, icons::kQueue, r.x + 26, 21, accent::Library);
      const uint32_t n = i->artist(id_).trackCount;
      trnf(sub, sizeof(sub), S::library_all_tracks_sub, n, n);
      const char* all = tr(S::library_all_tracks);
      ListView::lines(r, r.x + 54, right, all, strlen(all), sub, strlen(sub), col::TXT);
      break;
    }
    case RowKind::Track: {
      if (kind_ == PageKind::SearchResults) {
        // A song found: a note (the EQ glyph while it plays), its title,
        // and under it its artist and its album ("Artist · Album", the
        // parts it has), from any album: no number.
        const int x = now ? ListView::playing(r, accent::Library) : ListView::icon(r, icons::kNote, col::DIM);
        char title[160];
        const size_t len = titleOf(rr.id, title, sizeof(title));
        const size_t subLen = foundSub(*i, rr.id, sub, sizeof(sub));
        if (found) {
          drawFound(r, ui_.search(), x, r.right - 8, title, len, sub, subLen);
        } else {
          ListView::lines(r, x, r.right - 8, title, len, sub, subLen, titleInk, titleFont);
        }
        break;
      }
      // Its number (its tag's, else its name's, else its place), its title,
      // and under it its own artist where it isn't the album's line (and on
      // an artist's All tracks, its album).
      const uint16_t number = i->track(rr.id).number;
      const int x =
          now ? ListView::playing(r, accent::Library) : ListView::number(r, number ? number : rr.index + 1, col::DIM);
      char title[160];
      const size_t len = titleOf(rr.id, title, sizeof(title));
      librarytext::trackSub(*i, rr.id, kind_ == PageKind::ArtistTracks, sub, sizeof(sub));
      ListView::lines(r, x, r.right - 8, title, len, sub, strlen(sub), titleInk, titleFont);
      break;
    }
    case RowKind::SearchMore: {
      // "19,248 more: add a letter to narrow them": one dim line, centred.
      moreText(rr.id, sub, sizeof(sub));
      const int room = r.right - r.x - 16;
      Fonts::instance().draw(r.c, Font::Small, sub, r.x + (r.right - r.x) / 2, 21, room, col::DIM, r.bg,
                             Fonts::Align::Centre);
      break;
    }
    case RowKind::Disc: {
      // "Disc 2" over a thin line: a divider, not a control (no bar, no sheet).
      char t[24];
      librarytext::discText(rr.id, t, sizeof(t));
      const int x = r.x + uitext::kDiscTextX;
      Fonts::instance().draw(r.c, Font::Bold, t, x, 25, uitext::kDiscTextW, accent::Library, r.bg);
      r.c.fillRect(x, 39, r.right - 8 - x, 1, col::DIV);
      break;
    }
    case RowKind::Folder: {
      const int x = ListView::icon(r, icons::kFolder, col::AMBER);
      const int right = ListView::chevron(r);
      const LibraryIndex::Folder& d = i->folder(rr.id);
      librarytext::folderCounts(d.folderCount, d.fileCount, d.otherCount, false, sub, sizeof(sub));
      const char* name = i->folderName(rr.id);
      ListView::lines(r, x, right, name, strlen(name), sub, strlen(sub), titleInk, titleFont);
      break;
    }
    case RowKind::File: {
      const int x = now ? ListView::playing(r, accent::Library) : ListView::icon(r, icons::kFile, col::DIM);
      const LibraryIndex::Format fmt = i->track(rr.id).format;
      const int right = ListView::badge(r, fmt == LibraryIndex::Format::Flac   ? "FLAC"
                                           : fmt == LibraryIndex::Format::Opus ? "OPUS"
                                                                               : "MP3");
      // The file's name as it is, less its extension ("08 - Nightcall").
      const char* name = i->trackFileName(rr.id);
      const char* dot = strrchr(name, '.');
      const size_t len = dot && dot != name ? static_cast<size_t>(dot - name) : strlen(name);
      ListView::lines(r, x, right, name, len, nullptr, 0, titleInk, titleFont);
      break;
    }
    default:
      break;
  }
}

int LibraryPage::actions(int32_t row, const char* labels[3]) {
  if (row < 0 && root()) {
    // The Folders root: the whole card, said as it is (the review's graft).
    labels[0] = playAll_;
    labels[1] = tr(S::library_action_queue);
    return 2;
  }
  for (int k = 0; k < 3; ++k) labels[k] = tr(kActions[k]);
  return 3;
}

void LibraryPage::onRowAction(const RowRef& r, int action, bool topBar) {
  (void)topBar;  // (the page's own container reads None, and container() knows it by the page's kind)
  LibraryIndex::Span span;
  const char* name = "";
  if (container(r, &span, &name)) {
    act(IdView::of(span.ids, span.count), -1, action, name);
    return;
  }
  if (r.kind != RowKind::Track && r.kind != RowKind::File) return;
  if (action == 0 && kind_ == PageKind::SearchResults) {
    playFound(r.id);  // (its album from it: a page of songs from everywhere has no list of its own to play)
  } else if (action == 0) {
    const LibraryIndex::Span t = pageTracks();
    act(IdView::of(t.ids, t.count), static_cast<int32_t>(r.index), 0, "");  // its album or folder, from it
  } else {
    uint32_t one = r.id;
    act(IdView::of(&one, 1), -1, action, "");
  }
}

ListView::Tap LibraryPage::onTap(uint32_t row) {
  const RowRef r = rowAt(row);
  switch (r.kind) {
    case RowKind::Artist: ui_.push(page(PageKind::Artist, r.id)); return ListView::Tap::Handled;
    case RowKind::Album: ui_.push(page(PageKind::Album, r.id)); return ListView::Tap::Handled;
    case RowKind::AllTracks: ui_.push(page(PageKind::ArtistTracks, r.id)); return ListView::Tap::Handled;
    case RowKind::Folder: ui_.push(page(PageKind::Folder, r.id)); return ListView::Tap::Handled;
    case RowKind::Track:
    case RowKind::File: return ListView::Tap::Expand;  // its inline bar
    default: return ListView::Tap::Handled;            // (a disc divider: nothing)
  }
}

// Every row but a disc divider holds: the same three actions in a sheet,
// without opening it.
bool LibraryPage::holds(uint32_t row) {
  const RowKind k = rowAt(row).kind;
  return k != RowKind::None && k != RowKind::Disc && k != RowKind::SearchMore;
}

// A disc divider is no control (3.7): no highlight under the finger, no
// tick, nothing on a tap or a hold; nor is the search's line saying how
// many more it found.
bool LibraryPage::pressable(uint32_t row) {
  const RowKind k = rowAt(row).kind;
  return k != RowKind::Disc && k != RowKind::SearchMore;
}

// ---- the search's results (PageKind::SearchResults) ----

bool LibraryPage::searchStale(const LibraryIndex* i) const {
  const librarysearch::Search& s = ui_.search();
  return !i || !s.isOpen() || s.generation() != id_ || !s.over(*i);
}

// The title in up to three pieces, each a Fonts::draw() from where the last
// ended: before the found part (TXT), the found part (the accent), the rest
// (TXT). A title too wide is cut once, where the room runs out with its
// "…" kept: before the found part (cut as any title), inside it (the "…"
// in the accent) or after it. The pieces' widths are measured as suffixes
// (`title` ends at `len`: the fonts' widths are sums of advances, and the
// found part starts and ends on whole characters, an NFD accent with its
// letter), so no piece is copied anywhere.
//
// (Written once, inlined into its two callers: the results' rows call
// drawFound(), whose frame is then the only one between drawLibraryRow()'s
// and the fonts', as it was.)
namespace {
__attribute__((always_inline)) inline int foundTitle(M5Canvas& c, const librarysearch::Search& s, Font font, int x,
                                                     int y, int right, const char* title, size_t len, uint16_t bg) {
  Fonts& f = Fonts::instance();
  const int room = right - x;
  size_t from = 0, to = 0;
  const bool hit = title[len] == 0 && s.highlight(title, len, &from, &to) && from < to && to <= len;
  const int whole = hit ? f.width(font, title) : 0;
  const int fromW = hit ? f.width(font, title + from) : 0;
  const int before = whole - fromW, part = fromW - (hit ? f.width(font, title + to) : 0);
  const int ell = hit && whole > room ? f.width(font, "\xE2\x80\xA6") : 0;
  if (!hit || before + ell > room) {
    // (Nothing found in it, or the room runs out before the found part.)
    return x + f.draw(c, font, title, len, x, y, room, col::TXT, bg);
  }
  const int w = f.draw(c, font, title, from, x, y, room, col::TXT, bg);
  if (whole > room && before + part + ell > room) {
    return x + w + f.draw(c, font, title + from, len - from, x + w, y, room - w, accent::Library, bg);
  }
  const int at = x + w + f.draw(c, font, title + from, to - from, x + w, y, room - w, accent::Library, bg);
  return at + f.draw(c, font, title + to, len - to, at, y, right - at, col::TXT, bg);
}
}  // namespace

int drawFoundTitle(M5Canvas& c, const librarysearch::Search& s, Font font, int x, int y, int right, const char* title,
                   size_t len, uint16_t bg) {
  return foundTitle(c, s, font, x, y, right, title, len, bg);
}

void drawFound(ListView::Row& r, const librarysearch::Search& s, int x, int right, const char* title, size_t len,
               const char* sub, size_t subLen) {
  foundTitle(r.c, s, Font::Body, x, sub && subLen ? 13 : 21, right, title, len, r.bg);
  if (sub && subLen) Fonts::instance().draw(r.c, Font::Small, sub, subLen, x, 31, right - x, col::DIM, r.bg);
}

namespace {

// A result's title and its line as its row in the results has them: an
// artist's shown name over its counts, an album's over "Artist · 2001", a
// song's title (the catalog's, as its rows read it) over "Artist · Album"
// (foundSub(), the row's own join). False: no index browsed, or `it` none
// of its items.
bool foundText(Ui& ui, librarysearch::Search::Item it, char* title, size_t titleSize, size_t* titleLen, char* sub,
               size_t subSize, size_t* subLen) {
  const LibraryIndex* i = ui.browseIndex();
  if (!i || !i->ready()) return false;
  *titleLen = *subLen = 0;
  switch (it.kind) {
    case librarysearch::Kind::Artist:
      if (it.id >= i->artistCount()) return false;
      *titleLen = uistr::copy(title, titleSize, librarytext::artistShown(*i, it.id));
      *subLen = librarytext::artistCounts(*i, it.id, sub, subSize);
      return true;
    case librarysearch::Kind::Album:
      if (it.id >= i->albumCount()) return false;
      *titleLen = uistr::copy(title, titleSize, librarytext::albumShown(*i, it.id));
      *subLen = librarytext::albumSub(*i, it.id, librarytext::AlbumPlace::AZ, sub, subSize);
      return true;
    case librarysearch::Kind::Song: {
      if (it.id >= i->trackCount()) return false;
      if (!ui.browsingSynthetic()) {
        *titleLen = ui.player().catalog().title(it.id, title, titleSize);
      } else {
        uint8_t n = 0;
        const char* t = i->trackTitle(it.id, &n);
        const int w = snprintf(title, titleSize, "%.*s", static_cast<int>(n), t);
        *titleLen = w < 0 ? 0 : std::min(static_cast<size_t>(w), titleSize - 1);
      }
      *subLen = foundSub(*i, it.id, sub, subSize);
      return true;
    }
  }
  return false;
}

}  // namespace

bool drawPreviewRow(Ui& ui, ListView::Row& r, librarysearch::Search::Item it) {
  char title[160], sub[160];
  size_t titleLen = 0, subLen = 0;
  if (!foundText(ui, it, title, sizeof(title), &titleLen, sub, sizeof(sub), &subLen)) return false;
  const LibraryIndex& i = *ui.browseIndex();
  int x = r.x, right = r.right - 8;
  switch (it.kind) {
    case librarysearch::Kind::Artist:
      x = ListView::disc(r, textfold::railKey(librarytext::railName(i, LibraryIndex::View::Artists, it.id)),
                         discColour(i.artistName(it.id)));
      right = ListView::chevron(r);
      break;
    case librarysearch::Kind::Album:
      x = ListView::thumb(r, nullptr);
      right = ListView::chevron(r);
      break;
    case librarysearch::Kind::Song:
      x = ListView::icon(r, icons::kNote, col::DIM);
      break;
  }
  drawFound(r, ui.search(), x, right, title, titleLen, sub, subLen);
  return true;
}

// (The canvas's line: its kind's word on a chip, then the title as found
// and its line after " · ", all in Small; the line only when its "…"
// fits too, so nothing runs into the right margin.)
bool drawPreviewLine(Ui& ui, M5Canvas& c, int y, uint16_t bg, librarysearch::Search::Item it) {
  char title[160], sub[160];
  size_t titleLen = 0, subLen = 0;
  if (!foundText(ui, it, title, sizeof(title), &titleLen, sub, sizeof(sub), &subLen)) return false;
  constexpr int kLeft = 8, kRight = 312, kChipPad = 5, kChipGap = 6, kChipH = 17, kChipR = 4;
  Fonts& f = Fonts::instance();
  const char* kind = tr(it.kind == librarysearch::Kind::Artist  ? S::search_kind_artist
                        : it.kind == librarysearch::Kind::Album ? S::search_kind_album
                                                                : S::search_kind_song);
  const int kw = std::min(f.width(Font::Small, kind), uitext::kSearchKindW);
  c.fillRoundRect(kLeft, y - kChipH / 2, kw + 2 * kChipPad, kChipH, kChipR, col::BTN);
  f.draw(c, Font::Small, kind, kLeft + kChipPad, y, uitext::kSearchKindW, col::SOFT, col::BTN);
  const int at =
      drawFoundTitle(c, ui.search(), Font::Small, kLeft + kw + 2 * kChipPad + kChipGap, y, kRight, title, titleLen, bg);
  const int dot = f.width(Font::Small, librarytext::kDot);
  if (subLen && at + dot + f.width(Font::Small, "\xE2\x80\xA6") <= kRight) {
    const int w = f.draw(c, Font::Small, librarytext::kDot, at, y, kRight - at, col::DIM, bg);
    f.draw(c, Font::Small, sub, subLen, at + w, y, kRight - at - w, col::DIM, bg);
  }
  return true;
}

void LibraryPage::playFound(uint32_t track) {
  const LibraryIndex* i = index();
  if (!i || track >= i->trackCount()) return;
  const LibraryIndex::Span t = i->tracksOfAlbum(i->track(track).album);
  uint32_t at = 0;
  while (at < t.count && t[at] != track) ++at;
  if (at == t.count) {
    // (Not in its album's tracks: never so, but then the song alone.)
    uint32_t one = track;
    act(IdView::of(&one, 1), 0, 0, "");
    return;
  }
  act(IdView::of(t.ids, t.count), static_cast<int32_t>(at), 0, "");
}

// ---- the Albums list's mood filter (docs/MOOD-FILTERS.md 4.2, 4.6) ----

const LibraryIndex* LibraryPage::filterIndex() const {
  const LibraryIndex* i = const_cast<Ui&>(ui_).browseIndex();
  return i && i->ready() ? i : nullptr;
}

bool LibraryPage::moodRow() const {
  if (!root() || segment() != LibrarySegment::Albums || !real()) return false;
  const LibraryIndex* i = index();
  return i && i->hasMoods();
}

LibraryIndex::Span LibraryPage::albumsShown(const LibraryIndex& i) const {
  return real() ? albums_.shown(i) : i.albumsAZ();
}

void LibraryPage::enterFilter(NavModel::PageRef& ref) {
  dropUnfilterable();
  if (root() && segment() == LibrarySegment::Albums) albumsShowing(ref);
}

void LibraryPage::dropUnfilterable() {
  const LibraryIndex* i = filterIndex();
  if (i && filter_.pack() && (!real() || !i->hasMoods())) {
    // No first row to show it or clear it (4.2): it goes, not kept for a
    // card it can't filter.
    Serial.printf("[ui] filters: the albums filter 0x%03X goes (%s)\n", static_cast<unsigned>(filter_.pack()),
                  real() ? "no mood data on this card" : "a synthetic library");
    filter_ = moodfilter::Filter();
    albums_.drop();
  }
}

void LibraryPage::albumsShowing(NavModel::PageRef& ref) {
  refreshFilter();
  if (albumsTop_ && ref.scrollPx != kShowPlaying) ref.scrollPx = 0;
  albumsTop_ = false;
}

void LibraryPage::reloadAlbums() {
  ListView& list = ui_.list();
  list.reload();  // (only marks it: drawn at the next frame)
  list.scrollTo(0);
  if (ref_) ref_->scrollPx = 0;
}

bool LibraryPage::dotDue() {
  if (!moodRow() || !filter_.active()) return false;
  ListView& list = ui_.list();
  // Where the list is, or (before attach(), after detach()) where it will be.
  const int32_t off = list.source() == this ? list.offset() : ref_ ? ref_->scrollPx : 0;
  return filtergrid::dotShown(true, true, off);
}

// The first row (7.2; frames in-rest, inA-on, A-few, A-empty-line, lang-row-ru):
// at rest the funnel DIM, "Filters", "1,741 albums" DIM and a chevron; a
// filter on, the funnel in the accent on its plate, what is set in the
// accent (Body, else Small, then cut), "312 of 1,741 albums" DIM, and a
// cross on a disc in the chevron's place. Its right is the list's: 284
// beside the rail, 312 beside the scroll bar, 320 with neither.
void LibraryPage::drawTopRow(ListView::Row& r) {
  namespace fg = filtergrid;
  if (root() && segment() == LibrarySegment::Artists) {
    drawEntryRow(r);  // (the listening stats' way in: 7.3)
    return;
  }
  topRight_ = r.right;
  const LibraryIndex* i = index();
  if (!i) return;
  Fonts& f = Fonts::instance();
  const bool on = filter_.active();
  const int room = fg::textRoom(r.right, on);
  char count[fg::kCountBytes];
  fg::countText(f.fit(Font::Small), room, fg::Scope::Albums, on, filterFits(), filterTotal(), count, sizeof(count));
  if (!on) {
    icons::drawCentred(r.c, icons::kFunnel, fg::kFunnelX, fg::kFunnelY, col::DIM);
    icons::drawCentred(r.c, icons::kChevronRight, r.right - fg::kChevronInset, 21, col::FAINT);
    f.draw(r.c, Font::Body, tr(S::mood_filters), fg::kTopTextX, fg::kTopTitleY, room, col::TXT, r.bg);
    f.draw(r.c, Font::Small, count, fg::kTopTextX, fg::kTopCountY, room, col::DIM, r.bg);
    return;
  }
  // A finger on the cross lights its disc, not the row.
  const int cx = fg::crossX(r.right);
  const bool crossDown = r.pressed && fg::topHit(r.pressX, r.pressX >= kW - 1, r.right, true) == fg::Top::Cross;
  if (crossDown) {
    r.bg = col::BG;
    r.c.fillSprite(r.bg);
  }
  r.c.fillRoundRect(fg::kPlateX, fg::kPlateY, fg::kPlateD, fg::kPlateD, fg::kPlateR, col::BTN_HI);
  icons::drawCentred(r.c, icons::kFunnel, fg::kFunnelX, fg::kFunnelY, accent::Library);
  r.c.fillCircle(cx, 21, fg::kDiscR, crossDown ? col::BTN_HI : col::BTN);
  icons::drawCentred(r.c, icons::kCross, cx, 21, col::TXT);
  char what[fg::kSummaryBytes];
  fg::summary(filter_, what, sizeof(what));
  f.draw(r.c, f.fitting(Font::Body, what, room), what, fg::kTopTextX, fg::kTopTitleY, room, accent::Library, r.bg);
  f.draw(r.c, Font::Small, count, fg::kTopTextX, fg::kTopCountY, room, col::DIM, r.bg);
}

// The cross clears the filter (no Undo: 3.2) and the list reloads at its
// top; the rest of the row opens the editor (7.4).
void LibraryPage::onTopRowTap(int x, bool rightEdge) {
  if (root() && segment() == LibrarySegment::Artists) {
    // The listening stats' row (7.3): the hub, after the tap's tick, while
    // it can be shown. It asks nothing itself: the held condition's rise
    // does (Ui::showTop()).
    entryTap();
    return;
  }
  if (!moodRow()) return;
  switch (filtergrid::topHit(x, rightEdge, topRight_, filter_.active())) {
    case filtergrid::Top::Cross:
      Serial.printf("[ui] filters: the first row's cross clears 0x%03X\n", static_cast<unsigned>(filter_.pack()));
      setFilterWord(0);  // (can't fail: no filter holds nothing)
      reloadAlbums();
      break;
    case filtergrid::Top::Rail:
      break;  // (the rail's: a Down there went to it)
    default:
      refreshFilter();
      ui_.openFilters(this);
      break;
  }
}

bool LibraryPage::setFilterWord(uint16_t q) {
  const moodfilter::Filter f = moodfilter::Filter::unpack(q);
  const LibraryIndex* i = filterIndex();
  if (!i) {
    // Behind the fence: kept, its albums worked out once the list has an
    // index again (4.2's "Updating").
    filter_ = f;
    albums_.drop();
    Serial.printf("[ui] filters: albums 0x%03X kept, nothing worked out (no index: the library is updating)\n",
                  static_cast<unsigned>(f.pack()));
    return true;
  }
  const uint32_t t0 = micros();
  const FilteredAlbums::Result r = albums_.recompute(*i, f);
  passUs_ = micros() - t0;
  ++passes_;
  char a[16], b[16], c[16];
  if (r == FilteredAlbums::Result::NoMemory) {
    // Its albums can't be held: the filter stays as it was (4.2).
    Serial.printf("[ui] filters: albums 0x%03X: NO MEMORY for %s albums' ids (%s B): the filter stays 0x%03X\n",
                  static_cast<unsigned>(f.pack()), queueview::grouped(i->albumCount(), a, sizeof(a)),
                  queueview::grouped(i->albumCount() * 4u, b, sizeof(b)), static_cast<unsigned>(filter_.pack()));
    ui_.toast(tr(S::toast_no_memory), false);
    return false;
  }
  filter_ = f;
  // Every pass and its time (MODELLED 8-35 ms idle at 20k albums' tracks;
  // gm<hex>'s albums pass, 9.6's run C: 14-31 ms).
  if (r == FilteredAlbums::Result::Unfiltered) {
    Serial.printf("[ui] filters: albums 0x%03X: no filter, every album (%s), the pass %lu us\n",
                  static_cast<unsigned>(f.pack()), queueview::grouped(i->albumCount(), a, sizeof(a)),
                  static_cast<unsigned long>(passUs_));
  } else {
    Serial.printf("[ui] filters: albums 0x%03X: %s of %s albums fit, the pass %lu us (%s B held)%s\n",
                  static_cast<unsigned>(f.pack()), queueview::grouped(albums_.count(), a, sizeof(a)),
                  queueview::grouped(albums_.total(), b, sizeof(b)), static_cast<unsigned long>(passUs_),
                  queueview::grouped(static_cast<uint32_t>(albums_.bytes()), c, sizeof(c)),
                  i->hasMoods() ? "" : " (no mood data on this card: none can fit)");
  }
  return true;
}

void LibraryPage::refreshFilter() {
  const LibraryIndex* i = filterIndex();
  if (!filter_.active() || !i || (albums_.held() && albums_.total() == i->albumCount())) return;
  if (!setFilterWord(filter_.pack())) filter_ = moodfilter::Filter();  // (no memory: said)
}

uint32_t LibraryPage::filterFits() { return albums_.held() ? albums_.count() : filterTotal(); }

uint32_t LibraryPage::filterTotal() {
  const LibraryIndex* i = filterIndex();
  return i ? i->albumCount() : 0;
}

void LibraryPage::onFiltersClosed(bool changed) {
  if (!changed) return;  // (the band pushed again as it was: Ui::repaintUnder())
  // The Albums list on screen: read again, from its top, once (reload()
  // only marks it: a close through a tab tap draws nothing here). Not on
  // screen (uiMa, uiMe elsewhere): from its top when it next shows. (The
  // list's source says whether this page shows: under a stats page, which
  // is another object, this one still holds the place it last showed, and
  // moodRow() alone would take the Albums root for the list on screen.)
  if (!moodRow() || ui_.list().source() != this || !ref_) {
    albumsTop_ = true;
    return;
  }
  reloadAlbums();
}

void LibraryPage::printFilter() const {
  char t[200], a[16], b[16], c[16];
  tagtext::filterText(filter_.pack(), t, sizeof(t));
  Serial.printf("[ui] filters: albums 0x%03X: %s\n", static_cast<unsigned>(filter_.pack()), t);
  if (albums_.held()) {
    Serial.printf("[ui] filters: %s of %s albums held (filter 0x%03X), carved %s B; %lu passes, the last %lu us\n",
                  queueview::grouped(albums_.count(), a, sizeof(a)), queueview::grouped(albums_.total(), b, sizeof(b)),
                  static_cast<unsigned>(albums_.word()),
                  queueview::grouped(static_cast<uint32_t>(albums_.bytes()), c, sizeof(c)),
                  static_cast<unsigned long>(passes_), static_cast<unsigned long>(passUs_));
  } else {
    Serial.printf("[ui] filters: no albums held (%s), nothing carved; %lu passes, the last %lu us\n",
                  !filter_.active() ? "no filter: every album shows"
                  : !filterIndex()  ? "the library is updating"
                                    : "dropped by a library update or change: worked out again when Albums shows",
                  static_cast<unsigned long>(passes_), static_cast<unsigned long>(passUs_));
  }
  const LibraryIndex* i = filterIndex();
  if (i && !i->hasMoods()) Serial.println("[ui] filters: no mood data on this card: a filter lets no album through");
}

// ---- the listening stats' way in: the Artists root's first row (7.3) ----

void LibraryPage::latchEntry() {
  entry_ = EntryRow::None;
  if (!root() || segment() != LibrarySegment::Artists) return;
  sv::Lifetime l;
  ui_.statsLifetime(l);
  const LibraryIndex* i = index();
  // Absent with the stats off, the card out, behind the update's fence, on
  // uil's synthetic library, and with no artists (D18: under a row the
  // empty state's buttons couldn't be pressed).
  if (!sv::entryDue(l, i != nullptr, !real(), i ? i->artistCount() : 0)) return;
  // Its line, RAM, as of now (call 1: the lifetime one in 204 px, else the
  // time alone; no plays).
  const sv::EntryLine k = sv::entryLine(l, smallWidth, nullptr, texts_.sub, sizeof(texts_.sub));
  entry_ = k == sv::EntryLine::Counting ? EntryRow::Counting : EntryRow::Shown;
}

void LibraryPage::drawEntryRow(ListView::Row& r) {
  libraryparts::drawBars(r.c);
  // (FAINT, at right - 14.) None on "Couldn't read the stats": the row
  // opens nothing then (onTopRowTap()).
  if (entry_ != EntryRow::Unread) ListView::chevron(r);
  Fonts& f = Fonts::instance();
  f.draw(r.c, Font::Body, tr(S::stats_title), kTextX, 13, sv::kEntryRoom, col::TXT, r.bg);
  f.draw(r.c, Font::Small, texts_.sub, kTextX, 31, sv::kEntryRoom, col::DIM, r.bg);
}

// The row's tap (after ListView's tick): the hub, when it can be shown now
// (statsview::hubReachable(), uiSh's rule: 4.4's Off has no hub). A20's
// "Couldn't read the stats", or a row whose stats went off since its latch,
// opens nothing: the double buzz, no toast (its line says why). The ask is
// the held condition's rise (Ui::showTop()), not the tap's.
void LibraryPage::entryTap() {
  if (entry_ == EntryRow::None) return;
  sv::Lifetime l;
  ui_.statsLifetime(l);
  const LibraryIndex* i = index();
  if (entry_ == EntryRow::Unread || !sv::hubReachable(l, i != nullptr, !real())) {
    ui_.input().missBuzz();
    Serial.printf("[ui] stats: the listening stats' row opens nothing now (%s)\n",
                  entry_ == EntryRow::Unread ? "couldn't read the stats: off this session"
                                             : "the hub isn't reachable: the stats are off");
    return;
  }
  ui_.push(page(PageKind::StatsHub, 0));
}

// The row at the boot fold's end (7.3, 7.10, A20): its line drawn again in
// place, once (update()'s, while the row reads "Counting plays…").
void LibraryPage::entryUpdate() {
  sv::Lifetime l;
  ui_.statsLifetime(l);
  if (!sv::entryFoldEnded(sv::EntryLine::Counting, l.folding)) return;
  const sv::EntryLine k = sv::entryLine(l, smallWidth, nullptr, texts_.sub, sizeof(texts_.sub));
  entry_ = k == sv::EntryLine::Unread ? EntryRow::Unread : EntryRow::Shown;  // (Unread: no chevron, opens nothing)
  ui_.list().refreshTopRow();
  Serial.printf("[ui] stats: Artists' first row at the boot fold's end: \"%s\"\n", texts_.sub);
}

// uiS on a Library list: the Artists root's entry row (a stats page's own:
// StatsPage::printStats()).
void LibraryPage::printStats() {
  if (root() && segment() == LibrarySegment::Artists) {
    Serial.printf("[ui] stats: Artists' first row: %s%s%s\n",
                  entry_ == EntryRow::None ? "none (at its enter(): the stats off, the card out, behind the "
                                             "fence, uil's library, or no artists)"
                  : entry_ == EntryRow::Counting ? "the listening stats' row, folding: \""
                  : entry_ == EntryRow::Unread   ? "the listening stats' row, opening nothing (the fold ended with "
                                                   "the stats off): \""
                                                 : "the listening stats' row: \"",
                  entry_ == EntryRow::None ? "" : texts_.sub, entry_ == EntryRow::None ? "" : "\"");
  } else {
    Serial.printf("[ui] stats: not a stats page (%s)\n", pageKindName(static_cast<uint8_t>(kind_)));
  }
}

}  // namespace ui
