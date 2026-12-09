// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// Host tests for the Queue screen's portable pieces (QueueView): the
// "12 up next · 49 min" summary from learned track lengths, the mark on
// what a Library add put in the queue, the failed-track ring, when an
// Undo toast goes because the undo went from under it (UndoWatch: a
// toggle, qu, Auto DJ's pick), and the texts of the queue's cap. (The
// shuffle's loop moved to lib/core/Shuffle.h: test_queue.)
// Run: pio test -e native
#include <unity.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

#include "QueueModel.h"
#include "QueueView.h"

using namespace queueview;

void setUp() {}
void tearDown() {}

namespace {

void fill(QueueModel& q, uint32_t n, int32_t current) {
  std::vector<uint32_t> ids(n);
  for (uint32_t i = 0; i < n; ++i) ids[i] = i;
  q.assign(ids.data(), n, current);
}

uint32_t builtinHint(void*, uint32_t id) { return id >= 0x80000000u ? 60000 : 0; }

}  // namespace

void test_durations_are_learned_per_track() {
  DurationBook b;
  TEST_ASSERT_TRUE(b.reset(10));
  TEST_ASSERT_EQUAL_UINT32(0, b.seconds(3));
  const uint32_t v = b.version();
  b.note(3, 200400);  // 3:20.4
  TEST_ASSERT_EQUAL_UINT32(200, b.seconds(3));
  TEST_ASSERT_NOT_EQUAL(v, b.version());
  const uint32_t v2 = b.version();
  b.note(3, 200100);  // the same second: nothing changed
  TEST_ASSERT_EQUAL_UINT32(v2, b.version());
  b.note(99, 1000);   // outside the book: ignored
  TEST_ASSERT_EQUAL_UINT32(0, b.seconds(99));
  b.note(4, 100 * 3600 * 1000u);  // capped
  TEST_ASSERT_EQUAL_UINT32(65535, b.seconds(4));
  TEST_ASSERT_TRUE(b.reset(5));   // a rebuilt library: all unknown again
  TEST_ASSERT_EQUAL_UINT32(0, b.seconds(3));
}

void test_up_next_time_adds_what_is_known() {
  QueueModel q;
  fill(q, 6, 1);  // entries 2..5 are up next
  DurationBook b;
  b.reset(6);
  b.note(1, 999000);  // the current one: not counted
  b.note(2, 180000);
  b.note(4, 240000);
  Time t = upNextTime(q, b, nullptr, nullptr);
  TEST_ASSERT_EQUAL_UINT32(420, t.knownS);
  TEST_ASSERT_EQUAL_UINT32(2, t.unknown);
  // The built-in tracks' hints count as known.
  QueueModel r;
  const uint32_t ids[] = {0, 0x80000000u, 0x80000001u};
  r.assign(ids, 3, 0);
  t = upNextTime(r, b, builtinHint, nullptr);
  TEST_ASSERT_EQUAL_UINT32(120, t.knownS);
  TEST_ASSERT_EQUAL_UINT32(0, t.unknown);
}

