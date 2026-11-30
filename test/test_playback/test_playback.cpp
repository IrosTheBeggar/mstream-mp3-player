// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// Host unit tests for PlaybackController. Run: pio test -e native
#include <unity.h>

#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

#include "AutoDjTrigger.h"
#include "HeadsetKeys.h"
#include "LibraryIndex.h"
#include "PlaybackController.h"
#include "QueueModel.h"
#include "QueueView.h"
#include "TrackCatalog.h"
#include "TrackSeek.h"
#include "hal/IAudioBackend.h"

namespace {
class FakeAudioBackend : public IAudioBackend {
public:
  std::string lastPath;
  int playCount = 0;
  bool playing = false;
  bool paused = false;
  bool finishedFlag = false;
  bool failedFlag = false;
  bool failEverything = false;  // every track played from now on fails
  std::string failPath;         // ... or this one file alone (one that really can't play)
  RateRefusal refusal;          // why it failed, when its rate was why
  std::string failureText;      // ... or its own few words for the note ("": none)
  std::string unseekable;       // the one path seekable() is false for (an .opus, say)
  int stopCount = 0;
  uint32_t lastStartMs = 0;  // where the last play() asked to start
  uint32_t lastHintMs = 0;   // the length it was handed
  uint32_t position = 0;     // what positionMs() says
  uint32_t duration = 0;
  // Starts are taken up later, as on the Core2 (its decode task): until
  // take(), positionKnown() is false and the position is the last track's.
  bool asyncStarts = false;
  bool pending = false;
  // Resume anchors (docs/SEEK.md): off, this fake has none, as the others
  // (IAudioBackend's defaults). The anchor the last play() was handed, and
  // the one resumeAnchor() gives for the held track.
  bool anchorsOn = false;
  ResumeAnchor lastAnchor;
  int anchoredPlays = 0;
  ResumeAnchor held;

  bool play(const std::string& p, const StartAt& at) override {
    if (!anchorsOn) return IAudioBackend::play(p, at);
    lastAnchor = at.anchor;
    if (at.anchor.valid()) ++anchoredPlays;
    return play(p, at.hintMs, at.ms);
  }
  bool resumeAnchor(ResumeAnchor* out) const override {
    if (!anchorsOn || !held.valid()) return false;
    *out = held;
    return true;
  }

  bool play(const std::string& p, uint32_t hintMs, uint32_t startMs) override {
    lastPath = p;
    lastStartMs = startMs;
    lastHintMs = hintMs;
    if (asyncStarts) {
      pending = true;
    } else {
      position = startMs;
    }
    ++playCount;
    playing = true;
    paused = false;
    finishedFlag = false;
    failedFlag = failEverything || p.empty() || p == failPath;  // "": an id the catalog doesn't know
    return true;
  }
  void pause() override { paused = true; }
  void resume() override { paused = false; }
  void stop() override {
    playing = false;
    paused = false;
    ++stopCount;
  }
  void loop(uint32_t) override {}
  bool isPlaying() const override { return playing && !paused; }
  uint32_t positionMs() const override { return position; }
  bool positionKnown() const override { return !pending; }
  uint32_t durationMs() const override { return duration; }
  // The pending start taken up (asyncStarts).
  void take() {
    if (!pending) return;
    pending = false;
    position = lastStartMs;
  }
  bool finished() const override { return finishedFlag; }
  // The track reaches its natural end: finished(), the position at the end
  // it got to (the one a test set, else a second in: a natural end with
  // the position still at 0:00 is an empty track, which the player takes
  // for a failure, test_an_end_at_0_00_is_a_failure).
  void finish() {
    finishedFlag = true;
    if (position == 0) position = 1000;
  }
  bool failed() const override { return failedFlag; }
  RateRefusal rateRefusal() const override { return failedFlag ? refusal : RateRefusal{}; }
  size_t failureNote(char* buf, size_t size) const override {
    snprintf(buf, size, "%s", failedFlag ? failureText.c_str() : "");
    return strlen(buf);
  }
  bool seekable(const char* path) const override { return unseekable != path; }
  // Gapless playback: the words the player sends, and joins it is told
  // were heard (advances, taken once each).
  std::vector<Next> nexts;
  std::vector<uint32_t> advances;
  void setNext(const Next& n) override { nexts.push_back(n); }
  bool takeAdvance(uint32_t* token) override {
    if (advances.empty()) return false;
    *token = advances.front();
    advances.erase(advances.begin());
    position = 0;  // the joined track's, from its start
    return true;
  }
};

// A library of up to eight tracks at the root ("/music/a.mp3" is id 0, b 1,
// c 2 ... h 7: ids are in the order the files were added), a queue of all
// of them, and the player.
// A play must wait while `hold` (the Core2's: Bluetooth is the output and
// the headphones aren't connected).
struct TestHold : PlaybackController::Hold {
  bool hold = false;
  bool holdPlay() const override { return hold; }
};

// The card the tracks are on (the Core2's: the SD wrapper's CachedDrive::cardOut()). Pulled,
// every open fails, as on the device (the backend's failEverything); put back, they work.
struct TestCard : PlaybackController::Card {
  explicit TestCard(FakeAudioBackend& audio) : audio_(audio) {}
  bool isOut = false;
  bool out() const override { return isOut; }
  void pull() {
    isOut = true;
    audio_.failEverything = true;
  }
  void putBack() {
    isOut = false;
    audio_.failEverything = false;
  }

private:
  FakeAudioBackend& audio_;
};

struct Rig {
  LibraryIndex index;
  TrackCatalog catalog{&index};
  QueueModel queue;
  FakeAudioBackend audio;
  PlaybackController player{audio, queue, catalog};

  explicit Rig(uint32_t tracks) {
    const char* files[] = {"/music/a.mp3", "/music/b.mp3", "/music/c.mp3", "/music/d.mp3",
                           "/music/e.mp3", "/music/f.mp3", "/music/g.mp3", "/music/h.mp3"};
    index.begin("/music");
    for (uint32_t i = 0; i < tracks; ++i) index.addFile(files[i]);
    index.finish();
    const uint32_t ids[] = {0, 1, 2, 3, 4, 5, 6, 7};
    queue.assign(ids, tracks, 0);
  }
};

// Rig's, its tracks with records of these lengths (0: no record, named by
// its path), which the catalog gives as its hint to the second.
struct LengthRig {
  LibraryIndex index;
  TrackCatalog catalog{&index};
  QueueModel queue;
  FakeAudioBackend audio;
  PlaybackController player{audio, queue, catalog};

  explicit LengthRig(std::initializer_list<uint32_t> lengths) {
    const char* files[] = {"/music/a.mp3", "/music/b.mp3", "/music/c.mp3", "/music/d.mp3"};
    index.begin("/music");
    uint32_t n = 0;
    for (uint32_t ms : lengths) {
      LibraryIndex::TagView tags;
      tags.durationMs = ms;
      if (ms) {
        index.addRecord(files[n], tags);
      } else {
        index.addFile(files[n]);
      }
      ++n;
    }
    index.finish();
    const uint32_t ids[] = {0, 1, 2, 3};
    queue.assign(ids, n, 0);
  }
};
}  // namespace

void setUp() {}
void tearDown() {}

void test_a_new_queue_selects_first_and_stops() {
  Rig r(2);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  TEST_ASSERT_EQUAL_INT(0, p.currentIndex());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)p.state());
}

void test_play_starts_selected_track() {
  Rig r(2);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.play(1);
  TEST_ASSERT_EQUAL_INT(1, p.currentIndex());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)p.state());
  TEST_ASSERT_EQUAL_STRING("/music/b.mp3", a.lastPath.c_str());
}

void test_toggle_play_pause_resume() {
  Rig r(2);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.togglePlayPause();  // Stopped -> Playing (track 0)
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)p.state());
  p.togglePlayPause();  // -> Paused
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)p.state());
  TEST_ASSERT_TRUE(a.paused);
  p.togglePlayPause();  // -> Playing
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)p.state());
  TEST_ASSERT_FALSE(a.paused);
}

// All (the engine's default): next and prev wrap at the queue's ends.
void test_repeat_all_wraps() {
  Rig r(2);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  TEST_ASSERT_EQUAL_INT((int)PlaybackController::Repeat::All, (int)p.repeat());
  p.play(1);
  p.next();  // wraps 1 -> 0
  TEST_ASSERT_EQUAL_INT(0, p.currentIndex());
  p.prev();  // wraps 0 -> 1
  TEST_ASSERT_EQUAL_INT(1, p.currentIndex());
  a.finish();
  p.update(0);  // the end of the last: the first, playing
  TEST_ASSERT_EQUAL_INT(0, p.currentIndex());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)p.state());
}

void test_auto_advance_when_track_finishes() {
  Rig r(2);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.play(0);
  a.finish();
  p.update(0);
  TEST_ASSERT_EQUAL_INT(1, p.currentIndex());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)p.state());
  TEST_ASSERT_EQUAL_INT(2, a.playCount);  // initial + advanced
}

void test_failed_track_is_skipped() {
  Rig r(2);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.play(0);
  a.failedFlag = true;
  p.update(0);
  TEST_ASSERT_EQUAL_INT(1, p.currentIndex());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)p.state());
  TEST_ASSERT_EQUAL_STRING("/music/b.mp3", a.lastPath.c_str());
}

// The UI's note and the Queue's "!" come from the failure record: which
// entry failed, counted once per failure.
void test_a_failure_is_recorded_with_its_entry() {
  Rig r(3);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  TEST_ASSERT_EQUAL_UINT32(0, p.lastFailure().count);
  p.play(1);
  const uint32_t key = r.queue.keyAt(1);
  a.failedFlag = true;
  p.update(0);
  TEST_ASSERT_EQUAL_UINT32(1, p.lastFailure().count);
  TEST_ASSERT_EQUAL_UINT32(1, p.lastFailure().track);
  TEST_ASSERT_EQUAL_UINT32(key, p.lastFailure().key);
  TEST_ASSERT_EQUAL_INT(2, p.currentIndex());  // skipped on
  // The next one plays: nothing new is recorded.
  p.update(0);
  TEST_ASSERT_EQUAL_UINT32(1, p.lastFailure().count);
  TEST_ASSERT_EQUAL_UINT32(0, p.lastFailure().rate.hz);  // not its rate: "can't play it"
}

// A sample rate the backend refused goes with the record, for the note's
// why ("96 kHz isn't supported", "needs the 240 MHz CPU speed"); the next
// failure for another reason clears it.
void test_a_rate_refusal_is_recorded_with_the_failure() {
  Rig r(3);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.play(0);
  a.refusal.hz = 96000;
  a.refusal.needsCpu = true;
  a.failedFlag = true;
  p.update(0);
  TEST_ASSERT_EQUAL_UINT32(1, p.lastFailure().count);
  TEST_ASSERT_EQUAL_UINT32(96000, p.lastFailure().rate.hz);
  TEST_ASSERT_TRUE(p.lastFailure().rate.needsCpu);
  a.refusal = {};
  a.failedFlag = true;
  p.update(0);
  TEST_ASSERT_EQUAL_UINT32(2, p.lastFailure().count);
  TEST_ASSERT_EQUAL_UINT32(0, p.lastFailure().rate.hz);
  TEST_ASSERT_FALSE(p.lastFailure().rate.needsCpu);
}

// The backend's own few words go with the record too ("surround Opus isn't
// supported": Now Playing's toast shows them instead of "can't play it");
// a failure without any leaves the note empty.
void test_the_backends_note_is_recorded_with_the_failure() {
  Rig r(3);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.play(0);
  a.failureText = "surround Opus isn't supported";
  a.failedFlag = true;
  p.update(0);
  TEST_ASSERT_EQUAL_UINT32(1, p.lastFailure().count);
  TEST_ASSERT_EQUAL_STRING("surround Opus isn't supported", p.lastFailure().note);
  TEST_ASSERT_EQUAL_UINT32(0, p.lastFailure().rate.hz);
  a.failureText.clear();
  a.failedFlag = true;
  p.update(0);
  TEST_ASSERT_EQUAL_UINT32(2, p.lastFailure().count);
  TEST_ASSERT_EQUAL_STRING("", p.lastFailure().note);
}

// The seek bar's knob follows the current entry, not the last play(): the
// backend is asked by the entry's path, so an entry waiting after a boot
// (no play() yet), a track joined gaplessly (no play() of its own) and the
// entry after a skip each get their own answer.
void test_seekable_is_the_current_entrys() {
  Rig r(3);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  a.unseekable = "/music/b.mp3";
  TEST_ASSERT_TRUE(p.seekable());  // stopped on a, as after a boot
  r.queue.setCurrent(1);
  TEST_ASSERT_FALSE(p.seekable());  // stopped on b: its own answer, no play() asked
  p.play(0);
  TEST_ASSERT_TRUE(p.seekable());
  const uint32_t t1 = a.nexts.back().token;  // b joins a
  a.advances.push_back(t1);
  p.update(0);
  TEST_ASSERT_EQUAL_INT(1, p.currentIndex());
  TEST_ASSERT_EQUAL_INT(1, a.playCount);  // heard, adopted: no play()
  TEST_ASSERT_FALSE(p.seekable());
  p.next();  // c
  TEST_ASSERT_TRUE(p.seekable());
  p.stop();
  p.clearQueue();
  TEST_ASSERT_FALSE(p.seekable());  // no entry
}

void test_all_tracks_failing_stops_after_one_pass() {
  Rig r(2);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  a.failEverything = true;
  p.play(0);
  p.update(0);  // track 0 failed -> try track 1
  TEST_ASSERT_EQUAL_INT(1, p.currentIndex());
  p.update(0);  // track 1 failed too: nothing in the queue plays
  TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)p.state());
  TEST_ASSERT_EQUAL_INT(2, a.playCount);
  p.update(0);  // and it stays stopped
  TEST_ASSERT_EQUAL_INT(2, a.playCount);
}

void test_a_finished_track_resets_the_failure_count() {
  Rig r(3);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.play(0);
  a.failedFlag = true;
  p.update(0);  // 0 failed -> 1
  a.finish();
  p.update(0);  // 1 played through -> 2
  TEST_ASSERT_EQUAL_INT(2, p.currentIndex());
  a.failedFlag = true;
  p.update(0);  // 2 failed -> 0: one failure since the last good track, keep going
  a.failedFlag = true;
  p.update(0);  // 0 failed -> 1
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)p.state());
  TEST_ASSERT_EQUAL_INT(1, p.currentIndex());
}

void test_user_skip_resets_the_failure_count() {
  Rig r(2);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  a.failEverything = true;
  p.play(0);
  p.update(0);  // 0 failed -> 1 (one failure)
  p.next();     // the user skips: counting starts over
  p.update(0);  // 0 failed -> 1
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)p.state());
}

void test_cue_while_stopped_only_moves() {
  Rig r(3);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.cueNext();
  TEST_ASSERT_EQUAL_INT(1, p.currentIndex());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)p.state());
  p.cuePrev();
  p.cuePrev();  // wraps 0 -> 2
  TEST_ASSERT_EQUAL_INT(2, p.currentIndex());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)p.state());
  TEST_ASSERT_EQUAL_INT(0, a.playCount);
  p.togglePlayPause();  // play starts the cued track
  TEST_ASSERT_EQUAL_STRING("/music/c.mp3", a.lastPath.c_str());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)p.state());
}

void test_cue_while_paused_stays_paused_and_play_starts_it() {
  Rig r(3);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.play(0);
  p.togglePlayPause();  // paused in track 0
  p.cueNext();
  p.cueNext();
  TEST_ASSERT_EQUAL_INT(2, p.currentIndex());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)p.state());
  TEST_ASSERT_EQUAL_INT(1, a.playCount);  // nothing started
  TEST_ASSERT_FALSE(a.playing);           // the paused track was dropped
  p.update(0);                            // nothing advances while paused
  TEST_ASSERT_EQUAL_INT(2, p.currentIndex());
  p.togglePlayPause();  // not a resume of track 0: the cued track from its start
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)p.state());
  TEST_ASSERT_EQUAL_STRING("/music/c.mp3", a.lastPath.c_str());
  TEST_ASSERT_EQUAL_INT(2, a.playCount);
  p.togglePlayPause();  // an ordinary pause and resume again
  p.togglePlayPause();
  TEST_ASSERT_EQUAL_INT(2, a.playCount);
  TEST_ASSERT_FALSE(a.paused);
}

// What a play/pause would do now (playStartsEntry(): the firmware's note
// behind the library update's fence): start an entry when stopped or on a
// cued one; pause or resume the track the backend holds otherwise.
void test_play_starts_entry_says_what_a_play_would_do() {
  Rig r(3);
  PlaybackController& p = r.player;
  TEST_ASSERT_TRUE(p.playStartsEntry());  // stopped: a play starts entry 0
  p.play(0);
  TEST_ASSERT_FALSE(p.playStartsEntry());  // playing: a pause
  p.togglePlayPause();
  TEST_ASSERT_FALSE(p.playStartsEntry());  // paused, held: a resume
  p.cueNext();
  TEST_ASSERT_TRUE(p.playStartsEntry());  // cued at 0:00: a start
  p.togglePlayPause();
  TEST_ASSERT_FALSE(p.playStartsEntry());  // playing it
}

void test_cue_while_playing_skips() {
  Rig r(3);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.play(1);
  p.cueNext();
  TEST_ASSERT_EQUAL_INT(2, p.currentIndex());
  TEST_ASSERT_EQUAL_STRING("/music/c.mp3", a.lastPath.c_str());
  p.cuePrev();
  TEST_ASSERT_EQUAL_STRING("/music/b.mp3", a.lastPath.c_str());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)p.state());
}

void test_next_after_a_cue_while_paused_plays() {
  Rig r(3);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.play(0);
  p.togglePlayPause();
  p.cueNext();  // paused on track 1, not started
  p.next();     // the Core2's own button: skips and plays, as before
  TEST_ASSERT_EQUAL_INT(2, p.currentIndex());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)p.state());
  p.togglePlayPause();  // then pause and resume are ordinary
  p.togglePlayPause();
  TEST_ASSERT_EQUAL_INT(2, a.playCount);
}

void test_cue_on_an_empty_queue_does_nothing() {
  Rig r(0);
  PlaybackController& p = r.player;
  p.cueNext();
  p.cuePrev();
  TEST_ASSERT_EQUAL_INT(-1, p.currentIndex());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)p.state());
}

// ---- the queue's edits and playback ----

void test_play_now_replaces_the_queue_and_plays_from_start() {
  Rig r(3);
  const uint32_t album[] = {2, 0, 1};
  TEST_ASSERT_TRUE(r.player.playNow(album, 3, 1));
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
  TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
  TEST_ASSERT_EQUAL_STRING("/music/a.mp3", r.audio.lastPath.c_str());
  r.audio.finish();
  r.player.update(0);  // the rest of the album follows
  TEST_ASSERT_EQUAL_STRING("/music/b.mp3", r.audio.lastPath.c_str());
}

void test_play_next_and_add_leave_playback_alone() {
  Rig r(3);
  r.player.play(0);
  const uint32_t c[] = {2};
  TEST_ASSERT_TRUE(r.player.playNext(c, 1));
  TEST_ASSERT_TRUE(r.player.addToQueue(c, 1));
  TEST_ASSERT_EQUAL_INT(1, r.audio.playCount);
  TEST_ASSERT_EQUAL_INT(0, r.player.currentIndex());
  r.player.next();  // Play next: right after what plays
  TEST_ASSERT_EQUAL_STRING("/music/c.mp3", r.audio.lastPath.c_str());
  TEST_ASSERT_EQUAL_UINT32(5, r.queue.size());
}

void test_adding_to_an_empty_queue_selects_without_playing() {
  Rig r(3);
  r.player.clearQueue();
  const uint32_t b[] = {1};
  r.player.addToQueue(b, 1);
  TEST_ASSERT_EQUAL_INT(0, r.player.currentIndex());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)r.player.state());
  r.player.togglePlayPause();  // B plays it
  TEST_ASSERT_EQUAL_STRING("/music/b.mp3", r.audio.lastPath.c_str());
}

void test_removing_the_playing_track_plays_the_next() {
  Rig r(3);
  r.player.play(1);
  const uint32_t pos[] = {1};
  const QueueModel::Removed rm = r.player.remove(pos, 1);
  TEST_ASSERT_TRUE(rm.current);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
  TEST_ASSERT_EQUAL_STRING("/music/c.mp3", r.audio.lastPath.c_str());
  TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
  // Undo: c keeps playing, b is back before it.
  const int plays = r.audio.playCount;
  TEST_ASSERT_TRUE(r.player.undo());
  TEST_ASSERT_EQUAL_INT(plays, r.audio.playCount);
  TEST_ASSERT_EQUAL_INT(2, r.player.currentIndex());
  TEST_ASSERT_EQUAL_UINT32(3, r.queue.size());
}

void test_removing_the_last_playing_track_stops() {
  Rig r(3);
  r.player.play(2);
  const uint32_t pos[] = {2};
  const QueueModel::Removed rm = r.player.remove(pos, 1);
  TEST_ASSERT_TRUE(rm.current && rm.pastEnd);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)r.player.state());
  TEST_ASSERT_FALSE(r.audio.playing);
  TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());  // on the last one left
}

void test_removing_the_paused_track_cues_the_next() {
  Rig r(3);
  r.player.play(0);
  r.player.togglePlayPause();
  const uint32_t pos[] = {0};
  r.player.remove(pos, 1);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)r.player.state());
  TEST_ASSERT_FALSE(r.audio.playing);  // the removed track can't be resumed
  TEST_ASSERT_EQUAL_INT(1, r.audio.playCount);
  r.player.togglePlayPause();  // plays what is current now, from its start
  TEST_ASSERT_EQUAL_STRING("/music/b.mp3", r.audio.lastPath.c_str());
}

void test_removing_other_tracks_changes_nothing_that_plays() {
  Rig r(3);
  r.player.play(1);
  const uint32_t pos[] = {0, 2};
  r.player.remove(pos, 2);
  TEST_ASSERT_EQUAL_INT(1, r.audio.playCount);
  TEST_ASSERT_EQUAL_INT(0, r.player.currentIndex());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
}

void test_clear_queue_stops_and_undo_brings_it_back_stopped() {
  Rig r(3);
  r.player.play(1);
  r.player.clearQueue();
  TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)r.player.state());
  TEST_ASSERT_EQUAL_INT(-1, r.player.currentIndex());
  r.player.togglePlayPause();  // nothing to play
  TEST_ASSERT_EQUAL_INT(1, r.audio.playCount);
  TEST_ASSERT_TRUE(r.player.undo());
  TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)r.player.state());
  r.player.togglePlayPause();
  TEST_ASSERT_EQUAL_STRING("/music/b.mp3", r.audio.lastPath.c_str());
}

void test_clear_up_next_keeps_playing() {
  Rig r(3);
  r.player.play(1);
  TEST_ASSERT_TRUE(r.player.clearUpNext());
  TEST_ASSERT_EQUAL_UINT32(2, r.queue.size());
  TEST_ASSERT_EQUAL_INT(1, r.audio.playCount);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
}

void test_undo_of_play_now_goes_back_to_the_old_track() {
  Rig r(3);
  r.player.play(2);
  const uint32_t one[] = {0};
  r.player.playNow(one, 1, 0);
  TEST_ASSERT_EQUAL_STRING("/music/a.mp3", r.audio.lastPath.c_str());
  TEST_ASSERT_TRUE(r.player.undo());
  TEST_ASSERT_EQUAL_UINT32(3, r.queue.size());
  TEST_ASSERT_EQUAL_INT(2, r.player.currentIndex());
  TEST_ASSERT_EQUAL_STRING("/music/c.mp3", r.audio.lastPath.c_str());  // it plays again, from its start
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
}

// The Undo of an edit that brings another entry back (a Play, Shuffle
// all's Play, a Clear) never starts what was silent (the device check of
// 2026-10-14: a Library Play over a queue paused on Auto DJ's cued pick,
// then the toast's Undo, played the paused queue again). The entry that was
// current comes back in the state the edit found when nothing sounded then
// (paused: cued at 0:00, the timer's and Auto DJ's marks as they were;
// stopped: stopped; a finished queue: finished), whatever plays now; when
// it played (or waited for the headphones) then, in the state now. Every
// edit from every state, the edit's queue left playing or paused since.
void test_undo_never_starts_what_was_silent() {
  enum class Was { Playing, Paused, PausedByTimer, CuedByAutoDj, Stopped, Finished, Waiting };
  enum class Edit { Play, ShuffleAll, Clear };
  const char* wasNames[] = {"playing", "paused", "paused by the timer", "cued by Auto DJ", "stopped", "finished",
                            "waiting"};
  const char* editNames[] = {"Play", "Shuffle all", "Clear"};
  const uint32_t ids[] = {0, 1, 2, 3, 4, 5, 6, 7};
  for (int w = 0; w <= static_cast<int>(Was::Waiting); ++w) {
    for (int e = 0; e <= static_cast<int>(Edit::Clear); ++e) {
      for (int pausedSince = 0; pausedSince < 2; ++pausedSince) {
        char what[96];
        snprintf(what, sizeof(what), "%s, then %s%s, then Undo", wasNames[w], editNames[e],
                 pausedSince ? " (paused since)" : "");
        const Was was = static_cast<Was>(w);
        Rig r(8);
        TestHold hold;
        FakeAudioBackend& a = r.audio;
        PlaybackController& p = r.player;
        p.setHold(&hold);
        p.setRepeat(PlaybackController::Repeat::Off);
        switch (was) {
          case Was::Playing: p.play(2); break;
          case Was::Paused:
            p.play(2);
            a.position = 30000;
            p.togglePlayPause();
            break;
          case Was::PausedByTimer:
            p.play(2);
            a.position = 30000;
            p.pauseByTimer();
            break;
          case Was::CuedByAutoDj:
            p.play(7);
            a.finish();
            p.update(0);
            TEST_ASSERT_TRUE_MESSAGE(p.addFromAutoDj(3, true), what);  // the finished queue's pick, cued
            break;
          case Was::Stopped:
            p.play(2);
            p.stop();
            break;
          case Was::Finished:
            p.play(7);
            a.finish();
            p.update(0);
            TEST_ASSERT_TRUE_MESSAGE(p.endedAtEnd(), what);
            break;
          case Was::Waiting:
            hold.hold = true;
            p.play(2);
            TEST_ASSERT_EQUAL_INT_MESSAGE((int)PlayState::Waiting, (int)p.state(), what);
            break;
        }
        const PlayState then = p.state();
        const int index = p.currentIndex();
        const uint32_t track = p.currentTrack();
        const uint32_t size = r.queue.size();
        const bool soundedThen = then == PlayState::Playing || then == PlayState::Waiting;
        switch (static_cast<Edit>(e)) {
          case Edit::Play: {
            const uint32_t two[] = {4, 5};
            TEST_ASSERT_TRUE_MESSAGE(p.playNow(two, 2, 0), what);
            break;
          }
          case Edit::ShuffleAll:
            TEST_ASSERT_TRUE_MESSAGE(p.playNow(ids, 8, PlaybackController::kAnyStart, true), what);
            break;
          case Edit::Clear: p.clearQueue(); break;
        }
        if (static_cast<Edit>(e) != Edit::Clear) {
          TEST_ASSERT_EQUAL_INT_MESSAGE((int)(hold.hold ? PlayState::Waiting : PlayState::Playing), (int)p.state(),
                                        what);
        }
        if (pausedSince && p.state() != PlayState::Stopped) p.togglePlayPause();
        const PlayState now = p.state();
        const int plays = a.playCount;
        TEST_ASSERT_TRUE_MESSAGE(p.undo(), what);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(size, r.queue.size(), what);
        TEST_ASSERT_EQUAL_INT_MESSAGE(index, p.currentIndex(), what);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(track, p.currentTrack(), what);
        TEST_ASSERT_FALSE_MESSAGE(p.shuffle(), what);  // (Shuffle all's mode undone with it)
        if (!soundedThen) {
          // Silent then: that state again, nothing started, the backend
          // holding nothing (the edit's track let go).
          const bool paused = was == Was::Paused || was == Was::PausedByTimer || was == Was::CuedByAutoDj;
          TEST_ASSERT_EQUAL_INT_MESSAGE((int)(paused ? PlayState::Paused : PlayState::Stopped), (int)p.state(), what);
          TEST_ASSERT_EQUAL_INT_MESSAGE(plays, a.playCount, what);
          TEST_ASSERT_FALSE_MESSAGE(a.isPlaying(), what);
          TEST_ASSERT_EQUAL_MESSAGE(was == Was::PausedByTimer, p.pausedByTimer(), what);
          TEST_ASSERT_EQUAL_MESSAGE(was == Was::CuedByAutoDj, p.cuedByAutoDj(), what);
          TEST_ASSERT_EQUAL_MESSAGE(was == Was::Finished, p.endedAtEnd(), what);
          // Play starts the entry from its beginning (a pause's second
          // doesn't come back with an Undo: currentMoved()'s rule).
          hold.hold = false;
          p.togglePlayPause();
          TEST_ASSERT_EQUAL_INT_MESSAGE((int)PlayState::Playing, (int)p.state(), what);
          TEST_ASSERT_EQUAL_INT_MESSAGE(plays + 1, a.playCount, what);
          TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, a.lastStartMs, what);
          continue;
        }
        // It sounded then: the state now carries on with the entry that was
        // current, and only a queue that sounds now sounds after.
        if (now == PlayState::Playing) {
          TEST_ASSERT_EQUAL_INT_MESSAGE((int)PlayState::Playing, (int)p.state(), what);
          TEST_ASSERT_EQUAL_INT_MESSAGE(plays + 1, a.playCount, what);
          TEST_ASSERT_EQUAL_STRING_MESSAGE("/music/c.mp3", a.lastPath.c_str(), what);
        } else if (now == PlayState::Waiting) {
          TEST_ASSERT_EQUAL_INT_MESSAGE((int)PlayState::Waiting, (int)p.state(), what);
          TEST_ASSERT_EQUAL_INT_MESSAGE(plays, a.playCount, what);
        } else {
          TEST_ASSERT_EQUAL_INT_MESSAGE((int)now, (int)p.state(), what);  // paused: cued; stopped (a Clear's)
          TEST_ASSERT_EQUAL_INT_MESSAGE(plays, a.playCount, what);
          TEST_ASSERT_FALSE_MESSAGE(a.isPlaying(), what);
        }
      }
    }
  }
}

