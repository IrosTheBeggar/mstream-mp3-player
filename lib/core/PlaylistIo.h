// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "PlaylistFiles.h"
#include "PlaylistText.h"
#include "TagStore.h"
#include "TextLines.h"

// The playlists' write parts that lib/core PlaylistFiles and PlaylistRewrite
// share (not an API: their two .cpp files include it): a file's bytes
// gathered into 4 KB pieces and copied by offset, what a write holds and
// gives back on every way out, the swap into place by 2.12.6's rule, a tmp's
// check, the next seq, a header read, and a cut rename's <id>.del settled
// before a write. Portable, host-tested through test_playlist_files and
// test_playlist_rewrite.
namespace playlistfiles {
namespace io {

// settle()'s check of a cut create's tmp: whole when its header and exactly its lines are
// there (playlist::check()). A read the card failed, or records that are damaged, is no
// verdict: the tmp may be the playlist's only copy.
class PlaylistCheck final : public tagstore::TmpCheck {
public:
  explicit PlaylistCheck(playlist::Work& w) : w_(w) {}
  Verdict check(tagstore::Fs& fs, const char* tmp) override {
    bool cardFailed = false;
    tagstore::File* f = fs.openRead(tmp, &cardFailed);
    if (!f) return cardFailed ? Verdict::Unknown : Verdict::Torn;
    tagstore::FileIn in(*f);
    const playlist::Check c = playlist::check(in, w_);
    const bool damaged = f->damaged();
    fs.close(f);
    if (c == playlist::Check::Whole) return Verdict::Whole;
    return c == playlist::Check::Failed || damaged ? Verdict::Unknown : Verdict::Torn;
  }

private:
  playlist::Work& w_;
};

// A new file's bytes, gathered in the caller's buffer and written a full buffer at a time at
// its offset: with a 4 KB buffer each write starts on a 4 KB boundary of the file and ends on
// the next (tagstore::writePiece()'s rule), one 8-sector card write.
class FileSink final : public ByteSink {
public:
  FileSink(tagstore::File& f, uint8_t* buf, size_t cap) : f_(f), buf_(buf), cap_(cap) {}
  bool write(const void* data, size_t n) override {
    if (failed_) return false;
    const auto* p = static_cast<const uint8_t*>(data);
    while (n) {
      const size_t k = n < cap_ - used_ ? n : cap_ - used_;
      std::memcpy(buf_ + used_, p, k);
      used_ += k;
      p += k;
      n -= k;
      if (used_ == cap_ && !flush()) return false;
    }
    return true;
  }
  // What is gathered, written.
  bool flush() {
    if (failed_) return false;
    if (used_ == 0) return true;
    if (!f_.write(at_, buf_, static_cast<uint32_t>(used_))) {
      failed_ = true;
      return false;
    }
    at_ += static_cast<uint32_t>(used_);
    used_ = 0;
    return true;
  }
  uint32_t bytes() const { return at_ + static_cast<uint32_t>(used_); }