void test_summary_texts() {
  char buf[64];
  Time t;
  t.knownS = 49 * 60 - 30;
  TEST_ASSERT_EQUAL_STRING("12 up next \xC2\xB7 49 min", summary(12, t, 0, 16, buf, sizeof(buf)));
  TEST_ASSERT_EQUAL_STRING("4 of 16 \xC2\xB7 12 up next \xC2\xB7 49 min", summary(12, t, 4, 16, buf, sizeof(buf)));
  t.unknown = 3;
  TEST_ASSERT_EQUAL_STRING("12 up next \xC2\xB7 49+ min", summary(12, t, 0, 16, buf, sizeof(buf)));
  t = Time{};
  t.unknown = 12;
  TEST_ASSERT_EQUAL_STRING("12 up next", summary(12, t, 0, 16, buf, sizeof(buf)));
  t.knownS = 20;
  t.unknown = 0;
  TEST_ASSERT_EQUAL_STRING("1 up next \xC2\xB7 1 min", summary(1, t, 0, 2, buf, sizeof(buf)));
  t.knownS = 125 * 60;
  TEST_ASSERT_EQUAL_STRING("30 up next \xC2\xB7 2 h 5 min", summary(30, t, 0, 31, buf, sizeof(buf)));
  TEST_ASSERT_EQUAL_STRING("Nothing up next", summary(0, t, 0, 1, buf, sizeof(buf)));
  // Without the count (the header's form when the long one is too wide):
  // the position stays.
  t = Time{};
  t.knownS = 49 * 60 - 30;
  TEST_ASSERT_EQUAL_STRING("4 of 16 \xC2\xB7 49 min", summary(12, t, 4, 16, buf, sizeof(buf), false));
  t.unknown = 2;
  TEST_ASSERT_EQUAL_STRING("4 of 16 \xC2\xB7 49+ min", summary(12, t, 4, 16, buf, sizeof(buf), false));
  t = Time{};
  TEST_ASSERT_EQUAL_STRING("4 of 16", summary(12, t, 4, 16, buf, sizeof(buf), false));
  t.knownS = 600;
  TEST_ASSERT_EQUAL_STRING("16 of 16", summary(0, t, 16, 16, buf, sizeof(buf), false));
  // A small buffer is cut, never overrun.
  char tiny[8];
  summary(12, t, 4, 16, tiny, sizeof(tiny));
  TEST_ASSERT_EQUAL_size_t(7, strlen(tiny));
  summary(12, t, 1234, 5678, tiny, sizeof(tiny), false);
  TEST_ASSERT_EQUAL_size_t(7, strlen(tiny));
}

// Play next and + Queue from the Library: the next visit finds and
// highlights everything added since the last one.
void test_added_mark_finds_what_was_added() {
  QueueModel q;
  fill(q, 5, 1);
  AddedMark m;
  TEST_ASSERT_FALSE(m.pending());
  TEST_ASSERT_EQUAL_UINT32(AddedMark::kNone, m.firstPosition(q));
  // + Queue: two at the end.
  const uint32_t two[] = {10, 11};
  const uint32_t endAt = q.size();
  q.append(two, 2);
  m.noteAdded(q.keyAt(endAt));
  // Play next: one right after the current entry.
  const uint32_t one[] = {12};
  q.insertNext(one, 1);
  m.noteAdded(q.keyAt(2));
  TEST_ASSERT_TRUE(m.pending());
  TEST_ASSERT_EQUAL_UINT32(2, m.firstPosition(q));  // the Play next one comes first now
  int marked = 0;
  for (uint32_t p = 0; p < q.size(); ++p) marked += m.marks(q.keyAt(p)) ? 1 : 0;
  TEST_ASSERT_EQUAL_INT(3, marked);
  TEST_ASSERT_FALSE(m.marks(q.keyAt(0)));
  // Undone and removed: nothing to show.
  const uint32_t at[] = {2, 6, 7};
  q.remove(at, 3);
  TEST_ASSERT_EQUAL_UINT32(AddedMark::kNone, m.firstPosition(q));
  m.clear();
  TEST_ASSERT_FALSE(m.pending());
}

// A ring of N keys: a key once, the oldest goes, kNone never; cleared, it
// starts again from empty. FailedKeys holds 16; a larger one the same way.
template <int N>
void ringOf() {
  KeyRing<N> r;
  r.add(5);
  r.add(5);
  TEST_ASSERT_EQUAL_INT(1, r.count());
  TEST_ASSERT_TRUE(r.has(5));
  for (uint32_t k = 100; k < 100 + N; ++k) r.add(k);
  TEST_ASSERT_EQUAL_INT(N, r.count());
  TEST_ASSERT_FALSE(r.has(5));  // the oldest went
  TEST_ASSERT_TRUE(r.has(100));
  TEST_ASSERT_TRUE(r.has(100 + N - 1));
  r.add(100);  // there already: the ring doesn't move
  TEST_ASSERT_TRUE(r.has(100));
  r.add(QueueModel::kNone);
  TEST_ASSERT_FALSE(r.has(QueueModel::kNone));
  // Cleared part way round: empty, then filled from its start again.
  r.add(1000);
  r.clear();
  TEST_ASSERT_EQUAL_INT(0, r.count());
  TEST_ASSERT_FALSE(r.has(1000));
  for (uint32_t k = 2000; k < 2000 + N + 1; ++k) {
    r.add(k);
    TEST_ASSERT_TRUE(r.has(k));
  }
  TEST_ASSERT_EQUAL_INT(N, r.count());
  TEST_ASSERT_FALSE(r.has(2000));
  TEST_ASSERT_TRUE(r.has(2001));
}

