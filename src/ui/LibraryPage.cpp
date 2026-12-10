// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// The Library's own lists (the tab bar spec §6.2, mockups 07-15, with the
// review's grafts; the page's shape is in Pages.h): the root's view pill
// and its header's search button, an artist, an album, all an
// artist's tracks, a folder; this player's playlists (the Playlists view,
// a playlist's page and its edit mode's header, ticks and touches (the rest
// of edit mode is the Ui's: ui/UiPlaylistEdit.cpp), a Playlists row's
// sheet, and the playlist picker: what was held added to one of them, on
// any tab); the search's results,
// and the keys page's previews of them (drawPreviewRow(), drawPreviewLine();
// the keys are SearchPage.cpp's); the Albums list's mood filter; and,
// last in this file, the view tiles' faces (Ui's LibraryTiles overlay:
// the pill's tap) and their Stats, the way in to the listening stats.
// What it shares with the stats' pages (the place shown, what plays, a
// row's actions and their toasts, a held row's sheet) is
// LibraryTabPage.cpp.
#include <algorithm>
#include <cstdio>
#include <cstring>

#include "LibraryText.h"
#include "PlaylistText.h"
#include "QueueView.h"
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
#include "ui/PlaylistEditor.h"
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
// (Unsized, each with its count's assert: a view left out fails the build,
// where a sized array would hold a zero name or a null icon for it.)
const S kSegments[] = {S::library_segment_artists, S::library_segment_albums, S::library_segment_folders,
                       S::library_segment_playlists};
