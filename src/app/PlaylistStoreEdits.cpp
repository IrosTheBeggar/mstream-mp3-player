// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// The playlist store's edits (app/PlaylistStore's members in a file of their
// own, as ui/UiPlaylists splits the Ui's): a page's Remove and ▲ / ▼ over
// the held doc, a rename, a delete, the last change's Undo and its record,
// the library update's fence's drop of a remove's record, and the console's
// edit forms (Yx, Ym, Yr, Yd). Each is written now, on the loop task, through
// lib/core PlaylistRewrite (the file's own bytes copied by offset into its
// tmp, then the swap) or PlaylistFiles' trash() (a rename aside), with a
// [playlist] line and its time:
//   [playlist] removed 3 from 0000002a "Road trip": 24 -> 21 lines (2 not in the library
//     kept), seq 7 kept, 1,872 B, its Undo kept (30 B), in 63 ms
//   [playlist] moved 2 rows up in 0000002a "Road trip" (places 4-6), 24 lines, seq 7 kept,
//     2,104 B, in 58 ms
//   [playlist] renamed 0000002a "Road trip" -> "Kitchen": 24 lines, seq 7 kept, 3,112 B,
//     in 41 ms
//   [playlist] deleted 0000002a "Road trip": put aside as 0000002a.del (its Undo kept), in 18 ms
//   [playlist] undone: a remove of 0000002a, 24 lines again, 2,214 B, in 55 ms
// The UI's own edits leave the new doc in place (no news for the page: only a
// held list freed is news); the console's close it after, so a shown page of
// that playlist reads again.
#include "app/PlaylistStore.h"

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "PlaylistEdit.h"
#include "PlaylistName.h"
#include "PlaylistRewrite.h"
#include "app/Library.h"
#include "app/Psram.h"
#include "storage/CardFat.h"

