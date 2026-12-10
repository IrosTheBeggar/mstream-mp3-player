// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// What the Library tab's two list pages share (the class is in Pages.h):
// LibraryPage, the Library's own lists (the search's results too), and
// StatsPage, the listening stats' pages. The place shown and its way in,
// what plays now and its mark in the rows, an album's cover arriving, the
// rail's names, and what a row or a container does: Play, Play next and
// + Queue, each with a toast and Undo (and View after an add: the Queue at
// the added tracks), a held row's sheet (Play, Play next, + Queue |
// + Playlist…: the playlist picker), "Auto DJ from here". Browsing a
// synthetic library ('uil<n>' on the console, to see the lists at the
// scale of thousands) is look-only: its ids aren't the player's.
#include <algorithm>
#include <cstdio>
#include <cstring>

#include "LibraryText.h"
#include "QueueView.h"
#include "TagText.h"
#include "TextFold.h"
#include "UiStrings.h"
#include "UiText.h"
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
using uistr::S;

namespace {

// The band shows at most 5 rows (4 whole ones and a part): room for them.
constexpr uint32_t kMaxShownRows = 8;

}  // namespace

// ---- where things are ----

const LibraryIndex* LibraryTabPage::index() const {
  const LibraryIndex* i = const_cast<Ui&>(ui_).browseIndex();
  if (!i || !i->ready()) return nullptr;
  // An id from before a rebuild is gone (the Ui resets the stacks, but be safe).
  switch (kind_) {
    case PageKind::Artist:
    case PageKind::ArtistTracks: return id_ < i->artistCount() ? i : nullptr;
    case PageKind::Album: return id_ < i->albumCount() ? i : nullptr;
    case PageKind::Folder: return id_ < i->folderCount() ? i : nullptr;
    case PageKind::Playlist: {
      // Its ids are those of the index it was read over (a doc of another
      // index's: none, so act() refuses it too).
      const playlist::Doc* d = playlistDoc();
      return d && d->stamp == i->buildStamp() ? i : nullptr;
    }
    default: return i;
  }
}

// The store's list: the Playlists root's, or the picker's.
const playlist::Catalogue* LibraryTabPage::catalogue() const {
  return playlistsRoot() || playlistPick() ? const_cast<Ui&>(ui_).host().playlists() : nullptr;
}

const playlist::Doc* LibraryTabPage::playlistDoc() const {
  if (kind_ != PageKind::Playlist) return nullptr;
  const playlist::Doc* d = const_cast<Ui&>(ui_).host().playlistDoc();
  return d && d->id == id_ ? d : nullptr;
}

bool LibraryTabPage::real() const { return !ui_.browsingSynthetic(); }

bool LibraryTabPage::container(const RowRef& r, LibraryIndex::Span* span, const char** name) const {
  const LibraryIndex* i = index();
  if (!i) return false;
  switch (r.kind) {
    case RowKind::None:  // the page's own
      switch (kind_) {
        case PageKind::Artist:
        case PageKind::ArtistTracks:
          *span = i->tracksOfArtist(id_);
          *name = librarytext::artistShown(*i, id_);
          return true;
        case PageKind::Album:
          *span = i->tracksOfAlbum(id_);
          *name = librarytext::albumShown(*i, id_);
          return true;
        case PageKind::Folder:
          *span = i->treeTracks(id_);
          *name = i->folderName(id_);
          return true;
        case PageKind::Library:
          if (segment() != LibrarySegment::Folders) return false;
          *span = i->treeTracks(LibraryIndex::rootFolder());
          *name = tr(S::library_everything);
          return true;
        case PageKind::Playlist: {
          // Its tracks the library lists, in its order (the top bar's Play
          // and + Queue; Shuffle is LibraryPage's).
          const playlist::Doc* d = playlistDoc();
          if (!d) return false;
          *span = LibraryIndex::Span{d->ids, d->shown};
          *name = d->name;
          return true;
        }
        default:
          return false;
      }
    case RowKind::Artist:
    case RowKind::AllTracks:
      *span = i->tracksOfArtist(r.id);
      *name = librarytext::artistShown(*i, r.id);
      return true;
    case RowKind::Album:
      *span = i->tracksOfAlbum(r.id);
      *name = librarytext::albumShown(*i, r.id);
      return true;
    case RowKind::Folder:
      *span = i->treeTracks(r.id);
      *name = i->folderName(r.id);
      return true;
    default:
      return false;
  }
}