void test_failed_keys_ring() {
  TEST_ASSERT_EQUAL_INT(16, FailedKeys::kSize);
  ringOf<FailedKeys::kSize>();
  ringOf<64>();
  ringOf<1>();
}

// Ui's pass, as Ui::loop makes it: the mode, an Undo toast up, the undo.
static UndoWatch::Gone pass(UndoWatch& w, const QueueModel& q, bool undoToast) {
  return w.pass(q.shuffled(), undoToast, q.undoable());
}

// A shuffle toggle drops the undo a toast offers (docs/QUEUE-MODES.md
// 2.6): the toast goes, "a shuffle toggle took the undo".
void test_undo_watch_a_toggle_takes_the_undo() {
  QueueModel q;
  fill(q, 5, 1);
  UndoWatch w;
  TEST_ASSERT_EQUAL(UndoWatch::Gone::Stays, pass(w, q, false));
  const uint32_t one[] = {12};
  TEST_ASSERT_TRUE(q.insertNext(one, 1));  // Play next, its toast with Undo
  TEST_ASSERT_EQUAL(UndoWatch::Gone::Stays, pass(w, q, true));
  TEST_ASSERT_FALSE(w.modeChanged());
  TEST_ASSERT_TRUE(q.setShuffled(true));
  TEST_ASSERT_EQUAL(QueueModel::Edit::None, q.undoable());
  TEST_ASSERT_EQUAL(UndoWatch::Gone::Toggle, pass(w, q, true));
  TEST_ASSERT_TRUE(w.modeChanged());  // (no badge flash)
  // The toast gone, the next pass sees no change.
  TEST_ASSERT_EQUAL(UndoWatch::Gone::Stays, pass(w, q, false));
  TEST_ASSERT_FALSE(w.modeChanged());
  // A toggle with no Undo toast up: nothing to take away.
  TEST_ASSERT_TRUE(q.setShuffled(false));
  TEST_ASSERT_EQUAL(UndoWatch::Gone::Stays, pass(w, q, false));
  TEST_ASSERT_TRUE(w.modeChanged());
}

// The review's case: shuffle off, an empty queue, Shuffle all (the mode
// set inside the Play: its toast stays), then the console's qu within the
// toast's 4 s. The undo puts the mode back, a change of mode that is no
// toggle: the toast goes, "undone from the console".
void test_undo_watch_qu_of_shuffle_all_is_no_toggle() {
  QueueModel q;
  UndoWatch w;
  TEST_ASSERT_EQUAL(UndoWatch::Gone::Stays, pass(w, q, false));
  const uint32_t ids[] = {0, 1, 2, 3, 4, 5, 6, 7};
  TEST_ASSERT_TRUE(q.replace(ids, 8, QueueModel::kAnyStart, /*shuffled=*/true));
  TEST_ASSERT_TRUE(q.shuffled());
  // "Shuffling 8 tracks" with Undo: the mode changed, the undo is there.
  TEST_ASSERT_EQUAL(UndoWatch::Gone::Stays, pass(w, q, true));
  TEST_ASSERT_TRUE(w.modeChanged());
  // qu.
  TEST_ASSERT_TRUE(q.undo());
  w.undone();
  TEST_ASSERT_FALSE(q.shuffled());
  TEST_ASSERT_EQUAL(QueueModel::Edit::None, q.undoable());
  TEST_ASSERT_EQUAL(UndoWatch::Gone::Undone, pass(w, q, true));
  TEST_ASSERT_TRUE(w.modeChanged());
  TEST_ASSERT_EQUAL(UndoWatch::Gone::Stays, pass(w, q, false));
}