// The edits that keep the current entry (Play next, + Queue, a move, Clear
// up next, a Remove of other entries): their Undo changes nothing that
// plays, in any state; and an edit whose snapshot the queue didn't take (a
// Clear of an empty queue) leaves the Undo the edit before's, with what
// that edit found.
void test_undo_of_an_edit_that_kept_the_entry_changes_nothing_that_plays() {
  for (int paused = 0; paused < 2; ++paused) {
    Rig r(8);
    FakeAudioBackend& a = r.audio;
    PlaybackController& p = r.player;
    p.play(2);
    if (paused) p.togglePlayPause();
    const PlayState state = p.state();
    const uint32_t e = 6;
    const uint32_t two[] = {0, 1};
    const uint32_t far[] = {6, 7};
    const int plays = a.playCount;
    TEST_ASSERT_TRUE(p.playNext(&e, 1));
    TEST_ASSERT_TRUE(p.undo());
    TEST_ASSERT_TRUE(p.addToQueue(&e, 1));
    TEST_ASSERT_TRUE(p.undo());
    TEST_ASSERT_TRUE(p.moveNext(far, 2));
    TEST_ASSERT_TRUE(p.undo());
    TEST_ASSERT_TRUE(p.clearUpNext());
    TEST_ASSERT_TRUE(p.undo());
    TEST_ASSERT_EQUAL_UINT32(2, p.remove(two, 2).count);
    TEST_ASSERT_TRUE(p.undo());
    TEST_ASSERT_EQUAL_INT((int)state, (int)p.state());
    TEST_ASSERT_EQUAL_INT(2, p.currentIndex());
    TEST_ASSERT_EQUAL_INT(plays, a.playCount);
    TEST_ASSERT_EQUAL(!paused, a.isPlaying());
  }
  // A Clear while paused, then a Clear of the empty queue (no snapshot: the
  // first Clear's Undo stays): the Undo brings the queue back paused, as
  // the first Clear found it, not stopped as the second did.
  Rig r(8);
  PlaybackController& p = r.player;
  p.play(2);
  p.togglePlayPause();
  p.clearQueue();
  TEST_ASSERT_TRUE(r.queue.undoable() == QueueModel::Edit::Clear);
  p.clearQueue();  // (empty: nothing to snapshot)
  TEST_ASSERT_TRUE(r.queue.undoable() == QueueModel::Edit::Clear);
  TEST_ASSERT_TRUE(p.undo());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)p.state());
  TEST_ASSERT_EQUAL_INT(2, p.currentIndex());
  TEST_ASSERT_FALSE(r.audio.isPlaying());
}

void test_builtin_tracks_play_by_their_tone_paths() {
  Rig r(0);
  const LibraryIndex::Span b = TrackCatalog::builtins();
  r.player.playNow(b.ids, b.count, 4);
  TEST_ASSERT_EQUAL_STRING("tone:click120", r.audio.lastPath.c_str());
}

void test_an_unknown_track_is_skipped() {
  Rig r(3);
  const uint32_t ids[] = {0, 77, 2};  // 77: not in the library (it was rebuilt, say)
  r.player.playNow(ids, 3, 1);
  TEST_ASSERT_EQUAL_STRING("", r.audio.lastPath.c_str());
  r.player.update(0);
  TEST_ASSERT_EQUAL_STRING("/music/c.mp3", r.audio.lastPath.c_str());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
}

// Off: the end of the last track stops there, on it; next at the last
// stops too; prev at the first plays the first again.
void test_repeat_off_stops_at_the_end() {
  Rig r(2);
  r.player.setRepeat(PlaybackController::Repeat::Off);
  r.player.play(1);
  r.audio.finish();
  r.player.update(0);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)r.player.state());
  TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
  r.player.prev();
  r.player.prev();  // at the start: the first track again, no wrap
  TEST_ASSERT_EQUAL_INT(0, r.player.currentIndex());
  r.player.play(1);
  r.player.next();
  TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)r.player.state());
  TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
}

void test_a_replaced_queue_starts_the_new_current_if_the_old_one_is_gone() {
  Rig r(3);
  r.player.play(0);
  const uint32_t ids[] = {1, 2};
  r.queue.assign(ids, 2, 0);
  r.player.queueReplaced(/*currentKept=*/true);
  TEST_ASSERT_EQUAL_INT(1, r.audio.playCount);  // what plays is still in the queue
  r.player.queueReplaced(/*currentKept=*/false);
  TEST_ASSERT_EQUAL_INT(2, r.audio.playCount);
  TEST_ASSERT_EQUAL_STRING("/music/b.mp3", r.audio.lastPath.c_str());
}

// ---- the sleep timer's asks (SleepTimer) ----

// "Pause after this track": at the natural end, the next entry, paused at
// 0:00 (cued: nothing held by the backend); a later play starts it.
void test_pause_after_this_track_cues_the_next_entry() {
  Rig r(3);
  r.player.play(0);
  r.player.setPauseAfterTrack(true);
  r.audio.finish();
  r.player.update(0);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)r.player.state());
  TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
  TEST_ASSERT_TRUE(r.player.pausedByTimer());
  TEST_ASSERT_FALSE(r.player.pauseAfterTrack());  // done: once
  TEST_ASSERT_EQUAL_UINT32(1, r.player.timerStops());
  TEST_ASSERT_EQUAL_INT(1, r.audio.playCount);    // nothing started
  TEST_ASSERT_FALSE(r.audio.playing);             // the finished track let go
  r.player.togglePlayPause();
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
  TEST_ASSERT_EQUAL_STRING("/music/b.mp3", r.audio.lastPath.c_str());
  TEST_ASSERT_FALSE(r.player.pausedByTimer());
}

// A skip or a failure isn't the track's end: the flag stays for the next.
void test_pause_after_this_track_survives_a_skip_and_a_failure() {
  Rig r(3);
  r.player.play(0);
  r.player.setPauseAfterTrack(true);
  r.player.next();
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
  r.audio.failedFlag = true;
  r.player.update(0);  // b fails: skipped to c
  TEST_ASSERT_EQUAL_INT(2, r.player.currentIndex());
  TEST_ASSERT_TRUE(r.player.pauseAfterTrack());
  r.audio.finish();
  r.player.update(0);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)r.player.state());
  TEST_ASSERT_EQUAL_INT(0, r.player.currentIndex());  // (repeat: the first entry)
}

// At the end of the queue without repeat: the natural stop.
void test_pause_after_the_last_track_without_repeat_stops() {
  Rig r(2);
  r.player.setRepeat(PlaybackController::Repeat::Off);
  r.player.play(1);
  r.player.setPauseAfterTrack(true);
  r.audio.finish();
  r.player.update(0);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)r.player.state());
  TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
  TEST_ASSERT_EQUAL_UINT32(1, r.player.timerStops());
}

// pauseByTimer(): playing pauses, a wait ends paused, a pause is marked;
// stopped stays stopped. Any play clears the mark.
void test_pause_by_timer_marks_the_pause() {
  Rig r(2);
  r.player.pauseByTimer();
  TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)r.player.state());
  TEST_ASSERT_FALSE(r.player.pausedByTimer());
  r.player.play(0);
  r.player.pauseByTimer();
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)r.player.state());
  TEST_ASSERT_TRUE(r.audio.paused);
  TEST_ASSERT_TRUE(r.player.pausedByTimer());
  r.player.cueNext();  // (the headphones' next while paused: still the timer's pause)
  TEST_ASSERT_TRUE(r.player.pausedByTimer());
  r.player.togglePlayPause();
  TEST_ASSERT_FALSE(r.player.pausedByTimer());
  r.player.togglePlayPause();  // the listener's own pause: not the timer's
  TEST_ASSERT_FALSE(r.player.pausedByTimer());
  r.player.pauseByTimer();     // a pause that is there becomes the timer's
  TEST_ASSERT_TRUE(r.player.pausedByTimer());
  r.player.next();             // a skip plays: cleared
  TEST_ASSERT_FALSE(r.player.pausedByTimer());
}


// pauseByComputer() (the USB visualizer's entry) never starts anything:
// Playing pauses, Waiting ends paused (both marked the computer's), Paused
// and Stopped stay as they are with their marks, a cued entry stays cued.
// Any play clears the mark.
void test_pause_by_computer_never_starts_playback() {
  Rig r(3);
  r.player.pauseByComputer();  // stopped: stays stopped
  TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)r.player.state());
  TEST_ASSERT_EQUAL_INT(0, r.audio.playCount);
  TEST_ASSERT_FALSE(r.player.pausedByComputer());
  r.player.play(1);
  r.player.pauseByComputer();
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)r.player.state());
  TEST_ASSERT_TRUE(r.audio.paused);
  TEST_ASSERT_TRUE(r.player.pausedByComputer());
  TEST_ASSERT_TRUE(r.player.pausedNotByListener());
  TEST_ASSERT_FALSE(r.player.pausedByTimer());
  r.player.pauseByComputer();  // paused: stays paused (togglePlayPause() would resume)
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)r.player.state());
  TEST_ASSERT_TRUE(r.audio.paused);
  TEST_ASSERT_EQUAL_INT(1, r.audio.playCount);
  r.player.cueNext();  // paused on a cued entry: stays cued, nothing starts, still the computer's
  r.player.pauseByComputer();
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)r.player.state());
  TEST_ASSERT_EQUAL_INT(1, r.audio.playCount);
  TEST_ASSERT_EQUAL_INT(2, r.player.currentIndex());
  TEST_ASSERT_TRUE(r.player.pausedByComputer());
  r.player.togglePlayPause();  // the Core2's play: cleared
  TEST_ASSERT_FALSE(r.player.pausedByComputer());
  r.player.togglePlayPause();  // the listener's own pause: not the computer's
  r.player.pauseByComputer();  // ... and stays theirs
  TEST_ASSERT_FALSE(r.player.pausedByComputer());
  TEST_ASSERT_FALSE(r.player.pausedNotByListener());

  // Waiting for the headphones: ends paused, and nothing played meanwhile.
  TestHold hold;
  r.player.setHold(&hold);
  hold.hold = true;
  r.player.play(0);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Waiting, (int)r.player.state());
  const int plays = r.audio.playCount;
  r.player.pauseByComputer();
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)r.player.state());
  TEST_ASSERT_TRUE(r.player.pausedByComputer());
  hold.hold = false;
  r.player.release();  // (a release after it: nothing waits any more)
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)r.player.state());
  TEST_ASSERT_EQUAL_INT(plays, r.audio.playCount);
  r.player.stop();  // stopped: no mark
  TEST_ASSERT_FALSE(r.player.pausedByComputer());

  // The sleep timer's pause stays the timer's.
  r.player.play(0);
  r.player.pauseByTimer();
  r.player.pauseByComputer();
  TEST_ASSERT_TRUE(r.player.pausedByTimer());
  TEST_ASSERT_FALSE(r.player.pausedByComputer());
  TEST_ASSERT_TRUE(r.player.pausedNotByListener());
}

// ---- start points (the resume point after a boot) ----

// Set while stopped (as QueueStore does at boot): nothing plays by itself;
// the next play starts there, once; Now Playing reads it meanwhile.
void test_a_start_point_waits_for_the_next_play() {
  Rig r(3);
  r.queue.setCurrent(1);
  r.player.setStartPoint(83000, 240000);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)r.player.state());
  TEST_ASSERT_EQUAL_INT(0, r.audio.playCount);
  uint32_t ms = 0, dur = 0;
  TEST_ASSERT_TRUE(r.player.startPoint(&ms, &dur));
  TEST_ASSERT_EQUAL_UINT32(83000, ms);
  TEST_ASSERT_EQUAL_UINT32(240000, dur);
  TEST_ASSERT_TRUE(r.player.resumePoint(&ms, &dur));  // what QueueSaver keeps
  TEST_ASSERT_EQUAL_UINT32(83000, ms);
  r.player.togglePlayPause();
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
  TEST_ASSERT_EQUAL_STRING("/music/b.mp3", r.audio.lastPath.c_str());
  TEST_ASSERT_EQUAL_UINT32(83000, r.audio.lastStartMs);
  TEST_ASSERT_FALSE(r.player.startPoint(&ms, &dur));
  TEST_ASSERT_FALSE(r.player.resumePoint(&ms, &dur));  // playing: nothing to save
  // Played again later (a tap on it): from its start.
  r.player.play(1);
  TEST_ASSERT_EQUAL_UINT32(0, r.audio.lastStartMs);
}

// Next, another entry, or an edit that changes the current entry drops it;
// prev on it goes to 0:00 of the same entry, and nothing starts (as a
// paused track's restart).
void test_a_start_point_belongs_to_its_entry() {
  {
    Rig r(3);
    r.queue.setCurrent(1);
    r.player.setStartPoint(83000, 0);
    r.player.next();
    TEST_ASSERT_EQUAL_INT(2, r.player.currentIndex());
    TEST_ASSERT_EQUAL_UINT32(0, r.audio.lastStartMs);
  }
  {
    Rig r(3);
    r.queue.setCurrent(1);
    r.player.setStartPoint(83000, 0);
    r.player.prev();
    TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());  // the same entry
    TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)r.player.state());
    TEST_ASSERT_EQUAL_INT(0, r.audio.playCount);
    uint32_t ms, dur;
    TEST_ASSERT_FALSE(r.player.startPoint(&ms, &dur));
    r.player.togglePlayPause();  // a play: from 0:00
    TEST_ASSERT_EQUAL_STRING("/music/b.mp3", r.audio.lastPath.c_str());
    TEST_ASSERT_EQUAL_UINT32(0, r.audio.lastStartMs);
    r.player.stop();
    r.player.prev();  // then prev as ever (stopped: the entry before, and it plays)
    TEST_ASSERT_EQUAL_INT(0, r.player.currentIndex());
    TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
  }
  {
    Rig r(3);
    r.queue.setCurrent(1);
    r.player.setStartPoint(83000, 0);
    r.player.play(2);  // another entry
    TEST_ASSERT_EQUAL_UINT32(0, r.audio.lastStartMs);
    r.player.stop();
    r.queue.setCurrent(1);  // back to it: the point was dropped
    r.player.togglePlayPause();
    TEST_ASSERT_EQUAL_UINT32(0, r.audio.lastStartMs);
  }
  {
    // The current entry removed: its point goes with it.
    Rig r(3);
    r.queue.setCurrent(1);
    r.player.setStartPoint(83000, 0);
    const uint32_t pos = 1;
    r.player.remove(&pos, 1);
    uint32_t ms, dur;
    TEST_ASSERT_FALSE(r.player.startPoint(&ms, &dur));
    // An edit that leaves it current (an entry before it removed) keeps it.
    r.player.setStartPoint(5000, 0);
    const uint32_t first = 0;
    r.player.remove(&first, 1);
    TEST_ASSERT_TRUE(r.player.startPoint(&ms, &dur));
    TEST_ASSERT_EQUAL_UINT32(5000, ms);
  }
  {
    // The headphones' cues while stopped: prev on it goes to 0:00 and
    // stays stopped; next moves on.
    Rig r(3);
    r.queue.setCurrent(1);
    r.player.setStartPoint(83000, 0);
    r.player.cuePrev();
    TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
    TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)r.player.state());
    uint32_t ms, dur;
    TEST_ASSERT_FALSE(r.player.startPoint(&ms, &dur));
    r.player.setStartPoint(83000, 0);
    r.player.cueNext();
    TEST_ASSERT_EQUAL_INT(2, r.player.currentIndex());
    TEST_ASSERT_FALSE(r.player.startPoint(&ms, &dur));
    TEST_ASSERT_EQUAL_INT(0, r.audio.playCount);
  }
}

// Set while playing (the console's qs): it starts there now. Set while
// paused: the held track is let go, and play starts there.
void test_a_start_point_while_playing_or_paused() {
  Rig r(2);
  r.player.play(0);
  r.player.setStartPoint(30000, 0);
  TEST_ASSERT_EQUAL_INT(2, r.audio.playCount);
  TEST_ASSERT_EQUAL_UINT32(30000, r.audio.lastStartMs);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
  r.player.togglePlayPause();  // paused on the held track
  r.player.setStartPoint(60000, 0);
  TEST_ASSERT_EQUAL_INT(1, r.audio.stopCount);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)r.player.state());
  r.player.togglePlayPause();
  TEST_ASSERT_EQUAL_INT(3, r.audio.playCount);
  TEST_ASSERT_EQUAL_UINT32(60000, r.audio.lastStartMs);
  // 0: none.
  r.player.stop();
  r.player.setStartPoint(60000, 0);
  r.player.setStartPoint(0, 0);
  r.player.togglePlayPause();
  TEST_ASSERT_EQUAL_UINT32(0, r.audio.lastStartMs);
}

// A dropped start point stays dropped: the current entry removed (or the
// queue cleared), then an undo that brings the entry back, then prev or a
// tap on it: from 0:00, and nothing for QueueSaver to save again.
void test_a_dropped_start_point_doesnt_come_back_with_an_undo() {
  uint32_t ms = 0, dur = 0;
  for (int how = 0; how < 3; ++how) {
    Rig r(3);
    r.queue.setCurrent(1);
    r.player.setStartPoint(130000, 240000);
    if (how < 2) {
      const uint32_t pos = 1;
      r.player.remove(&pos, 1);  // current: the old entry 2 (now at 1)
      TEST_ASSERT_FALSE(r.player.startPoint(&ms, &dur));
      TEST_ASSERT_TRUE(r.player.undo());  // the entry back, still current elsewhere
      TEST_ASSERT_FALSE(r.player.startPoint(&ms, &dur));
      if (how == 0) {
        r.player.prev();  // to the restored entry
      } else {
        r.player.play(1);  // a tap on it
      }
      TEST_ASSERT_EQUAL_STRING("/music/b.mp3", r.audio.lastPath.c_str());
      TEST_ASSERT_EQUAL_UINT32(0, r.audio.lastStartMs);
    } else {
      r.player.clearQueue();
      TEST_ASSERT_TRUE(r.player.undo());
      TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
      TEST_ASSERT_FALSE(r.player.startPoint(&ms, &dur));
      TEST_ASSERT_FALSE(r.player.resumePoint(&ms, &dur));
      r.player.togglePlayPause();
      TEST_ASSERT_EQUAL_UINT32(0, r.audio.lastStartMs);
    }
  }
  {
    // The last entry removed while current (stopped on the new last one),
    // then an undo: the same.
    Rig r(3);
    r.queue.setCurrent(2);
    r.player.setStartPoint(130000, 240000);
    const uint32_t pos = 2;
    r.player.remove(&pos, 1);
    TEST_ASSERT_TRUE(r.player.undo());
    r.queue.setCurrent(2);
    TEST_ASSERT_FALSE(r.player.startPoint(&ms, &dur));
  }
}

// The start point's length: the one given; else a waiting start point's,
// the held track's (the console's qs while paused), the one told for the
// entry (lengthHint(): stopped or cued, nothing held), or the catalog's
// hint. It goes to the backend with the play (a VBR file without a table
// of contents is placed by it); a play from 0:00 gets the catalog's hint.
void test_a_start_point_keeps_its_length() {
  uint32_t ms = 0, dur = 0;
  Rig r(2);
  r.player.play(0);
  r.audio.duration = 245000;
  r.audio.position = 60000;
  r.player.togglePlayPause();
  r.player.setStartPoint(120000, 0);  // qs120, paused
  TEST_ASSERT_TRUE(r.player.startPoint(&ms, &dur));
  TEST_ASSERT_EQUAL_UINT32(120000, ms);
  TEST_ASSERT_EQUAL_UINT32(245000, dur);
  r.audio.duration = 0;               // (the backend let it go)
  r.player.setStartPoint(90000, 0);   // qs again: the waiting one's length
  TEST_ASSERT_TRUE(r.player.startPoint(&ms, &dur));
  TEST_ASSERT_EQUAL_UINT32(245000, dur);
  r.player.togglePlayPause();
  TEST_ASSERT_EQUAL_UINT32(90000, r.audio.lastStartMs);
  TEST_ASSERT_EQUAL_UINT32(245000, r.audio.lastHintMs);
  r.player.play(0);                   // from 0:00: the catalog's hint (none for a file)
  TEST_ASSERT_EQUAL_UINT32(0, r.audio.lastHintMs);
  // Stopped, nothing held: the length told for the entry (its play from
  // the start point above), as the bar shows it meanwhile.
  r.player.stop();
  TEST_ASSERT_EQUAL_UINT32(245000, r.player.lengthHint());
  r.player.setStartPoint(30000, 0);
  TEST_ASSERT_TRUE(r.player.startPoint(&ms, &dur));
  TEST_ASSERT_EQUAL_UINT32(245000, dur);
  // An entry with no length told: the catalog's hint (none for a file).
  r.player.play(1);
  r.player.stop();
  r.player.setStartPoint(30000, 0);
  TEST_ASSERT_TRUE(r.player.startPoint(&ms, &dur));
  TEST_ASSERT_EQUAL_UINT32(0, dur);
}

// What QueueSaver saves: a paused track's position (the backend holds it),
// none while playing, stopped at 0:00, or cued.
void test_the_resume_point_is_a_paused_tracks_position() {
  Rig r(2);
  uint32_t ms = 0, dur = 0;
  TEST_ASSERT_FALSE(r.player.resumePoint(&ms, &dur));  // stopped
  r.player.play(0);
  r.audio.position = 42500;
  r.audio.duration = 200000;
  TEST_ASSERT_FALSE(r.player.resumePoint(&ms, &dur));  // playing
  r.player.togglePlayPause();
  TEST_ASSERT_TRUE(r.player.resumePoint(&ms, &dur));
  TEST_ASSERT_EQUAL_UINT32(42500, ms);
  TEST_ASSERT_EQUAL_UINT32(200000, dur);
  r.player.cueNext();  // the next entry, cued at 0:00
  TEST_ASSERT_FALSE(r.player.resumePoint(&ms, &dur));
}

// The console's tests that borrow the backend (Rt, Rb, b<n>) stop the
// player keeping the listener's place: a paused or playing track's second
// becomes a start point, so QueueSaver keeps it and the next play picks up
// there; nothing plays by itself.
void test_stop_keeping_place_keeps_a_paused_tracks_second() {
  Rig r(2);
  r.player.play(1);
  r.audio.position = 1380000;  // 23:00 into an audiobook
  r.audio.duration = 3600000;
  r.player.togglePlayPause();
  TEST_ASSERT_TRUE(r.player.stopKeepingPlace());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)r.player.state());
  TEST_ASSERT_FALSE(r.audio.playing);
  uint32_t ms = 0, dur = 0;
  TEST_ASSERT_TRUE(r.player.resumePoint(&ms, &dur));  // what QueueSaver keeps
  TEST_ASSERT_EQUAL_UINT32(1380000, ms);
  TEST_ASSERT_EQUAL_UINT32(3600000, dur);
  r.audio.position = 0;  // the test's own track came and went
  r.player.update(0);
  TEST_ASSERT_EQUAL_INT(1, r.audio.playCount);  // nothing started
  r.player.togglePlayPause();
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
  TEST_ASSERT_EQUAL_STRING("/music/b.mp3", r.audio.lastPath.c_str());
  TEST_ASSERT_EQUAL_UINT32(1380000, r.audio.lastStartMs);
  TEST_ASSERT_EQUAL_UINT32(3600000, r.audio.lastHintMs);
}

void test_stop_keeping_place_keeps_a_playing_tracks_second() {
  Rig r(2);
  r.player.play(0);
  r.audio.position = 61000;
  r.audio.duration = 200000;
  TEST_ASSERT_TRUE(r.player.stopKeepingPlace());
  uint32_t ms = 0, dur = 0;
  TEST_ASSERT_TRUE(r.player.resumePoint(&ms, &dur));
  TEST_ASSERT_EQUAL_UINT32(61000, ms);
  TEST_ASSERT_EQUAL_UINT32(200000, dur);
  // A start the backend hasn't taken up yet: where it was asked to start
  // (its length from the catalog, as after a boot).
  Rig q(2);
  q.audio.asyncStarts = true;
  q.player.play(0);
  q.audio.take();
  q.player.setStartPoint(90000, 0);  // playing: starts there now (pending)
  q.audio.position = 5;              // still the last start's
  TEST_ASSERT_TRUE(q.player.stopKeepingPlace());
  TEST_ASSERT_TRUE(q.player.resumePoint(&ms, &dur));
  TEST_ASSERT_EQUAL_UINT32(90000, ms);
}

void test_stop_keeping_place_has_nothing_to_keep() {
  uint32_t ms = 0, dur = 0;
  {
    Rig r(2);  // stopped: at 0:00 anyway
    TEST_ASSERT_FALSE(r.player.stopKeepingPlace());
    TEST_ASSERT_FALSE(r.player.resumePoint(&ms, &dur));
  }
  {
    Rig r(2);  // a failed track has no place
    r.player.play(0);
    r.audio.position = 30000;
    r.audio.failedFlag = true;
    TEST_ASSERT_FALSE(r.player.stopKeepingPlace());
    TEST_ASSERT_FALSE(r.player.resumePoint(&ms, &dur));
  }
  {
    Rig r(2);  // cued: the next entry at 0:00
    r.player.play(0);
    r.audio.position = 30000;
    r.player.togglePlayPause();
    r.player.cueNext();
    TEST_ASSERT_FALSE(r.player.stopKeepingPlace());
    TEST_ASSERT_FALSE(r.player.resumePoint(&ms, &dur));
  }
  {
    Rig r(2);  // a start point waiting (after a boot) stays as it was
    r.player.setStartPoint(45000, 120000);
    TEST_ASSERT_TRUE(r.player.stopKeepingPlace());
    TEST_ASSERT_TRUE(r.player.resumePoint(&ms, &dur));
    TEST_ASSERT_EQUAL_UINT32(45000, ms);
    TEST_ASSERT_EQUAL_UINT32(120000, dur);
  }
}

// ---- prev: this track again past 3 s, else the one before ----

void test_the_prev_rule() {
  using P = PlaybackController::Prev;
  const uint32_t k = PlaybackController::kRestartAfterMs;
  for (PlayState st : {PlayState::Playing, PlayState::Paused, PlayState::Waiting}) {
    TEST_ASSERT_EQUAL(P::Previous, PlaybackController::prevRule(st, false, true, 0));
    TEST_ASSERT_EQUAL(P::Previous, PlaybackController::prevRule(st, false, true, k));  // 3 s or less
    TEST_ASSERT_EQUAL(P::Restart, PlaybackController::prevRule(st, false, true, k + 1));
    TEST_ASSERT_EQUAL(P::Restart, PlaybackController::prevRule(st, false, true, 3600000));
    TEST_ASSERT_EQUAL(P::Previous, PlaybackController::prevRule(st, false, false, 200000));  // not known
    TEST_ASSERT_EQUAL(P::Restart, PlaybackController::prevRule(st, true, true, 0));  // a start point: its 0:00
  }
  // Stopped: the entry before, whatever the backend says; a start point
  // waiting (after a boot): its entry's 0:00, whatever the second.
  TEST_ASSERT_EQUAL(P::Previous, PlaybackController::prevRule(PlayState::Stopped, false, true, 200000));
  TEST_ASSERT_EQUAL(P::Restart, PlaybackController::prevRule(PlayState::Stopped, true, true, 0));
  TEST_ASSERT_EQUAL(P::Restart, PlaybackController::prevRule(PlayState::Stopped, true, false, 2000));
}