namespace {

using playlist::Edited;
using playlist::Undid;
using playlist::UndoKind;
using What = playlist::Edited::What;

const char* plural(uint32_t n) { return n == 1 ? "" : "s"; }

// An edit refused before the card was asked.
Edited notEdited(uint32_t id, What what) {
  Edited e;
  e.what = what;
  e.id = id;
  return e;
}

// A read's answer as an edit's (a rename of a playlist no page holds reads it for the call).
What editedOf(playlist::Opened o) {
  switch (o) {
    case playlist::Opened::Ok: return What::Ok;
    case playlist::Opened::NoStore: return What::NoStore;
    case playlist::Opened::Refused: return What::Refused;
    case playlist::Opened::Missing: return What::Missing;
    case playlist::Opened::Bad: return What::Bad;
    case playlist::Opened::NotWhole: return What::NotWhole;
    case playlist::Opened::CardFailed: return What::CardFailed;
    case playlist::Opened::NoMemory: return What::NoMemory;
  }
  return What::Failed;
}

// The answers after which the held doc no longer stands for the file (the store closes it: the page
// reads again): the folder's files may have changed (`touched`), or the file isn't as it was read.
bool readsAgain(const Edited& e) {
  return e.what != What::Ok &&
         (e.touched || e.what == What::Changed || e.what == What::Missing || e.what == What::Bad ||
          e.what == What::NotWhole);
}

// The log lines, each in a frame of its own (noinline): their buffers are never on the loop
// task's stack under a card call.

// " (the swap failed, the tmp settled: ...)": an add's line's words for a swap settled by a quarantine.
void twinsText(uint32_t twins, char* out, size_t size) {
  out[0] = 0;
  if (!twins) return;
  snprintf(out, size, " (the swap failed, the tmp settled: quarantined, %lu twin%s: the card wants a disk check)",
           static_cast<unsigned long>(twins), plural(twins));
}

__attribute__((noinline)) void logRemoved(const Edited& e, const char* name, size_t undoBytes, uint32_t ms) {
  char a[16], b[16], c[16], d[16];
  char hidden[48] = "";
  if (e.hidden) snprintf(hidden, sizeof(hidden), " (%s not in the library kept)", queueview::grouped(e.hidden, a, sizeof(a)));
  char undo[40];
  if (undoBytes) {
    snprintf(undo, sizeof(undo), "its Undo kept (%s B)", queueview::grouped(static_cast<uint32_t>(undoBytes), d, sizeof(d)));
  } else {
    snprintf(undo, sizeof(undo), "its Undo not kept");
  }
  char twins[112];
  twinsText(e.twins, twins, sizeof(twins));
  Serial.printf("[playlist] removed %s from %08lx \"%s\": %s -> %s lines%s, seq %lu kept, %s B, %s, in %lu ms%s\n",
                queueview::grouped(e.rows, b, sizeof(b)), static_cast<unsigned long>(e.id), name,
                queueview::grouped(e.tracks + e.rows, c, sizeof(c)), queueview::grouped(e.tracks, d, sizeof(d)), hidden,
                static_cast<unsigned long>(e.seq), queueview::grouped(e.bytes, a, sizeof(a)), undo,
                static_cast<unsigned long>(ms), twins);
}

__attribute__((noinline)) void logMoved(const Edited& e, const BitSet& ticks, bool up, const char* name, uint32_t ms) {
  char a[16], b[16], c[16];
  // The ticked rows it took to another place (a block left at the edge isn't counted).
  const uint32_t ticked = playlistedit::tickedMoved(ticks, e.lo, e.hi);
  char twins[112];
  twinsText(e.twins, twins, sizeof(twins));
  // (The places as the page numbers its rows: from 1.)
  Serial.printf("[playlist] moved %s row%s %s in %08lx \"%s\" (places %lu-%lu), %s lines, seq %lu kept, %s B, in %lu "
                "ms%s\n",
                queueview::grouped(ticked, a, sizeof(a)), plural(ticked), up ? "up" : "down",
                static_cast<unsigned long>(e.id), name, static_cast<unsigned long>(e.lo + 1),
                static_cast<unsigned long>(e.hi + 1), queueview::grouped(e.tracks, b, sizeof(b)),
                static_cast<unsigned long>(e.seq), queueview::grouped(e.bytes, c, sizeof(c)),
                static_cast<unsigned long>(ms), twins);
}

__attribute__((noinline)) void logRenamed(const Edited& e, const char* before, const char* after, uint32_t ms) {
  char a[16], b[16];
  char twins[112];
  twinsText(e.twins, twins, sizeof(twins));
  Serial.printf("[playlist] renamed %08lx \"%s\" -> \"%s\": %s lines, seq %lu kept, %s B, in %lu ms%s\n",
                static_cast<unsigned long>(e.id), before, after, queueview::grouped(e.tracks, a, sizeof(a)),
                static_cast<unsigned long>(e.seq), queueview::grouped(e.bytes, b, sizeof(b)),
                static_cast<unsigned long>(ms), twins);
}

__attribute__((noinline)) void logDeleted(uint32_t id, const char* name, uint32_t ms) {
  Serial.printf("[playlist] deleted %08lx \"%s\": put aside as %08lx.del (its Undo kept), in %lu ms\n",
                static_cast<unsigned long>(id), name, static_cast<unsigned long>(id), static_cast<unsigned long>(ms));
}

// "[playlist] not removed from 0000002a: the fence". `no`: the refusal's words (nullptr: the
// answer's); `name`: the rename's (its Taken and Same say it); `again`: the doc closed, the page
// reads again.
__attribute__((noinline)) void logNotEdited(const char* verb, const Edited& e, const char* no, const char* name,
                                            bool again) {
  char why[112];
  const char* text = no;
  if (!text) {
    text = why;
    switch (e.what) {
      case What::Taken:
        snprintf(why, sizeof(why), "\"%s\" is in use (%08lx)", name ? name : "", static_cast<unsigned long>(e.other));
        break;
      case What::Same: snprintf(why, sizeof(why), "the same name (\"%s\")", name ? name : ""); break;
      default: text = playlist::editedName(e.what); break;
    }
  }
  Serial.printf("[playlist] not %s %08lx: %s%s\n", verb, static_cast<unsigned long>(e.id), text,
                again ? " (read again)" : "");
}

// "a remove of 0000002a" (an add's "to"; the picker's New's "a new playlist 0000002a").
void changeOf(UndoKind k, uint32_t id, char* out, size_t size) {
  snprintf(out, size, "%s%s%08lx", playlist::undoKindName(k),
           k == UndoKind::Add ? " to " : k == UndoKind::Made ? " " : " of ", static_cast<unsigned long>(id));
}

__attribute__((noinline)) void logUndone(UndoKind k, uint32_t id, uint32_t lines, uint32_t bytes, uint32_t ms) {
  char what[48], a[16], b[16];
  changeOf(k, id, what, sizeof(what));
  switch (k) {
    case UndoKind::Made:
      Serial.printf("[playlist] undone: %s, put aside (the next listing purges it), in %lu ms\n", what,
                    static_cast<unsigned long>(ms));
      break;
    case UndoKind::Delete:
      Serial.printf("[playlist] undone: %s, back as it was, in %lu ms\n", what, static_cast<unsigned long>(ms));
      break;
    case UndoKind::Rename:
      Serial.printf("[playlist] undone: %s, its name back, %s B, in %lu ms\n", what,
                    queueview::grouped(bytes, b, sizeof(b)), static_cast<unsigned long>(ms));
      break;
    default:
      Serial.printf("[playlist] undone: %s, %s line%s again, %s B, in %lu ms\n", what,
                    queueview::grouped(lines, a, sizeof(a)), plural(lines), queueview::grouped(bytes, b, sizeof(b)),
                    static_cast<unsigned long>(ms));
      break;
  }
}

// "[playlist] not undone (a delete of 0000002a): the fence (the Undo kept)"; no record: no kind.
__attribute__((noinline)) void logNotUndone(UndoKind k, uint32_t id, const char* why, const char* more) {
  char what[56] = "";
  if (k != UndoKind::None && id) {
    char c[48];
    changeOf(k, id, c, sizeof(c));
    snprintf(what, sizeof(what), " (%s)", c);
  }
  Serial.printf("[playlist] not undone%s: %s%s\n", what, why, more ? more : "");
}

// The toast's Undo of another playlist's change than the record's.
__attribute__((noinline)) void logOtherChange(uint32_t id, UndoKind k, uint32_t last) {
  char c[48];
  changeOf(k, last, c, sizeof(c));
  Serial.printf("[playlist] not undone: %08lx nothing to undo (the last change was %s: its Undo kept)\n",
                static_cast<unsigned long>(id), c);
}

// The console's rows ("3", "3-7", "1,4,9", "1-3,7": 1-based, as the page numbers them) ticked in
// `ticks` (over `rows`). Returns where the rows end; nullptr: not that form (*bad 0), or a row past
// `rows` (*bad that row).
const char* tickRows(const char* s, BitSet& ticks, uint32_t rows, uint32_t* bad) {
  *bad = 0;
  const auto number = [](const char** at, uint32_t* out) {
    if (**at < '0' || **at > '9') return false;
    uint32_t n = 0;
    while (**at >= '0' && **at <= '9') {
      if (n > 1000000) return false;  // (far past any playlist's rows)
      n = n * 10 + static_cast<uint32_t>(**at - '0');
      ++*at;
    }
    *out = n;
    return true;
  };
  const char* p = s;
  for (;;) {
    uint32_t first = 0, last = 0;
    if (!number(&p, &first)) return nullptr;
    last = first;
    if (*p == '-') {
      ++p;
      if (!number(&p, &last)) return nullptr;
    }
    if (first == 0 || last < first) return nullptr;
    if (last > rows) {
      *bad = last;
      return nullptr;
    }
    for (uint32_t r = first; r <= last; ++r) ticks.set(r - 1, true);
    if (*p != ',') return p;
    ++p;
  }
}

}  // namespace