// qu of an edit that kept the mode (Play next) takes its toast away too;
// the toast's own Undo replaces it ("Undone", no Undo), and qu's word is
// told once: a later toast's undo taken by a toggle reads as a toggle.
void test_undo_watch_qu_of_any_edit() {
  QueueModel q;
  fill(q, 5, 1);
  UndoWatch w;
  const uint32_t one[] = {12};
  TEST_ASSERT_TRUE(q.insertNext(one, 1));
  TEST_ASSERT_EQUAL(UndoWatch::Gone::Stays, pass(w, q, true));
  TEST_ASSERT_TRUE(q.undo());
  w.undone();
  TEST_ASSERT_EQUAL(UndoWatch::Gone::Undone, pass(w, q, true));
  TEST_ASSERT_FALSE(w.modeChanged());
  // qu with no Undo toast up (it had gone): nothing to do, and the word goes.
  TEST_ASSERT_TRUE(q.insertNext(one, 1));
  TEST_ASSERT_TRUE(q.undo());
  w.undone();
  TEST_ASSERT_EQUAL(UndoWatch::Gone::Stays, pass(w, q, false));
  TEST_ASSERT_TRUE(q.insertNext(one, 1));
  TEST_ASSERT_EQUAL(UndoWatch::Gone::Stays, pass(w, q, true));
  TEST_ASSERT_TRUE(q.setShuffled(true));
  TEST_ASSERT_EQUAL(UndoWatch::Gone::Toggle, pass(w, q, true));
  // An undo that is still there keeps its toast, whatever was said.
  TEST_ASSERT_TRUE(q.insertNext(one, 1));
  w.undone();
  TEST_ASSERT_EQUAL(UndoWatch::Gone::Stays, pass(w, q, true));
}

// Auto DJ's pick (QueueModel::appendQuiet()) can drop the undo a toast
// offers: at a full queue it pushes out the oldest played entry, and the
// undo goes with it. The glue tells the watch (dropped(): undoable() was an
// edit before the pick and None after): the toast goes, "Auto DJ's pick
// took the undo". Not told, the toast stays (an undo gone for no known
// reason, as before); a pick mirrored into the undo keeps its toast,
// whatever was said, and the word is told once.
void test_undo_watch_auto_dj_s_pick_drops_the_undo() {
  QueueModel q;
  fill(q, QueueModel::kMaxEntries, 100);  // 100 played
  UndoWatch w;
  TEST_ASSERT_EQUAL(UndoWatch::Gone::Stays, pass(w, q, false));
  const uint32_t pos[] = {200};
  TEST_ASSERT_TRUE(q.moveNext(pos, 1));  // Play next, its toast with Undo
  TEST_ASSERT_EQUAL(UndoWatch::Gone::Stays, pass(w, q, true));
  TEST_ASSERT_TRUE(q.undoable() != QueueModel::Edit::None);
  TEST_ASSERT_TRUE(q.appendQuiet(7));
  TEST_ASSERT_EQUAL(QueueModel::kMaxEntries, q.size());
  TEST_ASSERT_EQUAL(QueueModel::Edit::None, q.undoable());
  TEST_ASSERT_EQUAL(UndoWatch::Gone::Stays, pass(w, q, true));  // not told
  w.dropped();
  TEST_ASSERT_EQUAL(UndoWatch::Gone::Dropped, pass(w, q, true));
  TEST_ASSERT_FALSE(w.modeChanged());
  TEST_ASSERT_EQUAL(UndoWatch::Gone::Stays, pass(w, q, false));
  // qu and a drop told in one pass: qu's.
  TEST_ASSERT_TRUE(q.moveNext(pos, 1));
  TEST_ASSERT_TRUE(q.undo());
  w.undone();
  w.dropped();
  TEST_ASSERT_EQUAL(UndoWatch::Gone::Undone, pass(w, q, true));
  // Room in the queue: the pick mirrored into the undo, which stays.
  QueueModel r;
  fill(r, 5, 1);
  const uint32_t one[] = {12};
  TEST_ASSERT_TRUE(r.insertNext(one, 1));
  TEST_ASSERT_TRUE(r.appendQuiet(8));
  TEST_ASSERT_TRUE(r.undoable() != QueueModel::Edit::None);
  w.dropped();
  TEST_ASSERT_EQUAL(UndoWatch::Gone::Stays, pass(w, r, true));
  TEST_ASSERT_TRUE(r.setShuffled(true));
  TEST_ASSERT_EQUAL(UndoWatch::Gone::Toggle, pass(w, r, true));  // (the word went)
}