// Playing past 3 s: the same entry from 0:00, playing (a start like any:
// the backend fades it in). At 3 s or less: the entry before.
void test_prev_while_playing_past_3_s_restarts_the_track() {
  Rig r(3);
  r.player.play(1);
  r.audio.position = 3001;
  r.player.prev();
  TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
  TEST_ASSERT_EQUAL_INT(2, r.audio.playCount);
  TEST_ASSERT_EQUAL_STRING("/music/b.mp3", r.audio.lastPath.c_str());
  TEST_ASSERT_EQUAL_UINT32(0, r.audio.lastStartMs);
  TEST_ASSERT_EQUAL_UINT32(0, r.audio.position);
  r.player.prev();  // within the first 3 s: the entry before
  TEST_ASSERT_EQUAL_INT(0, r.player.currentIndex());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
  TEST_ASSERT_EQUAL_STRING("/music/a.mp3", r.audio.lastPath.c_str());
  r.audio.position = PlaybackController::kRestartAfterMs;  // 3 s exactly: still the entry before
  r.player.prev();
  TEST_ASSERT_EQUAL_INT(2, r.player.currentIndex());  // (wrapped)
}

// Paused past 3 s: 0:00 of the same entry, still paused. Nothing starts
// (the speaker: nobody may be listening at that level); the backend lets
// the track go, so Now Playing reads 0:00 and there is no resume point to
// save. A play then starts it from its beginning.
void test_prev_while_paused_past_3_s_goes_to_0_and_stays_paused() {
  Rig r(3);
  r.player.play(1);
  r.audio.position = 95000;
  r.audio.duration = 240000;
  r.player.togglePlayPause();
  uint32_t ms = 0, dur = 0;
  TEST_ASSERT_TRUE(r.player.resumePoint(&ms, &dur));
  r.player.prev();
  TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)r.player.state());
  TEST_ASSERT_EQUAL_INT(1, r.audio.playCount);  // nothing started
  TEST_ASSERT_EQUAL_INT(1, r.audio.stopCount);  // the paused track let go
  TEST_ASSERT_FALSE(r.audio.playing);
  TEST_ASSERT_FALSE(r.player.resumePoint(&ms, &dur));  // at 0:00: nothing to pick up in
  TEST_ASSERT_FALSE(r.player.startPoint(&ms, &dur));
  r.player.update(0);  // nothing moves while paused
  TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
  r.player.togglePlayPause();  // not a resume at 1:35: the entry from its start
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
  TEST_ASSERT_EQUAL_STRING("/music/b.mp3", r.audio.lastPath.c_str());
  TEST_ASSERT_EQUAL_UINT32(0, r.audio.lastStartMs);
  TEST_ASSERT_EQUAL_INT(2, r.audio.playCount);
}

// A second prev on the paused track now at 0:00 (cued: whatever the
// backend last said): the entry before, as prev at 3 s or less always did
// (it plays).
void test_a_second_prev_while_paused_goes_to_the_entry_before() {
  Rig r(3);
  r.player.play(1);
  r.audio.position = 95000;
  r.player.togglePlayPause();
  r.player.prev();
  TEST_ASSERT_EQUAL(PlaybackController::Prev::Previous, r.player.prevAction());
  r.player.prev();
  TEST_ASSERT_EQUAL_INT(0, r.player.currentIndex());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
  TEST_ASSERT_EQUAL_STRING("/music/a.mp3", r.audio.lastPath.c_str());
  // Paused within the first 3 s: the entry before, as ever.
  r.audio.position = 2000;
  r.player.togglePlayPause();
  r.player.prev();
  TEST_ASSERT_EQUAL_INT(2, r.player.currentIndex());
}

// The headphones' PREV while paused (cuePrev()): the same rule, and still
// nothing starts: past 3 s, 0:00 of the same entry; then the entry before,
// cued.
void test_cue_prev_while_paused_past_3_s_restarts_paused() {
  Rig r(3);
  r.player.play(1);
  r.audio.position = 95000;
  r.player.togglePlayPause();
  r.player.cuePrev();
  TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)r.player.state());
  TEST_ASSERT_FALSE(r.audio.playing);
  r.player.cuePrev();
  TEST_ASSERT_EQUAL_INT(0, r.player.currentIndex());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)r.player.state());
  TEST_ASSERT_EQUAL_INT(1, r.audio.playCount);
  // Playing, the headphones' PREV is prev(): past 3 s, from 0:00.
  r.player.togglePlayPause();
  r.audio.position = 60000;
  r.player.cuePrev();
  TEST_ASSERT_EQUAL_INT(0, r.player.currentIndex());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
  TEST_ASSERT_EQUAL_INT(3, r.audio.playCount);
}

// Stopped (a track's position means nothing then): the entry before, as
// ever, and it plays.
void test_prev_while_stopped_goes_to_the_entry_before() {
  Rig r(3);
  r.player.play(1);
  r.audio.position = 95000;
  r.player.stop();
  r.player.prev();
  TEST_ASSERT_EQUAL_INT(0, r.player.currentIndex());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
}

// The first entry at 3 s or less: as ever (with repeat, the last entry;
// without, the first again from its start). Past 3 s: the first from 0:00.
void test_prev_on_the_first_entry() {
  {
    Rig r(3);
    r.player.play(0);
    r.audio.position = 1500;
    r.player.prev();
    TEST_ASSERT_EQUAL_INT(2, r.player.currentIndex());
  }
  {
    Rig r(3);
    r.player.setRepeat(PlaybackController::Repeat::Off);
    r.player.play(0);
    r.audio.position = 1500;
    r.player.prev();
    TEST_ASSERT_EQUAL_INT(0, r.player.currentIndex());
    TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
    TEST_ASSERT_EQUAL_INT(2, r.audio.playCount);
    r.audio.position = 50000;
    r.player.prev();
    TEST_ASSERT_EQUAL_INT(0, r.player.currentIndex());
    TEST_ASSERT_EQUAL_INT(3, r.audio.playCount);
  }
  {
    // A queue of one: the same either way.
    Rig r(1);
    r.player.play(0);
    r.audio.position = 50000;
    r.player.prev();
    TEST_ASSERT_EQUAL_INT(0, r.player.currentIndex());
    r.player.prev();
    TEST_ASSERT_EQUAL_INT(0, r.player.currentIndex());
    TEST_ASSERT_EQUAL_INT(3, r.audio.playCount);
  }
}

// The position isn't known while the backend hasn't taken a start up: it
// may still count the track before. A quick second prev after a restart
// (or a prev right after a skip) then goes to the entry before, not back
// to the start of the one just asked for.
void test_prev_before_the_backend_takes_a_start_goes_to_the_entry_before() {
  Rig r(3);
  r.audio.asyncStarts = true;
  r.player.play(2);
  r.audio.take();
  r.audio.position = 200000;
  r.player.prev();  // restart: the backend still counts 3:20 for a moment
  TEST_ASSERT_EQUAL_INT(2, r.player.currentIndex());
  TEST_ASSERT_EQUAL_UINT32(200000, r.audio.position);
  r.player.prev();  // the second press: the entry before
  TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
  TEST_ASSERT_EQUAL_STRING("/music/b.mp3", r.audio.lastPath.c_str());
  r.audio.take();
  r.audio.position = 5000;  // once it counts this track's: the rule as ever
  TEST_ASSERT_EQUAL(PlaybackController::Prev::Restart, r.player.prevAction());
  // After next near a track's end, the same.
  r.audio.position = 230000;
  r.player.next();
  r.player.prev();
  TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
}

// A start part of the way in (a resume point after a boot, qs while
// playing) is that far in from the moment it is asked for, as Now Playing
// shows it: a prev before the backend takes it up restarts the entry
// (the backend's position is still the track before's, near its start).
// The restart's own start is at 0:00: a second quick prev is the entry
// before.
void test_prev_right_after_a_start_part_of_the_way_in_restarts() {
  {
    Rig r(3);
    r.audio.asyncStarts = true;
    r.queue.setCurrent(2);
    r.player.setStartPoint(150000, 240000);  // the resume point, after a boot
    r.player.togglePlayPause();
    TEST_ASSERT_EQUAL_UINT32(150000, r.audio.lastStartMs);
    TEST_ASSERT_FALSE(r.audio.positionKnown());
    TEST_ASSERT_EQUAL_UINT32(0, r.audio.position);  // nothing of it counted yet
    TEST_ASSERT_EQUAL(PlaybackController::Prev::Restart, r.player.prevAction());
    r.player.prev();
    TEST_ASSERT_EQUAL_INT(2, r.player.currentIndex());
    TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
    TEST_ASSERT_EQUAL_INT(2, r.audio.playCount);
    TEST_ASSERT_EQUAL_UINT32(0, r.audio.lastStartMs);
    r.player.prev();  // the restart not taken up yet: at 0:00, the entry before
    TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
  }
  {
    Rig r(3);
    r.audio.asyncStarts = true;
    r.player.play(0);
    r.audio.take();
    r.audio.position = 1200;
    r.player.setStartPoint(83000, 0);  // qs while playing: there, now
    TEST_ASSERT_EQUAL_UINT32(83000, r.audio.lastStartMs);
    r.player.prev();
    TEST_ASSERT_EQUAL_INT(0, r.player.currentIndex());
    TEST_ASSERT_EQUAL_UINT32(0, r.audio.lastStartMs);
    TEST_ASSERT_EQUAL_INT(3, r.audio.playCount);
  }
  {
    // Paused before the backend took it up: 0:00 of the entry, still paused.
    Rig r(3);
    r.audio.asyncStarts = true;
    r.queue.setCurrent(1);
    r.player.setStartPoint(60000, 240000);
    r.player.togglePlayPause();
    r.player.togglePlayPause();
    r.player.cuePrev();
    TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
    TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)r.player.state());
    TEST_ASSERT_EQUAL_INT(1, r.audio.playCount);
    TEST_ASSERT_FALSE(r.audio.playing);
  }
}

// A track that failed (a file that won't open) has no place to go back
// to, whatever its position says (a resume point it was asked to start
// at): prev goes to the entry before.
void test_prev_on_a_failed_track_goes_to_the_entry_before() {
  Rig r(3);
  r.player.play(2);
  r.audio.position = 83000;
  r.audio.failedFlag = true;
  r.player.prev();
  TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
}

// The built-in tracks (tones, click tracks: their position is counted as
// any track's) follow the same rule.
void test_prev_restarts_a_builtin_track() {
  Rig r(0);
  const LibraryIndex::Span b = TrackCatalog::builtins();
  r.player.playNow(b.ids, b.count, 4);
  r.audio.position = 20000;
  r.player.prev();
  TEST_ASSERT_EQUAL_INT(4, r.player.currentIndex());
  TEST_ASSERT_EQUAL_STRING("tone:click120", r.audio.lastPath.c_str());
  TEST_ASSERT_EQUAL_UINT32(0, r.audio.lastStartMs);
  r.player.prev();
  TEST_ASSERT_EQUAL_INT(3, r.player.currentIndex());
}

// Waiting for the headphones: resuming a paused track past 3 s, prev
// makes it wait for the entry's 0:00 (the backend lets the track go);
// waiting on a cued entry, prev is the entry before, still waiting.
// Nothing plays until the wait is released.
void test_prev_while_waiting() {
  Rig r(3);
  TestHold hold;
  r.player.setHold(&hold);
  r.player.play(1);
  r.audio.position = 95000;
  r.player.togglePlayPause();
  hold.hold = true;
  r.player.togglePlayPause();  // waits to resume the paused track
  TEST_ASSERT_EQUAL_INT((int)PlayState::Waiting, (int)r.player.state());
  r.player.prev();
  TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Waiting, (int)r.player.state());
  TEST_ASSERT_FALSE(r.audio.playing);
  TEST_ASSERT_EQUAL_INT(1, r.audio.playCount);
  r.player.prev();  // cued at 0:00: the entry before, still waiting
  TEST_ASSERT_EQUAL_INT(0, r.player.currentIndex());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Waiting, (int)r.player.state());
  TEST_ASSERT_EQUAL_INT(1, r.audio.playCount);
  hold.hold = false;
  r.player.release();
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
  TEST_ASSERT_EQUAL_STRING("/music/a.mp3", r.audio.lastPath.c_str());
  TEST_ASSERT_EQUAL_UINT32(0, r.audio.lastStartMs);
}

// A restart is no skip, no end and no edit: "pause after this track"
// stays for the track's natural end (then the next entry, paused), and
// the timer's count of boundary pauses doesn't move.
void test_a_restart_keeps_the_sleep_timers_pause_after_this_track() {
  Rig r(3);
  r.player.play(0);
  r.player.setPauseAfterTrack(true);
  r.audio.position = 230000;
  r.player.prev();
  TEST_ASSERT_EQUAL_INT(0, r.player.currentIndex());
  TEST_ASSERT_TRUE(r.player.pauseAfterTrack());
  TEST_ASSERT_EQUAL_UINT32(0, r.player.timerStops());
  r.player.update(0);  // not an end
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
  TEST_ASSERT_EQUAL_UINT32(0, r.player.timerStops());
  r.audio.finish();
  r.player.update(0);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)r.player.state());
  TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
  TEST_ASSERT_EQUAL_UINT32(1, r.player.timerStops());
  // Paused by the timer, a restart keeps the mark (nothing played).
  Rig q(3);
  q.player.play(0);
  q.audio.position = 60000;
  q.player.pauseByTimer();
  q.player.cuePrev();
  TEST_ASSERT_TRUE(q.player.pausedByTimer());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)q.player.state());
  TEST_ASSERT_EQUAL_INT(0, q.player.currentIndex());
}

// The queue's undo: a restart doesn't touch the queue, so the last edit
// is still the one undone, and undoing it leaves the restarted entry
// playing (it was in the queue then).
void test_a_restart_leaves_the_queues_undo_alone() {
  Rig r(3);
  r.player.play(1);
  const uint32_t more[] = {0, 2};
  TEST_ASSERT_TRUE(r.player.addToQueue(more, 2));
  const QueueModel::Edit edit = r.queue.undoable();
  r.audio.position = 60000;
  r.player.prev();
  TEST_ASSERT_EQUAL((int)edit, (int)r.queue.undoable());
  TEST_ASSERT_EQUAL_UINT32(5, r.queue.size());
  const int plays = r.audio.playCount;
  TEST_ASSERT_TRUE(r.player.undo());
  TEST_ASSERT_EQUAL_UINT32(3, r.queue.size());
  TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
  TEST_ASSERT_EQUAL_INT(plays, r.audio.playCount);  // what plays carries on
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
}

// A start point waiting (the resume point after a boot, qs): prev goes to
// the entry's 0:00 whatever the second (2 s too), and starts nothing,
// stopped or paused; a second prev is the entry before.
void test_prev_on_a_start_point_goes_to_0_and_starts_nothing() {
  uint32_t ms = 0, dur = 0;
  {
    Rig r(3);
    r.queue.setCurrent(1);
    r.player.setStartPoint(2000, 240000);
    r.player.prev();
    TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
    TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)r.player.state());
    TEST_ASSERT_FALSE(r.player.startPoint(&ms, &dur));
    TEST_ASSERT_FALSE(r.player.resumePoint(&ms, &dur));
    TEST_ASSERT_EQUAL_INT(0, r.audio.playCount);
  }
  {
    Rig r(3);
    r.player.play(1);
    r.player.togglePlayPause();
    r.player.setStartPoint(83000, 0);  // qs while paused: the held track let go
    r.player.prev();
    TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
    TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)r.player.state());
    TEST_ASSERT_FALSE(r.player.startPoint(&ms, &dur));
    TEST_ASSERT_EQUAL_INT(1, r.audio.playCount);
    r.player.togglePlayPause();
    TEST_ASSERT_EQUAL_UINT32(0, r.audio.lastStartMs);
  }
}

// ---- gapless playback: the word on what follows, the heard advance ----

// The word names what advance() would start: the next entry; none at the
// end without repeat; the same entry in a queue of one with repeat; none
// while stopped (nothing is sent), with "pause after this track", with the
// gate shut, or with gapless off.
void test_gapless_the_word_is_what_advance_would_start() {
  Rig r(3);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.update(0);
  TEST_ASSERT_TRUE(a.nexts.empty());  // stopped: nothing
  p.play(0);
  TEST_ASSERT_EQUAL_UINT32(1, a.nexts.size());
  TEST_ASSERT_EQUAL_UINT32(0, a.nexts.back().after);
  TEST_ASSERT_TRUE(a.nexts.back().token != 0);
  TEST_ASSERT_EQUAL_STRING("/music/b.mp3", a.nexts.back().path.c_str());
  p.update(0);
  TEST_ASSERT_EQUAL_UINT32(1, a.nexts.size());  // unchanged: not sent again
  p.play(2);
  TEST_ASSERT_EQUAL_STRING("/music/a.mp3", a.nexts.back().path.c_str());  // repeat: wraps
  p.setRepeat(PlaybackController::Repeat::Off);
  p.update(0);
  TEST_ASSERT_EQUAL_UINT32(0, a.nexts.back().token);  // the end: nothing follows
  p.setRepeat(PlaybackController::Repeat::All);
  p.setPauseAfterTrack(true);
  p.update(0);
  TEST_ASSERT_EQUAL_UINT32(0, a.nexts.back().token);
  p.setPauseAfterTrack(false);
  p.update(0);
  TEST_ASSERT_TRUE(a.nexts.back().token != 0);
  p.setGapless(false);
  TEST_ASSERT_EQUAL_UINT32(0, a.nexts.back().token);
  p.setGapless(true);
  TEST_ASSERT_TRUE(a.nexts.back().token != 0);
  struct Shut : PlaybackController::NextGate {
    bool endsHere() const override { return true; }
  } shut;
  p.setNextGate(&shut);
  p.update(0);
  TEST_ASSERT_EQUAL_UINT32(0, a.nexts.back().token);
  p.setNextGate(nullptr);
  Rig one(1);
  one.player.play(0);
  TEST_ASSERT_EQUAL_STRING("/music/a.mp3", one.audio.nexts.back().path.c_str());  // itself, repeated
}

// The same track still next keeps its token (no cut); another track, or
// a new play(), gets a new one.
void test_gapless_tokens() {
  Rig r(3);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.play(0);
  const uint32_t t1 = a.nexts.back().token;
  const uint32_t c = 2;
  p.addToQueue(&c, 1);  // a, b, c, c: b still next
  TEST_ASSERT_EQUAL_UINT32(t1, a.nexts.back().token);
  p.playNext(&c, 1);  // a, c, b, c, c
  TEST_ASSERT_TRUE(a.nexts.back().token != t1);
  TEST_ASSERT_EQUAL_STRING("/music/c.mp3", a.nexts.back().path.c_str());
  const uint32_t t2 = a.nexts.back().token;
  p.play(0);  // a new request: a new token for the same next track
  TEST_ASSERT_EQUAL_STRING("/music/c.mp3", a.nexts.back().path.c_str());
  TEST_ASSERT_TRUE(a.nexts.back().token != t2);
}

// A heard advance moves the entry without a play(), keeps the state,
// drops the start point and names the next one after it.
void test_gapless_an_advance_moves_the_entry_without_a_play() {
  Rig r(3);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.play(0);
  const uint32_t t1 = a.nexts.back().token;
  a.advances.push_back(t1);
  p.update(0);
  TEST_ASSERT_EQUAL_INT(1, p.currentIndex());
  TEST_ASSERT_EQUAL_INT(1, a.playCount);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)p.state());
  TEST_ASSERT_EQUAL_UINT32(t1, a.nexts.back().after);  // the word after b
  TEST_ASSERT_EQUAL_STRING("/music/c.mp3", a.nexts.back().path.c_str());
  TEST_ASSERT_EQUAL_UINT32(1, p.gaplessStats().adopted);
}

// An advance that isn't what comes next any more (an edit too late to cut
// it out): what advance() would start is started.
void test_gapless_a_stale_advance_starts_what_comes_next() {
  Rig r(3);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.play(0);
  const uint32_t t1 = a.nexts.back().token;  // b
  const uint32_t c = 2;
  p.playNext(&c, 1);  // a, c, b, c
  a.advances.push_back(t1);
  p.update(0);
  TEST_ASSERT_EQUAL_INT(1, p.currentIndex());  // c (entry 1)
  TEST_ASSERT_EQUAL_INT(2, a.playCount);
  TEST_ASSERT_EQUAL_STRING("/music/c.mp3", a.lastPath.c_str());
  TEST_ASSERT_EQUAL_UINT32(1, p.gaplessStats().restarted);
}

// An advance comes before an action's own work: a next just after a join
// skips the joined track.
void test_gapless_actions_take_the_advance_first() {
  Rig r(3);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.play(0);
  a.advances.push_back(a.nexts.back().token);
  p.next();
  TEST_ASSERT_EQUAL_INT(2, p.currentIndex());
  TEST_ASSERT_EQUAL_STRING("/music/c.mp3", a.lastPath.c_str());
}

// With "pause after this track" at the advance (chosen too late to cut
// the joined track out): the boundary's pause, the joined entry cued.
void test_gapless_an_advance_with_pause_after_pauses_at_once() {
  Rig r(3);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.play(0);
  const uint32_t t1 = a.nexts.back().token;
  p.setPauseAfterTrack(true);
  a.advances.push_back(t1);
  const int stops = a.stopCount;
  p.update(0);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)p.state());
  TEST_ASSERT_EQUAL_INT(1, p.currentIndex());
  TEST_ASSERT_EQUAL_INT(stops + 1, a.stopCount);
  TEST_ASSERT_TRUE(p.pausedByTimer());
  TEST_ASSERT_FALSE(p.pauseAfterTrack());
}

// A failure after an advance is the joined entry's: the note names it.
void test_gapless_a_failure_after_an_advance_is_the_new_entry_s() {
  Rig r(3);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.play(0);
  a.advances.push_back(a.nexts.back().token);
  p.update(0);
  a.failedFlag = true;
  p.update(0);
  TEST_ASSERT_EQUAL_UINT32(1, p.lastFailure().track);  // b's id
  TEST_ASSERT_EQUAL_INT(2, p.currentIndex());          // skipped to c
}

// ---- repeat and shuffle (docs/QUEUE-MODES.md) ----

using Repeat = PlaybackController::Repeat;

// One: the entry again at its natural end (a play of the same key, gapless
// off), counted.
void test_repeat_one_plays_the_entry_again() {
  Rig r(3);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.setGapless(false);
  p.setRepeat(Repeat::One);
  TEST_ASSERT_EQUAL_INT((int)Repeat::One, (int)p.repeat());
  p.play(1);
  const uint32_t key = r.queue.currentKey();
  a.finish();
  p.update(0);
  TEST_ASSERT_EQUAL_INT(1, p.currentIndex());
  TEST_ASSERT_EQUAL_UINT32(key, r.queue.currentKey());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)p.state());
  TEST_ASSERT_EQUAL_INT(2, a.playCount);
  TEST_ASSERT_EQUAL_STRING("/music/b.mp3", a.lastPath.c_str());
  TEST_ASSERT_EQUAL_UINT32(0, a.lastStartMs);
  TEST_ASSERT_EQUAL_UINT32(1, p.repeats());
  a.finish();
  p.update(0);
  TEST_ASSERT_EQUAL_INT(3, a.playCount);
  TEST_ASSERT_EQUAL_UINT32(2, p.repeats());
  // Paused at the loop's start, nothing more.
  p.update(0);
  TEST_ASSERT_EQUAL_INT(3, a.playCount);
}

// With One, next and prev still move, and wrap at the queue's ends as
// All's do.
void test_repeat_one_next_and_prev_move_and_wrap() {
  Rig r(3);
  PlaybackController& p = r.player;
  p.setRepeat(Repeat::One);
  p.play(2);
  p.next();
  TEST_ASSERT_EQUAL_INT(0, p.currentIndex());
  p.prev();
  TEST_ASSERT_EQUAL_INT(2, p.currentIndex());
  p.cueNext();  // (playing: next)
  TEST_ASSERT_EQUAL_INT(0, p.currentIndex());
  TEST_ASSERT_EQUAL_UINT32(0, p.repeats());  // no skip is a loop
}

// A failure is a skip: it moves on even with One; every track failing in
// a row still stops.
void test_repeat_one_moves_on_from_a_failure() {
  Rig r(3);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.setRepeat(Repeat::One);
  p.play(0);
  a.failedFlag = true;
  p.update(0);
  TEST_ASSERT_EQUAL_INT(1, p.currentIndex());
  TEST_ASSERT_EQUAL_STRING("/music/b.mp3", a.lastPath.c_str());
  Rig all(2);
  all.player.setRepeat(Repeat::One);
  all.audio.failEverything = true;
  all.player.play(0);
  all.player.update(0);
  TEST_ASSERT_EQUAL_INT(1, all.player.currentIndex());
  all.player.update(0);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)all.player.state());
  TEST_ASSERT_EQUAL_INT(2, all.audio.playCount);
}

// A natural end with the position still at 0:00 is an empty track (no
// samples to play: an MP3 that is all delay and padding, a FLAC of 0
// samples; an empty Opus file is refused at its open): a failure, noted
// "no audio in it", so One moves on instead of starting it again at once,
// round and round; alone in the queue it stops, as every track failing
// in a row does; a track that ends a second in loops as ever.
void test_an_end_at_0_00_is_a_failure() {
  Rig r(3);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.setRepeat(Repeat::One);
  p.play(0);
  a.finishedFlag = true;  // (not finish(): the position stays at 0:00)
  p.update(0);
  TEST_ASSERT_EQUAL_INT(1, p.currentIndex());
  TEST_ASSERT_EQUAL_STRING("/music/b.mp3", a.lastPath.c_str());
  TEST_ASSERT_EQUAL_UINT32(1, p.lastFailure().count);
  TEST_ASSERT_EQUAL_UINT32(0, p.lastFailure().track);
  TEST_ASSERT_EQUAL_STRING("no audio in it", p.lastFailure().note);
  TEST_ASSERT_EQUAL_UINT32(0, p.repeats());  // a skip, not a loop
  a.finish();  // b ends a second in: One plays it again
  p.update(0);
  TEST_ASSERT_EQUAL_INT(1, p.currentIndex());
  TEST_ASSERT_EQUAL_INT(3, a.playCount);
  TEST_ASSERT_EQUAL_UINT32(1, p.repeats());
  TEST_ASSERT_EQUAL_UINT32(1, p.lastFailure().count);
  Rig one(1);
  one.player.setRepeat(Repeat::One);
  one.player.play(0);
  one.audio.finishedFlag = true;
  one.player.update(0);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)one.player.state());
  TEST_ASSERT_EQUAL_INT(1, one.audio.playCount);
  TEST_ASSERT_EQUAL_UINT32(1, one.player.lastFailure().count);
  one.player.update(0);
  TEST_ASSERT_EQUAL_INT(1, one.audio.playCount);
}

// The sleep timer wins: "pause after this track" with One cues this same
// entry at 0:00, paused, the timer's; a later play starts it from the top.
void test_repeat_one_with_pause_after_this_track() {
  Rig r(3);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.setRepeat(Repeat::One);
  p.play(1);
  p.setPauseAfterTrack(true);
  p.update(0);
  TEST_ASSERT_EQUAL_UINT32(0, a.nexts.back().token);  // no self-join decoded ahead
  a.position = 200000;
  a.finish();
  p.update(0);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)p.state());
  TEST_ASSERT_EQUAL_INT(1, p.currentIndex());
  TEST_ASSERT_TRUE(p.pausedByTimer());
  TEST_ASSERT_FALSE(p.pauseAfterTrack());
  TEST_ASSERT_EQUAL_UINT32(1, p.timerStops());
  TEST_ASSERT_EQUAL_INT(1, a.playCount);  // nothing started
  TEST_ASSERT_FALSE(a.playing);           // let go: cued
  uint32_t ms = 0, dur = 0;
  TEST_ASSERT_FALSE(p.resumePoint(&ms, &dur));  // at 0:00, nothing to resume in
  TEST_ASSERT_EQUAL_UINT32(0, p.repeats());
  p.togglePlayPause();
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)p.state());
  TEST_ASSERT_EQUAL_STRING("/music/b.mp3", a.lastPath.c_str());
  TEST_ASSERT_EQUAL_UINT32(0, a.lastStartMs);
  TEST_ASSERT_FALSE(p.pausedByTimer());
}