const char* PlaylistStore::editRefused(uint32_t id, const BitSet& ticks, bool held, What* what) {
  if (const char* no = refusal(held)) {
    *what = available() ? What::Refused : What::NoStore;
    return no;
  }
  if (!doc_ || doc_->id != id) {
    *what = What::NoDoc;
    return "not the page's playlist (none held)";
  }
  if (doc_->stamp != library_.index()->buildStamp() || ticks.size() != doc_->shown) {
    *what = What::Stale;
    return doc_->stamp != library_.index()->buildStamp() ? "another index's" : "the ticks aren't over its rows";
  }
  // Another mount may be another card, or the same one a computer wrote: the ticks are places in
  // the doc as it was read, so the page reads the file again and the next tap acts on that.
  if (remountsNow() != docRemounts_) {
    *what = What::Changed;
    changed(id, "the card was mounted again since it was read");
    return "the card was mounted again since it was read";
  }
  if (noCardAnswers()) {  // (list()'s rule: not asked, as the card failed)
    *what = What::CardFailed;
    return "no card answers";
  }
  *what = What::Ok;
  return nullptr;
}

playlist::Edited PlaylistStore::remove(uint32_t id, const BitSet& ticks, bool cardHeld) {
  const uint32_t t0 = micros();
  What what = What::Ok;
  const char* no = editRefused(id, ticks, cardHeld, &what);
  if (!no && ticks.count() == 0) {
    what = What::Nothing;
    no = "nothing ticked";
  }
  // The kept rows' order, the call's buffers and the record's block (10 B a removed row), each
  // before any card call: without them, nothing written (a Remove has its Undo or isn't made).
  uint16_t* order = nullptr;
  playlist::Work* w = nullptr;
  if (!no) {
    order = static_cast<uint16_t*>(psramAlloc(static_cast<size_t>(doc_->shown) * sizeof(uint16_t)));
    w = order ? psramNew<playlist::Work>() : nullptr;
    if (!w || !slot_.reserve(ticks.count())) {
      what = What::NoMemory;
      no = "no memory";
    }
  }
  playlistfiles::Rewrite r;
  if (!no) {
    r.order = order;
    r.m = playlistedit::planRemove(ticks, doc_->shown, order);
    r.removed = &ticks;
  }
  playlist::Doc* fresh = nullptr;
  playlistfiles::AddUndo file;
  // (One result, made in place by whichever answers: no copy of it in this frame.)
  Edited e = no ? notEdited(id, what)
                : playlistfiles::rewrite(*library_.fatfs(), *doc_, r, secondsOf, this, *w, psramAlloc, psramFree,
                                         &fresh, &file);
  psramDelete(w);
  psramFree(order);
  if (e.what == What::Ok) {
    // The record: this remove's rows (lib/core's fill, host-tested), on this mount, the one before it
    // dropped. A fill that fails can't follow an Ok over the same ticks; if it did, the remove stands
    // without its Undo.
    if (playlistfiles::fillRemoveUndo(*doc_, *fresh, ticks, slot_.pending())) {
      slot_.pending().remounts = remountsNow();
      slot_.pending().file = file;
      slot_.commit();
    } else {
      slot_.cancel();
      slot_.drop();
    }
    psramFree(doc_);
    doc_ = fresh;  // (docRemounts_ kept: this mount's)
    if (cat_) {    // it lacks the change: the shown view reads again
      psramFree(cat_);
      cat_ = nullptr;
      news_ = true;
    }
    e.rows = ticks.count();
    logRemoved(e, doc_->name, slot_.heldBytes(), msSince(t0));
    return e;
  }
  slot_.cancel();
  if (e.touched) slot_.drop();  // the file may have changed: a record of before it can't stand
  const bool again = !no && readsAgain(e);
  logNotEdited("removed from", e, no, nullptr, again || what == What::Changed);
  if (again) changed(id, e.touched ? "an edit's write failed" : "an edit found the file not as read");
  return e;
}

