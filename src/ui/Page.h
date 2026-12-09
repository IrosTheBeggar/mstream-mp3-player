// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstddef>
#include <cstdint>

#include "InputEvent.h"
#include "NavModel.h"

// A page of the UI: what a tab shows (its root) or what was pushed on it.
// One object per page (static, in the Ui, no heap churn; the Library's own
// lists are one LibraryPage's, the stats' pages one StatsPage's:
// Ui::pageFor()); the
// state of each place it is shown at lives in its nav entry (PageRef): the
// thing it shows (an artist id...), its scroll position, its expanded row.
namespace ui {

class Ui;

// PageRef::kind values.
enum class PageKind : uint8_t {
  None = 0,
  NowPlaying,
  Library,       // the Library's root: id is its segment (LibrarySegment)
  Artist,        // an artist: Play/Play next/+Queue, "All tracks", the albums
  Album,         // an album's tracks
  ArtistTracks,  // all of an artist's tracks
  Folder,        // a folder: its folders, then its audio files
  Queue,
  Dance,
  Output,
  Pair,   // the Output tab's Pair screen (a scan list)
  About,  // the Output tab's About
  DeviceInfo,  // About's Device info (the board, chips, memory, uptime)
  Language,    // Output > Language: the ten languages (id kFirstBootPicker: the first boot's)
  AutoDj,      // Auto DJ's page, over Now Playing ("..."): its switch, settings and status (the engine design's 5.1)
  // The listening stats' pages (docs/LISTENING-STATS.md 7.1), all three the
  // StatsPage's (Ui::pageFor()): the hub (id 0), a shelf (id: shelf * 4 +
  // window, statsview::shelfId()), Last 7 days. lib/core's statsview names
  // them 15-17 (Ui.cpp checks it).
  StatsHub,
  StatsShelf,
  StatsWeek,
  // The Library's search: its keys (SearchPage, a page of its own;
  // the query is the page's engine's, never its ref's) and what it found
  // (the LibraryPage's list: id, the engine's generation when it was
  // pushed: nothing shows once that has changed).
  Search,
  SearchResults,
  // Output > Equalizer: its preset, five bands and level (docs/EQ.md).
  Eq,
  // A playlist's page (the Library's list of its tracks: LibraryPage's; id:
  // the playlist's, its file's 8 hex digits, kept for life).
  Playlist,
  // The playlist picker (LibraryPage's, pushed on any tab and never kept
  // there: no tab change keeps one): what was held (or the track playing,
  // or the ticked queue) added to a playlist, or to a new one. Its item is
  // the host's (UiHost::playlistStash()), not its ref's (id kNone). The
  // last: the kinds before it keep their numbers.
  PlaylistPick,
};
// PageRef::id of the Language page shown as a fresh unit's first screen
// (no back arrow; a pick goes on to the touch check and the tips).
constexpr uint32_t kFirstBootPicker = 1;
// The Library root's views (its PageRef::id; NVS "ui"/"lib_view" keeps the
// one a view tile picked: nvslayout::libraryViewFrom()). Still called
// segments, after the three the root's header had until the view pill.
// Playlists: the playlists design's step 2a, this player's playlists
// (/.player/playlists).
enum class LibrarySegment : uint8_t { Artists = 0, Albums = 1, Folders = 2, Playlists = 3 };
inline constexpr uint32_t kLibrarySegments = 4;
const char* pageKindName(uint8_t kind);

// PageRef::scrollPx for a page opened from Now Playing: open at the playing
// track (the review's "scroll to the playing item"), not at the top.
constexpr int32_t kShowPlaying = -2;

// What a sheet or a dialog reports to whoever opened it.
class OverlayOwner {
public:
  // The row tapped (0..), or -1: closed without a choice.
  virtual void onSheet(int choice) { (void)choice; }
  // The button tapped (0..), or -1: closed (a tab tap).
  virtual void onDialog(int button) { (void)button; }

protected:
  ~OverlayOwner() = default;
};

class Page : public OverlayOwner {
public:
  explicit Page(Ui& ui) : ui_(ui) {}
  virtual ~Page() = default;
  virtual const char* name() const = 0;
  // Uses the list band's hardware scroll (ui/ListView).
  virtual bool scrolls() const { return false; }
  // Takes the content area (y 36-239) for the place `ref` names, and draws
  // all of it. `ref` stays valid while the page is up.
  virtual void enter(NavModel::PageRef& ref) = 0;
  // Leaving (another page, another tab, the display taken): save the place.
  virtual void leave() {}
  // Draw everything again, the state kept (an overlay closed).
  virtual void repaint() = 0;
  // Draw the header row again (the toast was over it).
  virtual void repaintHeader() { repaint(); }
  // It has the page header (y 36-71: ‹, a title, a pill), whose ‹ and pill
  // stay live under the toast. Now Playing and the Dance tab have none.
  virtual bool hasHeader() const { return true; }
  // Every loop pass while the page is up and nothing modal covers it:
  // redraw what changed. `frameDue`: an animation frame may be drawn now
  // (the Ui's frame clock); `wholeRows`: lists move in whole rows (the audio
  // is short of time). True if a frame was drawn.
  virtual bool update(uint32_t nowMs, bool frameDue, bool wholeRows) {
    (void)nowMs;
    (void)frameDue;
    (void)wholeRows;
    return false;
  }
  // Moving: the UI keeps its frame cadence (and the loop sleeps less).
  virtual bool animating() const { return false; }
  // Glass events of a touch that landed in the content area, or of a swipe
  // up from the button strip (fromStrip: it starts with a DragStart, no
  // Down; only a list may follow it, nothing may take it for a press).
  virtual void onEvent(const InputEvent& e) { (void)e; }
  // Its tab was tapped again at its root (e.g. the Queue: back to the
  // playing track).
  virtual void home() {}
  // Every UI pass, whether or not a modal covers it (update() doesn't run
  // then) and while dark: deadlines that mustn't wait for the page to be
  // seen (the Pair screen's 2 min scan). Draws nothing.
  virtual void tick(uint32_t nowMs) { (void)nowMs; }
  // The screen went off (ScreenPower): stop what costs power for nobody
  // (the Pair screen's scan). The page stays up, drawing nothing, until
  // repaint() on the wake.
  virtual void screenOff() {}
  // An album's cover thumbnail arrived (ui/Thumbs): redraw what shows it.
  virtual void thumbReady(uint32_t album) { (void)album; }
  // The page shows `album`'s cover, or would as soon as it is made (a list's
  // rows on screen and the ones kept beside them; Now Playing's cover): its
  // request stays when a list comes to rest, the others go
  // (Thumbs::dropUnshown()).
  virtual bool showsCover(uint32_t album) const {
    (void)album;
    return false;
  }
  // 'ui' on the console: one line about its state.
  virtual void describe(char* buf, size_t size) const;

protected:
  Ui& ui_;
};

}  // namespace ui