// A start point with no length said (the console's qs) on an entry the
// sleep timer's end-of-track pause cued, Repeat One's (the device check,
// QUEUE-MODES.md section 10 step 14): it takes the length told for the
// entry, which the bar shows meanwhile, so the bar stays live; the
// catalog's hint (0 for a library track) left it inert until a play. An
// entry with no length told keeps the catalog's hint, as before.
void test_a_start_point_on_a_cued_entry_keeps_its_told_length() {
  Rig r(3);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.setRepeat(Repeat::One);
  p.play(1);
  a.duration = 207000;
  TEST_ASSERT_EQUAL_UINT32(0, p.seeks());
  TEST_ASSERT_EQUAL(PlaybackController::Seek::Started, p.seek(r.queue.keyAt(1), 201000, 207000));
  TEST_ASSERT_EQUAL_UINT32(1, p.seeks());  // counted (the card worker's seekSeq)
  TEST_ASSERT_EQUAL(PlaybackController::Seek::Moved, p.seek(r.queue.keyAt(0), 1000, 207000));
  TEST_ASSERT_EQUAL_UINT32(1, p.seeks());  // nothing done: not counted
  p.setPauseAfterTrack(true);
  a.position = 207000;
  a.finish();
  p.update(0);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)p.state());
  TEST_ASSERT_EQUAL_INT(1, p.currentIndex());  // the same entry, cued at 0:00
  a.duration = 0;                              // (let go: the backend knows no length)
  a.position = 0;
  uint32_t pos = 1, len = 1;
  p.shownTime(&pos, &len);
  TEST_ASSERT_EQUAL_UINT32(207000, len);  // live before the start point
  p.setStartPoint(60000, 0);              // qs60
  p.shownTime(&pos, &len);
  TEST_ASSERT_EQUAL_UINT32(60000, pos);
  TEST_ASSERT_EQUAL_UINT32(207000, len);  // and after it
  TEST_ASSERT_EQUAL(PlaybackController::Seek::Waits, p.seek(r.queue.keyAt(1), 90000, len));
  p.togglePlayPause();
  TEST_ASSERT_EQUAL_UINT32(90000, a.lastStartMs);
  TEST_ASSERT_EQUAL_UINT32(207000, a.lastHintMs);
  // Nothing told for the entry (the next one, never played): the catalog's.
  Rig s(3);
  s.player.setStartPoint(60000, 0);
  s.player.shownTime(&pos, &len);
  TEST_ASSERT_EQUAL_UINT32(60000, pos);
  TEST_ASSERT_EQUAL_UINT32(0, len);
}

// The word at the last entry: Off nothing, All the first entry, One the
// entry itself, with a new token each loop (never the heard one).
void test_the_word_for_each_repeat_mode() {
  Rig r(3);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.play(2);
  TEST_ASSERT_EQUAL_STRING("/music/a.mp3", a.nexts.back().path.c_str());  // All (the default)
  p.setRepeat(Repeat::Off);
  TEST_ASSERT_EQUAL_UINT32(0, a.nexts.back().token);
  p.setRepeat(Repeat::One);
  TEST_ASSERT_EQUAL_STRING("/music/c.mp3", a.nexts.back().path.c_str());
  const uint32_t t1 = a.nexts.back().token;
  TEST_ASSERT_TRUE(t1 != 0);
  // The loop heard: the same entry stays current, no play(), a new word.
  a.advances.push_back(t1);
  p.update(0);
  TEST_ASSERT_EQUAL_INT(2, p.currentIndex());
  TEST_ASSERT_EQUAL_INT(1, a.playCount);
  TEST_ASSERT_EQUAL_UINT32(1, p.gaplessStats().adopted);
  TEST_ASSERT_EQUAL_UINT32(1, p.repeats());
  TEST_ASSERT_EQUAL_UINT32(t1, a.nexts.back().after);
  TEST_ASSERT_EQUAL_STRING("/music/c.mp3", a.nexts.back().path.c_str());
  const uint32_t t2 = a.nexts.back().token;
  TEST_ASSERT_TRUE(t2 != 0 && t2 != t1);
  a.advances.push_back(t2);
  p.update(0);
  TEST_ASSERT_EQUAL_UINT32(2, p.repeats());
  TEST_ASSERT_TRUE(a.nexts.back().token != t2);
  // Mid-queue: One's word is the entry itself, All's the next.
  p.play(0);
  TEST_ASSERT_EQUAL_STRING("/music/a.mp3", a.nexts.back().path.c_str());
  p.setRepeat(Repeat::All);
  TEST_ASSERT_EQUAL_STRING("/music/b.mp3", a.nexts.back().path.c_str());
}

// setRepeat() is an action: the word changes before any update().
void test_set_repeat_is_an_action() {
  Rig r(3);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.play(2);
  const size_t words = a.nexts.size();
  p.setRepeat(Repeat::Off);
  TEST_ASSERT_EQUAL_UINT32(words + 1, a.nexts.size());
  TEST_ASSERT_EQUAL_UINT32(0, a.nexts.back().token);
  p.setRepeat(Repeat::One);
  TEST_ASSERT_EQUAL_UINT32(words + 2, a.nexts.size());
  TEST_ASSERT_EQUAL_STRING("/music/c.mp3", a.nexts.back().path.c_str());
  p.setRepeat(Repeat::One);  // the same: nothing new to say
  TEST_ASSERT_EQUAL_UINT32(words + 2, a.nexts.size());
}

// A shuffle toggle changes nothing that plays: playing, paused, waiting,
// stopped with a start point. The same entry in the same state, no play or
// stop; the start point and the length kept; the word to the new next.
void test_set_shuffle_changes_nothing_that_plays() {
  for (int state = 0; state < 4; ++state) {
    Rig r(8);
    FakeAudioBackend& a = r.audio;
    PlaybackController& p = r.player;
    TestHold hold;
    p.setHold(&hold);
    uint32_t ms = 0, dur = 0;
    if (state == 3) {
      r.queue.setCurrent(2);
      p.setStartPoint(83000, 240000);  // stopped, waiting for the next play
    } else {
      if (state == 2) hold.hold = true;
      p.play(2);
      if (state == 1) p.togglePlayPause();
    }
    const PlayState st = p.state();
    const uint32_t key = r.queue.currentKey();
    const int plays = a.playCount, stops = a.stopCount;
    p.setShuffle(true);
    TEST_ASSERT_TRUE(p.shuffle());
    TEST_ASSERT_EQUAL_INT((int)st, (int)p.state());
    TEST_ASSERT_EQUAL_UINT32(key, r.queue.currentKey());
    TEST_ASSERT_EQUAL_INT(2, p.currentIndex());
    TEST_ASSERT_EQUAL_INT(plays, a.playCount);
    TEST_ASSERT_EQUAL_INT(stops, a.stopCount);
    if (state == 3) {
      TEST_ASSERT_TRUE(p.startPoint(&ms, &dur));
      TEST_ASSERT_EQUAL_UINT32(83000, ms);
      TEST_ASSERT_EQUAL_UINT32(240000, dur);
    }
    if (state == 0) {
      // The word names the new next entry at once.
      char want[32];
      r.catalog.path(r.queue.trackAt(3), want, sizeof(want));
      TEST_ASSERT_EQUAL_STRING(want, a.nexts.back().path.c_str());
    }
    p.setShuffle(false);
    TEST_ASSERT_FALSE(p.shuffle());
    TEST_ASSERT_EQUAL_UINT32(key, r.queue.currentKey());
    TEST_ASSERT_EQUAL_INT(2, p.currentIndex());  // (its own place)
    TEST_ASSERT_EQUAL_INT(plays, a.playCount);
    TEST_ASSERT_EQUAL_INT(stops, a.stopCount);
    if (state == 0) TEST_ASSERT_EQUAL_STRING("/music/d.mp3", a.nexts.back().path.c_str());
    if (state == 1) {
      p.togglePlayPause();  // resumes the same held track
      TEST_ASSERT_EQUAL_INT(plays, a.playCount);
      TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)p.state());
    }
  }
}

// Off when the own order has the same next track: the word keeps its token
// (nothing is cut).
void test_shuffle_off_with_the_same_next_keeps_the_word() {
  Rig r(3);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.play(1);  // a [b] c: only c is up next, so on and off keep it next
  const uint32_t t = a.nexts.back().token;
  p.setShuffle(true);
  TEST_ASSERT_EQUAL_UINT32(t, a.nexts.back().token);
  p.setShuffle(false);
  TEST_ASSERT_EQUAL_UINT32(t, a.nexts.back().token);
  TEST_ASSERT_EQUAL_STRING("/music/c.mp3", a.nexts.back().path.c_str());
}

// Play while shuffled: the chosen track first, or (kAnyStart) a random
// one; not shuffled, kAnyStart is the first.
void test_play_now_while_shuffled() {
  Rig r(8);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  const uint32_t ids[] = {0, 1, 2, 3, 4, 5, 6, 7};
  TEST_ASSERT_TRUE(p.playNow(ids, 8, PlaybackController::kAnyStart));
  TEST_ASSERT_EQUAL_INT(0, p.currentIndex());
  TEST_ASSERT_EQUAL_STRING("/music/a.mp3", a.lastPath.c_str());
  p.setShuffle(true);
  TEST_ASSERT_TRUE(p.playNow(ids, 8, 5));
  TEST_ASSERT_EQUAL_INT(0, p.currentIndex());
  TEST_ASSERT_EQUAL_STRING("/music/f.mp3", a.lastPath.c_str());
  TEST_ASSERT_TRUE(p.playNow(ids, 8, PlaybackController::kAnyStart));
  TEST_ASSERT_EQUAL_INT(0, p.currentIndex());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)p.state());
  const uint32_t first = r.queue.currentTrack();
  p.setShuffle(false);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(first), p.currentIndex());  // the given order around it
}

// The queue's cap (QueueModel::kMaxEntries, docs/QUEUE-MODES.md 15)
// through the player: a Play of 6,000 plays its chosen track from the
// window that holds it. The tracks before a tapped start never played:
// with the queue full, Play next and + Queue are refused (nothing to push
// out, 15.8). One track on, the tapped one has played, and makes way;
// nothing that plays changes. A tap on the first entry: nothing before
// it, refused again; a remove makes room.
void test_the_queue_cap_through_the_player() {
  Rig r(8);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  std::vector<uint32_t> ids(6000);
  for (uint32_t i = 0; i < 6000; ++i) ids[i] = i % 8;  // (the ids repeat: the queue doesn't mind)
  TEST_ASSERT_TRUE(p.playNow(ids.data(), 6000, 5500));
  TEST_ASSERT_EQUAL_UINT32(5000, r.queue.size());
  TEST_ASSERT_EQUAL_INT(4500, p.currentIndex());
  TEST_ASSERT_EQUAL_STRING("/music/e.mp3", a.lastPath.c_str());  // 5,500 % 8: e
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)p.state());
  const uint32_t one[] = {7};
  TEST_ASSERT_EQUAL_UINT32(0, r.queue.room());
  TEST_ASSERT_FALSE(p.playNext(one, 1));
  TEST_ASSERT_FALSE(p.addToQueue(one, 1));
  TEST_ASSERT_EQUAL_UINT32(5000, r.queue.size());
  p.next();  // the tapped track played
  const uint32_t tapped = r.queue.keyAt(4500);
  const int plays = a.playCount;
  TEST_ASSERT_TRUE(p.playNext(one, 1));  // it makes room
  TEST_ASSERT_EQUAL_UINT32(5000, r.queue.size());
  TEST_ASSERT_EQUAL_INT(4500, p.currentIndex());
  TEST_ASSERT_EQUAL_UINT32(QueueModel::kNone, r.queue.positionOf(tapped));
  TEST_ASSERT_EQUAL_UINT32(1, r.queue.undoPushed());
  TEST_ASSERT_EQUAL_UINT32(7, r.queue.trackAt(4501));  // right after the current entry
  TEST_ASSERT_EQUAL_INT(plays, a.playCount);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)p.state());
  // The first entry plays: nothing played before it, nothing can go: refused.
  p.play(0);
  const int plays0 = a.playCount;
  const uint32_t content = r.queue.contentVersion();
  TEST_ASSERT_FALSE(p.playNext(one, 1));
  TEST_ASSERT_FALSE(p.addToQueue(one, 1));
  TEST_ASSERT_EQUAL_UINT32(content, r.queue.contentVersion());
  TEST_ASSERT_EQUAL_INT(plays0, a.playCount);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)p.state());
  TEST_ASSERT_EQUAL_INT(0, p.currentIndex());
  const uint32_t at = 4999;
  p.remove(&at, 1);
  TEST_ASSERT_TRUE(p.playNext(one, 1));
  TEST_ASSERT_EQUAL_UINT32(5000, r.queue.size());
  TEST_ASSERT_EQUAL_UINT32(7, r.queue.trackAt(1));
  TEST_ASSERT_EQUAL_INT(plays0, a.playCount);
}

namespace {
// A full queue (the cap, 5,000) of the eight tracks over and over (entry i
// is track i % 8: a, b, ... h, a, ...), played from the first to entry
// `at`, one track after another: the `at` before it played (each heard,
// docs/QUEUE-MODES.md 15.8).
void playFull(Rig& r, uint32_t at) {
  std::vector<uint32_t> ids(QueueModel::kMaxEntries);
  for (uint32_t i = 0; i < ids.size(); ++i) ids[i] = i % 8;
  TEST_ASSERT_TRUE(r.player.playNow(ids.data(), static_cast<uint32_t>(ids.size()), 0));
  for (uint32_t i = 0; i < at; ++i) r.player.next();
  TEST_ASSERT_EQUAL_INT(static_cast<int>(at), r.player.currentIndex());
  TEST_ASSERT_EQUAL_UINT32(at, r.queue.played());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
}
std::vector<uint32_t> keysOf(const QueueModel& q) {
  std::vector<uint32_t> k;
  for (uint32_t i = 0; i < q.size(); ++i) k.push_back(q.keyAt(i));
  return k;
}
}  // namespace

// The push-out (docs/QUEUE-MODES.md 15.8) changes nothing that plays: the
// same entry (its key) plays on, a position or more further up, nothing
// starts or stops, and the word on what follows keeps its token while the
// next entry stays the same (nothing cut), changing only when the add
// itself puts a new entry next. A join heard just before an add is taken
// first: the joined entry is current, never pushed out. Shuffled the same.
void test_a_push_out_changes_nothing_that_plays() {
  for (int shuffled = 0; shuffled < 2; ++shuffled) {
    Rig r(8);
    FakeAudioBackend& a = r.audio;
    PlaybackController& p = r.player;
    p.setRepeat(PlaybackController::Repeat::Off);
    playFull(r, 4500);
    if (shuffled) p.setShuffle(true);  // what is up next shuffled; the 4,500 played stay
    const uint32_t key = r.queue.currentKey();
    const uint32_t nextKey = r.queue.keyAt(4501);
    const int plays = a.playCount, stops = a.stopCount;
    const size_t words = a.nexts.size();
    const uint32_t t = p.offeredToken();
    TEST_ASSERT_EQUAL_UINT32(nextKey, p.offeredKey());
    const uint32_t h = 7;
    TEST_ASSERT_TRUE(p.addToQueue(&h, 1));  // the oldest played entry goes; the next stays next
    TEST_ASSERT_EQUAL_INT(4499, p.currentIndex());
    TEST_ASSERT_EQUAL_UINT32(key, r.queue.currentKey());
    TEST_ASSERT_EQUAL_UINT32(nextKey, r.queue.keyAt(4500));
    TEST_ASSERT_EQUAL_INT(plays, a.playCount);
    TEST_ASSERT_EQUAL_INT(stops, a.stopCount);
    TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)p.state());
    TEST_ASSERT_EQUAL_size_t(words, a.nexts.size());  // nothing sent: nothing cut
    TEST_ASSERT_EQUAL_UINT32(t, p.offeredToken());
    // Play next puts h next: a new word, as with room to spare.
    TEST_ASSERT_TRUE(p.playNext(&h, 1));
    TEST_ASSERT_EQUAL_INT(4498, p.currentIndex());
    TEST_ASSERT_EQUAL_UINT32(key, r.queue.currentKey());
    TEST_ASSERT_TRUE(p.offeredToken() != t);
    TEST_ASSERT_EQUAL_STRING("/music/h.mp3", a.nexts.back().path.c_str());
    TEST_ASSERT_EQUAL_INT(plays, a.playCount);
    // h's join heard, then an add: h is current first (no play), then
    // the oldest entry goes from before it; what followed h follows it.
    a.advances.push_back(p.offeredToken());
    const uint32_t c = 2;
    TEST_ASSERT_TRUE(p.addToQueue(&c, 1));
    TEST_ASSERT_EQUAL_INT(4498, p.currentIndex());  // 4,499 once adopted, less the one pushed out
    TEST_ASSERT_EQUAL_UINT32(7, r.queue.currentTrack());
    TEST_ASSERT_EQUAL_INT(plays, a.playCount);
    TEST_ASSERT_EQUAL_UINT32(1, p.gaplessStats().adopted);
    TEST_ASSERT_EQUAL_UINT32(0, p.gaplessStats().restarted);
    TEST_ASSERT_EQUAL_UINT32(nextKey, p.offeredKey());
  }
}

// Repeat and the push-out (15.8). All: on the last entry the word is the
// first (the oldest played); an add pushes it out and puts its own entry
// next, so the loop is shorter by what went: after the added track it
// wraps to the oldest entry still there. One: the word is the entry
// itself, and stays (nothing cut); the loop goes on. Off: at the last
// entry, an add gives it a next where it would have stopped.
void test_a_push_out_under_each_repeat_mode() {
  const uint32_t c = 2;
  {
    Rig r(8);
    FakeAudioBackend& a = r.audio;
    PlaybackController& p = r.player;
    p.setRepeat(PlaybackController::Repeat::All);
    playFull(r, 4999);  // h
    TEST_ASSERT_EQUAL_STRING("/music/a.mp3", a.nexts.back().path.c_str());  // the first, round again
    const uint32_t t = p.offeredToken();
    TEST_ASSERT_TRUE(p.addToQueue(&c, 1));  // entry 0 (a) goes
    TEST_ASSERT_EQUAL_INT(4998, p.currentIndex());
    TEST_ASSERT_TRUE(p.offeredToken() != t);
    TEST_ASSERT_EQUAL_STRING("/music/c.mp3", a.nexts.back().path.c_str());
    a.finish();
    p.update(0);
    TEST_ASSERT_EQUAL_INT(4999, p.currentIndex());
    TEST_ASSERT_EQUAL_STRING("/music/c.mp3", a.lastPath.c_str());
    TEST_ASSERT_EQUAL_STRING("/music/b.mp3", a.nexts.back().path.c_str());  // round to the oldest left
    a.finish();
    p.update(0);
    TEST_ASSERT_EQUAL_INT(0, p.currentIndex());
    TEST_ASSERT_EQUAL_STRING("/music/b.mp3", a.lastPath.c_str());
  }
  {
    Rig r(8);
    FakeAudioBackend& a = r.audio;
    PlaybackController& p = r.player;
    p.setRepeat(PlaybackController::Repeat::One);
    playFull(r, 2000);  // a
    TEST_ASSERT_EQUAL_STRING("/music/a.mp3", a.nexts.back().path.c_str());  // itself
    const uint32_t t = p.offeredToken();
    const size_t words = a.nexts.size();
    TEST_ASSERT_TRUE(p.addToQueue(&c, 1));
    TEST_ASSERT_TRUE(p.playNext(&c, 1));
    TEST_ASSERT_EQUAL_INT(1998, p.currentIndex());
    TEST_ASSERT_EQUAL_UINT32(t, p.offeredToken());
    TEST_ASSERT_EQUAL_size_t(words, a.nexts.size());
    const int plays = a.playCount;
    a.finish();
    p.update(0);  // One: the same entry again
    TEST_ASSERT_EQUAL_INT(1998, p.currentIndex());
    TEST_ASSERT_EQUAL_STRING("/music/a.mp3", a.lastPath.c_str());
    TEST_ASSERT_EQUAL_INT(plays + 1, a.playCount);
    TEST_ASSERT_EQUAL_UINT32(1, p.repeats());
  }
  {
    Rig r(8);
    FakeAudioBackend& a = r.audio;
    PlaybackController& p = r.player;
    p.setRepeat(PlaybackController::Repeat::Off);
    playFull(r, 4999);  // h, the last: nothing follows
    TEST_ASSERT_EQUAL_UINT32(0, p.offeredToken());
    TEST_ASSERT_TRUE(p.addToQueue(&c, 1));
    TEST_ASSERT_EQUAL_INT(4998, p.currentIndex());
    TEST_ASSERT_EQUAL_STRING("/music/c.mp3", a.nexts.back().path.c_str());
    a.finish();
    p.update(0);
    TEST_ASSERT_EQUAL_INT(4999, p.currentIndex());
    TEST_ASSERT_EQUAL_STRING("/music/c.mp3", a.lastPath.c_str());
    a.finish();
    p.update(0);  // Off: the end
    TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)p.state());
    TEST_ASSERT_EQUAL_INT(4999, p.currentIndex());
  }
}

// The Previous button's history is the queue's positions before the
// current one: what an add pushed out is gone from it. With every played
// entry gone (the current one first), prev at the first entry: Off, the
// first again from 0:00; All, round to the last.
void test_prev_after_a_push_out() {
  Rig r(8);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.setRepeat(PlaybackController::Repeat::Off);
  playFull(r, 3);  // d
  const uint32_t h = 7;
  TEST_ASSERT_TRUE(p.addToQueue(&h, 1));  // a goes
  TEST_ASSERT_EQUAL_INT(2, p.currentIndex());
  p.prev();  // within its first 3 s: the entry before
  TEST_ASSERT_EQUAL_STRING("/music/c.mp3", a.lastPath.c_str());
  p.prev();
  TEST_ASSERT_EQUAL_STRING("/music/b.mp3", a.lastPath.c_str());
  TEST_ASSERT_EQUAL_INT(0, p.currentIndex());
  const int plays = a.playCount;
  p.prev();  // the first now: itself again (a is gone)
  TEST_ASSERT_EQUAL_INT(0, p.currentIndex());
  TEST_ASSERT_EQUAL_STRING("/music/b.mp3", a.lastPath.c_str());
  TEST_ASSERT_EQUAL_INT(plays + 1, a.playCount);
  // d again (entry 2), and an add of 3 that takes every played entry (2)
  // and then fits only 2: d first.
  p.play(2);
  const uint32_t three[] = {7, 7, 7};
  TEST_ASSERT_TRUE(p.addToQueue(three, 3));
  TEST_ASSERT_EQUAL_INT(0, p.currentIndex());
  TEST_ASSERT_EQUAL_UINT32(3, r.queue.currentTrack());
  TEST_ASSERT_EQUAL_UINT32(2, r.queue.undoPushed());
  p.setRepeat(PlaybackController::Repeat::All);
  p.prev();
  TEST_ASSERT_EQUAL_INT(4999, p.currentIndex());
  TEST_ASSERT_EQUAL_STRING("/music/h.mp3", a.lastPath.c_str());
}

// The Undo of an add that pushed out (the toast's, or the console's qu):
// what went comes back where it was, and what plays plays on (the same
// entry, at its old position, nothing started). Once the player moved on
// into the add, the Undo goes back to the entry that was current, as any
// add's Undo does.
void test_undo_of_a_push_out_through_the_player() {
  Rig r(8);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  playFull(r, 100);  // e
  const std::vector<uint32_t> before = keysOf(r.queue);
  const int plays = a.playCount;
  const uint32_t twelve[12] = {7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7};
  TEST_ASSERT_TRUE(p.addToQueue(twelve, 12));
  TEST_ASSERT_EQUAL_INT(88, p.currentIndex());
  TEST_ASSERT_EQUAL_UINT32(12, r.queue.undoPushed());
  TEST_ASSERT_TRUE(p.undo());
  TEST_ASSERT_EQUAL_INT(100, p.currentIndex());
  TEST_ASSERT_TRUE(keysOf(r.queue) == before);
  TEST_ASSERT_EQUAL_INT(plays, a.playCount);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)p.state());
  // Play next, then on into it; the Undo: the entry that was current.
  const uint32_t c = 2;
  TEST_ASSERT_TRUE(p.playNext(&c, 1));
  TEST_ASSERT_EQUAL_INT(99, p.currentIndex());
  p.next();
  TEST_ASSERT_EQUAL_STRING("/music/c.mp3", a.lastPath.c_str());
  TEST_ASSERT_TRUE(p.undo());
  TEST_ASSERT_EQUAL_INT(100, p.currentIndex());
  TEST_ASSERT_EQUAL_STRING("/music/e.mp3", a.lastPath.c_str());
  TEST_ASSERT_TRUE(keysOf(r.queue) == before);
}

// What an add did is read off the queue after the call
// (queueview::addOutcome()), never worked out before it: the call takes a
// heard gapless join first, which moves the current entry, and what an add
// can push out with it (docs/QUEUE-MODES.md 15.8). Repeat All on a full
// queue's last entry, its join round to the first heard: room() read
// before says 4,999, but the add finds the first entry current and nothing
// played before it, and is refused (the refusal's note, not "Not enough
// memory"). Entry 100 with its join to 101 heard: a + Queue of 300 takes
// 101 and pushes out 101, the first of them at 4,899 (not 100, 100 and
// 4,900, as read before). Play next the same, right after the entry the
// join made current. An add to an empty queue: its first is current.
void test_an_add_is_read_after_a_heard_join() {
  const uint32_t c = 2;
  {
    Rig r(8);
    FakeAudioBackend& a = r.audio;
    PlaybackController& p = r.player;
    p.setRepeat(PlaybackController::Repeat::All);
    playFull(r, 4999);
    TEST_ASSERT_EQUAL_UINT32(4999, r.queue.room());  // (stale by the time the add looks)
    a.advances.push_back(p.offeredToken());          // the first entry's join, heard
    const uint32_t sizeBefore = r.queue.size();
    const bool ok = p.addToQueue(&c, 1);
    TEST_ASSERT_FALSE(ok);
    TEST_ASSERT_EQUAL_INT(0, p.currentIndex());
    const queueview::AddOutcome o = queueview::addOutcome(r.queue, sizeBefore, 1, false, ok);
    TEST_ASSERT_TRUE(o.refused);
    TEST_ASSERT_EQUAL_UINT32(0, o.took);
    TEST_ASSERT_EQUAL_UINT32(0, o.pushed);
    TEST_ASSERT_EQUAL_UINT32(QueueModel::kNone, o.first);
  }
  {
    Rig r(8);
    FakeAudioBackend& a = r.audio;
    PlaybackController& p = r.player;
    p.setRepeat(PlaybackController::Repeat::Off);
    playFull(r, 100);
    TEST_ASSERT_EQUAL_UINT32(100, r.queue.pushedBy(300));  // (stale too)
    a.advances.push_back(p.offeredToken());               // 101's join, heard
    const std::vector<uint32_t> many(300, c);
    uint32_t sizeBefore = r.queue.size();
    bool ok = p.addToQueue(many.data(), 300);
    TEST_ASSERT_TRUE(ok);
    queueview::AddOutcome o = queueview::addOutcome(r.queue, sizeBefore, 300, false, ok);
    TEST_ASSERT_FALSE(o.refused);
    TEST_ASSERT_EQUAL_UINT32(101, o.took);
    TEST_ASSERT_EQUAL_UINT32(101, o.pushed);
    TEST_ASSERT_EQUAL_UINT32(4899, o.first);
    TEST_ASSERT_EQUAL_UINT32(7, r.queue.trackAt(o.first - 1));  // the last entry before the add (h)
    for (uint32_t i = o.first; i < 5000; ++i) TEST_ASSERT_EQUAL_UINT32(c, r.queue.trackAt(i));
    TEST_ASSERT_EQUAL_INT(0, p.currentIndex());
    // Its Undo (the 101 back, the 101 added gone), then Play next with a
    // join heard again: right after the entry the join made current.
    TEST_ASSERT_TRUE(p.undo());
    TEST_ASSERT_EQUAL_INT(101, p.currentIndex());
    a.advances.push_back(p.offeredToken());  // 102's join, heard
    sizeBefore = r.queue.size();
    const uint32_t three[] = {c, c, c};
    ok = p.playNext(three, 3);
    TEST_ASSERT_TRUE(ok);
    o = queueview::addOutcome(r.queue, sizeBefore, 3, true, ok);
    TEST_ASSERT_EQUAL_UINT32(3, o.took);
    TEST_ASSERT_EQUAL_UINT32(3, o.pushed);
    TEST_ASSERT_EQUAL_INT(99, p.currentIndex());  // 102 once the join was taken, less the 3
    TEST_ASSERT_EQUAL_UINT32(100, o.first);
    for (uint32_t i = 0; i < 3; ++i) TEST_ASSERT_EQUAL_UINT32(c, r.queue.trackAt(o.first + i));
  }
  {
    QueueModel q;
    const uint32_t three[] = {c, c, c};
    TEST_ASSERT_TRUE(q.insertNext(three, 3));
    const queueview::AddOutcome o = queueview::addOutcome(q, 0, 3, true, true);
    TEST_ASSERT_EQUAL_UINT32(3, o.took);
    TEST_ASSERT_EQUAL_UINT32(0, o.first);
    TEST_ASSERT_EQUAL_UINT32(0, queueview::addOutcome(q, 3, 0, true, true).took);  // nothing asked
  }
}