playlist::Edited PlaylistStore::move(uint32_t id, BitSet& ticks, bool up, bool cardHeld) {
  const uint32_t t0 = micros();
  What what = What::Ok;
  const char* no = editRefused(id, ticks, cardHeld, &what);
  if (!no && !playlistedit::canMove(ticks, doc_->shown, up)) {
    what = What::Nothing;
    no = up ? "nothing moves up (none ticked, or each block at the top)"
            : "nothing moves down (none ticked, or each block at the bottom)";
  }
  uint16_t* order = nullptr;
  playlist::Work* w = nullptr;
  if (!no) {
    order = static_cast<uint16_t*>(psramAlloc(static_cast<size_t>(doc_->shown) * sizeof(uint16_t)));
    w = order ? psramNew<playlist::Work>() : nullptr;
    if (!w) {
      what = What::NoMemory;
      no = "no memory";
    }
  }
  playlistfiles::Rewrite r;
  uint32_t moved = 0, lo = 0, hi = 0;
  if (!no) {
    moved = playlistedit::planMove(ticks, doc_->shown, up, order, &lo, &hi);
    r.order = order;
    r.m = doc_->shown;
  }
  playlist::Doc* fresh = nullptr;
  Edited e = no ? notEdited(id, what)
                : playlistfiles::rewrite(*library_.fatfs(), *doc_, r, secondsOf, this, *w, psramAlloc, psramFree,
                                         &fresh, nullptr);
  psramDelete(w);
  psramFree(order);
  if (e.what == What::Ok) {
    // A move has no Undo of its own and takes the last change's away (it would undo the moves too).
    slot_.drop();
    playlistedit::moveTicks(ticks, doc_->shown, up);  // (the ticks follow their rows)
    psramFree(doc_);
    doc_ = fresh;
    if (cat_) {
      psramFree(cat_);
      cat_ = nullptr;
      news_ = true;
    }
    e.rows = moved;
    e.lo = lo;
    e.hi = hi;
    logMoved(e, ticks, up, doc_->name, msSince(t0));
    return e;
  }
  if (e.touched) slot_.drop();
  const bool again = !no && readsAgain(e);
  logNotEdited("moved in", e, no, nullptr, again || what == What::Changed);
  if (again) changed(id, e.touched ? "an edit's write failed" : "an edit found the file not as read");
  return e;
}