// A track's title: the catalog's for the card's library (its tag's, or the
// playing track's fresher tags: TrackCatalog's overlay), the synthetic
// index's own otherwise. Cut to `size` at a character boundary.
size_t LibraryTabPage::titleOf(uint32_t track, char* buf, size_t size) const {
  if (size == 0) return 0;
  buf[0] = 0;
  if (real()) return ui_.player().catalog().title(track, buf, size);
  const LibraryIndex* i = index();
  if (!i || track >= i->trackCount()) return 0;
  uint8_t len = 0;
  const char* t = i->trackTitle(track, &len);
  const int n = snprintf(buf, size, "%.*s", static_cast<int>(len), t);
  return n < 0 ? 0 : static_cast<size_t>(n) < size ? static_cast<size_t>(n) : size - 1;
}

// ---- what plays now ----

void LibraryTabPage::notePlaying() {
  playTrack_ = playAlbum_ = playArtist_ = LibraryIndex::kNone;
  const LibraryIndex* i = index();
  const AppState& s = ui_.state();
  if (!i || !real() || s.current < 0 || s.trackId >= i->trackCount()) return;
  playTrack_ = s.trackId;
  const LibraryIndex::Track& t = i->track(s.trackId);
  playAlbum_ = t.album;
  playArtist_ = t.artist;
}

// (A folder on the playing track's path: LibraryPage's, which has folders.)
bool LibraryTabPage::playing(const RowRef& r) const {
  if (playTrack_ == LibraryIndex::kNone) return false;
  switch (r.kind) {
    case RowKind::Artist: return r.id == playArtist_;
    case RowKind::Album: return r.id == playAlbum_;
    case RowKind::Track:
    case RowKind::File:
    case RowKind::Ranked: return r.id == playTrack_;
    default: return false;
  }
}

// What plays is marked (tinted, the EQ glyph) in every list: at a track
// change, the rows on screen whose mark changes are drawn again in place
// (the one that played, the one that plays: usually neither is on screen),
// not the whole band (50-78 ms, 80-110 with an MP3 playing, at every track
// change while the Library was up).
void LibraryTabPage::marksFollow() {
  const uint32_t t = ui_.state().trackId;
  if (t == drawnTrack_) return;
  drawnTrack_ = t;
  ListView& list = ui_.list();
  uint32_t first = 0, last = 0;
  const bool shown = list.visibleRows(&first, &last) && last - first < kMaxShownRows;
  bool before[kMaxShownRows] = {};
  if (shown) {
    for (uint32_t r = first; r <= last; ++r) before[r - first] = playing(rowAt(r));
  }
  notePlaying();
  if (shown) {
    for (uint32_t r = first; r <= last; ++r) {
      if (before[r - first] != playing(rowAt(r))) list.refreshRow(r);
    }
  }
  // (A row the list keeps rendered just outside the band may be the one
  // whose mark changed: those are rendered again when they come on.)
  list.forgetHidden();
}

// ---- the page ----

// The way in, its two ends (a page's own between them: what it reads at an
// enter()). The place first: the last touch forgotten, the track as drawn.
void LibraryTabPage::enterPlace(NavModel::PageRef& ref) {
  kind_ = static_cast<PageKind>(ref.kind);
  id_ = ref.id;
  ref_ = &ref;
  touchInList_ = false;
  headerPressed_ = 0;
  drawnTrack_ = ui_.state().trackId;
}

// ... then the header drawn and the list attached.
void LibraryTabPage::enterList(NavModel::PageRef& ref) {
  repaintHeader();
  const bool showPlaying = ref.scrollPx == kShowPlaying;
  // (A stats shelf whose rows are pending keeps it in its ref, 7.2: its
  // rows' arrival finds the playing one, StatsPage::statsFollow().)
  if (showPlaying && !pending()) ref.scrollPx = -1;
  ListView& list = ui_.list();
  list.attach(this, &ref, 0);
  // From Now Playing: the playing track's row (or what holds it) on
  // screen, with a row of context above it when the list has to move.
  const int32_t row = showPlaying ? playingRow() : -1;
  if (row >= 0) {
    const uint32_t item = list.layout().itemOfRow(static_cast<uint32_t>(row));
    if (list.layout().reveal(item, 0, ListView::kHeight) != 0) {
      list.scrollTo((static_cast<int32_t>(item) - 1) * ListLayout::kPitch);
    }
  }
}

void LibraryTabPage::leave() { ui_.list().detach(); }

void LibraryTabPage::repaint() {
  repaintHeader();
  ui_.repaintList();
}