// Shuffle all (Ui::shuffleAll()): a Play that turns shuffle on, one edit;
// its Undo puts back the queue and the mode it found (docs/QUEUE-MODES.md
// section 2.6).
void test_shuffle_all_and_its_undo() {
  const uint32_t ids[] = {0, 1, 2, 3, 4, 5, 6, 7};
  {
    // Over a queue that plays, shuffle off.
    Rig r(8);
    FakeAudioBackend& a = r.audio;
    PlaybackController& p = r.player;
    p.play(2);
    TEST_ASSERT_TRUE(p.playNow(ids, 8, PlaybackController::kAnyStart, true));
    TEST_ASSERT_TRUE(p.shuffle());
    TEST_ASSERT_EQUAL_INT(0, p.currentIndex());
    TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)p.state());
    TEST_ASSERT_TRUE(p.undo());
    TEST_ASSERT_FALSE(p.shuffle());
    TEST_ASSERT_EQUAL_INT(2, p.currentIndex());  // the track that was current, in its own order
    TEST_ASSERT_EQUAL_STRING("/music/c.mp3", a.lastPath.c_str());
    TEST_ASSERT_EQUAL_STRING("/music/d.mp3", a.nexts.back().path.c_str());  // the word: the own order's next
    for (uint32_t i = 0; i < 8; ++i) TEST_ASSERT_EQUAL_UINT32(i, r.queue.trackAt(i));
  }
  {
    // From an empty queue (the empty states' button): empty, stopped and
    // off again, not "shuffle on" over nothing.
    Rig r(8);
    PlaybackController& p = r.player;
    p.clearQueue();
    TEST_ASSERT_TRUE(p.playNow(ids, 8, PlaybackController::kAnyStart, true));
    TEST_ASSERT_TRUE(p.shuffle());
    TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)p.state());
    TEST_ASSERT_TRUE(p.undo());
    TEST_ASSERT_FALSE(p.shuffle());
    TEST_ASSERT_FALSE(p.hasTrack());
    TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)p.state());
  }
  {
    // Already shuffled: it stays on.
    Rig r(8);
    PlaybackController& p = r.player;
    p.setShuffle(true);
    TEST_ASSERT_TRUE(p.playNow(ids, 8, PlaybackController::kAnyStart, true));
    TEST_ASSERT_TRUE(p.undo());
    TEST_ASSERT_TRUE(p.shuffle());
  }
}

// ---- resume anchors (docs/SEEK.md section 5) ----

namespace {
ResumeAnchor anchorAt(uint64_t sample) {
  ResumeAnchor a;
  a.kind = ResumeAnchor::Kind::Mp3;
  a.exact = true;
  a.rate = 44100;
  a.sample = sample;
  a.fileSize = 5000000;
  a.prerollByte = 100000;
  a.frameByte = 103000;
  a.skip = 77;
  a.frameHash = 0xBEEF;
  return a;
}
}  // namespace

// A start point with an anchor (the resume point after a boot): it reaches
// the backend with the play, once; QueueSaver reads it back meanwhile.
void test_a_start_points_anchor_reaches_the_play_once() {
  Rig r(3);
  r.audio.anchorsOn = true;
  r.queue.setCurrent(1);
  const ResumeAnchor a = anchorAt(3660300);
  r.player.setStartPoint(83000, 240000, &a);
  uint32_t ms = 0, dur = 0;
  ResumeAnchor got;
  TEST_ASSERT_TRUE(r.player.startPoint(&ms, &dur, &got));
  TEST_ASSERT_TRUE(got == a);
  got = ResumeAnchor{};
  TEST_ASSERT_TRUE(r.player.resumePoint(&ms, &dur, &got));
  TEST_ASSERT_TRUE(got == a);
  r.player.togglePlayPause();
  TEST_ASSERT_EQUAL_UINT32(83000, r.audio.lastStartMs);
  TEST_ASSERT_EQUAL_UINT32(240000, r.audio.lastHintMs);
  TEST_ASSERT_TRUE(r.audio.lastAnchor == a);
  TEST_ASSERT_EQUAL_INT(1, r.audio.anchoredPlays);
  // Played again: from its start, no anchor.
  r.player.play(1);
  TEST_ASSERT_FALSE(r.audio.lastAnchor.valid());
  TEST_ASSERT_EQUAL_INT(1, r.audio.anchoredPlays);
}

// The anchor goes with its start point: next, another entry, an edit that
// changes the entry, prev's restart; a qs (a second without one) replaces
// an older anchor.
void test_a_start_points_anchor_goes_with_it() {
  const ResumeAnchor a = anchorAt(3660300);
  {
    Rig r(3);
    r.audio.anchorsOn = true;
    r.queue.setCurrent(1);
    r.player.setStartPoint(83000, 0, &a);
    r.player.next();
    TEST_ASSERT_FALSE(r.audio.lastAnchor.valid());
    TEST_ASSERT_EQUAL_INT(0, r.audio.anchoredPlays);
  }
  {
    Rig r(3);
    r.audio.anchorsOn = true;
    r.queue.setCurrent(1);
    r.player.setStartPoint(83000, 0, &a);
    r.player.play(2);
    TEST_ASSERT_EQUAL_INT(0, r.audio.anchoredPlays);
  }
  {
    Rig r(3);
    r.audio.anchorsOn = true;
    r.queue.setCurrent(1);
    r.player.setStartPoint(83000, 0, &a);
    const uint32_t pos = 1;
    r.player.remove(&pos, 1);
    TEST_ASSERT_TRUE(r.player.undo());
    uint32_t ms, dur;
    ResumeAnchor got;
    TEST_ASSERT_FALSE(r.player.startPoint(&ms, &dur, &got));
    r.player.play(1);
    TEST_ASSERT_EQUAL_INT(0, r.audio.anchoredPlays);
  }
  {
    Rig r(3);
    r.audio.anchorsOn = true;
    r.queue.setCurrent(1);
    r.player.setStartPoint(83000, 0, &a);
    r.player.setStartPoint(90000, 0);  // qs90: no anchor
    uint32_t ms, dur;
    ResumeAnchor got = a;
    TEST_ASSERT_TRUE(r.player.startPoint(&ms, &dur, &got));
    TEST_ASSERT_EQUAL_UINT32(90000, ms);
    TEST_ASSERT_FALSE(got.valid());
    r.player.togglePlayPause();
    TEST_ASSERT_EQUAL_UINT32(90000, r.audio.lastStartMs);
    TEST_ASSERT_FALSE(r.audio.lastAnchor.valid());
  }
  {
    Rig r(3);
    r.audio.anchorsOn = true;
    r.queue.setCurrent(1);
    r.player.setStartPoint(83000, 0, &a);
    r.player.prev();  // its 0:00
    r.player.togglePlayPause();
    TEST_ASSERT_EQUAL_UINT32(0, r.audio.lastStartMs);
    TEST_ASSERT_EQUAL_INT(0, r.audio.anchoredPlays);
  }
}

// resumePoint(): while paused, the backend's anchor for the held track
// (none from a backend without anchors); while a start point waits, its
// own; playing: nothing.
void test_the_resume_point_carries_the_held_tracks_anchor() {
  Rig r(2);
  r.audio.anchorsOn = true;
  r.player.play(0);
  r.audio.position = 42500;
  r.audio.duration = 200000;
  r.audio.held = anchorAt(1874250);
  uint32_t ms = 0, dur = 0;
  ResumeAnchor got;
  TEST_ASSERT_FALSE(r.player.resumePoint(&ms, &dur, &got));  // playing
  r.player.togglePlayPause();
  TEST_ASSERT_TRUE(r.player.resumePoint(&ms, &dur, &got));
  TEST_ASSERT_EQUAL_UINT32(42500, ms);
  TEST_ASSERT_TRUE(got == r.audio.held);
  r.audio.held = ResumeAnchor{};  // (G0, a built-in track: none)
  got = anchorAt(1);
  TEST_ASSERT_TRUE(r.player.resumePoint(&ms, &dur, &got));
  TEST_ASSERT_FALSE(got.valid());
  // A start point while paused (qs): its own, none.
  r.audio.held = anchorAt(1874250);
  r.player.setStartPoint(60000, 0);
  got = anchorAt(1);
  TEST_ASSERT_TRUE(r.player.resumePoint(&ms, &dur, &got));
  TEST_ASSERT_EQUAL_UINT32(60000, ms);
  TEST_ASSERT_FALSE(got.valid());
}

// stopKeepingPlace() (the benches borrow the backend): the start point it
// sets keeps the backend's anchor, which the next play gets; none while
// the backend hasn't taken its start up yet.
void test_stop_keeping_place_keeps_the_backends_anchor() {
  {
    Rig r(2);
    r.audio.anchorsOn = true;
    r.player.play(0);
    r.audio.position = 42500;
    r.audio.held = anchorAt(1874250);
    r.player.togglePlayPause();
    TEST_ASSERT_TRUE(r.player.stopKeepingPlace());
    uint32_t ms = 0, dur = 0;
    ResumeAnchor got;
    TEST_ASSERT_TRUE(r.player.startPoint(&ms, &dur, &got));
    TEST_ASSERT_EQUAL_UINT32(42500, ms);
    TEST_ASSERT_TRUE(got == r.audio.held);
    r.player.togglePlayPause();
    TEST_ASSERT_TRUE(r.audio.lastAnchor == anchorAt(1874250));
  }
  {
    Rig r(2);
    r.audio.anchorsOn = true;
    r.audio.asyncStarts = true;
    r.audio.held = anchorAt(1874250);
    r.player.play(0);
    r.player.setStartPoint(30000, 0);  // playing: starts there (not taken up yet)
    TEST_ASSERT_TRUE(r.player.stopKeepingPlace());
    uint32_t ms = 0, dur = 0;
    ResumeAnchor got = anchorAt(1);
    TEST_ASSERT_TRUE(r.player.startPoint(&ms, &dur, &got));
    TEST_ASSERT_EQUAL_UINT32(30000, ms);
    TEST_ASSERT_FALSE(got.valid());
  }
}

// A backend without anchors (every fake but this one's anchorsOn): starts
// and resume points as before, by the millisecond.
void test_a_backend_without_anchors_is_as_before() {
  Rig r(2);
  const ResumeAnchor a = anchorAt(3660300);
  r.player.setStartPoint(83000, 240000, &a);
  r.player.togglePlayPause();
  TEST_ASSERT_EQUAL_UINT32(83000, r.audio.lastStartMs);  // the 3-argument play()
  TEST_ASSERT_EQUAL_UINT32(240000, r.audio.lastHintMs);
  r.audio.position = 90000;
  r.player.togglePlayPause();
  uint32_t ms = 0, dur = 0;
  ResumeAnchor got = a;
  TEST_ASSERT_TRUE(r.player.resumePoint(&ms, &dur, &got));
  TEST_ASSERT_EQUAL_UINT32(90000, ms);
  TEST_ASSERT_FALSE(got.valid());
}

// ---- Now Playing's seek bar: seek() (docs/SEEK-BAR.md section 5) ----

namespace {
constexpr uint32_t kL = 245000;  // 4:05
}  // namespace

// Playing: it starts there now (one play, with the bar's length as the
// hint); until the backend takes it up, where it was asked to start is the
// position (and prev restarts the entry).
void test_a_seek_while_playing_starts_there_now() {
  Rig r(2);
  r.player.play(0);
  r.audio.position = 30000;
  r.audio.duration = kL;
  TEST_ASSERT_EQUAL(PlaybackController::Seek::Started, r.player.seek(r.queue.keyAt(0), 90000, kL));
  TEST_ASSERT_EQUAL_INT(2, r.audio.playCount);
  TEST_ASSERT_EQUAL_UINT32(90000, r.audio.lastStartMs);
  TEST_ASSERT_EQUAL_UINT32(kL, r.audio.lastHintMs);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
  uint32_t ms = 0, dur = 0;
  TEST_ASSERT_FALSE(r.player.startPoint(&ms, &dur));
  TEST_ASSERT_FALSE(r.player.pendingStart(&ms));  // (this fake takes every start at once)
  // A backend that takes the start up later (the Core2's decode task).
  Rig q(2);
  q.audio.asyncStarts = true;
  q.player.play(0);
  q.audio.take();
  q.audio.position = 30000;
  q.audio.duration = kL;
  TEST_ASSERT_FALSE(q.player.pendingStart(&ms));
  TEST_ASSERT_EQUAL(PlaybackController::Seek::Started, q.player.seek(q.queue.keyAt(0), 90000, kL));
  TEST_ASSERT_TRUE(q.player.pendingStart(&ms));
  TEST_ASSERT_EQUAL_UINT32(90000, ms);
  TEST_ASSERT_EQUAL_UINT32(30000, q.audio.positionMs());  // still the run before's
  TEST_ASSERT_EQUAL(PlaybackController::Prev::Restart, q.player.prevAction());
  q.audio.take();
  TEST_ASSERT_FALSE(q.player.pendingStart(&ms));
  TEST_ASSERT_EQUAL_UINT32(90000, q.audio.positionMs());
}

// 0:00 is prev's restart in every state (a start point of 0 only clears
// one): playing, a play from 0:00; paused, still paused at 0:00, the held
// track let go, nothing to resume at; stopped on a start point, it goes.
void test_a_seek_to_0_is_prevs_restart_in_every_state() {
  uint32_t ms = 0, dur = 0;
  {
    Rig r(2);
    r.player.play(0);
    r.audio.position = 60000;
    TEST_ASSERT_EQUAL(PlaybackController::Seek::Started, r.player.seek(r.queue.keyAt(0), 0, kL));
    TEST_ASSERT_EQUAL_INT(2, r.audio.playCount);
    TEST_ASSERT_EQUAL_UINT32(0, r.audio.lastStartMs);
    TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
  }
  {
    Rig r(2);
    r.player.play(0);
    r.audio.position = 60000;
    r.player.togglePlayPause();
    TEST_ASSERT_EQUAL(PlaybackController::Seek::Waits, r.player.seek(r.queue.keyAt(0), 0, kL));
    TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)r.player.state());
    TEST_ASSERT_EQUAL_INT(1, r.audio.stopCount);
    TEST_ASSERT_EQUAL_INT(1, r.audio.playCount);
    TEST_ASSERT_FALSE(r.player.startPoint(&ms, &dur));
    TEST_ASSERT_FALSE(r.player.resumePoint(&ms, &dur));
    r.player.togglePlayPause();
    TEST_ASSERT_EQUAL_INT(2, r.audio.playCount);
    TEST_ASSERT_EQUAL_UINT32(0, r.audio.lastStartMs);
  }
  {
    Rig r(2);
    r.queue.setCurrent(1);
    r.player.setStartPoint(83000, kL);  // the resume point, after a boot
    TEST_ASSERT_EQUAL(PlaybackController::Seek::Waits, r.player.seek(r.queue.keyAt(1), 0, kL));
    TEST_ASSERT_FALSE(r.player.startPoint(&ms, &dur));
    TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)r.player.state());
    TEST_ASSERT_EQUAL_INT(0, r.audio.playCount);
  }
  {
    // The contrast: setStartPoint(0) while playing starts nothing.
    Rig r(2);
    r.player.play(0);
    r.audio.position = 60000;
    r.player.setStartPoint(0, kL);
    TEST_ASSERT_EQUAL_INT(1, r.audio.playCount);
  }
}

// Paused: the held track is let go once (the stop keeps the run's index),
// the state stays Paused, and the seek is the resume point (no anchor: the
// old one was the paused sample's), which QueueSaver saves in the same pass
// (its anchor changed). Play starts there, by the second.
void test_a_seek_while_paused_lets_the_track_go_and_is_the_resume_point() {
  Rig r(2);
  r.audio.anchorsOn = true;
  r.player.play(0);
  r.audio.position = 30000;
  r.audio.duration = kL;
  r.audio.held = anchorAt(1323000);
  r.player.togglePlayPause();
  uint32_t ms = 0, dur = 0;
  ResumeAnchor got;
  TEST_ASSERT_TRUE(r.player.resumePoint(&ms, &dur, &got));
  TEST_ASSERT_EQUAL_UINT32(30000, ms);
  TEST_ASSERT_TRUE(got == r.audio.held);
  TEST_ASSERT_EQUAL(PlaybackController::Seek::Waits, r.player.seek(r.queue.keyAt(0), 120000, kL));
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)r.player.state());
  TEST_ASSERT_EQUAL_INT(1, r.audio.stopCount);
  got = anchorAt(1);
  TEST_ASSERT_TRUE(r.player.resumePoint(&ms, &dur, &got));
  TEST_ASSERT_EQUAL_UINT32(120000, ms);
  TEST_ASSERT_EQUAL_UINT32(kL, dur);
  TEST_ASSERT_FALSE(got.valid());
  // A second paused seek: no second stop.
  TEST_ASSERT_EQUAL(PlaybackController::Seek::Waits, r.player.seek(r.queue.keyAt(0), 150000, kL));
  TEST_ASSERT_EQUAL_INT(1, r.audio.stopCount);
  TEST_ASSERT_EQUAL(PlaybackController::Seek::Waits, r.player.seek(r.queue.keyAt(0), 120000, kL));
  TEST_ASSERT_EQUAL_INT(1, r.audio.playCount);
  r.player.togglePlayPause();
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
  TEST_ASSERT_EQUAL_INT(2, r.audio.playCount);
  TEST_ASSERT_EQUAL_UINT32(120000, r.audio.lastStartMs);
  TEST_ASSERT_EQUAL_UINT32(kL, r.audio.lastHintMs);
  TEST_ASSERT_EQUAL_INT(0, r.audio.anchoredPlays);
}

// Waiting for the headphones: the start point waits with it; the release
// (they connected, or Play on speaker) starts there, and so does a play
// after the wait was cancelled.
void test_a_seek_while_waiting_starts_there_when_they_connect() {
  {
    Rig r(2);
    TestHold hold;
    r.player.setHold(&hold);
    hold.hold = true;
    r.player.play(0);
    TEST_ASSERT_EQUAL_INT((int)PlayState::Waiting, (int)r.player.state());
    TEST_ASSERT_EQUAL(PlaybackController::Seek::Waits, r.player.seek(r.queue.keyAt(0), 60000, kL));
    TEST_ASSERT_EQUAL_INT((int)PlayState::Waiting, (int)r.player.state());
    uint32_t ms = 0, dur = 0;
    TEST_ASSERT_TRUE(r.player.startPoint(&ms, &dur));
    TEST_ASSERT_EQUAL_UINT32(60000, ms);
    TEST_ASSERT_EQUAL_INT(0, r.audio.playCount);
    r.player.release();
    TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
    TEST_ASSERT_EQUAL_UINT32(60000, r.audio.lastStartMs);
  }
  {
    Rig r(2);
    TestHold hold;
    r.player.setHold(&hold);
    hold.hold = true;
    r.player.play(0);
    TEST_ASSERT_EQUAL(PlaybackController::Seek::Waits, r.player.seek(r.queue.keyAt(0), 60000, kL));
    r.player.cancelWait();
    TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)r.player.state());
    hold.hold = false;
    r.player.togglePlayPause();
    TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
    TEST_ASSERT_EQUAL_UINT32(60000, r.audio.lastStartMs);
  }
  {
    // Playing when the hold comes (the headphones dropped): it waits there.
    Rig r(2);
    TestHold hold;
    r.player.setHold(&hold);
    r.player.play(0);
    hold.hold = true;
    TEST_ASSERT_EQUAL(PlaybackController::Seek::Waits, r.player.seek(r.queue.keyAt(0), 60000, kL));
    TEST_ASSERT_EQUAL_INT((int)PlayState::Waiting, (int)r.player.state());
    TEST_ASSERT_EQUAL_INT(1, r.audio.playCount);
    hold.hold = false;
    r.player.release();
    TEST_ASSERT_EQUAL_UINT32(60000, r.audio.lastStartMs);
  }
}

// Stopped: the start point waits for the next play, with the bar's length.
void test_a_seek_while_stopped_waits() {
  Rig r(3);
  r.queue.setCurrent(1);
  TEST_ASSERT_EQUAL(PlaybackController::Seek::Waits, r.player.seek(r.queue.keyAt(1), 60000, kL));
  TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)r.player.state());
  TEST_ASSERT_EQUAL_INT(0, r.audio.playCount);
  uint32_t ms = 0, dur = 0;
  TEST_ASSERT_TRUE(r.player.startPoint(&ms, &dur));
  TEST_ASSERT_EQUAL_UINT32(60000, ms);
  TEST_ASSERT_EQUAL_UINT32(kL, dur);
  TEST_ASSERT_TRUE(r.player.resumePoint(&ms, &dur));
  r.player.togglePlayPause();
  TEST_ASSERT_EQUAL_STRING("/music/b.mp3", r.audio.lastPath.c_str());
  TEST_ASSERT_EQUAL_UINT32(60000, r.audio.lastStartMs);
  TEST_ASSERT_EQUAL_UINT32(kL, r.audio.lastHintMs);
}

// The finger's entry isn't current any more: a join heard since (taken
// first, inside seek()), a skip, an empty queue. Nothing is done.
void test_a_seek_for_an_entry_that_moved_does_nothing() {
  uint32_t ms = 0, dur = 0;
  {
    Rig r(3);
    r.player.play(0);
    const uint32_t key0 = r.queue.keyAt(0);
    r.audio.advances.push_back(r.audio.nexts.back().token);  // the join is heard
    TEST_ASSERT_EQUAL(PlaybackController::Seek::Moved, r.player.seek(key0, 120000, kL));
    TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
    TEST_ASSERT_EQUAL_INT(1, r.audio.playCount);
    TEST_ASSERT_FALSE(r.player.startPoint(&ms, &dur));
  }
  {
    Rig r(3);
    r.player.play(0);
    const uint32_t key0 = r.queue.keyAt(0);
    r.player.next();
    TEST_ASSERT_EQUAL(PlaybackController::Seek::Moved, r.player.seek(key0, 120000, kL));
    TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
    TEST_ASSERT_EQUAL_INT(2, r.audio.playCount);
    TEST_ASSERT_FALSE(r.player.startPoint(&ms, &dur));
  }
  {
    Rig r(0);
    TEST_ASSERT_EQUAL(PlaybackController::Seek::NoPlace, r.player.seek(QueueModel::kNone, 120000, kL));
    TEST_ASSERT_EQUAL_INT(0, r.audio.playCount);
  }
}

// Never into the tail (a start in the last 5 s would go to 0:00): the
// length less 6 s, a whole second; a track of 6 s or less: its 0:00.
void test_a_seek_never_asks_the_tail() {
  Rig r(2);
  r.player.play(0);
  r.player.seek(r.queue.keyAt(0), 243000, kL);
  TEST_ASSERT_EQUAL_UINT32(239000, r.audio.lastStartMs);
  r.player.seek(r.queue.keyAt(0), 300000, kL);
  TEST_ASSERT_EQUAL_UINT32(239000, r.audio.lastStartMs);
  TEST_ASSERT_EQUAL_UINT32(239000, trackseek::seekLimitMs(kL));
  TEST_ASSERT_EQUAL_UINT32(kL - 239000 - 1000, trackseek::kTailMs);
  r.player.seek(r.queue.keyAt(0), 3000, 5000);
  TEST_ASSERT_EQUAL_UINT32(0, r.audio.lastStartMs);
  TEST_ASSERT_EQUAL_INT(4, r.audio.playCount);
  TEST_ASSERT_EQUAL_UINT32(0, trackseek::seekLimitMs(6000));
  TEST_ASSERT_EQUAL_UINT32(1000, trackseek::seekLimitMs(7999));
}

// A track that failed, or a length of 0 (the dotted line): nothing at all.
void test_a_seek_on_a_failed_or_unknown_length_track_does_nothing() {
  {
    Rig r(2);
    r.player.play(0);
    r.audio.failedFlag = true;  // (before the update that would skip it)
    TEST_ASSERT_EQUAL(PlaybackController::Seek::NoPlace, r.player.seek(r.queue.keyAt(0), 60000, kL));
    TEST_ASSERT_EQUAL_INT(1, r.audio.playCount);
    TEST_ASSERT_EQUAL_INT(0, r.audio.stopCount);
  }
  {
    Rig r(2);
    r.player.play(0);
    r.player.togglePlayPause();
    TEST_ASSERT_EQUAL(PlaybackController::Seek::NoPlace, r.player.seek(r.queue.keyAt(0), 60000, 0));
    TEST_ASSERT_EQUAL_INT(1, r.audio.playCount);
    TEST_ASSERT_EQUAL_INT(0, r.audio.stopCount);
    uint32_t ms = 0, dur = 0;
    TEST_ASSERT_FALSE(r.player.startPoint(&ms, &dur));
  }
}

// The sleep timer's marks and "pause after this track" stay: a seek is no
// play from a pause, no skip and no end.
void test_a_seek_keeps_the_timers_marks_and_pause_after() {
  Rig r(3);
  r.player.play(0);
  r.player.setPauseAfterTrack(true);
  r.audio.position = 60000;
  TEST_ASSERT_EQUAL(PlaybackController::Seek::Started, r.player.seek(r.queue.keyAt(0), 120000, kL));
  TEST_ASSERT_TRUE(r.player.pauseAfterTrack());
  r.player.pauseByTimer();
  TEST_ASSERT_EQUAL(PlaybackController::Seek::Waits, r.player.seek(r.queue.keyAt(0), 30000, kL));
  TEST_ASSERT_TRUE(r.player.pausedByTimer());
  TEST_ASSERT_TRUE(r.player.pauseAfterTrack());
  TEST_ASSERT_EQUAL(PlaybackController::Seek::Waits, r.player.seek(r.queue.keyAt(0), 0, kL));
  TEST_ASSERT_TRUE(r.player.pausedByTimer());
  TEST_ASSERT_EQUAL_UINT32(0, r.player.timerStops());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)r.player.state());
  // The computer's pause too (the USB visualizer).
  Rig q(2);
  q.player.play(0);
  q.player.pauseByComputer();
  q.player.seek(q.queue.keyAt(0), 30000, kL);
  TEST_ASSERT_TRUE(q.player.pausedByComputer());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)q.player.state());
}

// A seek is a listener's action: the count of failures in a row starts over
// (as after next or prev), so a queue that fails again isn't given up early.
void test_a_seek_resets_the_failures_in_a_row() {
  Rig r(2);
  r.player.play(0);
  r.audio.failedFlag = true;
  r.player.update(0);  // 0 failed: 1 plays (one failure in a row)
  TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
  TEST_ASSERT_EQUAL(PlaybackController::Seek::Started, r.player.seek(r.queue.keyAt(1), 60000, kL));
  r.audio.failedFlag = true;
  r.player.update(0);  // 1 failed: one in a row again, not two (which would stop)
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
  TEST_ASSERT_EQUAL_INT(0, r.player.currentIndex());
}

// lengthHint() belongs to its entry: another entry current, none; the same
// entry again (its track never changes), the same length.
void test_the_length_hint_follows_its_entry() {
  Rig r(3);
  r.player.play(0);
  TEST_ASSERT_EQUAL_UINT32(0, r.player.lengthHint());
  r.audio.position = 60000;
  r.player.seek(r.queue.keyAt(0), 120000, kL);
  TEST_ASSERT_EQUAL_UINT32(kL, r.player.lengthHint());
  r.player.next();
  TEST_ASSERT_EQUAL_UINT32(0, r.player.lengthHint());
  r.player.prev();  // (at 0:00: the entry before)
  TEST_ASSERT_EQUAL_INT(0, r.player.currentIndex());
  TEST_ASSERT_EQUAL_UINT32(kL, r.player.lengthHint());
  // A play's hint (a resume point's length) is noted too.
  r.player.stop();
  r.queue.setCurrent(2);
  r.player.setStartPoint(30000, 180000);
  r.player.togglePlayPause();
  TEST_ASSERT_EQUAL_UINT32(180000, r.player.lengthHint());
}

// Prev's restart while paused lets the track go (the backend knows no
// length then): the length it had stays the hint, so Now Playing keeps
// "0:00 / 4:05" and the seek bar.
void test_prev_restart_while_paused_keeps_the_length() {
  Rig r(2);
  r.player.play(0);
  r.audio.duration = kL;
  r.audio.position = 30000;
  r.player.togglePlayPause();
  r.player.prev();
  TEST_ASSERT_EQUAL_INT(0, r.player.currentIndex());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)r.player.state());
  TEST_ASSERT_EQUAL_UINT32(kL, r.player.lengthHint());
}