// The queue's cap (QueueModel::kMaxEntries, docs/QUEUE-MODES.md 15): its
// counts grouped by thousands, and the toast of what it cut short.
void test_capped_texts() {
  char b[96];
  TEST_ASSERT_EQUAL_STRING("0", grouped(0, b, sizeof(b)));
  TEST_ASSERT_EQUAL_STRING("999", grouped(999, b, sizeof(b)));
  TEST_ASSERT_EQUAL_STRING("1,000", grouped(1000, b, sizeof(b)));
  TEST_ASSERT_EQUAL_STRING("19,412", grouped(19412, b, sizeof(b)));
  TEST_ASSERT_EQUAL_STRING("100,000", grouped(100000, b, sizeof(b)));
  TEST_ASSERT_EQUAL_STRING("4,294,967,295", grouped(4294967295u, b, sizeof(b)));
  char small[4];
  TEST_ASSERT_EQUAL_STRING("1,0", grouped(1000, small, sizeof(small)));  // cut, never past the buffer
  TEST_ASSERT_EQUAL_STRING("Shuffling 5,000 of 19,412: the queue holds 5,000 tracks",
                           cappedText(Capped::Shuffle, 5000, 19412, b, sizeof(b)));
  TEST_ASSERT_EQUAL_STRING("Playing 5,000 of 6,021: the queue holds 5,000 tracks",
                           cappedText(Capped::Play, 5000, 6021, b, sizeof(b)));
  TEST_ASSERT_EQUAL_STRING("Added 37 of 300: the queue holds 5,000 tracks",
                           cappedText(Capped::Add, 37, 300, b, sizeof(b)));
  TEST_ASSERT_EQUAL_STRING("10 of 12 play next: the queue holds 5,000 tracks",
                           cappedText(Capped::Next, 10, 12, b, sizeof(b)));
  char tiny[12];
  TEST_ASSERT_EQUAL_STRING("Added 37 of", cappedText(Capped::Add, 37, 300, tiny, sizeof(tiny)));
}

// An add that pushed out what played to make room (docs/QUEUE-MODES.md
// 15.8): the add's what, then how many played tracks made way; cut short by
// the cap as well, the cap's counts in the what.
void test_pushed_texts() {
  char b[96];
  TEST_ASSERT_EQUAL_STRING("Plays next: 1 played track made way", pushedText(Capped::Next, 1, 1, 1, b, sizeof(b)));
  TEST_ASSERT_EQUAL_STRING("Added: 3 played tracks made way", pushedText(Capped::Add, 1, 1, 3, b, sizeof(b)));
  TEST_ASSERT_EQUAL_STRING("Added 12 tracks: 12 played tracks made way",
                           pushedText(Capped::Add, 12, 12, 12, b, sizeof(b)));
  TEST_ASSERT_EQUAL_STRING("12 tracks play next: 5 played tracks made way",
                           pushedText(Capped::Next, 12, 12, 5, b, sizeof(b)));
  TEST_ASSERT_EQUAL_STRING("Added 37 of 300: 37 played tracks made way",
                           pushedText(Capped::Add, 37, 300, 37, b, sizeof(b)));
  TEST_ASSERT_EQUAL_STRING("4,999 of 6,021 play next: 4,999 played tracks made way",
                           pushedText(Capped::Next, 4999, 6021, 4999, b, sizeof(b)));
  char tiny[12];
  TEST_ASSERT_EQUAL_STRING("Added 12 tr", pushedText(Capped::Add, 12, 12, 12, tiny, sizeof(tiny)));
  char edge[20];  // the what fits, the line is cut, never past the buffer
  TEST_ASSERT_EQUAL_STRING("Added 12 tracks: 12", pushedText(Capped::Add, 12, 12, 12, edge, sizeof(edge)));
}