static_assert(sizeof(kSegments) / sizeof(kSegments[0]) == kLibrarySegments, "a name for every view");
// Each view's icon (the pill's, its tile's) and its ink at rest: the
// folder AMBER, as the Folders list's rows draw it.
const icons::Icon* const kViewIcons[] = {&icons::kArtist, &icons::kAlbum, &icons::kFolder, &icons::kPlaylist};
static_assert(sizeof(kViewIcons) / sizeof(kViewIcons[0]) == kLibrarySegments, "an icon for every view");
uint16_t viewInk(int k) { return k == static_cast<int>(LibrarySegment::Folders) ? col::AMBER : col::SOFT; }
// headerPressed_ for the root's search button and its view pill.
constexpr int kSearchHit = 9, kPillHit = 10;
// The console's names for them (it speaks English, whatever the UI's language).
const char* const kSegmentNames[] = {"Artists", "Albums", "Folders", "Playlists"};
static_assert(sizeof(kSegmentNames) / sizeof(kSegmentNames[0]) == kLibrarySegments, "a console name for every view");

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
      } else if (segment() == LibrarySegment::Playlists) {
        // Row 0 the "On this player" heading, then this player's playlists
        // A-Z; no list held (or none in it): no rows, row 0 included.
        const playlist::Catalogue* c = catalogue();
        if (!c || c->count == 0) break;
        if (row == 0) {
          r.kind = RowKind::Section;
        } else if (row <= c->count) {
          r.kind = RowKind::Playlist;
          r.id = c->entries[row - 1].id;
          r.index = row - 1;
        }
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
    case PageKind::Playlist: {
      // Its tracks the library lists, in its order (index: the place).
      const playlist::Doc* d = playlistDoc();
      if (d && row < d->shown) {
        r.kind = RowKind::Track;
        r.id = d->ids[row];
        r.index = row;
      }
      break;
    }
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
    case PageKind::PlaylistPick: {
      // This player's playlists, the last added to first, then the rest A-Z
      // (the list's `recent`); index: its place in the list, as the view's
      // rows.
      const playlist::Catalogue* c = catalogue();
      if (c && row < c->count) {
        const uint32_t k = c->recent ? c->recent[row] : row;
        r.kind = RowKind::Playlist;
        r.id = c->entries[k].id;
        r.index = k;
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
    case PageKind::Playlist: {
      const playlist::Doc* d = playlistDoc();
      return d ? LibraryIndex::Span{d->ids, d->shown} : LibraryIndex::Span{};
    }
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
  pickAsk_ = kNoPick;
  enterPlace(ref);
  if (kind_ == PageKind::Library && id_ >= kLibrarySegments) id_ = ref.id = 0;
  discs_.clear();
  if (kind_ == PageKind::Album && index()) discs_.set(*index(), id_);
  // (Before anything reads index(): a playlist's page has none until its
  // playlist is read.) Then its edit mode, which a re-read keeps (the
  // store's news: leave() and enter() again): its ticks over the doc read
  // now (cleared when the rows changed), or edit mode ended (no doc); its
  // band set before the list is attached (but under a modal: repaint()
  // sets it once the modal goes).
  if (kind_ == PageKind::Playlist) {
    openPlaylist();
    ui_.playlistEditEntered();
  }
  notePlaying();
  if (root() && segment() == LibrarySegment::Folders && index()) {
    const uint32_t n = index()->treeTracks(LibraryIndex::rootFolder()).count;
    trnf(playAll_, sizeof(playAll_), S::library_play_all, n, n);
  }
  enterFilter(ref);
  if (listsPlaylists()) listPlaylists();  // (the Playlists root's, the picker's)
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
  if (editor()) ui_.drawEditBar();  // (edit mode's bar, under its band)
}

void LibraryPage::leave() {
  pickAsk_ = kNoPick;
  ui_.list().detach();
  if (root() && ref_) segScroll_[static_cast<int>(segment())] = ref_->scrollPx;
  // The host's blocks this page read go back (every way off the page passes
  // here: back, a push, a tab, the fence's or a rebuild's reset, suspend(),
  // showLibrary()). Not the picker's item: the news pass and a language
  // change leave and enter the same picker; the Ui's edge drops it once no
  // picker shows.
  if (listsPlaylists()) {
    ui_.host().playlistsRelease(playlistPick() ? "the picker left" : "the Playlists view left");
  }
  if (kind_ == PageKind::Playlist) ui_.host().playlistClose("its page left");
}

void LibraryPage::repaintHeader() {
  if (root()) {
    drawRootHeader();
  } else {
    ui_.drawHeader(header());
  }
}

// (QueuePage::repaint()'s order: the header, edit mode's bar, the rows.)
// A playlist's page whose edit mode ended under a modal (the news pass's
// re-read found no doc: Ui::playlistEditEntered() left the edit band then)
// gets its band whole here, once the modal has gone (repaintUnder(), a
// wake's redrawAll(), which draws the modal again after). (Its page never
// has the status line: the whole band is its only one out of edit mode.)
void LibraryPage::repaint() {
  if (kind_ == PageKind::Playlist && !editor() && ui_.list().height() != ListView::kHeight) {
    ui_.setListBand(ListView::kHeight);
  }
  repaintHeader();
  if (editor()) ui_.drawEditBar();
  ui_.repaintList();
}

// The search button, then the view pill: the root's header (the
// playlists design's B: the view's icon, its label, the dot, the row count
// and a caret, up while the tiles are), its numbers lib/core/SearchLayout's
// (with the hits onEvent() uses).
void LibraryPage::drawRootHeader() {
  namespace sl = searchlayout;
  M5Canvas& s = gfx::strip();
  Fonts& f = Fonts::instance();
  s.fillRect(0, 0, kW, kHeaderH, col::HEAD);
  s.fillRoundRect(sl::kPlateX, sl::kPlateY, sl::kPlateW, sl::kPlateH, sl::kPlateR, col::CARD);
  // The button: the magnifier on the plate; under a finger, a pressed plate.
  if (headerPressed_ == kSearchHit) {
    s.fillRoundRect(sl::kButtonX, sl::kSegmentY, sl::kButtonW, sl::kSegmentH, sl::kSegmentR, col::ROW_SEL);
  }
  icons::drawCentred(s, icons::kSearch, sl::kButtonCentre, sl::kLabelY, col::TXT);
  // The pill: on the plate at rest, BTN_HI while the tiles are up, ROW_SEL
  // under a finger.
  const bool open = ui_.tilesUp();
  const bool down = headerPressed_ == kPillHit;
  uint16_t bg = col::CARD;
  if (open || down) {
    bg = down ? col::ROW_SEL : col::BTN_HI;
    s.fillRoundRect(sl::kViewX, sl::kSegmentY, sl::kViewW, sl::kSegmentH, sl::kSegmentR, bg);
  }
  const int k = static_cast<int>(segment());
  icons::drawCentred(s, *kViewIcons[k], sl::kViewIconX, sl::kLabelY, viewInk(k));
  const char* label = tr(kSegments[k]);
  const int w = f.draw(s, f.fitting(Font::Bold, label, sl::kViewLabelRoom), label, sl::kViewLabelX, sl::kLabelY,
                       sl::kViewLabelRoom, col::TXT, bg);
  // The dot after "Albums": a filter on, its first row scrolled away (7.2,
  // frame inA-scrolled); the Albums tile picked again goes back to it.
  drawnDot_ = dotDue();
  if (drawnDot_) {
    s.fillRoundRect(sl::viewDotX(w), filtergrid::kDotY, filtergrid::kDotD, filtergrid::kDotD, filtergrid::kDotD / 2,
                    accent::Library);
  }
  // The list's rows (none behind the fence or with no card), whole or not
  // at all.
  uint32_t n = 0;
  if (viewRows(segment(), &n)) {
    const uistr::Arg count = uistr::grouped(n);
    const int room = sl::viewCountRoom(w, drawnDot_);
    if (f.width(Font::Small, count.str()) <= room) {
      f.draw(s, Font::Small, count.str(), sl::viewCountX(w, drawnDot_), sl::kLabelY, room, col::DIM, bg);
    }
  }
  icons::drawCentred(s, open ? icons::kCaretUp : icons::kCaretDown, sl::kViewCaretX, sl::kLabelY, col::SOFT);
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
  if (playlistsRoot()) ui_.host().playlistsRelease("another view");
  id_ = ref_->id = static_cast<uint32_t>(seg);
  ref_->scrollPx = segScroll_[static_cast<int>(seg)];
  ref_->expanded = -1;
  if (seg == LibrarySegment::Folders && index()) {
    const uint32_t n = index()->treeTracks(LibraryIndex::rootFolder()).count;
    trnf(playAll_, sizeof(playAll_), S::library_play_all, n, n);
  }
  if (seg == LibrarySegment::Albums) albumsShowing(*ref_);
  if (seg == LibrarySegment::Playlists) listPlaylists();
  drawRootHeader();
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
    case PageKind::Playlist: {
      const playlist::Doc* d = playlistDoc();
      h.title = d ? d->name : tr(S::library_segment_playlists);
      if (const PlaylistEditor* ed = editor()) {
        // Edit mode (the playlists design's PlEdit): ✕, its name, and "3
        // selected", or with none ticked "Tap tracks to pick them", beside
        // the name when it fits whole there, else under it (subBelow, set
        // above: never left out; under the name it has 187 px from x 36 to
        // the pill in the narrowest language, which every language's line
        // fits: test_ui_playlists' test_edit_header_fits, so never cut);
        // the pill All, or None once every row is ticked; no pill with no
        // rows. (subWhole does nothing while subBelow is set; without it,
        // the line would be whole beside the name or left out.)
        h.back = false;
        h.cross = true;
        h.subWhole = true;
        const uint32_t n = ed->ticks.count();
        const uint32_t shown = d ? d->shown : 0;
        if (n) {
          trnf(sub, subSize, S::queue_selected, n, n);
        } else if (shown) {
          trf(sub, subSize, S::playlist_edit_hint);
        }
        if (shown) {
          h.right = tr(n == shown ? S::queue_none : S::queue_all);
          h.rightMaxW = uitext::kQueuePillTextW;  // Small past it, as the Queue's
          h.pressed = headerPressed_ == 2;
        }
        break;
      }
      // Its name, then "24 tracks · 92 min" of the tracks the library lists
      // (the time given way, never the count cut, in the second line's
      // room: no crumb here, so 282 px; beside the Edit pill what it leaves,
      // 62-87 px less: about 219 in English), or "No tracks yet"; nothing
      // under the title while it isn't read.
      int room = lineW();
      if (editPill()) {
        h.right = tr(S::queue_edit);
        h.rightMaxW = uitext::kQueuePillTextW;  // Small past it ("Wählen"), as the Queue's
        h.pressed = headerPressed_ == 2;
        room = uitext::headerRight(Header::pillW(h.right, uitext::kQueuePillTextW, false)) - 28;
      }
      if (d && d->lines == 0) {
        h.sub = tr(S::playlist_no_tracks);
      } else if (d) {
        const textfit::Font small = Fonts::instance().fit(Font::Small);
        playlist::subText(&small, room, d->shown, d->knownS, d->untimed, sub, subSize);
      }
      break;
    }
    case PageKind::PlaylistPick:
      // "Add to playlist" after its ✕ (the picker is a page: its ✕ at the
      // left closes it), the item's line beside it when it fits whole, else
      // under it: the line its caller made for this room ("Discovery, 14
      // tracks", a track's "<title>, 1 track", "12 of 16 selected"), the
      // host's. No crumb.
      h.back = false;
      h.cross = true;
      h.title = tr(S::playlist_pick_title);
      h.sub = const_cast<Ui&>(ui_).host().playlistStashLabel();
      break;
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
  const bool frame = ui_.list().update(nowMs, frameDue, wholeRows);
  // The pill's dot comes and goes once the list rests, never a header push
  // in the middle of a fling (7.5).
  if (root() && !ui_.list().animating() && dotDue() != drawnDot_) drawRootHeader();
  return frame;
}

void LibraryPage::onEvent(const InputEvent& e) {
  using T = InputEvent::Type;
  // A playlist's edit mode: every event of a touch that went down on its
  // bar (under the band) is the bar's, a drag's too (it scrolls nothing);
  // a swipe up from the strip scrolls the list, even from under the bar
  // (QueuePage's rules).
  PlaylistEditor* const ed = editor();
  if (e.type == T::Down) {
    if (ed) ed->onBar = e.y >= ListView::kTop + ui_.list().height();
    touchInList_ = e.y >= ListView::kTop && !(ed && ed->onBar);
    if (e.y < ListView::kTop) {
      if (root()) {
        // The search button (from the left edge), or the view pill (to the
        // right edge): searchlayout's split, at the gap's middle on a
        // calibrated panel, right of it on one with no correction saved
        // (it may read right).
        const int zone = searchlayout::rootHit(e.x, e.atRightEdge(), !ui_.input().calibrated());
        headerPressed_ = zone == searchlayout::kRootSearch ? kSearchHit : kPillHit;
        drawRootHeader();
      } else {
        headerPressed_ = header().hit(e);
        if (headerPressed_ == 2) repaintHeader();
      }
    }
  } else if (e.type == T::DragStart && e.fromStrip) {
    touchInList_ = true;  // a swipe up from the strip: it scrolls the list
    if (ed) ed->onBar = false;
  }
  if (ed && ed->onBar) {
    ui_.editBarEvent(e);
    return;
  }
  if (touchInList_) {
    ui_.list().onEvent(e);
    // Edit mode: a row ticked or unticked (onTap()): the bar and the
    // header's count.
    if (e.type == T::Tap && editor()) ui_.editToggled();
    return;
  }
  if (e.type == T::Tap) {
    const int hit = headerPressed_;
    headerPressed_ = 0;
    if (ed) {
      // Edit mode's header: its ✕ ends it (the top bar back above the same
      // rows), its pill ticks every row, or none.
      if (hit == 1) {
        ui_.tick();
        ui_.endPlaylistEdit("its X");
      } else if (hit == 2) {
        ui_.tick();
        ui_.editAll();
      }
      return;
    }
    if (hit == 2 && editPill()) {
      // The Edit pill. A row a sheet left held is forgotten as edit mode
      // begins (forgetHeld(), there: the console's uiYe takes the same
      // way), so no sheet of edit mode's may answer for it (holds() is false
      // while edit mode lives: none is held then).
      ui_.tick();
      ui_.beginPlaylistEdit();
      // Refused: the pill up again (a toast over the header row draws the
      // header as it goes).
      if (!editor() && !ui_.toastUp()) repaintHeader();
      return;
    }
    if (hit == kSearchHit) {
      // The keys (refused: a toast over the header, which draws it again,
      // the press gone, when it goes).
      ui_.tick();
      ui_.openSearch();
    } else if (hit == kPillHit) {
      // The view tiles (Ui's overlay: it draws the pill open).
      ui_.tick();
      ui_.openTiles();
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
    if (was == 2 || was == kPillHit || was == kSearchHit) repaintHeader();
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
  // This player's playlists: the block the page reads (the host's; uiY and
  // the console's Y say more), and the picker's item.
  char a[16];
  if (listsPlaylists()) {
    size_t at = static_cast<size_t>(n);
    if (playlistPick()) {
      const UiHost& host = const_cast<Ui&>(ui_).host();
      const int k = snprintf(buf + at, size - at, ", the picker for \"%s\" (%lu tracks stashed of %lu)",
                             host.playlistStashLabel(), static_cast<unsigned long>(host.playlistStashed()),
                             static_cast<unsigned long>(host.playlistStashOffered()));
      if (k < 0 || static_cast<size_t>(k) >= size - at) return;
      at += static_cast<size_t>(k);
    }
    const playlist::Catalogue* c = catalogue();
    if (c) {
      snprintf(buf + at, size - at, ", %lu playlist%s held (%s B)", static_cast<unsigned long>(c->count),
               c->count == 1 ? "" : "s", queueview::grouped(c->bytes, a, sizeof(a)));
    } else {
      snprintf(buf + at, size - at, ", no list held");
    }
    return;
  }
  if (kind_ == PageKind::Playlist) {
    const playlist::Doc* d = playlistDoc();
    int k = 0;
    if (d) {
      k = snprintf(buf + n, size - n, ", playlist %08lx \"%s\": %lu lines, %lu shown, %lu hidden (%s B)",
                   static_cast<unsigned long>(id_), d->name, static_cast<unsigned long>(d->lines),
                   static_cast<unsigned long>(d->shown), static_cast<unsigned long>(d->hidden),
                   queueview::grouped(d->bytes, a, sizeof(a)));
    } else {
      k = snprintf(buf + n, size - n, ", playlist %08lx NOT READ", static_cast<unsigned long>(id_));
    }
    // Its edit mode (uiY says more).
    const PlaylistEditor* const ed = editor();
    if (!ed || k < 0 || static_cast<size_t>(k) >= size - n) return;
    size_t at = static_cast<size_t>(n) + static_cast<size_t>(k);
    k = snprintf(buf + at, size - at, ", editing: %lu of %lu ticked (seq %lu)",
                 static_cast<unsigned long>(ed->ticks.count()), static_cast<unsigned long>(ed->ticks.size()),
                 static_cast<unsigned long>(ed->seq));
    if (ed->pressed < 0 || k < 0 || static_cast<size_t>(k) >= size - at) return;
    at += static_cast<size_t>(k);
    snprintf(buf + at, size - at, ", the bar's %d pressed", static_cast<int>(ed->pressed));
    return;
  }
  // The search's results: the query they are of (uiQ says more).
  if (kind_ == PageKind::SearchResults) {
    const librarysearch::Search& s = ui_.search();
    snprintf(buf + n, size - n, ", the search \"%s\" (%lu found, %lu ranked)%s", s.query(),
             static_cast<unsigned long>(s.count()), static_cast<unsigned long>(s.ranked()),
             searchStale(index()) ? ": STALE, no rows (another query, or the search closed)" : "");
    return;
  }
  if (!moodRow()) return;
  // The Albums list's first row: its filter and what it holds (uiM says more).
  if (!filter_.active()) {
    snprintf(buf + n, size - n, ", the filters row (no filter)");
  } else {
    snprintf(buf + n, size - n, ", the filters row (0x%03X: %lu of %lu albums)%s",
             static_cast<unsigned>(filter_.pack()), static_cast<unsigned long>(albums_.count()),
             static_cast<unsigned long>(albums_.total()), drawnDot_ ? ", the dot on the pill" : "");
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
        case LibrarySegment::Playlists: {
          // The heading and the playlists; none listed: no heading either.
          const playlist::Catalogue* c = catalogue();
          return c && c->count ? 1 + c->count : 0;
        }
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
    case PageKind::Playlist: {
      const playlist::Doc* d = playlistDoc();
      return d ? d->shown : 0;
    }
    case PageKind::PlaylistPick: {
      // The playlists (no heading: under the New playlist row).
      const playlist::Catalogue* c = catalogue();
      return c ? c->count : 0;
    }
    default: return 0;
  }
}

bool LibraryPage::topBar() {
  // The picker: the New playlist row, the store's (under uil's browse too:
  // the picker's item is the card index's ids, its list the card's).
  if (playlistPick()) return ui_.host().playlistsAvailable();
  if (!index()) return false;
  // Playlists: the New playlist row (the card's library, a store to write
  // to); a playlist's page: Play / Shuffle / + Queue while it shows tracks.
  if (playlistsRoot()) return real() && ui_.host().playlistsAvailable();
  // (Not in edit mode: the band holds the playlist's rows alone; the rows
  // on screen stay where they were as the top bar goes and comes back:
  // Ui::beginPlaylistEdit(), endPlaylistEdit().)
  if (kind_ == PageKind::Playlist) {
    const playlist::Doc* d = playlistDoc();
    return d && d->shown > 0 && !editor();
  }
  // Albums: the mood filters' first row, on a card with mood data (4.2).
  if (root() && segment() == LibrarySegment::Albums) return moodRow();
  // The search's results: a mixed list, no container to play.
  if (kind_ == PageKind::SearchResults) return false;
  return !root() || segment() == LibrarySegment::Folders;
}

bool LibraryPage::topBarIsRow() {
  return (root() && (segment() == LibrarySegment::Albums || segment() == LibrarySegment::Playlists)) || playlistPick();
}

uint32_t LibraryPage::railRows() {
  const LibraryIndex* i = index();
  if (!i) return 0;
  if (playlistsRoot()) {
    // The heading and the playlists (its key the first name's: rowName()).
    const playlist::Catalogue* c = catalogue();
    return c && c->count ? 1 + c->count : 0;
  }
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
  // The picker with none (under its New playlist row), or no list read (the
  // card held or failed, no store): whatever the Library browses, its list
  // is the card's.
  if (playlistPick()) return tr(catalogue() ? S::playlist_none_yet : S::library_empty_nothing);
  if (real() && ui_.state().libraryFenced) return tr(S::library_updating_list);  // (the status line says it too)
  const LibraryIndex* i = const_cast<Ui&>(ui_).browseIndex();
  if (!i || !i->ready()) return tr(S::library_empty_no_music);
  // The Playlists view with none (under the New playlist row), or no list
  // (no store, the card held or failed, uil's library).
  if (playlistsRoot()) return tr(catalogue() && real() ? S::playlist_none_yet : S::library_empty_nothing);
  // A playlist's page: lines but none the library lists, "Nothing here";
  // none read, "Can't read this playlist"; edit mode on an empty one, its
  // empty state's title (that state's button would sit under the bar).
  if (kind_ == PageKind::Playlist) {
    const playlist::Doc* d = playlistDoc();
    if (editor() && d && d->lines == 0) return tr(S::playlist_empty_title);
    return tr(!real() || (d && d->lines > 0) ? S::library_empty_nothing : S::playlist_cant_read);
  }
  // No album fits the filter: the line under the first row (4.2, D12).
  if (moodRow() && filter_.active() && albums_.held()) return tr(S::mood_no_albums);
  return tr(folderList() ? S::library_empty_no_audio : S::library_empty_nothing);
}

// The root with nothing to show (spec §7): no card, or a card without
// music; both with Try again.
bool LibraryPage::emptyState(EmptyState& e) {
  // An empty playlist (the playlists design's PlEmpty): its glyph, how to
  // add tracks, and a way to some. Not in edit mode (its button would sit
  // under the bar): emptyText()'s line.
  if (kind_ == PageKind::Playlist) {
    const playlist::Doc* d = playlistDoc();
    if (!d || d->lines != 0 || !real() || editor()) return false;
    e.icon = &icons::kPlaylist;
    e.iconColour = col::SOFT;
    e.title = tr(S::playlist_empty_title);
    e.lines = tr(S::playlist_empty_lines);
    e.buttons[0] = tr(S::playlist_go_to_albums);
    return true;
  }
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
  // An empty playlist's Go to Albums: the Albums view, at what plays (a
  // jump, not saved as the view: Now Playing's Go to's way).
  if (kind_ == PageKind::Playlist) {
    ui_.showLibrary(LibrarySegment::Albums, nullptr, 0);
    return;
  }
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
      if (kind_ == PageKind::Playlist) {
        // A playlist's track: its place in the playlist (the EQ glyph while
        // it plays), its title, and under it its artist and its album
        // ("Artist · Album", the parts it has: tracks from anywhere). (The
        // doc shows library tracks only; the guard stands, as track() is
        // unchecked.)
        const int x = now ? ListView::playing(r, accent::Library) : ListView::number(r, rr.index + 1, col::DIM);
        char title[160];
        const size_t len = titleOf(rr.id, title, sizeof(title));
        const size_t subLen = rr.id < i->trackCount() ? foundSub(*i, rr.id, sub, sizeof(sub)) : (sub[0] = 0, 0);
        ListView::lines(r, x, r.right - 8, title, len, sub, subLen, titleInk, titleFont);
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
    case RowKind::Section:
      drawSectionRow(r);
      break;
    case RowKind::Playlist: {
      const playlist::Catalogue* c = catalogue();
      if (c && rr.index < c->count) drawPlaylistRow(r, c->entries[rr.index]);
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
  if (row < 0 && kind_ == PageKind::Playlist) {
    // A playlist's top bar: Play, Shuffle (it shuffled, playing), + Queue.
    labels[0] = tr(kActions[0]);
    labels[1] = tr(S::playlist_shuffle);
    labels[2] = tr(S::library_action_queue);
    return 3;
  }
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
  // A playlist's top bar's middle button is Shuffle (container() would
  // make it Play next); its Play and + Queue are the container's, below.
  if (kind_ == PageKind::Playlist && topBar && action == 1) {
    shufflePlaylist();
    return;
  }
  // A Playlists row's sheet: its file read for the act.
  if (r.kind == RowKind::Playlist) {
    actPlaylist(r.id, action);
    return;
  }
  // (The page's own container reads None, and container() knows it by the
  // page's kind.)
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
  // A playlist's edit mode: the row ticked, or unticked (ListView draws it
  // again; onEvent() the bar and the header's count).
  if (PlaylistEditor* const ed = editor()) {
    ed->ticks.toggle(row);
    return ListView::Tap::Handled;
  }
  const RowRef r = rowAt(row);
  switch (r.kind) {
    case RowKind::Artist: ui_.push(page(PageKind::Artist, r.id)); return ListView::Tap::Handled;
    case RowKind::Album: ui_.push(page(PageKind::Album, r.id)); return ListView::Tap::Handled;
    case RowKind::AllTracks: ui_.push(page(PageKind::ArtistTracks, r.id)); return ListView::Tap::Handled;
    case RowKind::Folder: ui_.push(page(PageKind::Folder, r.id)); return ListView::Tap::Handled;
    case RowKind::Playlist:
      if (playlistPick()) {
        // A pick (ListView has ticked): the Ui adds the item to it once this
        // event is done (takePick()), then pops the picker.
        pickAsk_ = static_cast<uint8_t>(r.index);
        Serial.printf("[ui] playlists: the picker: %08lx picked\n", static_cast<unsigned long>(r.id));
        return ListView::Tap::Handled;
      }
      ui_.push(page(PageKind::Playlist, r.id));
      return ListView::Tap::Handled;
    case RowKind::Track:
    case RowKind::File: return ListView::Tap::Expand;  // its inline bar
    default: return ListView::Tap::Handled;            // (a disc divider: nothing)
  }
}

// Every row but a disc divider holds: the bar's three actions and
// + Playlist… in a sheet, without opening it. Not on the picker: its
// sheet's split row would offer + Playlist… over a picker; nor in a
// playlist's edit mode (a long press ticks, as a tap: no sheet).
bool LibraryPage::holds(uint32_t row) {
  if (playlistPick() || editor()) return false;
  const RowKind k = rowAt(row).kind;
  return k != RowKind::None && k != RowKind::Disc && k != RowKind::SearchMore && k != RowKind::Section;
}

// A disc divider is no control (3.7): no highlight under the finger, no
// tick, nothing on a tap or a hold; nor is the search's line saying how
// many more it found, nor the Playlists view's heading.
bool LibraryPage::pressable(uint32_t row) {
  const RowKind k = rowAt(row).kind;
  return k != RowKind::Disc && k != RowKind::SearchMore && k != RowKind::Section;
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

// ---- this player's playlists (the Playlists view, PageKind::Playlist, the picker) ----
//
// The blocks are the host's (app/PlaylistStore, through UiHost), read on
// the way in and given back on the way out (leave(), switchSegment()); the
// host logs each read, its time and what it holds. The rows read them anew
// at each draw (catalogue(), playlistDoc()): never a pointer kept. The
// picker (PageKind::PlaylistPick) reads the list as the view does, its
// rows in the list's `recent` order; its item is the host's stash, which
// the Ui drops (its edge), never this page.

void LibraryPage::listPlaylists() {
  // (The picker's item is the card index's ids and its list the card's
  // playlists: uil's browse doesn't stop it.)
  if (!ui_.host().playlistsAvailable() || (!playlistPick() && (!index() || !real()))) return;
  ui_.host().playlistsList(playlistPick() ? "the picker" : "the Playlists view");
}

void LibraryPage::openPlaylist() {
  if (!real() || ui_.state().libraryFenced) return;  // (the fence's line, or uil's "Nothing here")
  ui_.host().playlistOpen(id_);
}

// ---- a playlist's edit mode (its state and the rest of it are the Ui's: ui/UiPlaylistEdit.cpp) ----
//
// The page draws its header (header()), hands ListView the editor for the
// checkboxes (selection(), onTap()), and hands the Ui every event of a
// touch on the bar (onEvent()), the More sheet's and the delete dialog's
// answers (onSheet(), onDialog(): their owner is the page), and its own
// enter() (Ui::playlistEditEntered(): the store's news re-reads the page
// under edit mode).

PlaylistEditor* LibraryPage::editor() const {
  PlaylistEditor* const ed = ui_.playlistEditor();
  return kind_ == PageKind::Playlist && ed && ed->id == id_ ? ed : nullptr;
}

bool LibraryPage::editPill() const {
  return kind_ == PageKind::Playlist && real() && !ui_.state().libraryFenced &&
         const_cast<Ui&>(ui_).host().playlistsAvailable() && index() && playlistDoc();
}

ListView::Selection* LibraryPage::selection() { return editor(); }

void LibraryPage::onSheet(int choice) {
  // (A More sheet answered after its editor ended under it, the news pass
  // finding no doc, falls through to a held row that is empty: nothing.)
  const PlaylistEditor* const ed = editor();
  if (ed && ed->ask == PlaylistEditor::Ask::More) {
    ui_.editSheetAnswer(choice);
    return;
  }
  LibraryTabPage::onSheet(choice);
}

void LibraryPage::onDialog(int button) {
  // (Nothing of this page after it: its Delete goes back to the Playlists
  // view, which this object then shows.)
  const PlaylistEditor* const ed = editor();
  if (ed && ed->ask == PlaylistEditor::Ask::Delete) ui_.editDialogAnswer(button);
}

// The sheet's act on a row of the view: the file read now (it isn't held
// there: the view holds the list), the act as an album's (act(): Play from
// the first, or a random one while shuffled; Play next; + Queue, with the
// queue's cap, refusal and View; + Playlist…, its tracks and name handed to
// the playlist picker), and the block given back at once.
void LibraryPage::actPlaylist(uint32_t id, int action) {
  if (!real()) {
    ui_.toast(tr(S::library_synthetic), false);
    return;
  }
  if (ui_.state().libraryFenced) {
    ui_.toast(tr(S::library_updating_wait), false);
    return;
  }
  UiHost& host = ui_.host();
  const playlist::Opened o = host.playlistOpen(id);
  const playlist::Doc* d = host.playlistDoc();
  if (o != playlist::Opened::Ok || !d || d->id != id) {
    // (Nothing held: the host gave back any doc before it read.)
    ui_.toast(tr(o == playlist::Opened::NoMemory ? S::toast_no_memory : S::playlist_cant_read), false);
    host.playlistClose("a Playlists row's sheet acted");
    return;
  }
  if (d->shown == 0) {
    // As its page says it (emptyText(), emptyState()): no lines, "Nothing in it yet"; lines
    // but none the library's tracks (taken off the card, a computer's), "Nothing here".
    ui_.toast(tr(d->lines == 0 ? S::playlist_empty_title : S::library_empty_nothing), false);
  } else {
    act(IdView::of(d->ids, d->shown), -1, action, d->name);
  }
  host.playlistClose("a Playlists row's sheet acted");
}

// Ui::shuffleAll()'s way, over the playlist's tracks: one edit with the
// mode in it, so the toast's Undo puts back the queue and the mode it found
// (the play log calls the start shuffle: player_.shuffle()).
void LibraryPage::shufflePlaylist() {
  if (!real()) {
    ui_.toast(tr(S::library_synthetic), false);
    return;
  }
  if (ui_.state().libraryFenced) {
    ui_.toast(tr(S::library_updating_wait), false);
    return;
  }
  const playlist::Doc* d = playlistDoc();
  if (!d || !index() || d->shown == 0) {
    ui_.input().missBuzz();
    Serial.printf("[ui] playlists: shuffle %08lx: nothing to play (%s)\n", static_cast<unsigned long>(id_),
                  !d || !index() ? "not read" : "no track the library lists");
    return;
  }
  PlaybackController& p = ui_.player();
  const bool was = p.shuffle();
  const bool ok = p.playNow(IdView::of(d->ids, d->shown), PlaybackController::kAnyStart, /*shuffle=*/true);
  if (ok) ui_.added().clear();  // a new queue: nothing "added" to show in it
  const uint32_t took = std::min(d->shown, QueueModel::kMaxEntries);
  char text[96];
  if (took < d->shown) {
    queueview::cappedText(queueview::Capped::Shuffle, took, d->shown, text, sizeof(text));
  } else {
    trnf(text, sizeof(text), S::toast_shuffling, d->shown, d->shown);
  }
  Serial.printf("[ui] playlists: shuffle \"%s\": %lu tracks (shuffle on; was %s)%s\n", d->name,
                static_cast<unsigned long>(d->shown), was ? "on" : "off", ok ? "" : ": NO MEMORY");
  ui_.toast(ok ? text : tr(S::toast_no_memory), ok);
}

// The All tracks row's recipe (the playlists design's newRow): the [+] in
// the accent on a 40 x 40 plate, "New playlist" over its line, a chevron.
void LibraryPage::drawNewPlaylistRow(ListView::Row& r) {
  const int right = ListView::chevron(r);
  r.c.fillRoundRect(r.x + 6, 1, 40, 40, 4, col::BTN);
  icons::drawCentred(r.c, icons::kPlus, r.x + 26, 21, accent::Library);
  const char* t = tr(S::playlist_new);
  const char* s = tr(S::playlist_new_sub);
  ListView::lines(r, r.x + 54, right, t, strlen(t), s, strlen(s), col::TXT);
}

// "On this player   4" (the playlists design's sec()): a Disc divider's
// look with the count right of it, Small DIM, and the line under both. No
// list held (a stale layout's row 0 after it went): nothing drawn.
void LibraryPage::drawSectionRow(ListView::Row& r) {
  const playlist::Catalogue* c = catalogue();
  if (!c) return;
  Fonts& f = Fonts::instance();
  const uistr::Arg n = uistr::grouped(c->count);
  const int countW = f.width(Font::Small, n.str());
  f.draw(r.c, Font::Small, n.str(), r.right - uitext::kSectionCountInset, uitext::kSectionTitleY,
         uitext::kSectionCountW, col::DIM, r.bg, Fonts::Align::Right);
  const int x = r.x + uitext::kSectionTextX;
  const int room = r.right - uitext::kSectionCountInset - countW - uitext::kSectionGap - x;
  f.draw(r.c, Font::Bold, tr(S::playlist_on_this_player), x, uitext::kSectionTitleY, room, accent::Library, r.bg);
  r.c.fillRect(x, uitext::kSectionLineY, r.right - uitext::kSectionCountInset - x, 1, col::DIV);
}

// A playlist's row (the playlists design's plRow, its glyph form): the
// glyph in the accent on a 40 x 40 plate, its name over "24 tracks · 92
// min" (its header's: the time given way where it doesn't fit the row's
// room, never the count cut) or "No tracks yet", a chevron (none on the
// picker: a tap there picks, it opens nothing).
void LibraryPage::drawPlaylistRow(ListView::Row& r, const playlist::Entry& e) {
  const int right = playlistPick() ? r.right - 8 : ListView::chevron(r);
  r.c.fillRoundRect(r.x + 6, 1, 40, 40, 4, col::BTN);
  icons::drawCentred(r.c, icons::kPlaylist, r.x + 26, 21, accent::Library);
  char sub[96];
  const char* line = sub;
  size_t lineLen = 0;
  if (e.tracks) {
    const textfit::Font small = Fonts::instance().fit(Font::Small);
    lineLen = playlist::subText(&small, right - (r.x + 54), e.tracks, e.seconds, e.untimed, sub, sizeof(sub));
  } else {
    line = tr(S::playlist_no_tracks);
    lineLen = strlen(line);
  }
  ListView::lines(r, r.x + 54, right, e.name, strlen(e.name), line, lineLen, col::TXT);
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
  topRight_ = static_cast<int16_t>(r.right);
  if (listsPlaylists()) {
    drawNewPlaylistRow(r);  // (the Playlists root's, the picker's)
    return;
  }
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
  if (listsPlaylists()) {
    // The New playlist row (ListView has ticked): the Ui opens the name pad
    // once this event is done (takeNewPlaylistAsk()); over the picker, its
    // Save makes the playlist with the picker's item.
    newPlaylistAsk_ = true;
    Serial.println(playlistPick() ? "[ui] playlists: New playlist (the picker's)" : "[ui] playlists: New playlist");
    return;
  }
  if (!moodRow()) return;
  switch (filtergrid::topHit(x, rightEdge, topRight_, filter_.active())) {
    case filtergrid::Top::Cross:
      Serial.printf("[ui] filters: the first row's cross clears 0x%03X\n", static_cast<unsigned>(filter_.pack()));
      setFilterWord(0);  // (can't fail: no filter holds nothing)
      reloadAlbums();
      drawRootHeader();  // the pill's count: every album again (the page shows: the tap was its)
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

// ---- the view tiles (Ui's LibraryTiles; the pill's tap opens them) ----

bool LibraryPage::viewRows(LibrarySegment s, uint32_t* n) const {
  const LibraryIndex* i = index();
  if (!i) return false;
  switch (s) {
    case LibrarySegment::Artists: *n = i->artistCount(); break;
    case LibrarySegment::Albums: *n = albumsShown(*i).count; break;
    case LibrarySegment::Playlists:
      // The list's while the view shows (what it lists), else the host's
      // count of the folder's files (one pass over their names, kept).
      if (const playlist::Catalogue* c = catalogue()) {
        *n = c->count;
        return true;
      }
      return real() && const_cast<Ui&>(ui_).host().playlistsCount(n);
    default: {
      const uint32_t f = LibraryIndex::rootFolder();
      *n = i->subfolders(f).count + i->filesIn(f).count;
      break;
    }
  }
  return true;
}

void LibraryPage::tileFaces(LibraryTiles::Face* faces) {
  namespace vt = viewtiles;
  for (int s = 0; s < vt::kSlots; ++s) faces[s] = LibraryTiles::Face();
  for (int k = 0; k < static_cast<int>(kLibrarySegments); ++k) {
    LibraryTiles::Face& t = faces[vt::slotOf(k)];
    t.label = tr(kSegments[k]);
    t.icon = kViewIcons[k];
    t.ink = viewInk(k);
    t.live = true;
    uint32_t n = 0;
    if (viewRows(static_cast<LibrarySegment>(k), &n)) uistr::copy(t.count, sizeof(t.count), uistr::grouped(n).str());
  }
  // Stats: live while the hub can show (statsview::hubReachable(), the
  // rule the Artists root's first row had: no hub with the stats off,
  // behind the fence, on uil's library; the card out, the hub says so).
  LibraryTiles::Face& st = faces[vt::kStats];
  st.label = tr(S::library_view_stats);
  st.icon = &icons::kChart;
  st.ink = col::SOFT;
  sv::Lifetime l;
  ui_.statsLifetime(l);
  st.live = sv::hubReachable(l, index() != nullptr, !real());
}

void LibraryPage::pickView(LibrarySegment s) {
  if (!root() || !ref_) return;
  // Saved on every pick, the view shown too: Now Playing's Go to moves the
  // root without saving, so the view shown may not be the one saved (NVS
  // skips a write of the same value).
  ui_.host().saveLibraryView(static_cast<int>(s));
  if (s == segment()) {
    ui_.list().scrollTo(0);  // the view shown: its top (the dot's way back, 7.2)
    return;
  }
  switchSegment(s);
}

// The tile's tap (after its tick): the hub, when it can show now (uiSh's
// rule: 4.4's Off has no hub). Refused, the double buzz, no toast (the
// tile is drawn FAINT: why is the stats' business). The ask is the held
// condition's rise (Ui::showTop()), not the tap's.
bool LibraryPage::openStats() {
  sv::Lifetime l;
  ui_.statsLifetime(l);
  const LibraryIndex* i = index();
  if (!sv::hubReachable(l, i != nullptr, !real())) {
    ui_.input().missBuzz();
    Serial.printf("[ui] stats: the Stats tile opens nothing now (%s)\n",
                  !i ? "behind the library update's fence" : !real() ? "uil's synthetic library" : "the stats are off");
    return false;
  }
  ui_.push(page(PageKind::StatsHub, 0));
  return true;
}

// uiS on a Library list (a stats page's own: StatsPage::printStats()).
void LibraryPage::printStats() {
  sv::Lifetime l;
  ui_.statsLifetime(l);
  const LibraryIndex* i = index();
  Serial.printf("[ui] stats: not a stats page (%s); the view tiles' Stats %s\n",
                pageKindName(static_cast<uint8_t>(kind_)),
                sv::hubReachable(l, i != nullptr, !real())
                    ? "opens the hub"
                    : "is FAINT and opens nothing (the stats off, behind the fence, or uil's library)");
}

}  // namespace ui