// Paused before the backend took a seek's start up: the resume point is
// where it was asked to start (not the run before's second), no anchor.
void test_the_resume_point_while_a_start_is_pending() {
  Rig r(2);
  r.audio.asyncStarts = true;
  r.audio.anchorsOn = true;
  r.player.play(0);
  r.audio.take();
  r.audio.position = 30000;
  r.audio.duration = kL;
  r.audio.held = anchorAt(1323000);
  TEST_ASSERT_EQUAL(PlaybackController::Seek::Started, r.player.seek(r.queue.keyAt(0), 90000, kL));
  r.player.togglePlayPause();
  uint32_t ms = 0, dur = 0;
  ResumeAnchor got = anchorAt(1);
  TEST_ASSERT_TRUE(r.player.resumePoint(&ms, &dur, &got));
  TEST_ASSERT_EQUAL_UINT32(90000, ms);
  TEST_ASSERT_EQUAL_UINT32(kL, dur);
  TEST_ASSERT_FALSE(got.valid());
  r.audio.take();  // taken up (paused): the backend's own again
  r.audio.position = 90000;
  TEST_ASSERT_TRUE(r.player.resumePoint(&ms, &dur, &got));
  TEST_ASSERT_TRUE(got == r.audio.held);
}

// What Now Playing shows (shownTime(), the snapshot's): a skip's start the
// backend hasn't taken up yet is 0:00 with no length, never the track
// before's, which the backend still gives until its decode task takes the
// request up (the seek bar would seek the new entry by it); then the
// backend's. A seek's pending start: its target and the bar's length. A
// backend that knows no length: the one told, unless the track failed.
void test_the_shown_time_never_lends_the_track_befores_length() {
  Rig r(2);
  uint32_t pos = 1, len = 1;
  r.player.shownTime(&pos, &len);  // (stopped at entry 0, nothing held, no record)
  TEST_ASSERT_EQUAL_UINT32(0, pos);
  TEST_ASSERT_EQUAL_UINT32(0, len);
  r.audio.asyncStarts = true;
  r.player.play(0);
  r.audio.take();
  r.audio.position = 120000;
  r.audio.duration = 300000;
  r.player.shownTime(&pos, &len);
  TEST_ASSERT_EQUAL_UINT32(120000, pos);
  TEST_ASSERT_EQUAL_UINT32(300000, len);
  r.player.next();  // pending: the backend still says the last track's
  TEST_ASSERT_EQUAL_UINT32(300000, r.audio.durationMs());
  r.player.shownTime(&pos, &len);
  TEST_ASSERT_EQUAL_UINT32(0, pos);
  TEST_ASSERT_EQUAL_UINT32(0, len);  // not known: the bar is inert
  r.audio.take();
  r.audio.duration = 180000;
  r.player.shownTime(&pos, &len);
  TEST_ASSERT_EQUAL_UINT32(0, pos);
  TEST_ASSERT_EQUAL_UINT32(180000, len);
  // A seek: its target and the bar's length until taken up.
  r.audio.position = 30000;
  r.audio.duration = 179000;  // (an estimate that moved meanwhile)
  TEST_ASSERT_EQUAL(PlaybackController::Seek::Started, r.player.seek(r.queue.keyAt(1), 90000, 180000));
  r.player.shownTime(&pos, &len);
  TEST_ASSERT_EQUAL_UINT32(90000, pos);
  TEST_ASSERT_EQUAL_UINT32(180000, len);
  r.audio.take();
  r.audio.duration = 0;  // a header-less file's first second
  r.player.shownTime(&pos, &len);
  TEST_ASSERT_EQUAL_UINT32(90000, pos);
  TEST_ASSERT_EQUAL_UINT32(180000, len);
  r.audio.failedFlag = true;
  r.player.shownTime(&pos, &len);
  TEST_ASSERT_EQUAL_UINT32(0, len);
}

// A seek to 0:00 while a start is pending (an entry whose length was told
// before, come round again by prev) keeps the bar's length: restart()
// doesn't note the backend's, which is still the track before's.
void test_a_seek_to_0_while_a_start_is_pending_keeps_the_bars_length() {
  Rig r(3);
  r.audio.asyncStarts = true;
  r.player.play(0);
  r.audio.take();
  r.player.next();  // entry 1
  r.audio.take();
  r.audio.duration = 180000;
  TEST_ASSERT_EQUAL(PlaybackController::Seek::Started, r.player.seek(r.queue.keyAt(1), 60000, 180000));
  r.audio.take();
  r.player.next();  // entry 2 (no hint: entry 1's length stays told)
  r.audio.take();
  r.audio.duration = 300000;
  r.audio.position = 0;
  r.player.prev();  // entry 1 again, pending: the backend still says entry 2's
  TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
  uint32_t pos = 1, len = 1;
  r.player.shownTime(&pos, &len);
  TEST_ASSERT_EQUAL_UINT32(0, pos);
  TEST_ASSERT_EQUAL_UINT32(180000, len);
  TEST_ASSERT_EQUAL(PlaybackController::Seek::Started, r.player.seek(r.queue.keyAt(1), 0, 180000));
  TEST_ASSERT_EQUAL_UINT32(180000, r.player.lengthHint());
  r.player.shownTime(&pos, &len);
  TEST_ASSERT_EQUAL_UINT32(180000, len);
}

// An entry nothing holds (stopped; cued at 0:00) shows 0:00 and a length, so
// its bar can be sought and Now Playing's waveform shows before the first
// play: the length told for the entry, else the catalog's (the record's, to
// the second). Never the backend's figures, still the track before's until
// its decode task takes the stop up. No record, no length (the dotted
// line); none for a failed track.
void test_an_entry_nothing_holds_shows_its_records_length() {
  LengthRig r({181400, 207000, 0});
  TEST_ASSERT_EQUAL_UINT32(181000, r.catalog.durationHintMs(0));  // (the rig: rounded)
  TEST_ASSERT_EQUAL_UINT32(0, r.catalog.durationHintMs(2));
  uint32_t pos = 1, len = 1;
  r.player.shownTime(&pos, &len);  // stopped after a boot, no resume point
  TEST_ASSERT_EQUAL_UINT32(0, pos);
  TEST_ASSERT_EQUAL_UINT32(181000, len);
  // Its bar sought: a start point at that length, the next play from there.
  TEST_ASSERT_EQUAL(PlaybackController::Seek::Waits, r.player.seek(r.queue.keyAt(0), 60000, len));
  r.player.shownTime(&pos, &len);
  TEST_ASSERT_EQUAL_UINT32(60000, pos);
  TEST_ASSERT_EQUAL_UINT32(181000, len);
  r.player.togglePlayPause();
  TEST_ASSERT_EQUAL_UINT32(60000, r.audio.lastStartMs);
  TEST_ASSERT_EQUAL_UINT32(181000, r.audio.lastHintMs);
  // Paused 2 min in, then prev's restart: let go, cued at 0:00, with the
  // backend's length to the ms (told), not the record's.
  r.audio.position = 120000;
  r.audio.duration = 181400;
  r.player.togglePlayPause();
  r.player.prev();
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)r.player.state());
  r.player.shownTime(&pos, &len);
  TEST_ASSERT_EQUAL_UINT32(0, pos);
  TEST_ASSERT_EQUAL_UINT32(181400, len);
  // Next while paused: cued on entry 1, its record's length, though the
  // backend still says entry 0's.
  r.player.cueNext();
  TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
  r.player.shownTime(&pos, &len);
  TEST_ASSERT_EQUAL_UINT32(0, pos);
  TEST_ASSERT_EQUAL_UINT32(207000, len);
  // Stopped, next: entry 2 has no record.
  r.player.stop();
  r.player.cueNext();
  TEST_ASSERT_EQUAL_INT(2, r.player.currentIndex());
  r.player.shownTime(&pos, &len);
  TEST_ASSERT_EQUAL_UINT32(0, pos);
  TEST_ASSERT_EQUAL_UINT32(0, len);
  // Back to entry 1 with the backend's track failed: none.
  r.player.cuePrev();
  TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
  r.player.shownTime(&pos, &len);
  TEST_ASSERT_EQUAL_UINT32(207000, len);
  r.audio.failedFlag = true;
  r.player.shownTime(&pos, &len);
  TEST_ASSERT_EQUAL_UINT32(0, len);
}

// ---- Auto DJ (the engine design's 2.3, 2.3.1, 2.11 and 2.12) ----

namespace {
// Auto DJ's step as the firmware will run it, the engine left out: the
// trigger read off the player, and `track` added when it says so.
// True: added.
bool autoDjPass(PlaybackController& p, uint32_t track, autodj::TriggerIn in = autodj::TriggerIn()) {
  in.on = true;
  const autodj::TriggerOut o = autodj::decide(autodj::fromPlayer(p, in));
  if (!o.pick) return false;
  TEST_ASSERT_TRUE(p.addFromAutoDj(track, o.cue));
  return true;
}
}  // namespace

// The pick added as the last entry starts: the word on it goes to the
// backend in the same call (one Act), nothing restarts, and the listener's
// last edit stays the one Undo undoes. Late (1.2 s left: a skip into a
// short last entry) the backend still has the word in time and joins it.
void test_auto_dj_s_pick_sends_the_word_at_once() {
  Rig r(8);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.setRepeat(PlaybackController::Repeat::Off);
  const uint32_t album[] = {0, 1, 2};
  TEST_ASSERT_TRUE(p.playNow(album, 3, 2));  // c.mp3, the last entry, starts
  TEST_ASSERT_EQUAL_UINT32(0, a.nexts.back().token);  // the end, Off: nothing follows
  const uint32_t epoch = r.queue.playEpoch();
  a.duration = 200000;
  a.position = 198800;  // 1.2 s left
  const size_t words = a.nexts.size();
  TEST_ASSERT_TRUE(p.addFromAutoDj(5, false));
  TEST_ASSERT_EQUAL_UINT32(words + 1, a.nexts.size());
  TEST_ASSERT_EQUAL_STRING("/music/f.mp3", a.nexts.back().path.c_str());
  TEST_ASSERT_TRUE(a.nexts.back().token != 0);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)p.state());
  TEST_ASSERT_EQUAL_INT(2, p.currentIndex());
  TEST_ASSERT_EQUAL_INT(1, a.playCount);
  TEST_ASSERT_EQUAL_UINT32(4, r.queue.size());
  TEST_ASSERT_TRUE(r.queue.undoable() == QueueModel::Edit::Replace);  // the Play's, not the pick's
  TEST_ASSERT_EQUAL_UINT32(epoch, r.queue.playEpoch());
  // The backend joins it: no play(), the pick current.
  a.advances.push_back(a.nexts.back().token);
  p.update(0);
  TEST_ASSERT_EQUAL_INT(3, p.currentIndex());
  TEST_ASSERT_EQUAL_INT(1, a.playCount);
  TEST_ASSERT_EQUAL_UINT32(1, p.gaplessStats().adopted);
  // Repeat All: the word when the last entry starts is the first (the
  // wrap); the pick's replaces it at once, with a new token.
  Rig w(8);
  const uint32_t two[] = {0, 1};
  TEST_ASSERT_TRUE(w.player.playNow(two, 2, 1));
  TEST_ASSERT_EQUAL_STRING("/music/a.mp3", w.audio.nexts.back().path.c_str());
  const uint32_t wrap = w.audio.nexts.back().token;
  TEST_ASSERT_TRUE(w.player.addFromAutoDj(6, false));
  TEST_ASSERT_EQUAL_STRING("/music/g.mp3", w.audio.nexts.back().path.c_str());
  TEST_ASSERT_TRUE(w.audio.nexts.back().token != wrap);
  // + Queue after it, then Undo: the listener's add goes, the pick stays.
  const uint32_t d = 3;
  TEST_ASSERT_TRUE(w.player.addToQueue(&d, 1));
  TEST_ASSERT_TRUE(w.player.addFromAutoDj(7, false));
  TEST_ASSERT_TRUE(w.player.undo());
  TEST_ASSERT_EQUAL_UINT32(4, w.queue.size());
  TEST_ASSERT_EQUAL_UINT32(6, w.queue.trackAt(2));
  TEST_ASSERT_EQUAL_UINT32(7, w.queue.trackAt(3));
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)w.player.state());
  TEST_ASSERT_EQUAL_INT(1, w.player.currentIndex());
}

// Behind the library update's fence the queue is the build's: refused,
// nothing sent.
void test_auto_dj_s_pick_is_refused_behind_the_fence() {
  Rig r(8);
  PlaybackController& p = r.player;
  p.play(7);
  const size_t words = r.audio.nexts.size();
  p.setFenced(true);
  TEST_ASSERT_FALSE(p.addFromAutoDj(5, false));
  TEST_ASSERT_FALSE(p.addFromAutoDj(5, true));
  TEST_ASSERT_EQUAL_UINT32(8, r.queue.size());
  TEST_ASSERT_EQUAL_UINT32(words, r.audio.nexts.size());
  autodj::TriggerIn in;
  in.on = true;
  TEST_ASSERT_TRUE(autodj::decide(autodj::fromPlayer(p, in)).wait == autodj::Wait::Fenced);
  p.setFenced(false);
  TEST_ASSERT_TRUE(p.addFromAutoDj(5, false));
  TEST_ASSERT_EQUAL_UINT32(9, r.queue.size());
}

// Repeat All with Auto DJ adding: the queue never reaches its end, so it
// never wraps (the mobile app's), whether the tracks end by a natural end
// or a gapless join.
void test_repeat_all_never_wraps_with_auto_dj() {
  Rig r(8);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  TEST_ASSERT_TRUE(p.repeat() == PlaybackController::Repeat::All);
  const uint32_t two[] = {0, 1};
  TEST_ASSERT_TRUE(p.playNow(two, 2, 0));
  int ends = 0, picks = 0;
  for (int pass = 0; pass < 40; ++pass) {
    if (autoDjPass(p, 2 + static_cast<uint32_t>(picks) % 6)) ++picks;
    if (pass % 2 == 0) continue;
    // The track ends: by its natural end, or joined.
    const int before = p.currentIndex();
    if (pass % 4 == 1) {
      a.finish();
    } else {
      a.advances.push_back(a.nexts.back().token);
    }
    p.update(0);
    ++ends;
    TEST_ASSERT_EQUAL_INT(before + 1, p.currentIndex());  // never back to the first
    TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)p.state());
  }
  TEST_ASSERT_EQUAL_INT(20, ends);
  TEST_ASSERT_EQUAL_INT(20, p.currentIndex());
  TEST_ASSERT_EQUAL_INT(19, picks);
  TEST_ASSERT_EQUAL_UINT32(21, r.queue.size());  // (the last pick plays now; the next comes at the next pass)
}

// Repeat One holds Auto DJ ("Waiting"): the track loops, nothing added;
// once One is off a pick follows. The sleep timer's End of queue holds it
// too: the queue stops at its end; once the timer's choice is over, the
// pick is cued, paused at 0:00, and Play starts it, not the last track
// again; headphone Play leaves it.
void test_auto_dj_holds_for_repeat_one_and_end_of_queue() {
  Rig r(8);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  const uint32_t two[] = {0, 1};
  TEST_ASSERT_TRUE(p.playNow(two, 2, 1));
  p.setRepeat(PlaybackController::Repeat::One);
  autodj::TriggerIn on;
  on.on = true;
  autodj::TriggerOut o = autodj::decide(autodj::fromPlayer(p, on));
  TEST_ASSERT_FALSE(o.pick);
  TEST_ASSERT_TRUE(o.hold == autodj::Hold::RepeatOne);
  a.finish();
  p.update(0);
  TEST_ASSERT_EQUAL_INT(1, p.currentIndex());
  TEST_ASSERT_EQUAL_UINT32(1, p.repeats());
  TEST_ASSERT_FALSE(autoDjPass(p, 5));
  TEST_ASSERT_EQUAL_UINT32(2, r.queue.size());
  p.setRepeat(PlaybackController::Repeat::Off);
  TEST_ASSERT_TRUE(autoDjPass(p, 5));
  TEST_ASSERT_EQUAL_UINT32(3, r.queue.size());

  // End of queue (the timer arms "pause after this track" on the last entry).
  Rig s(8);
  PlaybackController& q = s.player;
  q.setRepeat(PlaybackController::Repeat::Off);
  TEST_ASSERT_TRUE(q.playNow(two, 2, 1));
  autodj::TriggerIn timer;
  timer.sleepEndOfQueue = true;
  TEST_ASSERT_FALSE(autoDjPass(q, 5, timer));
  TEST_ASSERT_TRUE(autodj::decide(autodj::fromPlayer(q, on)).pick);  // (without the timer it would)
  q.setPauseAfterTrack(true);
  s.audio.finish();
  q.update(0);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)q.state());
  TEST_ASSERT_EQUAL_UINT32(1, q.timerStops());
  TEST_ASSERT_TRUE(q.endedAtEnd());
  TEST_ASSERT_FALSE(autoDjPass(q, 5, timer));  // the timer's choice not over yet
  const int plays = s.audio.playCount;
  TEST_ASSERT_TRUE(autoDjPass(q, 5));          // over: the pick, cued
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)q.state());
  TEST_ASSERT_EQUAL_INT(2, q.currentIndex());
  TEST_ASSERT_EQUAL_UINT32(5, q.currentTrack());
  TEST_ASSERT_EQUAL_INT(plays, s.audio.playCount);  // nothing started
  TEST_ASSERT_FALSE(q.endedAtEnd());
  TEST_ASSERT_TRUE(q.cuedByAutoDj());
  TEST_ASSERT_TRUE(q.pausedNotByListener());
  TEST_ASSERT_FALSE(autoDjPass(q, 6));  // (cued: no second pick)
  TEST_ASSERT_TRUE(HeadsetKeys::decide(q.state(), HeadsetKeys::Key::Play, q.pausedNotByListener()) ==
                   HeadsetKeys::Action::Ignore);
  // Play: the pick from its start.
  q.togglePlayPause();
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)q.state());
  TEST_ASSERT_EQUAL_STRING("/music/f.mp3", s.audio.lastPath.c_str());
  TEST_ASSERT_EQUAL_UINT32(0, s.audio.lastStartMs);
  TEST_ASSERT_FALSE(q.cuedByAutoDj());
  TEST_ASSERT_FALSE(q.pausedNotByListener());
}

// endedAtEnd(): set where the queue stops at its end with repeat Off (a
// natural end, a skip past the last, a failure there; the sleep timer's
// boundary; a track that ended inside the fence), cleared by any start, a
// jump, a cue that moves and an edit that moves the current entry; kept
// across a read-back that keeps the current entry. fromPlayer() reads it.
void test_ended_at_end_is_set_and_cleared() {
  Rig r(8);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.setRepeat(PlaybackController::Repeat::Off);
  const uint32_t three[] = {0, 1, 2};
  TEST_ASSERT_TRUE(p.playNow(three, 3, 2));
  TEST_ASSERT_FALSE(p.endedAtEnd());
  const auto end = [&] {
    p.play(2);
    TEST_ASSERT_FALSE(p.endedAtEnd());
    a.finish();
    p.update(0);
    TEST_ASSERT_TRUE(p.endedAtEnd());
    TEST_ASSERT_EQUAL_INT(2, p.currentIndex());
  };
  end();
  autodj::TriggerIn in = autodj::fromPlayer(p);
  TEST_ASSERT_TRUE(in.finished);
  TEST_ASSERT_EQUAL_UINT32(3, in.queueSize);
  TEST_ASSERT_EQUAL_UINT32(0, in.upNext);
  TEST_ASSERT_TRUE(in.play == PlayState::Stopped);
  TEST_ASSERT_FALSE(in.repeatOne);
  TEST_ASSERT_FALSE(in.fenced);
  // A cue that can't move (the end), a stop: still finished.
  p.cueNext();
  TEST_ASSERT_TRUE(p.endedAtEnd());
  p.stop();
  TEST_ASSERT_TRUE(p.endedAtEnd());
  // Play: the last track again (no Auto DJ): not finished; nor once it is
  // stopped part of the way through.
  p.togglePlayPause();
  TEST_ASSERT_FALSE(p.endedAtEnd());
  p.stop();
  TEST_ASSERT_FALSE(p.endedAtEnd());
  p.togglePlayPause();
  a.finish();
  p.update(0);
  TEST_ASSERT_TRUE(p.endedAtEnd());
  // next at the last entry stops there: finished.
  p.play(2);
  p.next();
  TEST_ASSERT_TRUE(p.endedAtEnd());
  // A cue back (it moves), a jump: not finished.
  p.cuePrev();
  TEST_ASSERT_FALSE(p.endedAtEnd());
  end();
  p.play(0);
  TEST_ASSERT_FALSE(p.endedAtEnd());
  // + Queue after it: still finished (nothing moved), but not last.
  end();
  const uint32_t d = 3;
  TEST_ASSERT_TRUE(p.addToQueue(&d, 1));
  TEST_ASSERT_TRUE(p.endedAtEnd());
  autodj::TriggerIn on;
  on.on = true;
  TEST_ASSERT_TRUE(autodj::decide(autodj::fromPlayer(p, on)).wait == autodj::Wait::UpNext);
  const uint32_t last = 3;
  TEST_ASSERT_EQUAL_UINT32(1, p.remove(&last, 1).count);  // removed again: last, and finished
  TEST_ASSERT_TRUE(autodj::decide(autodj::fromPlayer(p, on)).cue);
  // An edit that moves the current entry: not finished.
  const uint32_t cur = 2;
  TEST_ASSERT_TRUE(p.remove(&cur, 1).current);
  TEST_ASSERT_FALSE(p.endedAtEnd());
  TEST_ASSERT_TRUE(p.undo());
  end();
  p.clearQueue();
  TEST_ASSERT_FALSE(p.endedAtEnd());
  TEST_ASSERT_TRUE(p.undo());
  end();
  TEST_ASSERT_TRUE(p.playNow(three, 3, 2));
  TEST_ASSERT_FALSE(p.endedAtEnd());
  // A failure at the last entry stops there: finished.
  a.failEverything = true;
  p.play(2);
  p.update(0);
  TEST_ASSERT_TRUE(p.endedAtEnd());
  a.failEverything = false;
  // The sleep timer's boundary at the last entry.
  p.play(2);
  p.setPauseAfterTrack(true);
  a.finish();
  p.update(0);
  TEST_ASSERT_TRUE(p.endedAtEnd());
  TEST_ASSERT_FALSE(p.pauseAfterTrack());
  // A join heard while paused at the last entry, the queue's end since
  // (repeat Off now): stopped there, as an end would.
  p.setRepeat(PlaybackController::Repeat::All);
  p.play(2);
  const uint32_t wrap = a.nexts.back().token;  // the first entry, after the last
  p.togglePlayPause();
  p.setRepeat(PlaybackController::Repeat::Off);
  a.advances.push_back(wrap);
  p.update(0);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)p.state());
  TEST_ASSERT_EQUAL_INT(2, p.currentIndex());
  TEST_ASSERT_TRUE(p.endedAtEnd());
  // A read-back (a library rebuild's: fresh keys) keeping the current
  // entry keeps it; one that doesn't, doesn't.
  r.queue.assign(three, 3, 2);
  p.queueReplaced(true);
  TEST_ASSERT_TRUE(p.endedAtEnd());
  r.queue.assign(three, 3, 1);
  p.queueReplaced(false);
  TEST_ASSERT_FALSE(p.endedAtEnd());
  // A track that ends inside the fence with nothing after it.
  p.play(2);
  p.setFenced(true);
  a.finish();
  p.update(0);
  TEST_ASSERT_FALSE(p.endedAtEnd());  // (the queue is away)
  p.setFenced(false);
  r.queue.assign(three, 3, 2);
  p.queueReplaced(true);
  TEST_ASSERT_TRUE(p.endedAtEnd());
  TEST_ASSERT_EQUAL_UINT32(1, p.fenceStops());
  // Repeat All wraps: never.
  p.setRepeat(PlaybackController::Repeat::All);
  p.play(2);
  a.finish();
  p.update(0);
  TEST_ASSERT_FALSE(p.endedAtEnd());
  TEST_ASSERT_EQUAL_INT(0, p.currentIndex());
}

// Every track failing in a row stops the player after one pass. With
// repeat Off that pass ends on the last entry: the queue's end, so Auto DJ
// cues a pick there (a one-track Play whose track fails, then the pick
// plays). Repeat All's pass wraps and may stop anywhere: not finished.
void test_every_track_failing_finishes_the_queue_at_its_end() {
  Rig r(8);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.setRepeat(PlaybackController::Repeat::Off);
  a.failEverything = true;
  const uint32_t one[] = {0};
  TEST_ASSERT_TRUE(p.playNow(one, 1, 0));
  p.update(0);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)p.state());
  TEST_ASSERT_TRUE(p.endedAtEnd());
  autodj::TriggerIn on;
  on.on = true;
  TEST_ASSERT_TRUE(autodj::decide(autodj::fromPlayer(p, on)).cue);
  a.failEverything = false;
  TEST_ASSERT_TRUE(p.addFromAutoDj(5, true));
  TEST_ASSERT_TRUE(p.cuedByAutoDj());
  TEST_ASSERT_EQUAL_INT(1, p.currentIndex());
  p.togglePlayPause();
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)p.state());
  TEST_ASSERT_EQUAL_STRING("/music/f.mp3", a.lastPath.c_str());
  // Two entries played from the first, both failing: stopped on the last.
  a.failEverything = true;
  const uint32_t two[] = {0, 1};
  TEST_ASSERT_TRUE(p.playNow(two, 2, 0));
  p.update(0);
  TEST_ASSERT_FALSE(p.endedAtEnd());
  p.update(0);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)p.state());
  TEST_ASSERT_EQUAL_INT(1, p.currentIndex());
  TEST_ASSERT_TRUE(p.endedAtEnd());
  // Repeat All: from the middle, round to the first entry, stopped there.
  p.setRepeat(PlaybackController::Repeat::All);
  const uint32_t three[] = {0, 1, 2};
  TEST_ASSERT_TRUE(p.playNow(three, 3, 1));
  for (int i = 0; i < 3; ++i) p.update(0);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)p.state());
  TEST_ASSERT_EQUAL_INT(0, p.currentIndex());
  TEST_ASSERT_FALSE(p.endedAtEnd());
  // ... and on the last one (from the first): still not the end (it wraps).
  TEST_ASSERT_TRUE(p.playNow(three, 3, 0));
  for (int i = 0; i < 3; ++i) p.update(0);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)p.state());
  TEST_ASSERT_EQUAL_INT(2, p.currentIndex());
  TEST_ASSERT_FALSE(p.endedAtEnd());
}

// The cue applies only to a finished queue: while a track plays it is a
// plain append. Its mark goes with any play, and with a stop.
void test_auto_dj_s_cue_only_at_a_finished_queue() {
  Rig r(8);
  PlaybackController& p = r.player;
  p.setRepeat(PlaybackController::Repeat::Off);
  const uint32_t two[] = {0, 1};
  TEST_ASSERT_TRUE(p.playNow(two, 2, 1));
  TEST_ASSERT_TRUE(p.addFromAutoDj(5, true));
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)p.state());
  TEST_ASSERT_EQUAL_INT(1, p.currentIndex());
  TEST_ASSERT_FALSE(p.cuedByAutoDj());
  // Stopped but not at the end (a paused queue stopped): no cue either.
  p.stop();
  p.play(0);
  p.stop();
  TEST_ASSERT_FALSE(p.endedAtEnd());
  TEST_ASSERT_TRUE(p.addFromAutoDj(6, true));
  TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)p.state());
  TEST_ASSERT_EQUAL_INT(0, p.currentIndex());
  // At a finished queue: cued; the mark goes with a stop, and with a skip
  // that plays.
  p.play(3);
  r.audio.finish();
  p.update(0);
  TEST_ASSERT_TRUE(p.endedAtEnd());
  TEST_ASSERT_TRUE(p.addFromAutoDj(7, true));
  TEST_ASSERT_TRUE(p.cuedByAutoDj());
  p.cuePrev();  // (paused: it only moves; still Auto DJ's cue)
  TEST_ASSERT_TRUE(p.cuedByAutoDj());
  p.stop();
  TEST_ASSERT_FALSE(p.cuedByAutoDj());
  p.play(4);
  r.audio.finish();
  p.update(0);
  TEST_ASSERT_TRUE(p.addFromAutoDj(2, true));
  TEST_ASSERT_TRUE(p.cuedByAutoDj());
  p.prev();
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)p.state());
  TEST_ASSERT_FALSE(p.cuedByAutoDj());
}