playlist::Edited PlaylistStore::rename(uint32_t id, const char* name, bool cardHeld) {
  const uint32_t t0 = micros();
  char t[playlist::kNameBytes];
  playlistname::trimmed(name ? name : "", t, sizeof(t));
  What what = What::Ok;
  const char* no = refusal(cardHeld);
  if (no) {
    what = available() ? What::Refused : What::NoStore;
  } else if (!playlistname::valid(t)) {
    what = What::Bad;
    no = "not a name";
  } else if (noCardAnswers()) {  // (list()'s rule: not asked, as the card failed)
    what = What::CardFailed;
    no = "no card answers";
  }
  // "In use": against the held list (the rename pad's: only this store writes the folder while the
  // card is in, so it is current), else a listing made for this call and freed by it.
  playlist::Catalogue* made = nullptr;
  uint32_t other = 0;
  if (what == What::Ok) {
    const playlist::Catalogue* listed = cat_;
    if (!listed) {
      playlistfiles::Listed got;
      made = listNow("a rename", &got);  // (no folder yet: a list of 0, and the read finds no file)
      listed = made;
      if (!made) {
        what = got.got == playlistfiles::Listed::Got::NoMemory ? What::NoMemory : What::CardFailed;
        no = what == What::NoMemory ? "no memory" : "the card failed (the listing)";
      }
    }
    if (listed) other = playlistfiles::takenBy(listed, t, id);
    if (other) what = What::Taken;
  }
  // The doc: the held one if it is that playlist's (its page's), else one read for the call.
  playlist::Work* w = what == What::Ok ? psramNew<playlist::Work>() : nullptr;
  if (what == What::Ok && !w) {
    what = What::NoMemory;
    no = "no memory";
  }
  const playlist::Doc* doc = nullptr;
  playlist::Doc* read = nullptr;
  if (what == What::Ok && doc_ && doc_->id == id) {
    if (remountsNow() != docRemounts_) {
      what = What::Changed;
      no = "the card was mounted again since it was read";
      changed(id, no);
    } else {
      doc = doc_;
    }
  } else if (what == What::Ok) {
    const playlist::Read got = playlistfiles::load(*library_.fatfs(), id, library_.catalog(), secondsOf, this,
                                                   library_.index()->buildStamp(), *w, psramAlloc, psramFree, &read);
    if (got.got == playlist::Opened::Ok && read) {
      doc = read;
    } else {
      what = got.got == playlist::Opened::Ok ? What::NoMemory : editedOf(got.got);
    }
  }
  playlistfiles::Rewrite r;
  r.name = t;
  playlist::Doc* fresh = nullptr;
  playlistfiles::AddUndo file;
  Edited e = what != What::Ok ? notEdited(id, what)
                              : playlistfiles::rewrite(*library_.fatfs(), *doc, r, secondsOf, this, *w, psramAlloc,
                                                       psramFree, &fresh, &file);
  psramDelete(w);
  psramFree(made);  // (never cat_: a held list is freed below, once)
  if (e.what == What::Ok) {
    // The record: the old name back while the file is as the rename left it.
    setUndo(UndoKind::Rename, id, &file, doc->name);
    if (doc == doc_) {
      psramFree(doc_);
      doc_ = fresh;  // (the page's, in place: no news for it)
    } else {
      psramFree(fresh);
    }
    psramFree(read);
    if (cat_) {  // the rename pad's, or a view's: it has the old name
      psramFree(cat_);
      cat_ = nullptr;
      news_ = true;
    }
    logRenamed(e, slot_.record().name, t, msSince(t0));
    return e;
  }
  psramFree(read);
  e.other = other;
  if (e.touched) slot_.drop();
  const bool again = what == What::Ok && readsAgain(e);
  logNotEdited("renamed", e, no, t, again || what == What::Changed);
  if (again) changed(id, e.touched ? "a rename's write failed" : "a rename found the file not as read");
  return e;
}

