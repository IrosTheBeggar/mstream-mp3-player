// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstdint>

#include "InputEvent.h"
#include "PlaylistText.h"

// The playlists' name pad: the playlists design's Name frame
// (Library.dc.html:101-111, :218-224, :732-760), a playlist's name typed
// on the search's letter grid:
//
//   36-71    ‹  [ Road trip|         ]  [Save]     the header, the rule under it
//   72-239   A B C D E F G                         the search's 7 x 4 keys,
//            H I J K L M N                         every one live (the
//            O P Q R S T U                         letters, then the space
//            V W X Y Z space delete                and delete)
//
// A capital first letter, lowercase after it (after a space too: "Road
// trip"), 24 bytes at most, a space only after a character that isn't one
// (playlistname::type(): a key refused is the Ui's double buzz); delete's
// hold empties it. While nothing is typed the default name ("Playlist 5",
// the UI's language) shows dim after the caret, and Save gives it; in
// rename mode (a playlist's More sheet's Rename…) the field starts with the
// playlist's name, no default shows, and an empty field's Save is refused.
// Save is where the search's count pill is, as wide as its word (Bold
// within uitext::kNameSaveTextW, else Small), the field what it leaves.
//
// An overlay over the content area (y 36-239), the tab bar live, not a
// page: any tab tap, push, dialog, sheet, language, the library update's
// fence or a screen of its own closes it (Ui::closeModal()), cancelling.
// Drawn in the overlays' panel (overlayPanel(), 320 x 204, PSRAM) whole, a
// key's press alone (re-rendered whole first when another overlay's
// picture is there, as FilterSheet's units). A toast over its header stays
// on top: its pushes aren't `over` (the amber "Name in use" note, whose ‹
// and Save pass through it: Ui::route()). The object is PSRAM's, made at
// the open and given back at the close (ui::Ui keeps a pointer in its
// padding: no growth). Loop task only.
class Input;  // (ui/Input.h: the touch and the buttons, outside namespace ui)

namespace ui {

class NamePad {
public:
  // What its Save makes. New: the Playlists view's New playlist row (and
  // uiYn): an empty playlist. FromPicker: the playlist picker's New
  // playlist row: its Save makes the playlist with the picker's item (the
  // picker keeps its stash; ‹ goes back to it). Rename: a playlist's More
  // sheet's Rename… (Ui::openRenamePad()): prefilled with its name
  // (trimmed; a computer's may be up to 63 bytes: typing then waits for
  // deletes to bring it under 24), no hint; an empty field's Save is
  // refused (the buzz); its Save renames playlist id().
  enum class For : uint8_t { New, FromPicker, Rename };
  // What a touch did: nothing; ‹ (cancel); Save tapped; a key typed (the
  // field drawn again); a key refused (nothing changed: the double buzz).
  enum class Did : uint8_t { Nothing, Cancel, Save, Typed, Refused };
  static constexpr int kY = 36;
  // down_'s values besides a key's 0-27 (SearchPage's numbers).
  static constexpr int8_t kDownNone = -1, kDownSave = 28, kDownBack = 29;

  // Up for `what` with the default name's number `defaultN`, in `accent`
  // (the tab's; over the picker, its violet: Ui::accent()). `ownsList`:
  // the open made the store's list (none was held): the close gives it
  // back (Ui::closeNamePad()). Nothing drawn: draw() after.
  void open(For what, uint16_t defaultN, uint16_t accent, bool ownsList);
  // Rename mode's field: `name` trimmed (cut at a character boundary), the
  // playlist `playlistId`'s. Nothing drawn (the caller draws).
  void prefill(const char* name, uint32_t playlistId);
  For what() const { return for_; }
  const char* text() const { return text_; }
  // The playlist a rename's Save renames (0 but in rename mode).
  uint32_t id() const { return id_; }
  // Its Save says something: the text has a character besides spaces (a
  // rename's empty field doesn't: the default name is only New's).
  bool saves() const;
  uint16_t defaultNumber() const { return defaultN_; }
  bool ownsList() const { return ownsList_; }
  // The list is the Playlists root's now (the Ui's news pass re-entered the
  // root under the pad, and the root's enter() listed it): the root's leave()
  // gives it back, not the close.
  void disownList() { ownsList_ = false; }
  // The whole panel, pushed at y 36.
  void draw();
  // The header rows a toast covered (y 36-71), as the panel holds them,
  // when it goes (Ui::uncover()).
  void drawTop();
  // A glass event (`skewed`: no touch correction saved: the keys' splits
  // as the search's). A Down draws its key or Save pressed; ‹ has no press
  // look (as every page's). A Tap answers where its Down landed.
  Did onEvent(const InputEvent& e, bool skewed, Input& input);
  // The console's uiYk: a key (searchlayout's id: letters 0-25, the space
  // 26, delete 27) as its tap types it (the field drawn again).
  Did key(int k);
  // The console's uiYk!: delete's hold as its long press does, the field
  // emptied and drawn again (Typed); nothing to empty: Refused.
  Did hold();

private:
  // The panel as it is: the header, then the keys.
  void render();
  void renderHeader(bool pressedSave);
  void renderKey(int k);
  // The header rendered and pushed (under a toast: not `over`).
  void pushHeader();
  // Key k rendered as it is (pressed or not) and pushed alone.
  void pushKey(int k);
  // A press look gone: the key's or Save's drawn again.
  void unpress();

  // A stored name's room (63 bytes and its NUL), not the typed 24: a
  // rename prefills a name a computer may have made longer, and nothing
  // here changes then. playlistname::type() still stops letters at 24
  // bytes; deletes step code points.
  char text_[playlist::kNameBytes] = "";
  uint16_t defaultN_ = 1;
  uint16_t accent_ = 0;
  int8_t down_ = kDownNone;  // a key 0-27, kDownBack, kDownSave
  For for_ = For::New;
  bool ownsList_ = false;
  uint32_t id_ = 0;  // rename mode's playlist
};
static_assert(sizeof(NamePad) <= 80, "the name pad's state is small (PSRAM, made at its open; 0 B of ui::Ui)");

}  // namespace ui