void LibraryTabPage::home() { ui_.list().scrollTo(0); }

// Two levels down (the root > an artist > an album), the root crumb; never
// on the search's results, whose ‹ goes back to the keys (the pill there
// was the count's: a double tap would have left the search), nor on a
// playlist's page (its header's one pill is the Edit pill, or edit mode's
// All / None), nor on the playlist picker (its header's only control is
// its ✕).
bool LibraryTabPage::crumb() const {
  return kind_ != PageKind::SearchResults && kind_ != PageKind::Playlist && kind_ != PageKind::PlaylistPick &&
         ui_.nav().depth() > 2;
}

bool LibraryTabPage::animating() const { return ui_.list().animating(); }

// A row with a sprite shows the album: on screen, or kept beside the band
// (rendered ahead of where the list was going, a resting list's neighbours:
// their covers are worth having when they come on).
bool LibraryTabPage::showsCover(uint32_t album) const {
  if (!real()) return false;
  uint32_t rows[ListView::kSlots];
  const int n = ui_.list().heldRows(rows);
  for (int k = 0; k < n; ++k) {
    const RowRef rr = rowAt(rows[k]);
    if (rr.kind == RowKind::Album && rr.id == album) return true;
  }
  return false;
}

// An album's cover arrived: into every row that shows the album and has a
// sprite, on screen or kept beside the band, and where it shows its 40 x 40
// pushed alone (ListView::patchRow()). The row rendered and pushed whole
// for it was 9 ms of the loop a cover, each time a list of albums stopped,
// and the rows kept beside the band were forgotten at each arrival, to be
// rendered again: by the first frame of a swipe that came before they were.
void LibraryTabPage::thumbReady(uint32_t album) {
  if (!real()) return;
  ListView& list = ui_.list();
  uint32_t rows[ListView::kSlots];
  const int n = list.heldRows(rows);
  const uint16_t* px = nullptr;
  for (int k = 0; k < n; ++k) {
    const RowRef rr = rowAt(rows[k]);
    if (rr.kind != RowKind::Album || rr.id != album) continue;
    // (Asked only once a row shows the album: the large size alone may have
    // arrived, Now Playing's, and a miss here asks for the small one.)
    if (!px) px = ui_.thumbs().get(album, ThumbCache::Size::Small);
    if (!px) return;
    list.patchRow(rows[k], ListView::kThumbX, ListView::kThumbY, ListView::kThumbPx, ListView::kThumbPx,
                  ListView::paintThumb, const_cast<uint16_t*>(px));
  }
}

// ---- the list ----

uint16_t LibraryTabPage::accent() { return accent::Library; }

const char* LibraryTabPage::rowName(uint32_t row) const {
  const LibraryIndex* i = index();
  if (!i) return "";
  const RowRef r = rowAt(row);
  switch (r.kind) {
    case RowKind::Artist: return i->artistName(r.id);
    case RowKind::Album: return i->albumName(r.id);
    case RowKind::Folder: return i->folderName(r.id);
    case RowKind::Track:
    case RowKind::File: return i->trackFileName(r.id);
    case RowKind::Playlist: {
      const playlist::Catalogue* c = catalogue();
      return c && r.index < c->count ? c->entries[r.index].name : "";
    }
    case RowKind::Section: {
      // The Playlists view's heading: the first name's key, so the rail's
      // and the jump grid's keys never go down over [0, railRows()) (the
      // heading is row 0 of the rail's rows). None held: "".
      const playlist::Catalogue* c = catalogue();
      return c && c->count ? c->entries[0].name : "";
    }
    default: return "";
  }
}

// The artists and albums sort by their sort keys (a sort tag, else the
// name) past a leading "The" (textfold::sortName(): "The Lantern Choir"
// under L, "Daniel Bowery" tagged "Bowery, Daniel" under B), so their rail, their
// rows' letters and the jump grid go by that, as the index's buckets do; the
// folders sort by their names as they are.
const char* LibraryTabPage::railName(uint32_t row) {
  const LibraryIndex* i = index();
  if (!i) return "";
  const RowRef r = rowAt(row);
  if (r.kind == RowKind::Artist) return librarytext::railName(*i, LibraryIndex::View::Artists, r.id);
  if (r.kind == RowKind::Album) return librarytext::railName(*i, LibraryIndex::View::Albums, r.id);
  return rowName(row);
}

bool LibraryTabPage::tinted(uint32_t row) { return playing(rowAt(row)); }