playlist::Edited PlaylistStore::erase(uint32_t id, bool cardHeld) {
  const uint32_t t0 = micros();
  What what = What::Ok;
  const char* no = refusal(cardHeld);
  if (no) {
    what = available() ? What::Refused : What::NoStore;
  } else if (noCardAnswers()) {  // (list()'s rule: not asked, as the card failed)
    what = What::CardFailed;
    no = "no card answers";
  }
  // Its name for the line (the held doc's, else the held list's): both stand until changed() below.
  const playlist::Entry* listed = cat_ ? cat_->find(id) : nullptr;
  const char* name = doc_ && doc_->id == id ? doc_->name : listed ? listed->name : "";
  Edited e = what != What::Ok ? notEdited(id, what) : playlistfiles::trash(*library_.fatfs(), id);
  if (e.what == What::Ok) {
    setUndo(UndoKind::Delete, id, nullptr, nullptr);  // (its .del kept from the listings' purge)
    logDeleted(id, name, msSince(t0));
    changed(id, "a delete");
    count_ = -1;  // (the view tile's count: one fewer)
    return e;
  }
  if (e.touched) slot_.drop();
  const bool again = what == What::Ok && (e.touched || e.what == What::Missing);
  logNotEdited("deleted", e, no, nullptr, again);
  if (again) changed(id, e.touched ? "a delete failed" : "a delete found no file");
  return e;
}