// An add the full queue refuses changes nothing: its note keeps the Undo
// (and the View) of the toast it covers, so the Play all that filled the
// queue can still be undone from the screen (QUEUE-MODES.md 15.5).
void test_a_refusal_keeps_the_last_undo() {
  std::vector<uint32_t> all(6000);
  for (uint32_t i = 0; i < all.size(); ++i) all[i] = i;
  QueueModel q;
  TEST_ASSERT_TRUE(q.replace(all.data(), static_cast<uint32_t>(all.size()), QueueModel::kAnyStart, false));
  TEST_ASSERT_EQUAL_UINT32(0, q.room());
  const uint32_t one = 7;
  TEST_ASSERT_FALSE(q.insertNext(&one, 1));  // refused: nothing changes
  TEST_ASSERT_TRUE(q.undoable() == QueueModel::Edit::Replace);
  // Over "Playing 5,000 of 6,000" (Undo): the note keeps its Undo.
  ToastButtons k = keptByRefusal(true, true, false, QueueModel::kNone, q.undoable());
  TEST_ASSERT_TRUE(k.undo);
  TEST_ASSERT_EQUAL_UINT32(QueueModel::kNone, k.viewKey);
  // Over an add's toast (Undo, View): both.
  k = keptByRefusal(true, true, true, 42, q.undoable());
  TEST_ASSERT_TRUE(k.undo);
  TEST_ASSERT_EQUAL_UINT32(42, k.viewKey);
  // No toast up (it went, and its undo with it), or one without buttons:
  // a plain note.
  k = keptByRefusal(false, true, true, 42, q.undoable());
  TEST_ASSERT_FALSE(k.undo);
  TEST_ASSERT_EQUAL_UINT32(QueueModel::kNone, k.viewKey);
  k = keptByRefusal(true, false, false, 42, q.undoable());
  TEST_ASSERT_FALSE(k.undo);
  TEST_ASSERT_EQUAL_UINT32(QueueModel::kNone, k.viewKey);
  // Nothing left to undo (undone since): no Undo.
  TEST_ASSERT_TRUE(q.undo());
  k = keptByRefusal(true, true, false, QueueModel::kNone, q.undoable());
  TEST_ASSERT_FALSE(k.undo);
}

// One toast offers the queue's Undo or a playlist add's (ui/Overlays'
// Toast), told apart by a bit of its look byte: the queue's sites (its
// undo dropped or watched) see only the queue's; Auto DJ's news waits for
// either; the playlist glyph's and the two lines' bits change nothing.
void test_toast_undo_owner() {
  constexpr uint8_t kPlaylistUndo = 4;
  for (uint8_t look = 0; look < 8; ++look) {
    const ToastUndo none = toastUndo(false, look, kPlaylistUndo);
    TEST_ASSERT_FALSE(none.queue);
    TEST_ASSERT_FALSE(none.any);
    TEST_ASSERT_FALSE(none.playlist);
  }
  const uint8_t queueLooks[] = {0, 1 | 2};  // the queue's toast; a playlist's look without the bit
  for (uint8_t look : queueLooks) {
    const ToastUndo q = toastUndo(true, look, kPlaylistUndo);
    TEST_ASSERT_TRUE(q.queue);
    TEST_ASSERT_TRUE(q.any);
    TEST_ASSERT_FALSE(q.playlist);
  }
  const uint8_t playlistLooks[] = {4, 4 | 1 | 2};
  for (uint8_t look : playlistLooks) {
    const ToastUndo pl = toastUndo(true, look, kPlaylistUndo);
    TEST_ASSERT_FALSE(pl.queue);
    TEST_ASSERT_TRUE(pl.any);
    TEST_ASSERT_TRUE(pl.playlist);
  }
}