// ---- what a row does ----

void LibraryTabPage::act(const IdView& span, int32_t start, int action, const char* name) {
  if (!real()) {
    ui_.toast(tr(S::library_synthetic), false);
    return;
  }
  const LibraryIndex* i = index();
  if (!i || span.count == 0) return;
  PlaybackController& p = ui_.player();
  QueueModel& q = ui_.queue();
  // A single track is called by its title.
  char what[96];
  if (span.count == 1 || start >= 0) titleOf(span[start >= 0 ? static_cast<uint32_t>(start) : 0], what, sizeof(what));
  // "+ Playlist…" (the hold sheet's right half): no queue edit. The ids
  // (their first 5,000) go to the playlist picker, which the Ui pushes once
  // this sheet's answer is done (Ui::pickPlaylist()): a container by its
  // name and whole count, one track by its title.
  if (action == libraryparts::kToPlaylist) {
    const bool one = span.count == 1 && !(name && name[0]);
    ui_.pickPlaylist(span, one ? what : name);  // ("Discovery, 14 tracks"; a track's "<title>, 1 track")
    return;
  }
  // An add is read off the queue after the call (queueview::addOutcome()),
  // never worked out before it: the call first takes a gapless join the
  // backend has heard, which moves the current entry, and what an add can
  // push out moves with it (docs/QUEUE-MODES.md 15.8).
  const uint32_t sizeBefore = q.size();
  bool ok = false;
  switch (action) {
    case 0:
      // A tapped track plays first; a container's Play (an artist, an
      // album, a folder, "Play all N") starts on the first, or, while
      // shuffled, on a random track (docs/QUEUE-MODES.md section 2.5).
      ok = p.playNow(span, start >= 0 ? static_cast<uint32_t>(start) : PlaybackController::kAnyStart);
      break;
    case 1:
      ok = p.playNext(span);
      break;
    default:
      ok = p.addToQueue(span);
      break;
  }
  // The queue's cap (QueueModel::kMaxEntries, docs/QUEUE-MODES.md 15): a
  // Play takes 5,000 of a bigger set; an add as many as fit, after pushing
  // out what already played to make room (15.8: the heard entries before
  // the current one, oldest first), none when the queue is full and no
  // played track can go (refused: its own toast).
  const queueview::AddOutcome added = action == 0 ? queueview::AddOutcome{}
                                                  : queueview::addOutcome(q, sizeBefore, span.count, action == 1, ok);
  const uint32_t took = action == 0 ? std::min(span.count, QueueModel::kMaxEntries) : added.took;
  const bool full = added.refused;
  const uint32_t pushed = added.pushed;
  char text[128];
  switch (action) {
    case 0:
      if (ok) ui_.added().clear();  // a new queue: nothing "added" to show in it
      if (ok && ui_.state().headphonesWait(p.state())) {
        // The headphones aren't connected: it plays once they are (Now
        // Playing shows the wait, and its way out). (A start the listening
        // stats hold a moment says Playing.)
        const char* plays = start >= 0 ? what : name;
        if (ui_.state().btName[0]) {
          trf(text, sizeof(text), S::library_waiting_for, ui_.state().btName, plays);
        } else {
          trf(text, sizeof(text), S::library_waiting_for_headphones, plays);
        }
      } else if (start < 0 && took < span.count) {
        // A container past the cap: the news is what the queue took.
        queueview::cappedText(queueview::Capped::Play, took, span.count, text, sizeof(text));
      } else {
        trf(text, sizeof(text), S::library_playing, start >= 0 ? what : name);
      }
      break;
    case 1:
      if (pushed > 0) {
        // The news is what went to make room (the toast's Undo brings it back).
        queueview::pushedText(queueview::Capped::Next, took, span.count, pushed, text, sizeof(text));
      } else if (took < span.count) {
        queueview::cappedText(queueview::Capped::Next, took, span.count, text, sizeof(text));
      } else if (span.count == 1) {
        trf(text, sizeof(text), S::library_plays_next, what);
      } else {
        trnf(text, sizeof(text), S::library_plays_next_many, span.count, span.count);
      }
      break;
    default:
      if (pushed > 0) {
        queueview::pushedText(queueview::Capped::Add, took, span.count, pushed, text, sizeof(text));
      } else if (took < span.count) {
        queueview::cappedText(queueview::Capped::Add, took, span.count, text, sizeof(text));
      } else if (span.count == 1) {
        trf(text, sizeof(text), S::library_added, what);
      } else {
        trnf(text, sizeof(text), S::library_added_many, span.count, span.count);
      }
      break;
  }
  static const char* const kVerbs[3] = {"play", "play next", "add"};
  char outcome[128] = "";
  int at = 0;
  if (full) {
    snprintf(outcome, sizeof(outcome), ": REFUSED, the queue is full (%lu) and no played track can make way",
             static_cast<unsigned long>(QueueModel::kMaxEntries));
  } else if (!ok) {
    snprintf(outcome, sizeof(outcome), ": NO MEMORY");
  } else if (took < span.count) {
    at = snprintf(outcome, sizeof(outcome), ": %lu of them (the queue holds %lu)", static_cast<unsigned long>(took),
                  static_cast<unsigned long>(QueueModel::kMaxEntries));
  }
  if (ok && pushed > 0 && at >= 0 && static_cast<size_t>(at) < sizeof(outcome)) {
    snprintf(outcome + at, sizeof(outcome) - at, "%s %lu played pushed out to make room", at ? ";" : ":",
             static_cast<unsigned long>(pushed));
  }
  Serial.printf("[ui] library: %s %lu track%s (%s)%s\n", kVerbs[action < 0 || action > 2 ? 2 : action],
                static_cast<unsigned long>(span.count), span.count == 1 ? "" : "s", span.count == 1 ? what : name,
                outcome);
  if (full) {
    // Nothing changed: the Undo (and View) the last toast offered stay on
    // the note (docs/QUEUE-MODES.md 15.5): the queue's; a playlist's toast
    // keeps neither (Ui::refuse()).
    char note[128];
    trnf(note, sizeof(note), S::queue_cap_full, QueueModel::kMaxEntries, uistr::grouped(QueueModel::kMaxEntries));
    ui_.refuse(note);
    return;
  }
  const uint32_t viewKey = ok && action != 0 ? q.keyAt(added.first) : QueueModel::kNone;
  ui_.toast(ok ? text : tr(S::toast_no_memory), ok, viewKey);
}