// Auto DJ starts a new session whenever the queue is a new one: every
// entry point the firmware has for a Play or a Clear bumps
// QueueModel::playEpoch(), so no call site is hooked. From the code
// (src/): the Library's Play (LibraryTabPage.cpp: a tapped track, a
// container's Play, "Play all N"), Shuffle all (Ui.cpp), the Queue's Clear
// (QueuePage.cpp), the Undo toast (Ui.cpp), the console's qa, qb, qp, qx
// and qu (main.cpp), the power lab's silence (PowerLab.cpp); later Auto DJ's
// own (its empty-state button, "Auto DJ from here": one-track Plays). They
// all reach playNow(), clearQueue() or undo(). Nothing else does.
void test_every_play_and_clear_bumps_the_epoch() {
  Rig r(8);
  PlaybackController& p = r.player;
  const QueueModel& q = r.queue;
  uint32_t e = q.playEpoch();
  const auto bumped = [&](const char* what) {
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(e + 1, q.playEpoch(), what);
    e = q.playEpoch();
  };
  const auto same = [&](const char* what) { TEST_ASSERT_EQUAL_UINT32_MESSAGE(e, q.playEpoch(), what); };
  const uint32_t album[] = {1, 2, 3};
  const uint32_t all[] = {0, 1, 2, 3, 4, 5, 6, 7};
  TEST_ASSERT_TRUE(p.playNow(album, 3, 1));
  bumped("Library: a tapped track's Play");
  TEST_ASSERT_TRUE(p.playNow(album, 3, PlaybackController::kAnyStart));
  bumped("Library: a container's Play, Play all");
  TEST_ASSERT_TRUE(p.playNow(all, 8, PlaybackController::kAnyStart, /*shuffle=*/true));
  bumped("Shuffle all");
  TEST_ASSERT_TRUE(p.undo());
  bumped("Undo (the toast, qu) of Shuffle all");
  TEST_ASSERT_TRUE(p.playNow(all, 8, 0));
  bumped("console qa");
  const LibraryIndex::Span b = TrackCatalog::builtins();
  TEST_ASSERT_TRUE(p.playNow(b.ids, b.count, 0));
  bumped("console qb");
  TEST_ASSERT_TRUE(p.playNow(album, 3, 0));
  bumped("console qp");
  const uint32_t one = 4;
  TEST_ASSERT_TRUE(p.playNow(&one, 1, 0));
  bumped("the power lab's silence; Auto DJ's one-track Plays");
  p.clearQueue();
  bumped("Queue: Clear");
  TEST_ASSERT_TRUE(p.undo());
  bumped("Undo of a Clear");
  p.clearQueue();
  bumped("console qx");
  p.clearQueue();
  bumped("console qx of an empty queue");
  TEST_ASSERT_TRUE(p.playNow(nullptr, 0, 0));
  bumped("a Play of nothing (a Clear)");
  // Not a new queue.
  TEST_ASSERT_TRUE(p.playNow(all, 8, 2));
  bumped("a Play");
  TEST_ASSERT_TRUE(p.playNext(album, 2));
  TEST_ASSERT_TRUE(p.addToQueue(album, 2));
  TEST_ASSERT_TRUE(p.undo());
  const uint32_t pos[] = {5};
  TEST_ASSERT_EQUAL_UINT32(1, p.remove(pos, 1).count);
  TEST_ASSERT_TRUE(p.moveNext(pos, 1));
  TEST_ASSERT_TRUE(p.clearUpNext());
  TEST_ASSERT_TRUE(p.undo());
  p.setShuffle(true);
  p.setShuffle(false);
  p.setRepeat(PlaybackController::Repeat::One);
  p.setRepeat(PlaybackController::Repeat::All);
  p.next();
  p.prev();
  p.play(4);
  p.cueNext();
  p.cuePrev();
  p.togglePlayPause();
  p.togglePlayPause();
  TEST_ASSERT_TRUE(p.addFromAutoDj(6, false));
  same("the other edits, the transport, Auto DJ's own append");
  // The boot's restore (QueueStore: queuetext::read() assigns, then
  // queueReplaced()), main.cpp's queue of everything at boot, a library
  // rebuild's read-back (QueueRemap: release(), then assign()): the same
  // queue, kept.
  r.queue.assign(all, 8, 2);
  p.queueReplaced(false);
  r.queue.release();
  r.queue.assign(all, 8, 2);
  p.queueReplaced(true);
  same("a restore, a remap");
  // Behind the fence every edit is refused: no Play, no new session.
  p.setFenced(true);
  TEST_ASSERT_FALSE(p.playNow(album, 3, 0));
  p.clearQueue();
  TEST_ASSERT_FALSE(p.undo());
  same("fenced");
  p.setFenced(false);
}

// naturalEnds(): the tracks that played to their end, whichever way the
// player took the end (an end update() saw, a join heard, Repeat One's
// loop, the sleep timer's pause, the queue's end, an end inside the
// fence), and never a skip, a prev, a failure or an edit: Auto DJ tells a
// quick skip from an end by it.
void test_natural_ends_are_counted_and_skips_are_not() {
  Rig r(5);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  p.setRepeat(PlaybackController::Repeat::Off);
  TEST_ASSERT_EQUAL_UINT32(0, p.naturalEnds());
  p.play(0);
  a.position = 5000;
  a.finish();
  p.update(0);  // a's end: b plays
  TEST_ASSERT_EQUAL_INT(1, p.currentIndex());
  TEST_ASSERT_EQUAL_UINT32(1, p.naturalEnds());
  a.position = 5000;
  p.next();  // a skip
  p.prev();  // ... and back (the entry before)
  p.next();
  TEST_ASSERT_EQUAL_UINT32(1, p.naturalEnds());
  a.advances.push_back(a.nexts.back().token);
  p.update(0);  // c joined to d: c's end
  TEST_ASSERT_EQUAL_INT(3, p.currentIndex());
  TEST_ASSERT_EQUAL_UINT32(2, p.naturalEnds());
  a.failedFlag = true;
  p.update(0);  // d failed: a skip to e, no end
  TEST_ASSERT_EQUAL_INT(4, p.currentIndex());
  TEST_ASSERT_EQUAL_UINT32(2, p.naturalEnds());
  // Repeat One's loop, then the queue's end (repeat Off): both ends.
  p.setRepeat(PlaybackController::Repeat::One);
  a.failedFlag = false;
  a.position = 5000;
  a.finish();
  p.update(0);
  TEST_ASSERT_EQUAL_INT(4, p.currentIndex());
  TEST_ASSERT_EQUAL_UINT32(3, p.naturalEnds());
  p.setRepeat(PlaybackController::Repeat::Off);
  a.position = 5000;
  a.finish();
  p.update(0);
  TEST_ASSERT_TRUE(p.endedAtEnd());
  TEST_ASSERT_EQUAL_UINT32(4, p.naturalEnds());
  // The sleep timer's pause at a boundary: an end.
  p.play(0);
  p.setPauseAfterTrack(true);
  a.position = 5000;
  a.finish();
  p.update(0);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)p.state());
  TEST_ASSERT_EQUAL_UINT32(5, p.naturalEnds());
  p.setPauseAfterTrack(false);
  // An edit that moves the current entry, and a Play: no end.
  p.play(1);
  const uint32_t cur = 1;
  p.remove(&cur, 1);
  const uint32_t two[] = {2, 3};
  p.playNow(two, 2, 0);
  TEST_ASSERT_EQUAL_UINT32(5, p.naturalEnds());
  // A track that ends inside the fence with nothing joined: an end; one
  // that failed there: none.
  p.setFenced(true);
  a.position = 5000;
  a.finish();
  p.setFenced(false);
  p.queueReplaced(true);
  TEST_ASSERT_EQUAL_UINT32(6, p.naturalEnds());
  p.play(0);
  p.setFenced(true);
  a.failedFlag = true;
  p.setFenced(false);
  p.queueReplaced(true);
  TEST_ASSERT_EQUAL_UINT32(6, p.naturalEnds());
}

// ---- the play log's word (setPlays(); docs/METADATA.md 2.20.5) ----

namespace {
// What the player told the play log, as words: "+<track>@<ms>" a play
// began, then how it ended.
struct PlayWords : PlaybackController::Plays {
  std::vector<std::string> v;
  void began(uint32_t key, uint32_t track, uint32_t fromMs) override {
    (void)key;
    char b[32];
    snprintf(b, sizeof(b), "+%u@%u", static_cast<unsigned>(track), static_cast<unsigned>(fromMs));
    v.push_back(b);
  }
  void ended(End how) override {
    v.push_back(how == End::Completed ? "completed" : how == End::Skipped ? "skipped" : "stopped");
  }
  // The words since the last take.
  std::string take() {
    std::string s;
    for (const std::string& w : v) s += (s.empty() ? "" : " ") + w;
    v.clear();
    return s;
  }
};
}  // namespace

// A play begins at each start from 0:00 or a start point and ends when
// the track goes: a natural end Completed; next, prev, a pick, a restart
// (prev past 3 s, a seek to 0:00), a cue Skipped; stop and Clear Stopped.
// A pause, its resume and a seek (playing or paused) are the same play.
void test_the_play_logs_word_for_each_action() {
  Rig r(3);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  PlayWords w;
  p.setPlays(&w);
  a.duration = 200000;
  p.setGapless(false);  // (natural ends through update(), not joins)
  p.play(0);
  TEST_ASSERT_EQUAL_STRING("+0@0", w.take().c_str());
  TEST_ASSERT_TRUE(p.playOpen());
  a.finish();
  p.update(0);
  TEST_ASSERT_EQUAL_STRING("completed +1@0", w.take().c_str());
  p.next();
  TEST_ASSERT_EQUAL_STRING("skipped +2@0", w.take().c_str());
  p.togglePlayPause();
  p.togglePlayPause();
  TEST_ASSERT_EQUAL_STRING("", w.take().c_str());
  // Seeks: playing, and paused (the track let go, the start goes on with
  // the play at the next Play).
  TEST_ASSERT_TRUE(p.seek(r.queue.currentKey(), 60000, 200000) == PlaybackController::Seek::Started);
  p.togglePlayPause();
  TEST_ASSERT_TRUE(p.seek(r.queue.currentKey(), 90000, 200000) == PlaybackController::Seek::Waits);
  p.togglePlayPause();
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)p.state());
  TEST_ASSERT_EQUAL_UINT32(90000, a.lastStartMs);
  TEST_ASSERT_EQUAL_STRING("", w.take().c_str());
  // A restart: prev past 3 s; a seek to 0:00.
  a.position = 10000;
  p.prev();
  TEST_ASSERT_EQUAL_STRING("skipped +2@0", w.take().c_str());
  a.position = 10000;
  p.seek(r.queue.currentKey(), 0, 200000);
  TEST_ASSERT_EQUAL_STRING("skipped +2@0", w.take().c_str());
  // Paused: prev past 3 s cues 0:00 (the play is over); Play begins one.
  p.togglePlayPause();
  a.position = 10000;
  p.prev();
  TEST_ASSERT_EQUAL_STRING("skipped", w.take().c_str());
  p.togglePlayPause();
  TEST_ASSERT_EQUAL_STRING("+2@0", w.take().c_str());
  // Paused: a cue to the next (a seek's start point dropped with it).
  p.togglePlayPause();
  p.seek(r.queue.currentKey(), 50000, 200000);
  p.cueNext();
  TEST_ASSERT_EQUAL_STRING("skipped", w.take().c_str());
  p.togglePlayPause();
  TEST_ASSERT_EQUAL_STRING("+0@0", w.take().c_str());
  p.play(1);
  TEST_ASSERT_EQUAL_STRING("skipped +1@0", w.take().c_str());
  p.stop();
  TEST_ASSERT_EQUAL_STRING("stopped", w.take().c_str());
  TEST_ASSERT_FALSE(p.playOpen());
  p.togglePlayPause();
  p.togglePlayPause();
  p.stop();  // (paused)
  TEST_ASSERT_EQUAL_STRING("+1@0 stopped", w.take().c_str());
  p.play(0);
  p.clearQueue();
  TEST_ASSERT_EQUAL_STRING("+0@0 stopped", w.take().c_str());
  p.stop();
  TEST_ASSERT_EQUAL_STRING("", w.take().c_str());
}

// A join heard ends the track before (Completed) and begins the joined
// one from 0:00, without a play(); Repeat One's loop is a new play; a
// failure ends the play (Stopped) and the next begins; next at the last
// entry with repeat Off is a skip that stops; the sleep timer's end of
// track is Completed, and the cued entry begins only at Play.
void test_the_play_logs_word_at_joins_loops_and_failures() {
  Rig r(3);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  PlayWords w;
  p.setPlays(&w);
  p.play(0);
  a.advances.push_back(a.nexts.back().token);
  p.update(0);
  TEST_ASSERT_EQUAL_INT(1, a.playCount);
  TEST_ASSERT_EQUAL_STRING("+0@0 completed +1@0", w.take().c_str());
  p.setRepeat(PlaybackController::Repeat::One);
  a.advances.push_back(a.nexts.back().token);
  p.update(0);
  TEST_ASSERT_EQUAL_INT(1, p.currentIndex());
  TEST_ASSERT_EQUAL_STRING("completed +1@0", w.take().c_str());
  p.setRepeat(PlaybackController::Repeat::Off);
  a.failedFlag = true;
  p.update(0);
  TEST_ASSERT_EQUAL_STRING("stopped +2@0", w.take().c_str());
  p.next();  // the last entry, repeat Off: stopped there
  TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)p.state());
  TEST_ASSERT_EQUAL_STRING("skipped", w.take().c_str());
  p.play(0);
  p.setPauseAfterTrack(true);
  p.setGapless(false);
  a.finish();
  p.update(0);
  TEST_ASSERT_EQUAL_STRING("+0@0 completed", w.take().c_str());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)p.state());
  p.togglePlayPause();
  TEST_ASSERT_EQUAL_STRING("+1@0", w.take().c_str());
}

// A play waiting for the headphones begins when it starts; a wait on the
// paused track is the same play; a resume point begins one at its second;
// the current entry removed is a skip; an Undo back to a paused queue ends
// the edit's play; the library update's fence: a track that ended inside
// it is Completed, one the build took away Stopped; stopKeepingPlace() and
// the firmware's endPlay() (a power-off) Stopped.
void test_the_play_logs_word_through_waits_edits_and_the_fence() {
  Rig r(3);
  FakeAudioBackend& a = r.audio;
  PlaybackController& p = r.player;
  PlayWords w;
  TestHold hold;
  p.setPlays(&w);
  p.setHold(&hold);
  hold.hold = true;
  p.play(0);
  TEST_ASSERT_EQUAL_STRING("", w.take().c_str());
  hold.hold = false;
  p.release();
  TEST_ASSERT_EQUAL_STRING("+0@0", w.take().c_str());
  p.togglePlayPause();
  hold.hold = true;
  p.togglePlayPause();  // waits on the paused track
  TEST_ASSERT_EQUAL_INT((int)PlayState::Waiting, (int)p.state());
  hold.hold = false;
  p.release();
  TEST_ASSERT_EQUAL_STRING("", w.take().c_str());
  hold.hold = true;
  p.next();  // a skip while held: the play ends, the next waits
  TEST_ASSERT_EQUAL_STRING("skipped", w.take().c_str());
  hold.hold = false;
  p.release();
  TEST_ASSERT_EQUAL_STRING("+1@0", w.take().c_str());
  p.stop();
  w.take();
  // A resume point (a boot's): the play begins at its second.
  p.setStartPoint(30000, 200000);
  p.togglePlayPause();
  TEST_ASSERT_EQUAL_STRING("+1@30000", w.take().c_str());
  const uint32_t cur = static_cast<uint32_t>(p.currentIndex());
  p.remove(&cur, 1);
  TEST_ASSERT_EQUAL_STRING("skipped +2@0", w.take().c_str());
  // Undo of a Play made while paused: the edit's play ends, the old entry
  // cued.
  p.togglePlayPause();
  const uint32_t ids[] = {0, 2};
  p.playNow(ids, 2, 0);
  TEST_ASSERT_EQUAL_STRING("skipped +0@0", w.take().c_str());
  TEST_ASSERT_TRUE(p.undo());
  TEST_ASSERT_EQUAL_STRING("skipped", w.take().c_str());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)p.state());
  // The fence: a track that ended inside it.
  const uint32_t three[] = {0, 1, 2};
  r.queue.assign(three, 3, 0);
  p.queueReplaced(false);
  w.take();
  p.play(0);
  p.setFenced(true);
  a.finish();
  p.update(0);
  TEST_ASSERT_EQUAL_STRING("+0@0", w.take().c_str());
  p.setFenced(false);
  r.queue.assign(three, 3, 0);
  p.queueReplaced(true);
  TEST_ASSERT_EQUAL_STRING("completed", w.take().c_str());
  // A track the build took away (the current entry not kept).
  p.play(0);
  r.queue.assign(three, 3, 1);
  p.queueReplaced(false);
  TEST_ASSERT_EQUAL_STRING("+0@0 stopped +1@0", w.take().c_str());
  // The console's stop keeping the place: Stopped, and the next play
  // begins at that second.
  a.position = 42000;
  TEST_ASSERT_TRUE(p.stopKeepingPlace());
  TEST_ASSERT_EQUAL_STRING("stopped", w.take().c_str());
  p.togglePlayPause();
  TEST_ASSERT_EQUAL_STRING("+1@42000", w.take().c_str());
  // The firmware's power-off: the open play Stopped (paused or playing).
  p.togglePlayPause();
  p.endPlay();
  TEST_ASSERT_EQUAL_STRING("stopped", w.take().c_str());
  TEST_ASSERT_FALSE(p.playOpen());
  p.endPlay();
  TEST_ASSERT_EQUAL_STRING("", w.take().c_str());
}

// ---- the card hold (docs/METADATA.md 3.8) ----

// The device check's pull (2026-11-04): the playing track's read fails and is its end, then
// every open fails, about 2 s an entry, until the queue has run out; the queue's save kept that
// as the place. Now the entry after it holds, nothing counted, and the card put back plays it.
void test_a_pull_no_longer_runs_the_queue_out() {
  {
    // No card seam: as before.
    Rig r(8);
    r.player.setRepeat(Repeat::Off);
    r.player.play(2);
    r.audio.failEverything = true;
    r.audio.finish();
    for (uint32_t t = 0; t <= 25000; t += 2000) r.player.update(t);
    TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)r.player.state());
    TEST_ASSERT_EQUAL_INT(7, r.player.currentIndex());
    TEST_ASSERT_EQUAL_UINT32(5, r.player.lastFailure().count);
  }
  Rig r(8);
  TestCard card(r.audio);
  r.player.setCard(&card);
  r.player.setRepeat(Repeat::Off);
  r.player.play(2);
  card.pull();
  r.audio.finish();
  r.player.update(0);  // c's end, as its read failed: d starts, and its open fails
  TEST_ASSERT_EQUAL_INT(3, r.player.currentIndex());
  for (uint32_t t = 20; t <= 25000; t += 20) r.player.update(t);
  TEST_ASSERT_EQUAL_INT(3, r.player.currentIndex());
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
  TEST_ASSERT_TRUE(r.player.heldForCard());
  TEST_ASSERT_EQUAL_UINT32(0, r.player.lastFailure().count);  // no "Skipped", no mark on its row
  TEST_ASSERT_EQUAL_UINT32(1, r.player.cardHolds().begun);
  TEST_ASSERT_EQUAL_UINT32(3, r.player.cardHolds().retries);  // 2, 6 and 14 s on
  TEST_ASSERT_EQUAL_INT(5, r.audio.playCount);                // c, d and d's 3 tries
  TEST_ASSERT_FALSE(r.audio.isPlaying());
  // Put back: someone's mount finds it (the hold's own try's, on the device): d plays.
  card.putBack();
  r.player.update(25020);
  TEST_ASSERT_EQUAL_INT(6, r.audio.playCount);
  TEST_ASSERT_EQUAL_STRING("/music/d.mp3", r.audio.lastPath.c_str());
  r.player.update(25040);
  TEST_ASSERT_FALSE(r.player.heldForCard());
  TEST_ASSERT_EQUAL_UINT32(1, r.player.cardHolds().resumed);
  TEST_ASSERT_TRUE(r.audio.isPlaying());
  // And the queue goes on from there.
  r.audio.finish();
  r.player.update(25060);
  TEST_ASSERT_EQUAL_INT(4, r.player.currentIndex());
  TEST_ASSERT_EQUAL_STRING("/music/e.mp3", r.audio.lastPath.c_str());
  TEST_ASSERT_EQUAL_UINT32(0, r.player.lastFailure().count);
}

// Tries at 2, 6, 14 and 30 s, then every 30 s, the last at 2 minutes: still out then, paused
// there, cued. Nothing starts by itself after that, the card back or not; Play starts it.
void test_a_card_hold_tries_on_a_widening_wait_then_ends_paused() {
  Rig r(3);
  TestCard card(r.audio);
  r.player.setCard(&card);
  card.pull();
  r.player.play(1);
  std::vector<uint32_t> tries;
  int plays = r.audio.playCount;
  for (uint32_t t = 0; t <= 130000; t += 10) {
    r.player.update(t);
    if (r.audio.playCount != plays) {
      plays = r.audio.playCount;
      tries.push_back(t);
      r.player.update(t);  // its open fails at once (a Core2's takes 1-2 s, the driver's tries)
    }
  }
  const uint32_t want[] = {2000, 6000, 14000, 30000, 60000, 90000, 120000};
  TEST_ASSERT_EQUAL_UINT32(7, tries.size());
  for (size_t i = 0; i < tries.size() && i < 7; ++i) TEST_ASSERT_EQUAL_UINT32(want[i], tries[i]);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)r.player.state());
  TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
  TEST_ASSERT_FALSE(r.player.heldForCard());
  TEST_ASSERT_TRUE(r.player.playStartsEntry());  // cued: Play starts the entry
  TEST_ASSERT_EQUAL_UINT32(0, r.player.lastFailure().count);
  const PlaybackController::CardHolds& h = r.player.cardHolds();
  TEST_ASSERT_EQUAL_UINT32(1, h.begun);
  TEST_ASSERT_EQUAL_UINT32(7, h.retries);
  TEST_ASSERT_EQUAL_UINT32(0, h.resumed);
  TEST_ASSERT_EQUAL_UINT32(1, h.paused);
  card.putBack();
  for (uint32_t t = 130000; t <= 200000; t += 100) r.player.update(t);
  TEST_ASSERT_EQUAL_INT(plays, r.audio.playCount);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)r.player.state());
  r.player.togglePlayPause();
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
  TEST_ASSERT_EQUAL_STRING("/music/b.mp3", r.audio.lastPath.c_str());
  TEST_ASSERT_EQUAL_INT(plays + 1, r.audio.playCount);
}

// Each open taking a second to fail, as a Core2's does: the waits run from each failure, and the
// last try comes at 2 minutes, not a wait past it.
void test_a_card_holds_last_try_is_at_its_bound() {
  Rig r(3);
  r.audio.asyncStarts = true;  // (a start taken up only when it opens: none, while out)
  TestCard card(r.audio);
  r.player.setCard(&card);
  card.isOut = true;
  r.player.play(1);
  std::vector<uint32_t> tries;
  int plays = r.audio.playCount;
  uint32_t failAt = 1000;
  for (uint32_t t = 0; t <= 130000 && r.player.state() == PlayState::Playing; t += 10) {
    if (t == failAt) r.audio.failedFlag = true;  // the open's driver tries over: it failed
    r.player.update(t);
    if (r.audio.playCount != plays) {
      plays = r.audio.playCount;
      tries.push_back(t);
      failAt = t + 1000;
    }
  }
  // (The hold began at the first failure, 1 s in: its 2 minutes end at 121 s.)
  const uint32_t want[] = {3000, 8000, 17000, 34000, 65000, 96000, 121000};
  TEST_ASSERT_EQUAL_UINT32(7, tries.size());
  for (size_t i = 0; i < tries.size() && i < 7; ++i) TEST_ASSERT_EQUAL_UINT32(want[i], tries[i]);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)r.player.state());
  TEST_ASSERT_EQUAL_UINT32(0, r.player.cardHolds().resumed);
  TEST_ASSERT_EQUAL_UINT32(1, r.player.cardHolds().paused);
}

// A track that really can't play is still skipped and named: a try that fails with the card
// answering is the track's, and so is a failure with a reason of its own, card or not.
void test_a_card_hold_hides_no_track_that_cant_play() {
  {
    Rig r(3);
    TestCard card(r.audio);
    r.player.setCard(&card);
    card.pull();
    r.player.play(0);
    r.player.update(0);
    TEST_ASSERT_TRUE(r.player.heldForCard());
    card.putBack();
    r.audio.failPath = "/music/a.mp3";  // the card back, and this file still fails
    r.player.update(10);                // the try, at once
    TEST_ASSERT_EQUAL_INT(2, r.audio.playCount);
    r.player.update(20);
    TEST_ASSERT_FALSE(r.player.heldForCard());
    TEST_ASSERT_EQUAL_UINT32(1, r.player.lastFailure().count);
    TEST_ASSERT_EQUAL_UINT32(0, r.player.lastFailure().track);
    TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());  // skipped on
    TEST_ASSERT_EQUAL_STRING("/music/b.mp3", r.audio.lastPath.c_str());
  }
  {
    // The same at the queue's end, repeat Off: stopped there, finished, its second not kept.
    Rig r(3);
    TestCard card(r.audio);
    r.player.setCard(&card);
    r.player.setRepeat(Repeat::Off);
    r.queue.setCurrent(2);
    r.player.setStartPoint(83000, 240000);
    card.pull();
    r.player.togglePlayPause();
    r.player.update(0);
    TEST_ASSERT_TRUE(r.player.heldForCard());
    card.putBack();
    r.audio.failPath = "/music/c.mp3";
    r.player.update(10);
    TEST_ASSERT_EQUAL_UINT32(83000, r.audio.lastStartMs);
    r.player.update(20);
    r.player.update(30);
    TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)r.player.state());
    TEST_ASSERT_TRUE(r.player.endedAtEnd());
    TEST_ASSERT_EQUAL_UINT32(1, r.player.lastFailure().count);
    uint32_t ms = 0, dur = 0;
    TEST_ASSERT_FALSE(r.player.startPoint(&ms, &dur));
  }
  {
    // Its rate refused, the card out.
    Rig r(3);
    TestCard card(r.audio);
    r.player.setCard(&card);
    r.player.play(0);
    card.isOut = true;
    r.audio.refusal.hz = 96000;
    r.audio.failedFlag = true;
    r.player.update(0);
    TEST_ASSERT_FALSE(r.player.heldForCard());
    TEST_ASSERT_EQUAL_UINT32(1, r.player.lastFailure().count);
    TEST_ASSERT_EQUAL_UINT32(96000, r.player.lastFailure().rate.hz);
    TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
    TEST_ASSERT_EQUAL_UINT32(0, r.player.cardHolds().begun);
  }
  {
    // The backend's own words.
    Rig r(3);
    TestCard card(r.audio);
    r.player.setCard(&card);
    r.player.play(0);
    card.isOut = true;
    r.audio.failureText = "surround Opus isn't supported";
    r.audio.failedFlag = true;
    r.player.update(0);
    TEST_ASSERT_FALSE(r.player.heldForCard());
    TEST_ASSERT_EQUAL_UINT32(1, r.player.lastFailure().count);
    TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
  }
  {
    // An end at 0:00 (no audio in it) is the file's, whatever the card.
    Rig r(3);
    TestCard card(r.audio);
    r.player.setCard(&card);
    r.player.play(0);
    card.isOut = true;
    r.audio.finishedFlag = true;
    r.player.update(0);
    TEST_ASSERT_FALSE(r.player.heldForCard());
    TEST_ASSERT_EQUAL_UINT32(1, r.player.lastFailure().count);
    TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
  }
  {
    // The card answering: a failure as ever.
    Rig r(3);
    TestCard card(r.audio);
    r.player.setCard(&card);
    r.player.play(0);
    r.audio.failedFlag = true;
    r.player.update(0);
    TEST_ASSERT_EQUAL_UINT32(1, r.player.lastFailure().count);
    TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
    TEST_ASSERT_EQUAL_UINT32(0, r.player.cardHolds().begun);
  }
}

