// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#include "PixelZoom.h"

#include <algorithm>

namespace pixelzoom {

namespace {

// A stored pixel's channels (5, 6 and 5 bits), and back.
struct Rgb {
  uint32_t r, g, b;
};

Rgb unpack(uint16_t stored) {
  const uint32_t v = static_cast<uint16_t>((stored >> 8) | (stored << 8));
  return Rgb{v >> 11, (v >> 5) & 63u, v & 31u};
}

uint16_t pack(uint32_t r, uint32_t g, uint32_t b) {
  const uint32_t v = (r << 11) | (g << 5) | b;
  return static_cast<uint16_t>((v >> 8) | ((v & 0xFFu) << 8));
}

// Where the middle of the result's pixel `i` (of `dn`) lies along a source
// of `sn` pixels, in 1/256 of a pixel from the first one's middle, held
// between the first and the last: floor((2i + 1) * sn * 256 / (2 * dn)) -
// 128, for i = 0, 1, 2, ... in turn. Its division is done once for the run,
// not once a pixel (a 64-bit one, in software on the ESP32: of the 6.6 ms a
// 78 x 78 letter took on the Core2, about 6): from then on the quotient
// and the remainder go by their steps, to the same values.
// (In 32 bits: with sides of kMaxSide at the most the largest value here is
// sn * 512, under 2^30.)
class Places {
public:
  Places(int dn, int sn) : den_(2 * dn), max_((sn - 1) * 256) {
    const int32_t first = sn * 256;  // (2 * 0 + 1) * sn * 256
    const int32_t step = first * 2;  // a pixel on: 2 * sn * 256 more
    q_ = first / den_;
    r_ = first % den_;
    stepQ_ = step / den_;
    stepR_ = step % den_;
  }
  int32_t at() const { return std::max<int32_t>(0, std::min<int32_t>(q_ - 128, max_)); }
  void next() {
    q_ += stepQ_;
    r_ += stepR_;
    if (r_ >= den_) {
      r_ -= den_;
      ++q_;
    }
  }

private:
  int32_t den_, max_;
  int32_t q_ = 0, r_ = 0, stepQ_ = 0, stepR_ = 0;
};

bool sized(int sw, int sh, int dw, int dh) {
  return sw > 0 && sh > 0 && dw > 0 && dh > 0 && sw <= kMaxSide && sh <= kMaxSide && dw <= kMaxSide && dh <= kMaxSide;
}

// A stored pixel's green channel: of a glyph drawn white on black, its
// coverage (0..63).
uint32_t cover(uint16_t stored) { return ((stored & 7u) << 3) | (stored >> 13); }

}  // namespace

void bilinear(const uint16_t* src, int sw, int sh, int sstride, uint16_t* dst, int dw, int dh, int dstride) {
  if (!src || !dst || !sized(sw, sh, dw, dh)) return;
  const Places columns(dw, sw);
  Places row(dh, sh);
  for (int y = 0; y < dh; ++y, row.next()) {
    const int32_t v = row.at();
    const int y0 = v >> 8;
    const uint32_t fy = static_cast<uint32_t>(v & 255);
    const uint16_t* above = src + static_cast<int32_t>(y0) * sstride;
    const uint16_t* below = src + static_cast<int32_t>(std::min(y0 + 1, sh - 1)) * sstride;
    uint16_t* out = dst + static_cast<int32_t>(y) * dstride;
    Places column = columns;
    for (int x = 0; x < dw; ++x, column.next()) {
      const int32_t u = column.at();
      const int x0 = u >> 8;
      const int x1 = std::min(x0 + 1, sw - 1);
      const uint32_t fx = static_cast<uint32_t>(u & 255);
      const uint16_t a = above[x0], b = above[x1], c = below[x0], d = below[x1];
      if (a == b && a == c && a == d) {  // (flat: most of a glyph's box)
        out[x] = a;
        continue;
      }
      // The four weights add up to 65,536.
      const uint32_t wa = (256 - fx) * (256 - fy), wb = fx * (256 - fy), wc = (256 - fx) * fy, wd = fx * fy;
      const Rgb pa = unpack(a), pb = unpack(b), pc = unpack(c), pd = unpack(d);
      out[x] = pack((pa.r * wa + pb.r * wb + pc.r * wc + pd.r * wd + 32768) >> 16,
                    (pa.g * wa + pb.g * wb + pc.g * wc + pd.g * wd + 32768) >> 16,
                    (pa.b * wa + pb.b * wb + pc.b * wc + pd.b * wd + 32768) >> 16);
    }
  }
}

void tinted(const uint16_t* src, int sw, int sh, int sstride, uint16_t* dst, int dw, int dh, int dstride,
            uint16_t ground, uint16_t ink) {
  if (!src || !dst || !sized(sw, sh, dw, dh)) return;
  // The colour of each coverage, ground to ink.
  uint16_t shade[64];
  const Rgb g = unpack(ground), k = unpack(ink);
  for (uint32_t c = 0; c < 64; ++c) {
    shade[c] = pack((g.r * (63 - c) + k.r * c + 31) / 63, (g.g * (63 - c) + k.g * c + 31) / 63,
                    (g.b * (63 - c) + k.b * c + 31) / 63);
  }
  const Places columns(dw, sw);
  Places row(dh, sh);
  for (int y = 0; y < dh; ++y, row.next()) {
    const int32_t v = row.at();
    const int y0 = v >> 8;
    const uint32_t fy = static_cast<uint32_t>(v & 255);
    const uint16_t* above = src + static_cast<int32_t>(y0) * sstride;
    const uint16_t* below = src + static_cast<int32_t>(std::min(y0 + 1, sh - 1)) * sstride;
    uint16_t* out = dst + static_cast<int32_t>(y) * dstride;
    Places column = columns;
    for (int x = 0; x < dw; ++x, column.next()) {
      const int32_t u = column.at();
      const int x0 = u >> 8;
      const int x1 = std::min(x0 + 1, sw - 1);
      const uint32_t a = cover(above[x0]), b = cover(above[x1]), c = cover(below[x0]), d = cover(below[x1]);
      if (a == b && a == c && a == d) {  // (flat: the ground, a stroke's inside)
        out[x] = shade[a];
        continue;
      }
      const uint32_t fx = static_cast<uint32_t>(u & 255);
      // The four weights add up to 65,536.
      const uint32_t wa = (256 - fx) * (256 - fy), wb = fx * (256 - fy), wc = (256 - fx) * fy, wd = fx * fy;
      out[x] = shade[(a * wa + b * wb + c * wc + d * wd + 32768) >> 16];
    }
  }
}

bool inked(const uint16_t* src, int w, int h, int stride, uint16_t ground, Box* box) {
  if (!src || !box || w <= 0 || h <= 0) return false;
  int x0 = w, y0 = h, x1 = 0, y1 = 0;
  for (int y = 0; y < h; ++y) {
    const uint16_t* row = src + static_cast<int32_t>(y) * stride;
    for (int x = 0; x < w; ++x) {
      if (row[x] == ground) continue;
      x0 = std::min(x0, x);
      x1 = std::max(x1, x + 1);
      y0 = std::min(y0, y);
      y1 = y + 1;
    }
  }
  if (x1 <= x0) return false;
  *box = Box{x0, y0, x1, y1};
  return true;
}

}  // namespace pixelzoom