void LibraryTabPage::onAction(int32_t row, int action) {
  if (row >= 0) {
    onRowAction(rowAt(static_cast<uint32_t>(row)), action);
    return;
  }
  // The top bar: the page's own container. The Folders root has two
  // buttons: Play all, + Queue.
  if (root() && action == 1) action = 2;
  onRowAction(RowRef{}, action, true);
}

void LibraryTabPage::onHold(uint32_t row) {
  held_ = rowAt(row);
  const LibraryIndex* i = index();
  if (!i || held_.kind == RowKind::None || held_.kind == RowKind::Disc || held_.kind == RowKind::Section ||
      held_.kind == RowKind::StatsTryAgain || held_.kind == RowKind::SearchMore) {
    held_ = RowRef{};
    return;
  }
  char title[128];
  // Every sheet's last row is split, "+ Queue | + Playlist…" (the
  // playlists design's Hold frame): a sheet holds 4 rows, and a track Auto
  // DJ knows uses them, so + Playlist… takes the right half of + Queue's
  // row; Play and Play next stay where the thumb knows them. Its right half
  // leaves the page: the playlist picker is pushed over the sheet
  // (Ui::pickPlaylist()), the page not drawn again first; a refusal there
  // stays, the page drawn under its toast.
  if (held_.kind == RowKind::Playlist) {
    // A Playlists row (the playlists design's hold({type:'pl'})): Play,
    // Play next and + Queue | + Playlist… (no Auto DJ row), the file read
    // at the act (LibraryPage::actPlaylist()). Its name and the tracks its
    // header says.
    const playlist::Catalogue* c = catalogue();
    const playlist::Entry* e = c ? c->find(held_.id) : nullptr;
    if (!e) {
      held_ = RowRef{};
      return;
    }
    librarytext::holdTitle(Fonts::instance().fit(Font::Small), sheet::kTitleW, e->name, e->tracks, title,
                           sizeof(title));
    heldDj_ = false;
    const char* const rows[3] = {tr(kActions[0]), tr(kActions[1]), tr(kActions[2])};
    const char* const details[3] = {nullptr, nullptr, tr(S::library_action_playlist)};
    ui_.openSheet(this, title, rows, 3, details, /*primary=*/0, -1, nullptr, /*split=*/true);  // Play
    ui_.sheetLeaves(3);
    return;
  }
  LibraryIndex::Span span;
  const char* name = "";
  if (container(held_, &span, &name)) {
    // The name cut to what the count leaves (Sheet draws the title in Small).
    librarytext::holdTitle(Fonts::instance().fit(Font::Small), sheet::kTitleW, name, span.count, title, sizeof(title));
  } else {
    titleOf(held_.id, title, sizeof(title));
  }
  // A 4th row on a track the card's Auto DJ index knows (the engine
  // design's 2.4): "Auto DJ from here". Albums, artists and folders keep
  // three, as the inline bar does. (Before the index is joined, whether it
  // knows the track is a few small reads: once a long press.) It is the
  // sheet's first row: a sheet rises from the bottom (SheetLayout.h), so
  // Play, Play next and + Queue stay where a 3-row sheet has them, and a
  // tap from habit never lands on another action (as the 4th, it would sit
  // where + Queue is on an album's sheet, and Play would be where Play
  // next is). A stats shelf's ranked row is a track too (7.6).
  const AppState& s = ui_.state();
  heldDj_ = (held_.kind == RowKind::Track || held_.kind == RowKind::File || held_.kind == RowKind::Ranked) && real() &&
            s.autoDj.usable && !s.libraryFenced && ui_.host().autoDjHasNeighbours(held_.id);
  const char* const rows[4] = {tr(S::library_autodj_here), tr(kActions[0]), tr(kActions[1]), tr(kActions[2])};
  const char* const details[4] = {nullptr, nullptr, nullptr, tr(S::library_action_playlist)};
  if (heldDj_) {
    ui_.openSheet(this, title, rows, 4, details, /*primary=*/1, -1, nullptr, /*split=*/true);  // Play
    ui_.sheetLeaves(4);
  } else {
    ui_.openSheet(this, title, rows + 1, 3, details + 1, /*primary=*/0, -1, nullptr, /*split=*/true);  // Play
    ui_.sheetLeaves(3);
  }
}