// A start point (a resume point's, a seek's) is put back at each failure: the tries, and the card
// put back, start where it would have, with its anchor. QueueSaver reads the same point all
// along, the tries' own starts included, so the saved one isn't cleared and written again.
void test_a_card_hold_keeps_the_start_point_and_its_anchor() {
  Rig r(3);
  r.audio.anchorsOn = true;
  TestCard card(r.audio);
  r.player.setCard(&card);
  r.queue.setCurrent(1);
  const ResumeAnchor a = anchorAt(3660300);
  r.player.setStartPoint(83000, 240000, &a);
  card.pull();
  r.player.togglePlayPause();
  TEST_ASSERT_EQUAL_UINT32(83000, r.audio.lastStartMs);
  r.player.update(0);
  TEST_ASSERT_TRUE(r.player.heldForCard());
  uint32_t ms = 0, dur = 0;
  ResumeAnchor got;
  TEST_ASSERT_TRUE(r.player.startPoint(&ms, &dur, &got));
  TEST_ASSERT_EQUAL_UINT32(83000, ms);
  TEST_ASSERT_EQUAL_UINT32(240000, dur);
  TEST_ASSERT_TRUE(got == a);
  uint32_t shown = 0, length = 0;
  r.player.shownTime(&shown, &length);
  TEST_ASSERT_EQUAL_UINT32(83000, shown);  // Now Playing shows where it picks up
  r.player.update(2000);                   // the try
  TEST_ASSERT_EQUAL_INT(2, r.audio.playCount);
  TEST_ASSERT_EQUAL_UINT32(83000, r.audio.lastStartMs);
  TEST_ASSERT_EQUAL_UINT32(240000, r.audio.lastHintMs);
  TEST_ASSERT_TRUE(r.audio.lastAnchor == a);
  got = ResumeAnchor{};
  TEST_ASSERT_TRUE(r.player.resumePoint(&ms, &dur, &got));  // its start under way
  TEST_ASSERT_EQUAL_UINT32(83000, ms);
  TEST_ASSERT_TRUE(got == a);
  r.player.update(2010);  // still out: held again, the start point back
  TEST_ASSERT_TRUE(r.player.heldForCard());
  TEST_ASSERT_TRUE(r.player.resumePoint(&ms, &dur, &got));
  TEST_ASSERT_EQUAL_UINT32(83000, ms);
  card.putBack();
  r.player.update(2020);  // the card answers: at once
  TEST_ASSERT_EQUAL_INT(3, r.audio.playCount);
  TEST_ASSERT_EQUAL_UINT32(83000, r.audio.lastStartMs);
  TEST_ASSERT_TRUE(r.audio.lastAnchor == a);
  r.player.update(2030);
  TEST_ASSERT_FALSE(r.player.heldForCard());
  TEST_ASSERT_FALSE(r.player.resumePoint(&ms, &dur, &got));  // playing: nothing to save
  TEST_ASSERT_FALSE(r.player.startPoint(&ms, &dur));
}

// Whatever the listener does ends the hold: a pause leaves the entry cued (Play starts it, and
// holds again if the card is still out); a skip starts the next entry at once (held there in its
// turn, from the first wait); a stop stops. No try comes after any of them.
void test_the_listener_ends_a_card_hold() {
  {
    Rig r(3);
    TestCard card(r.audio);
    r.player.setCard(&card);
    card.pull();
    r.player.play(1);
    r.player.update(0);
    TEST_ASSERT_TRUE(r.player.heldForCard());
    r.player.togglePlayPause();
    TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)r.player.state());
    TEST_ASSERT_FALSE(r.player.heldForCard());
    const int plays = r.audio.playCount;
    for (uint32_t t = 0; t <= 20000; t += 100) r.player.update(t);
    TEST_ASSERT_EQUAL_INT(plays, r.audio.playCount);
    r.player.togglePlayPause();  // Play: the entry
    TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
    TEST_ASSERT_EQUAL_STRING("/music/b.mp3", r.audio.lastPath.c_str());
    TEST_ASSERT_EQUAL_INT(plays + 1, r.audio.playCount);
    r.player.update(20100);  // still out: a new hold
    TEST_ASSERT_TRUE(r.player.heldForCard());
    TEST_ASSERT_EQUAL_UINT32(2, r.player.cardHolds().begun);
  }
  {
    Rig r(3);
    TestCard card(r.audio);
    r.player.setCard(&card);
    card.pull();
    r.player.play(0);
    r.player.update(0);
    r.player.update(1000);
    r.player.next();
    TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
    TEST_ASSERT_EQUAL_STRING("/music/b.mp3", r.audio.lastPath.c_str());
    TEST_ASSERT_EQUAL_INT(2, r.audio.playCount);
    r.player.update(1010);  // held at b: its first wait from here
    TEST_ASSERT_TRUE(r.player.heldForCard());
    TEST_ASSERT_EQUAL_UINT32(2, r.player.cardHolds().begun);
    r.player.update(3009);
    TEST_ASSERT_EQUAL_INT(2, r.audio.playCount);
    r.player.update(3010);
    TEST_ASSERT_EQUAL_INT(3, r.audio.playCount);
    TEST_ASSERT_EQUAL_UINT32(0, r.player.lastFailure().count);
  }
  {
    Rig r(3);
    TestCard card(r.audio);
    r.player.setCard(&card);
    card.pull();
    r.player.play(0);
    r.player.update(0);
    r.player.stop();
    for (uint32_t t = 0; t <= 20000; t += 100) r.player.update(t);
    TEST_ASSERT_EQUAL_INT(1, r.audio.playCount);
    TEST_ASSERT_EQUAL_INT((int)PlayState::Stopped, (int)r.player.state());
    TEST_ASSERT_FALSE(r.player.heldForCard());
  }
}

// A pause or a stop while a try's open is under way (1-2 s on a Core2, its start not taken up):
// the entry is left cued at the second it asked for. The failed request isn't resumed by the next
// Play, where, the card back by then, it would count against the track and skip it; and the
// resume point the saver reads stays that second (a failed request's position is 0:00).
void test_a_pause_or_a_stop_during_a_try_keeps_the_place() {
  for (int how = 0; how < 3; ++how) {  // the B button's pause, the sleep timer's, a stop
    Rig r(3);
    r.audio.asyncStarts = true;  // (opens take time: a start taken up, or failed, later)
    TestCard card(r.audio);
    r.player.setCard(&card);
    card.isOut = true;
    r.queue.setCurrent(1);
    r.player.setStartPoint(83000, 240000);
    r.player.togglePlayPause();
    r.audio.failedFlag = true;  // its open failed: the card is out
    r.player.update(0);
    TEST_ASSERT_TRUE(r.player.heldForCard());
    r.player.update(2000);  // the try: opening
    TEST_ASSERT_EQUAL_INT(2, r.audio.playCount);
    if (how == 0) r.player.togglePlayPause();
    if (how == 1) r.player.pauseByTimer();
    if (how == 2) r.player.stop();
    r.player.update(2100);
    r.audio.failedFlag = true;  // the try's open fails, the card still out
    r.player.update(3000);
    TEST_ASSERT_FALSE(r.player.heldForCard());
    TEST_ASSERT_TRUE(r.player.playStartsEntry());  // cued (or stopped): Play starts the entry afresh
    uint32_t ms = 0, dur = 0;
    TEST_ASSERT_TRUE(r.player.resumePoint(&ms, &dur));
    TEST_ASSERT_EQUAL_UINT32(83000, ms);
    for (uint32_t t = 3000; t <= 30000; t += 100) r.player.update(t);
    TEST_ASSERT_EQUAL_INT(2, r.audio.playCount);  // no try after it
    card.isOut = false;  // put back, someone else's mount found it
    r.player.togglePlayPause();  // the B button (the timer's pause: not the headphones')
    TEST_ASSERT_EQUAL_INT(3, r.audio.playCount);
    TEST_ASSERT_EQUAL_STRING("/music/b.mp3", r.audio.lastPath.c_str());
    TEST_ASSERT_EQUAL_UINT32(83000, r.audio.lastStartMs);
    r.audio.take();
    r.player.update(30100);
    TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
    TEST_ASSERT_EQUAL_INT(1, r.player.currentIndex());
    TEST_ASSERT_EQUAL_UINT32(0, r.player.lastFailure().count);
  }
}

// Paused while a try opens, the card back meanwhile, so it would have opened: still let go, and
// the next Play starts the entry at its second (no start point left over on a request that
// plays, which the saver would take for a resume point while it plays).
void test_a_pause_during_a_try_that_would_open_leaves_no_start_point_behind() {
  Rig r(3);
  r.audio.asyncStarts = true;
  TestCard card(r.audio);
  r.player.setCard(&card);
  card.isOut = true;
  r.queue.setCurrent(1);
  r.player.setStartPoint(83000, 240000);
  r.player.togglePlayPause();
  r.audio.failedFlag = true;
  r.player.update(0);
  r.player.update(2000);  // the try, opening
  card.isOut = false;     // and the card answers it
  r.player.togglePlayPause();
  r.player.update(2100);
  r.audio.take();  // (its start taken up, too late)
  r.player.update(2200);
  r.player.togglePlayPause();
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
  TEST_ASSERT_EQUAL_INT(3, r.audio.playCount);
  TEST_ASSERT_EQUAL_UINT32(83000, r.audio.lastStartMs);
  uint32_t ms = 0, dur = 0;
  TEST_ASSERT_FALSE(r.player.startPoint(&ms, &dur));
  r.audio.take();
  r.player.update(2300);
  TEST_ASSERT_FALSE(r.player.resumePoint(&ms, &dur));  // playing: nothing to save
}

// The same for the first open after a pull, before any hold: paused while it opens, it fails
// with the card out, and Play starts the entry afresh at its second once the card is back.
void test_a_pause_while_the_first_open_fails_with_the_card_out_keeps_the_place() {
  Rig r(3);
  r.audio.asyncStarts = true;
  TestCard card(r.audio);
  r.player.setCard(&card);
  r.queue.setCurrent(1);
  r.player.setStartPoint(83000, 240000);
  r.player.togglePlayPause();  // opening
  r.player.togglePlayPause();  // paused before it opened
  card.isOut = true;
  r.audio.failedFlag = true;  // and its open failed: the card was pulled
  r.player.update(0);
  TEST_ASSERT_TRUE(r.player.playStartsEntry());
  uint32_t ms = 0, dur = 0;
  TEST_ASSERT_TRUE(r.player.resumePoint(&ms, &dur));
  TEST_ASSERT_EQUAL_UINT32(83000, ms);
  card.isOut = false;
  r.player.togglePlayPause();
  TEST_ASSERT_EQUAL_INT(2, r.audio.playCount);
  TEST_ASSERT_EQUAL_UINT32(83000, r.audio.lastStartMs);
  r.audio.take();
  r.player.update(100);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
  TEST_ASSERT_EQUAL_UINT32(0, r.player.lastFailure().count);
}

// The headphones gone at a try (Bluetooth the output): the play waits for them instead, and that
// wait is PlayGate's; the card hold tries no more.
void test_a_wait_for_the_headphones_takes_over_a_card_hold() {
  Rig r(3);
  TestHold hold;
  r.player.setHold(&hold);
  TestCard card(r.audio);
  r.player.setCard(&card);
  card.pull();
  r.player.play(1);
  r.player.update(0);
  TEST_ASSERT_TRUE(r.player.heldForCard());
  hold.hold = true;
  r.player.update(2000);  // the try: a wait
  TEST_ASSERT_EQUAL_INT((int)PlayState::Waiting, (int)r.player.state());
  TEST_ASSERT_FALSE(r.player.heldForCard());
  TEST_ASSERT_EQUAL_INT(1, r.audio.playCount);
  TEST_ASSERT_EQUAL_UINT32(0, r.player.cardHolds().retries);  // (no open: not a try)
  for (uint32_t t = 2000; t <= 40000; t += 100) r.player.update(t);
  TEST_ASSERT_EQUAL_INT(1, r.audio.playCount);
  card.putBack();
  hold.hold = false;
  r.player.release();
  TEST_ASSERT_EQUAL_INT((int)PlayState::Playing, (int)r.player.state());
  TEST_ASSERT_EQUAL_STRING("/music/b.mp3", r.audio.lastPath.c_str());
  // Released in the very pass its try became a wait, the card still out: a hold of its own, from
  // the first wait, not the old one's.
  Rig s(3);
  TestHold sh;
  s.player.setHold(&sh);
  TestCard sc(s.audio);
  s.player.setCard(&sc);
  sc.pull();
  s.player.play(1);
  s.player.update(0);
  for (uint32_t t = 10; t <= 2000; t += 10) s.player.update(t);  // its tries at 2 and 6 s: the first
  s.player.update(2000);  // (its open fails at once)
  sh.hold = true;
  s.player.update(6000);  // the second: a wait
  sh.hold = false;
  s.player.release();     // (no pass between)
  s.player.update(6010);  // its open failed, the card still out
  TEST_ASSERT_TRUE(s.player.heldForCard());
  TEST_ASSERT_EQUAL_UINT32(2, s.player.cardHolds().begun);
  const int plays = s.audio.playCount;
  s.player.update(8009);
  TEST_ASSERT_EQUAL_INT(plays, s.audio.playCount);
  s.player.update(8010);  // 2 s on: the first wait again
  TEST_ASSERT_EQUAL_INT(plays + 1, s.audio.playCount);
}

// ---- the play log's word through a card hold (docs/METADATA.md 2.20.5, 3.8) ----

// A start that fails with the card out began a play: it ends (Stopped) when the hold lets the
// backend go, and each try begins one that ends the same way, so none is open while nothing is
// held. The try that opens is the play that is heard.
void test_the_play_logs_word_through_a_card_hold() {
  Rig r(8);
  TestCard card(r.audio);
  PlayWords w;
  r.player.setCard(&card);
  r.player.setPlays(&w);
  r.player.setRepeat(Repeat::Off);
  r.audio.duration = 200000;
  r.player.play(2);
  TEST_ASSERT_EQUAL_STRING("+2@0", w.take().c_str());
  card.pull();
  r.audio.finish();
  r.player.update(0);  // c's end, as its read failed: d starts
  TEST_ASSERT_EQUAL_STRING("completed +3@0", w.take().c_str());
  r.player.update(20);  // d's open failed, the card out: held, the backend let go
  TEST_ASSERT_TRUE(r.player.heldForCard());
  TEST_ASSERT_EQUAL_STRING("stopped", w.take().c_str());
  TEST_ASSERT_FALSE(r.player.playOpen());
  // A try, 2 s on: a play begun, and ended when it fails too.
  for (uint32_t t = 40; t <= 2020; t += 20) r.player.update(t);
  TEST_ASSERT_EQUAL_UINT32(1, r.player.cardHolds().retries);
  TEST_ASSERT_EQUAL_STRING("+3@0", w.take().c_str());
  r.player.update(2040);
  TEST_ASSERT_EQUAL_STRING("stopped", w.take().c_str());
  TEST_ASSERT_FALSE(r.player.playOpen());
  // The card back: the try that opens is the play, to its end.
  card.putBack();
  r.player.update(2060);
  TEST_ASSERT_EQUAL_STRING("+3@0", w.take().c_str());
  r.player.update(2080);
  TEST_ASSERT_FALSE(r.player.heldForCard());
  TEST_ASSERT_TRUE(r.player.playOpen());
  r.audio.finish();
  r.player.update(2100);
  TEST_ASSERT_EQUAL_STRING("completed +4@0", w.take().c_str());
}

// A seek's start that fails with the card out went on with a play that had been heard: that
// play ends there, Stopped, and the try at the seek's second is a new one.
void test_a_seek_into_a_card_hold_ends_the_play_it_went_on_with() {
  Rig r(3);
  TestCard card(r.audio);
  PlayWords w;
  r.player.setCard(&card);
  r.player.setPlays(&w);
  r.audio.duration = 200000;
  r.player.play(1);
  r.player.update(0);
  TEST_ASSERT_EQUAL_STRING("+1@0", w.take().c_str());
  card.pull();
  TEST_ASSERT_TRUE(r.player.seek(r.queue.currentKey(), 60000, 200000) == PlaybackController::Seek::Started);
  TEST_ASSERT_EQUAL_STRING("", w.take().c_str());  // (the same play, from the new second)
  r.player.update(20);  // its open failed, the card out
  TEST_ASSERT_TRUE(r.player.heldForCard());
  TEST_ASSERT_EQUAL_STRING("stopped", w.take().c_str());
  card.putBack();
  r.player.update(40);  // the card answers: the try, from the seek's second
  TEST_ASSERT_EQUAL_UINT32(60000, r.audio.lastStartMs);
  TEST_ASSERT_EQUAL_STRING("+1@60000", w.take().c_str());
}

// Still out at the hold's bound: paused there, and no play left open behind it. So a seek on
// that entry and a Play, however long after, are a play of their own from the seek's second,
// begun at that Play (a play a try had left open would have gone on, dated from the try).
void test_a_card_hold_that_ends_paused_leaves_no_play_open() {
  Rig r(8);
  TestCard card(r.audio);
  PlayWords w;
  r.player.setCard(&card);
  r.player.setPlays(&w);
  r.audio.duration = 200000;
  card.pull();
  r.player.play(3);
  for (uint32_t t = 0; t <= PlaybackController::kCardWaitMs + 5000; t += 20) r.player.update(t);
  TEST_ASSERT_EQUAL_INT((int)PlayState::Paused, (int)r.player.state());
  TEST_ASSERT_EQUAL_UINT32(1, r.player.cardHolds().paused);
  TEST_ASSERT_FALSE(r.player.playOpen());
  w.take();
  card.putBack();
  TEST_ASSERT_TRUE(r.player.seek(r.queue.currentKey(), 60000, 200000) == PlaybackController::Seek::Waits);
  TEST_ASSERT_EQUAL_STRING("", w.take().c_str());
  r.player.togglePlayPause();
  TEST_ASSERT_EQUAL_UINT32(60000, r.audio.lastStartMs);
  TEST_ASSERT_EQUAL_STRING("+3@60000", w.take().c_str());
}

// A pause while a try opens, or under the first open after a pull: the start is let go (the
// entry cued at its second), and its play with it.
void test_a_pause_that_lets_a_card_failure_go_ends_its_play() {
  {
    Rig r(3);
    r.audio.asyncStarts = true;
    TestCard card(r.audio);
    PlayWords w;
    r.player.setCard(&card);
    r.player.setPlays(&w);
    card.isOut = true;
    r.player.play(1);
    r.audio.failedFlag = true;  // its open failed: the card is out
    r.player.update(0);
    TEST_ASSERT_TRUE(r.player.heldForCard());
    r.player.update(2000);  // the try: opening
    TEST_ASSERT_EQUAL_STRING("+1@0 stopped +1@0", w.take().c_str());
    r.player.togglePlayPause();  // paused while it opens
    r.player.update(2100);  // let go: cued
    TEST_ASSERT_EQUAL_STRING("stopped", w.take().c_str());
    TEST_ASSERT_FALSE(r.player.playOpen());
    TEST_ASSERT_TRUE(r.player.playStartsEntry());
  }
  {
    // The first open after a pull, paused before it failed.
    Rig r(3);
    r.audio.asyncStarts = true;
    TestCard card(r.audio);
    PlayWords w;
    r.player.setCard(&card);
    r.player.setPlays(&w);
    card.isOut = true;
    r.player.play(1);
    r.player.togglePlayPause();
    r.audio.failedFlag = true;  // its open failed under the pause
    r.player.update(0);
    TEST_ASSERT_EQUAL_STRING("+1@0 stopped", w.take().c_str());
    TEST_ASSERT_FALSE(r.player.playOpen());
    TEST_ASSERT_TRUE(r.player.playStartsEntry());
  }
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_a_pull_no_longer_runs_the_queue_out);
  RUN_TEST(test_a_card_hold_tries_on_a_widening_wait_then_ends_paused);
  RUN_TEST(test_a_card_holds_last_try_is_at_its_bound);
  RUN_TEST(test_a_card_hold_hides_no_track_that_cant_play);
  RUN_TEST(test_a_card_hold_keeps_the_start_point_and_its_anchor);
  RUN_TEST(test_the_listener_ends_a_card_hold);
  RUN_TEST(test_a_pause_or_a_stop_during_a_try_keeps_the_place);
  RUN_TEST(test_a_pause_during_a_try_that_would_open_leaves_no_start_point_behind);
  RUN_TEST(test_a_pause_while_the_first_open_fails_with_the_card_out_keeps_the_place);
  RUN_TEST(test_a_wait_for_the_headphones_takes_over_a_card_hold);
  RUN_TEST(test_a_new_queue_selects_first_and_stops);
  RUN_TEST(test_play_starts_selected_track);
  RUN_TEST(test_toggle_play_pause_resume);
  RUN_TEST(test_repeat_all_wraps);
  RUN_TEST(test_auto_advance_when_track_finishes);
  RUN_TEST(test_failed_track_is_skipped);
  RUN_TEST(test_a_failure_is_recorded_with_its_entry);
  RUN_TEST(test_a_rate_refusal_is_recorded_with_the_failure);
  RUN_TEST(test_the_backends_note_is_recorded_with_the_failure);
  RUN_TEST(test_seekable_is_the_current_entrys);
  RUN_TEST(test_all_tracks_failing_stops_after_one_pass);
  RUN_TEST(test_a_finished_track_resets_the_failure_count);
  RUN_TEST(test_user_skip_resets_the_failure_count);
  RUN_TEST(test_cue_while_stopped_only_moves);
  RUN_TEST(test_cue_while_paused_stays_paused_and_play_starts_it);
  RUN_TEST(test_play_starts_entry_says_what_a_play_would_do);
  RUN_TEST(test_cue_while_playing_skips);
  RUN_TEST(test_next_after_a_cue_while_paused_plays);
  RUN_TEST(test_cue_on_an_empty_queue_does_nothing);
  RUN_TEST(test_play_now_replaces_the_queue_and_plays_from_start);
  RUN_TEST(test_play_next_and_add_leave_playback_alone);
  RUN_TEST(test_adding_to_an_empty_queue_selects_without_playing);
  RUN_TEST(test_removing_the_playing_track_plays_the_next);
  RUN_TEST(test_removing_the_last_playing_track_stops);
  RUN_TEST(test_removing_the_paused_track_cues_the_next);
  RUN_TEST(test_removing_other_tracks_changes_nothing_that_plays);
  RUN_TEST(test_clear_queue_stops_and_undo_brings_it_back_stopped);
  RUN_TEST(test_clear_up_next_keeps_playing);
  RUN_TEST(test_undo_of_play_now_goes_back_to_the_old_track);
  RUN_TEST(test_undo_never_starts_what_was_silent);
  RUN_TEST(test_undo_of_an_edit_that_kept_the_entry_changes_nothing_that_plays);
  RUN_TEST(test_builtin_tracks_play_by_their_tone_paths);
  RUN_TEST(test_an_unknown_track_is_skipped);
  RUN_TEST(test_repeat_off_stops_at_the_end);
  RUN_TEST(test_a_replaced_queue_starts_the_new_current_if_the_old_one_is_gone);
  RUN_TEST(test_pause_after_this_track_cues_the_next_entry);
  RUN_TEST(test_pause_after_this_track_survives_a_skip_and_a_failure);
  RUN_TEST(test_pause_after_the_last_track_without_repeat_stops);
  RUN_TEST(test_pause_by_timer_marks_the_pause);
  RUN_TEST(test_pause_by_computer_never_starts_playback);
  RUN_TEST(test_a_start_point_waits_for_the_next_play);
  RUN_TEST(test_a_start_point_belongs_to_its_entry);
  RUN_TEST(test_a_start_point_while_playing_or_paused);
  RUN_TEST(test_the_resume_point_is_a_paused_tracks_position);
  RUN_TEST(test_stop_keeping_place_keeps_a_paused_tracks_second);
  RUN_TEST(test_stop_keeping_place_keeps_a_playing_tracks_second);
  RUN_TEST(test_stop_keeping_place_has_nothing_to_keep);
  RUN_TEST(test_a_dropped_start_point_doesnt_come_back_with_an_undo);
  RUN_TEST(test_a_start_point_keeps_its_length);
  RUN_TEST(test_the_prev_rule);
  RUN_TEST(test_prev_while_playing_past_3_s_restarts_the_track);
  RUN_TEST(test_prev_while_paused_past_3_s_goes_to_0_and_stays_paused);
  RUN_TEST(test_a_second_prev_while_paused_goes_to_the_entry_before);
  RUN_TEST(test_cue_prev_while_paused_past_3_s_restarts_paused);
  RUN_TEST(test_prev_while_stopped_goes_to_the_entry_before);
  RUN_TEST(test_prev_on_the_first_entry);
  RUN_TEST(test_prev_before_the_backend_takes_a_start_goes_to_the_entry_before);
  RUN_TEST(test_prev_right_after_a_start_part_of_the_way_in_restarts);
  RUN_TEST(test_prev_on_a_failed_track_goes_to_the_entry_before);
  RUN_TEST(test_prev_restarts_a_builtin_track);
  RUN_TEST(test_prev_while_waiting);
  RUN_TEST(test_a_restart_keeps_the_sleep_timers_pause_after_this_track);
  RUN_TEST(test_a_restart_leaves_the_queues_undo_alone);
  RUN_TEST(test_prev_on_a_start_point_goes_to_0_and_starts_nothing);
  RUN_TEST(test_gapless_the_word_is_what_advance_would_start);
  RUN_TEST(test_gapless_tokens);
  RUN_TEST(test_gapless_an_advance_moves_the_entry_without_a_play);
  RUN_TEST(test_gapless_a_stale_advance_starts_what_comes_next);
  RUN_TEST(test_gapless_actions_take_the_advance_first);
  RUN_TEST(test_gapless_an_advance_with_pause_after_pauses_at_once);
  RUN_TEST(test_gapless_a_failure_after_an_advance_is_the_new_entry_s);
  RUN_TEST(test_repeat_one_plays_the_entry_again);
  RUN_TEST(test_repeat_one_next_and_prev_move_and_wrap);
  RUN_TEST(test_repeat_one_moves_on_from_a_failure);
  RUN_TEST(test_an_end_at_0_00_is_a_failure);
  RUN_TEST(test_repeat_one_with_pause_after_this_track);
  RUN_TEST(test_a_start_point_on_a_cued_entry_keeps_its_told_length);
  RUN_TEST(test_the_word_for_each_repeat_mode);
  RUN_TEST(test_set_repeat_is_an_action);
  RUN_TEST(test_set_shuffle_changes_nothing_that_plays);
  RUN_TEST(test_shuffle_off_with_the_same_next_keeps_the_word);
  RUN_TEST(test_play_now_while_shuffled);
  RUN_TEST(test_the_queue_cap_through_the_player);
  RUN_TEST(test_a_push_out_changes_nothing_that_plays);
  RUN_TEST(test_a_push_out_under_each_repeat_mode);
  RUN_TEST(test_prev_after_a_push_out);
  RUN_TEST(test_undo_of_a_push_out_through_the_player);
  RUN_TEST(test_an_add_is_read_after_a_heard_join);
  RUN_TEST(test_shuffle_all_and_its_undo);
  RUN_TEST(test_a_start_points_anchor_reaches_the_play_once);
  RUN_TEST(test_a_start_points_anchor_goes_with_it);
  RUN_TEST(test_the_resume_point_carries_the_held_tracks_anchor);
  RUN_TEST(test_stop_keeping_place_keeps_the_backends_anchor);
  RUN_TEST(test_a_backend_without_anchors_is_as_before);
  RUN_TEST(test_a_seek_while_playing_starts_there_now);
  RUN_TEST(test_a_seek_to_0_is_prevs_restart_in_every_state);
  RUN_TEST(test_a_seek_while_paused_lets_the_track_go_and_is_the_resume_point);
  RUN_TEST(test_a_seek_while_waiting_starts_there_when_they_connect);
  RUN_TEST(test_a_seek_while_stopped_waits);
  RUN_TEST(test_a_seek_for_an_entry_that_moved_does_nothing);
  RUN_TEST(test_a_seek_never_asks_the_tail);
  RUN_TEST(test_a_seek_on_a_failed_or_unknown_length_track_does_nothing);
  RUN_TEST(test_a_seek_keeps_the_timers_marks_and_pause_after);
  RUN_TEST(test_a_seek_resets_the_failures_in_a_row);
  RUN_TEST(test_the_length_hint_follows_its_entry);
  RUN_TEST(test_prev_restart_while_paused_keeps_the_length);
  RUN_TEST(test_the_resume_point_while_a_start_is_pending);
  RUN_TEST(test_the_shown_time_never_lends_the_track_befores_length);
  RUN_TEST(test_a_seek_to_0_while_a_start_is_pending_keeps_the_bars_length);
  RUN_TEST(test_an_entry_nothing_holds_shows_its_records_length);
  RUN_TEST(test_auto_dj_s_pick_sends_the_word_at_once);
  RUN_TEST(test_auto_dj_s_pick_is_refused_behind_the_fence);
  RUN_TEST(test_repeat_all_never_wraps_with_auto_dj);
  RUN_TEST(test_auto_dj_holds_for_repeat_one_and_end_of_queue);
  RUN_TEST(test_ended_at_end_is_set_and_cleared);
  RUN_TEST(test_every_track_failing_finishes_the_queue_at_its_end);
  RUN_TEST(test_auto_dj_s_cue_only_at_a_finished_queue);
  RUN_TEST(test_every_play_and_clear_bumps_the_epoch);
  RUN_TEST(test_natural_ends_are_counted_and_skips_are_not);
  RUN_TEST(test_the_play_logs_word_for_each_action);
  RUN_TEST(test_the_play_logs_word_at_joins_loops_and_failures);
  RUN_TEST(test_the_play_logs_word_through_waits_edits_and_the_fence);
  RUN_TEST(test_the_play_logs_word_through_a_card_hold);
  RUN_TEST(test_a_seek_into_a_card_hold_ends_the_play_it_went_on_with);
  RUN_TEST(test_a_card_hold_that_ends_paused_leaves_no_play_open);
  RUN_TEST(test_a_pause_that_lets_a_card_failure_go_ends_its_play);
  return UNITY_END();
}