playlist::Undid PlaylistStore::undo(uint32_t id, bool cardHeld) {
  const uint32_t t0 = micros();
  const UndoKind kind = slot_.kind();
  const uint32_t was = slot_.id();
  // An answer before any card call keeps the record, but Changed (another mount, but not for a
  // delete; or, for a remove, another index), which drops it: after the fence or no memory the
  // toast keeps its Undo, tapped again (or Yu) once the fence lifts or memory comes back (but a
  // remove's: the fence dropped its record, fenced(), so the ask then answers Nothing). No card
  // answering: the UI's amber note replaces that toast; the card's return is a remount, which the
  // next ask answers Changed, dropping the record (but for a delete: its rename back is safe
  // whatever happened since).
  if (const char* no = refusal(cardHeld)) {
    logNotUndone(kind, was, no, was ? " (the Undo kept)" : nullptr);
    return available() ? Undid::Refused : Undid::NoStore;
  }
  const uint32_t remounts = remountsNow();
  switch (slot_.ask(id, remounts, library_.index()->buildStamp())) {
    case playlistfiles::UndoSlot::Asked::Nothing:
      if (was) {
        logOtherChange(id, kind, was);
      } else {
        logNotUndone(UndoKind::None, 0, "nothing to undo", " (no change's record)");
      }
      return Undid::Nothing;
    case playlistfiles::UndoSlot::Asked::Changed:
      logNotUndone(kind, was, playlist::undidName(Undid::Changed),
                   slot_.record().remounts != remounts ? " (the card was mounted again since)"
                                                       : " (the library was updated since: its ids are another index's)");
      slot_.drop();
      return Undid::Changed;
    case playlistfiles::UndoSlot::Asked::Go: break;
  }
  if (noCardAnswers()) {  // (list()'s rule: not asked, as the card failed)
    logNotUndone(kind, was, "the card failed", " (no card answers: the Undo kept)");
    return Undid::CardFailed;
  }
  playlist::Work* w = psramNew<playlist::Work>();
  if (!w) {
    logNotUndone(kind, was, "no memory", " (the Undo kept)");
    return Undid::NoMemory;
  }
  const uint32_t lines = slot_.record().file.oldTracks;
  uint32_t bytes = 0;
  const Undid u = playlistfiles::undoChange(*library_.fatfs(), slot_.record(), library_.catalog(), *w, &bytes);
  psramDelete(w);
  // The card was asked: the record goes, but a delete's is kept on CardFailed or Failed (its .del perhaps
  // the only copy: the listings keep it while the record names it; or a half rename back, the playlist
  // back with its .del on its chain), and Yu tries again.
  const bool kept = slot_.answered(u);
  if (u == Undid::Ok) {
    logUndone(kind, was, lines, bytes, msSince(t0));
  } else {
    logNotUndone(kind, was, playlist::undidName(u), kept ? " (the Undo kept: Yu tries again)" : nullptr);
  }
  if (u == Undid::Ok || u == Undid::CardFailed || u == Undid::Failed) {
    changed(was, "a change's Undo changed the folder");
    if (kind == UndoKind::Delete || kind == UndoKind::Made) count_ = -1;  // (a playlist back, or gone)
  }
  return u;
}

playlist::UndoKind PlaylistStore::undoKind(uint32_t* id) const {
  if (id) *id = slot_.id();
  return slot_.kind();
}

void PlaylistStore::fenced() {
  const size_t bytes = slot_.heldBytes();
  if (!bytes) return;
  const uint32_t id = slot_.id();
  slot_.drop();
  char a[16];
  Serial.printf("[playlist] the fence: the last remove's Undo (%08lx, %s B) given back\n", static_cast<unsigned long>(id),
                queueview::grouped(static_cast<uint32_t>(bytes), a, sizeof(a)));
}

