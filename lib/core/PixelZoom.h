// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstdint>

// A box of pixels drawn larger, smoothly: each pixel of the result is mixed
// from the four around the place it comes from (bilinear). For the one thing
// the UI draws larger than its fonts go: the letter over a list while a
// finger scrubs its A-Z rail (ui/ListView, lib/core ScrubLetter), a glyph of
// the 22 px Title font at three times its size. (M5GFX's zoom repeats
// pixels, its anti-aliased one too where it enlarges: an edge in steps of
// three. A font of that size in flash would be some 40 KB for the 27 keys
// of a rail.) The list lays its letter in with tinted(), the two-colour
// way; bilinear() is the general one, which tinted() is held against.
//
// Pixels are RGB565 with the bytes swapped, as the sprites and the panel
// hold them. A side is 1,048,576 pixels at the most (kMaxSide: the places
// are stepped in 32 bits); nothing is done with a longer one. Portable,
// host-tested (test_pixel_zoom).
namespace pixelzoom {

constexpr int kMaxSide = 1 << 20;

// The pixels of `src` (sw x sh, `sstride` pixels from a row to the next)
// into `dst` (dw x dh, `dstride`), any size to any size. The two may be
// boxes of one sprite as long as they don't overlap. A pixel of the result
// takes its colour from where its middle lies in the source, held inside
// the source's box: nothing from outside it is read.
void bilinear(const uint16_t* src, int sw, int sh, int sstride, uint16_t* dst, int dw, int dh, int dstride);

// A glyph laid in larger, in two colours. `src` holds it as it was drawn
// white on black: each pixel's green channel (0..63) is how much of the
// pixel the glyph covers. Each pixel of the result is `ground` mixed toward
// `ink` by the coverage at its place, taken from the four pixels around it
// as bilinear() takes its colours: the picture bilinear() gives of the
// glyph drawn in `ink` on `ground`, to within a level of a channel, for a
// third of its arithmetic (one value a pixel to mix and a table of 64
// colours, where bilinear() mixes three channels a pixel: 6 ms for a 78 px
// letter on the Core2).
void tinted(const uint16_t* src, int sw, int sh, int sstride, uint16_t* dst, int dw, int dh, int dstride,
            uint16_t ground, uint16_t ink);

// The smallest box around the pixels of `src` that aren't `ground` (a glyph
// drawn on its background: where its ink is). x1 and y1 are one past.
// False: there are none.
struct Box {
  int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};
bool inked(const uint16_t* src, int w, int h, int stride, uint16_t ground, Box* box);

}  // namespace pixelzoom