  enum class Copied : uint8_t { Ok, ReadFailed, Damaged, WriteFailed };
  // `n` bytes of `src` from `at` into the file, read into the buffer's free part (one f_read of up to
  // 4 KB: whole sectors direct), its "\n"s counted and its last byte noted.
  Copied copy(tagstore::File& src, uint32_t at, uint32_t n, uint32_t* newlines, uint8_t* last) {
    while (n) {
      if (failed_) return Copied::WriteFailed;
      const size_t room = cap_ - used_;
      const uint32_t k = n < room ? n : static_cast<uint32_t>(room);
      uint8_t* p = buf_ + used_;
      if (!src.read(at, p, k)) return src.damaged() ? Copied::Damaged : Copied::ReadFailed;
      const uint8_t* end = p + k;
      for (const uint8_t* q = p; (q = static_cast<const uint8_t*>(std::memchr(q, '\n', end - q))) != nullptr; ++q) {
        ++*newlines;
      }
      *last = end[-1];
      used_ += k;
      at += k;
      n -= k;
      if (used_ == cap_ && !flush()) return Copied::WriteFailed;
    }
    return Copied::Ok;
  }

private:
  tagstore::File& f_;
  uint8_t* buf_;
  size_t cap_;
  size_t used_ = 0;
  uint32_t at_ = 0;
  bool failed_ = false;
};

// A header read off a file's first line. False: none (`failed`: the card failed the read).
inline bool readHeader(tagstore::Fs& fs, const char* path, playlist::Work& w, playlist::Header* h, bool* failed,
                       bool* gone) {
  *failed = *gone = false;
  bool cardFailed = false;
  tagstore::File* f = fs.openRead(path, &cardFailed);
  if (!f) {
    *failed = cardFailed;
    *gone = !cardFailed;
    return false;
  }
  tagstore::FileIn in(*f);
  textlines::LineReader lines(in, w.chunk, sizeof(w.chunk), w.line, sizeof(w.line));
  char* line = nullptr;
  bool overflow = false;
  // (A line past the buffer: its first 257 bytes, the name cut there as playlist::readDoc()'s.)
  const bool got = lines.next(&line, &overflow) && playlist::parseHeader(line, h);
  *failed = !got && in.failed();
  fs.close(f);
  return got;
}

// The seq a write gives a playlist: one past `top`, held at the top rather than wrapping to 0 (a
// computer may have written 4,294,967,295; seq 0 would sort the playlist with those never added to).
inline uint32_t nextSeq(uint32_t top) { return top == 0xFFFFFFFFu ? top : top + 1; }

// What a write holds while it runs: the old file open (read), the tmp open (written) and a
// block of its own (an add's new tracks' table), each given back on every way out (a tmp given
// back unfinished is removed: nothing of it stays).
struct Held {
  tagstore::Fs& fs;
  const char* tmpPath;
  MemorySink::FreeFn release;
  tagstore::File* old = nullptr;
  tagstore::File* tmp = nullptr;
  void* block = nullptr;
  Held(tagstore::Fs& f, const char* t, MemorySink::FreeFn r) : fs(f), tmpPath(t), release(r) {}
  ~Held() {
    if (tmp) {
      fs.close(tmp);
      fs.remove(tmpPath);
    }
    if (old) fs.close(old);
    if (block) release(block);
  }
};

// The tmp, written whole, made the file: flushed, synced and closed (FatFs's close reports a sync
// that failed: trusted, as create()'s), the old file closed (never replace() with it open) and
// `held.block` given back, then swapped in by replace(); a swap that failed is settled at once by
// 2.12.6's rule (the tmp alone and whole: promoted; on the file's chain: moved to a twin, the file
// the new one all the same). False: the old file stays (or the whole tmp alone, for the next
// listing to promote). `twins`: what a quarantine left.
bool swapIn(tagstore::Fs& fs, const Paths& p, Held& held, FileSink& out, playlist::Work& w, uint32_t* bytes,
            uint32_t* twins);

// An <id>.del beside a live <id>.txt: a rename cut half way (trash()'s or untrash()'s: create() never
// draws an id a .del holds), both names on one chain, or, after a computer's copy or disk check, a .del
// on a chain of its own: retired (tagstore::retire(): to a twin when it shares a chain, removed when
// not), so that replace()'s remove of the old file, which asks only the tmp and the twins, never frees
// the chain the .del still names. Called by every write to a live playlist (add(), undoAdd(),
// lib/core PlaylistRewrite's rewrite() and undoRemove()) after the file's identity check, before
// prepareTmp(). True: no .del, or retired. False: its own question the card failed (*cardFailed: the
// caller answers CardFailed), or the retire failed, whatever the reason, a question of its own the
// card failed included (*cardFailed stays false: the caller answers Failed); nothing of the playlist
// written either way.
bool settleTrash(tagstore::Fs& fs, const Paths& p, uint32_t id, bool* cardFailed);

}  // namespace io
}  // namespace playlistfiles