void PlaylistStore::setUndo(UndoKind kind, uint32_t id, const playlistfiles::AddUndo* file, const char* oldName) {
  playlistfiles::Undo u;
  u.kind = kind;
  u.id = id;
  u.remounts = remountsNow();
  if (file) u.file = *file;
  if (oldName) playlistname::trimmed(oldName, u.name, sizeof(u.name));
  slot_.set(u);
}

void PlaylistStore::setMadeUndo(uint32_t id, uint32_t header, uint32_t bytes, uint32_t seq, uint32_t tracks) {
  // The file as made: unmake() trashes it only while it is (its size, its header's length, seq and count).
  playlistfiles::AddUndo file;
  file.id = id;
  file.newHeader = header;
  file.newBytes = bytes;
  file.newSeq = seq;
  file.newTracks = tracks;
  setUndo(UndoKind::Made, id, &file, nullptr);
}

void PlaylistStore::editCommand(const char* a, bool held) {
  const char form = a[0];
  // The id: the 8 characters after the form's letter.
  char hex[9] = "";
  uint32_t id = 0;
  if (std::strlen(a) >= 9) {
    std::memcpy(hex, a + 1, 8);
    hex[8] = 0;
  }
  if (!hexId(hex, &id)) {
    Serial.printf("[playlist] Y%c<8 hex>: a playlist's id (Y lists them); Y? lists the forms\n", form);
    return;
  }
  const char* rest = a + 9;  // (Yd: nothing; exactly 9 characters, command()'s rule)
  while (*rest == ' ') ++rest;
  // Yx and Ym: the held doc if it is that playlist's, else one read for the call (open() gives back
  // any other: news, so the shown page reads again), and the rows ticked over its shown ones.
  BitSet ticks(psramAlloc, psramFree);
  bool opened = false, up = false;
  if (form == 'x' || form == 'm') {
    if (!doc_ || doc_->id != id) {
      const bool another = doc_ != nullptr;
      if (open(id, held) != playlist::Opened::Ok) {  // (its line)
        if (another) news_ = true;
        return;
      }
      opened = true;
    }
    uint32_t bad = 0;
    const char* end = ticks.resize(doc_->shown) ? tickRows(rest, ticks, doc_->shown, &bad) : nullptr;
    if (end && form == 'm') {
      while (*end == ' ') ++end;
      up = *end == 'u';
      end = *end == 'u' || *end == 'd' ? end + 1 : nullptr;
    }
    if (end) {
      while (*end == ' ') ++end;
      if (*end) end = nullptr;
    }
    if (!end) {
      if (ticks.size() != doc_->shown) {
        Serial.println("[playlist] no memory for the rows");
      } else if (bad) {
        Serial.printf("[playlist] Y%c: row %lu past %08lx's %lu\n", form, static_cast<unsigned long>(bad),
                      static_cast<unsigned long>(id), static_cast<unsigned long>(doc_->shown));
      } else {
        Serial.printf("[playlist] Y%c<8 hex> <rows>%s: rows 1-based, as its page numbers them (3, 3-7, 1,4,9)\n",
                      form, form == 'm' ? " u|d" : "");
      }
      if (opened) changed(id, "the console's edit");
      return;
    }
  }
  const Edited e = form == 'd'   ? erase(id, held)
                   : form == 'r' ? rename(id, rest, held)
                   : form == 'x' ? remove(id, ticks, held)
                                 : move(id, ticks, up, held);
  // The doc closed after (a delete's own changed() did): a shown page of it reads again, its editor
  // reconciled (a rename keeps its ticks, its header's new name drawn; a move keeps the seq and the
  // counts but not the rows' order: they are cleared).
  if (opened || e.what == What::Ok || e.touched) changed(id, "the console's edit");
}