// The 4-row sheet's first row is Auto DJ from here: the rest shift by one,
// so the split row's right half (answering n) is action 3, kToPlaylist, on
// both sheet sizes. The held row is forgotten at every answer, a dismissal
// (-1) included, before anything else: this page object shows every page
// of its kind in turn, and a row held on one must never be what a later
// sheet's answer acts on (a playlist's edit mode's More sheet answered
// after its editor ended under it falls through to here: nothing happens).
void LibraryTabPage::onSheet(int choice) {
  const RowRef r = held_;
  const bool dj = heldDj_;
  held_ = RowRef{};
  heldDj_ = false;
  if (choice < 0 || r.kind == RowKind::None) return;
  if (dj && choice == 0) {
    autoDjFromHere(r.id);
    return;
  }
  onRowAction(r, dj ? choice - 1 : choice);
}

// "Auto DJ from here": the track as a new queue (a Play: its toast has
// Undo), Auto DJ on, a session seeded by it (app/AutoDj::fromHere()).
void LibraryTabPage::autoDjFromHere(uint32_t track) {
  if (!real()) {
    ui_.toast(tr(S::library_synthetic), false);
    return;
  }
  // (A stats shelf's ranked row under a made-up view: look only, uiSx<n>.)
  if (statsShown() && ui_.statsLookOnly(statsview::Act::AutoDj, "Auto DJ from here")) return;
  if (ui_.state().libraryFenced) {
    ui_.toast(tr(S::library_updating_wait), false);
    return;
  }
  char what[96];
  if (!titleOf(track, what, sizeof(what))) snprintf(what, sizeof(what), "%s", tr(S::queue_it));
  const bool wasOn = ui_.state().autoDj.on;
  if (!ui_.host().autoDjFromHere(track)) {
    Serial.printf("[ui] library: Auto DJ from here (%s): NO MEMORY\n", what);
    ui_.toast(tr(S::toast_no_memory), false);
    return;
  }
  ui_.added().clear();  // a new queue: nothing "added" to show in it
  char text[128];
  if (ui_.state().headphonesWait(ui_.player().state())) {
    // The headphones aren't connected: it plays once they are.
    if (ui_.state().btName[0]) {
      trf(text, sizeof(text), S::library_waiting_for, ui_.state().btName, what);
    } else {
      trf(text, sizeof(text), S::library_waiting_for_headphones, what);
    }
  } else {
    trf(text, sizeof(text), S::toast_autodj_from_here, what);
  }
  Serial.printf("[ui] library: Auto DJ from here: %s\n", what);
  ui_.autoDjToast(text, !wasOn);  // (Undo: the queue as it was, and Auto DJ off if this switched it on)
}

}  // namespace ui
