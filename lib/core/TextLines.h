// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstddef>

#include "ByteStream.h"

// The line reader the player's text files share: queue.txt's (lib/core
// QueueText) and a playlist's (lib/core PlaylistText). Its buffers are the
// caller's: the queue's read keeps them on its stack, as before; a
// playlist's puts them in PSRAM (playlist::Work), a page's way in being deep
// on the loop task's 8 KB stack. It counts the bytes it has used up
// (consumed()): an add to a playlist (lib/core PlaylistFiles) copies the old
// lines from the end of its header on. Header only. Portable, host-tested
// (test_playlist_text, test_queue).
namespace textlines {

// Lines from a source through a chunk and a line buffer the caller gives.
// "\n" ends a line and a "\r" before it goes; a last line without one is a
// line. A line longer than the line buffer (less its NUL) comes back
// `overflow`, its text cut, so it matches nothing.
class LineReader {
public:
  LineReader(ByteSource& in, char* chunk, size_t chunkSize, char* line, size_t lineSize)
      : in_(in), chunk_(chunk), chunkSize_(chunkSize), line_(line), lineSize_(lineSize) {}

  // False at the end. `line` NUL-terminated, without "\r\n".
  bool next(char** line, bool* overflow) {
    size_t n = 0;
    bool any = false;
    *overflow = false;
    for (;;) {
      if (at_ == have_) {
        base_ += have_;
        have_ = in_.read(chunk_, chunkSize_);
        at_ = 0;
        if (have_ == 0) break;
      }
      any = true;
      const char c = chunk_[at_++];
      if (c == '\n') break;
      if (n + 1 < lineSize_) {
        line_[n++] = c;
      } else {
        *overflow = true;
      }
    }
    if (!any) return false;
    if (n && line_[n - 1] == '\r') --n;
    line_[n] = 0;
    *line = line_;
    return true;
  }

  // The source's bytes through the end of the last line returned, its "\n" in (a last line
  // without one: up to the source's end). A playlist's add copies its body from there.
  size_t consumed() const { return base_ + at_; }

private:
  ByteSource& in_;
  char* chunk_;
  size_t chunkSize_;
  char* line_;
  size_t lineSize_;
  size_t at_ = 0, have_ = 0;
  size_t base_ = 0;  // the source's bytes before the chunk's first
};

}  // namespace textlines