// Auto DJ's appends (the engine design's 2.14) aren't the listener's add:
// after a + Queue they have higher keys, yet neither the highlight nor the
// scroll-to takes them; with only its appends left, nothing shows.
void test_added_mark_leaves_auto_dj_s_appends() {
  QueueModel q;
  fill(q, 4, 1);
  AddedMark m;
  const uint32_t two[] = {10, 11};
  const uint32_t at = q.size();
  q.append(two, 2);
  m.noteAdded(q.keyAt(at));
  // Auto DJ appends two after them (its DJ marks: their keys).
  TEST_ASSERT_TRUE(q.appendQuiet(20));
  TEST_ASSERT_TRUE(q.appendQuiet(21));
  const uint32_t djKeys[2] = {q.keyAt(q.size() - 2), q.keyAt(q.size() - 1)};
  AddedMark::Quiet quiet;
  quiet.ctx = djKeys;
  quiet.has = [](uint32_t key, const void* ctx) {
    const uint32_t* k = static_cast<const uint32_t*>(ctx);
    return key == k[0] || key == k[1];
  };
  int marked = 0, markedQuiet = 0;
  for (uint32_t p = 0; p < q.size(); ++p) {
    marked += m.marks(q.keyAt(p)) ? 1 : 0;
    markedQuiet += m.marks(q.keyAt(p), quiet) ? 1 : 0;
  }
  TEST_ASSERT_EQUAL_INT(4, marked);       // (keys alone: every key since the add's)
  TEST_ASSERT_EQUAL_INT(2, markedQuiet);  // the listener's two
  TEST_ASSERT_FALSE(m.marks(djKeys[0], quiet));
  TEST_ASSERT_EQUAL_UINT32(at, m.firstPosition(q, quiet));
  // The listener's two removed: only Auto DJ's are left above the add's
  // key, and there is nothing to show.
  const uint32_t mine[] = {at, at + 1};
  q.remove(mine, 2);
  TEST_ASSERT_EQUAL_UINT32(at, m.firstPosition(q));  // (keys alone: Auto DJ's first)
  TEST_ASSERT_EQUAL_UINT32(AddedMark::kNone, m.firstPosition(q, quiet));
  TEST_ASSERT_FALSE(AddedMark::Quiet().of(djKeys[0]));
}

// The Queue tab's badge: up next growing flashes it, unless the growth is
// Auto DJ's own append (one a track: it would flash every track), a change
// of mode, or no change of the queue's content at all.
void test_the_badge_and_auto_dj_s_appends() {
  TEST_ASSERT_TRUE(badgeFlashes(0, 3, true, false, 0));    // a Library add
  TEST_ASSERT_FALSE(badgeFlashes(0, 1, true, false, 1));   // Auto DJ's pick
  TEST_ASSERT_FALSE(badgeFlashes(3, 4, true, false, 1));
  TEST_ASSERT_TRUE(badgeFlashes(0, 2, true, false, 1));    // the listener's add in the same pass
  TEST_ASSERT_FALSE(badgeFlashes(0, 2, true, false, 2));
  TEST_ASSERT_FALSE(badgeFlashes(0, 5, true, true, 0));    // a shuffle toggle
  TEST_ASSERT_FALSE(badgeFlashes(0, 5, false, false, 0));  // no content change (a skip back)
  TEST_ASSERT_FALSE(badgeFlashes(5, 4, true, false, 0));   // fewer
  TEST_ASSERT_FALSE(badgeFlashes(5, 5, true, false, 0));
  TEST_ASSERT_FALSE(badgeFlashes(1, 1, true, false, 1));   // its pick while the one before played out
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_capped_texts);
  RUN_TEST(test_pushed_texts);
  RUN_TEST(test_a_refusal_keeps_the_last_undo);
  RUN_TEST(test_toast_undo_owner);
  RUN_TEST(test_durations_are_learned_per_track);
  RUN_TEST(test_up_next_time_adds_what_is_known);
  RUN_TEST(test_summary_texts);
  RUN_TEST(test_added_mark_finds_what_was_added);
  RUN_TEST(test_failed_keys_ring);
  RUN_TEST(test_undo_watch_a_toggle_takes_the_undo);
  RUN_TEST(test_undo_watch_qu_of_shuffle_all_is_no_toggle);
  RUN_TEST(test_undo_watch_qu_of_any_edit);
  RUN_TEST(test_undo_watch_auto_dj_s_pick_drops_the_undo);
  RUN_TEST(test_added_mark_leaves_auto_dj_s_appends);
  RUN_TEST(test_the_badge_and_auto_dj_s_appends);
  return UNITY_END();
}
