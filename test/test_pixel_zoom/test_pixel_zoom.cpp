// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// Host tests for PixelZoom: a box of the sprites' pixels drawn larger,
// smoothly (the scrub's large letter, ui/ListView), and where a glyph's ink
// lies on its ground.
// Run: pio test -e native -f test_pixel_zoom
#include <unity.h>

#include <algorithm>
#include <cstdint>
#include <vector>

#include "PixelZoom.h"

namespace {

// A colour as the sprites hold it (RGB565, the bytes swapped), and its
// channels back.
uint16_t stored(unsigned r5, unsigned g6, unsigned b5) {
  const unsigned v = (r5 << 11) | (g6 << 5) | b5;
  return static_cast<uint16_t>((v >> 8) | ((v & 0xFFu) << 8));
}
unsigned red(uint16_t s) { return static_cast<uint16_t>((s >> 8) | (s << 8)) >> 11; }
unsigned green(uint16_t s) { return (static_cast<uint16_t>((s >> 8) | (s << 8)) >> 5) & 63u; }
unsigned blue(uint16_t s) { return static_cast<uint16_t>((s >> 8) | (s << 8)) & 31u; }

const uint16_t kBlack = stored(0, 0, 0);
const uint16_t kWhite = stored(31, 63, 31);
const uint16_t kAccent = stored(20, 34, 31);

}  // namespace

void setUp() {}
void tearDown() {}

void test_a_flat_box_stays_flat() {
  std::vector<uint16_t> src(5 * 4, kAccent);
  for (const int dw : {1, 5, 13, 15}) {
    for (const int dh : {1, 4, 12, 31}) {
      std::vector<uint16_t> dst(static_cast<size_t>(dw) * dh, kBlack);
      pixelzoom::bilinear(src.data(), 5, 4, 5, dst.data(), dw, dh, dw);
      for (const uint16_t p : dst) TEST_ASSERT_EQUAL_HEX16(kAccent, p);
    }
  }
}

void test_the_same_size_is_a_copy() {
  std::vector<uint16_t> src;
  for (unsigned i = 0; i < 6 * 5; ++i) src.push_back(stored(i % 32, (i * 7) % 64, (i * 3) % 32));
  std::vector<uint16_t> dst(src.size(), kBlack);
  pixelzoom::bilinear(src.data(), 6, 5, 6, dst.data(), 6, 5, 6);
  TEST_ASSERT_EQUAL_HEX16_ARRAY(src.data(), dst.data(), src.size());
}

void test_one_pixel_fills_the_result() {
  const uint16_t one = stored(9, 40, 3);
  std::vector<uint16_t> dst(7 * 3, kBlack);
  pixelzoom::bilinear(&one, 1, 1, 1, dst.data(), 7, 3, 7);
  for (const uint16_t p : dst) TEST_ASSERT_EQUAL_HEX16(one, p);
}

// Black beside white, three times as wide: each source pixel's middle keeps
// its colour, and between the two the result rises a third at a time (no
// step of a whole pixel, which a zoom that repeats pixels has).
void test_an_edge_is_a_ramp_at_three_times() {
  const uint16_t src[4] = {kBlack, kBlack, kWhite, kWhite};
  uint16_t dst[12];
  pixelzoom::bilinear(src, 4, 1, 4, dst, 12, 1, 12);
  // The result's pixels 4 and 7 are the middles of the source's 1 and 2.
  for (int x = 0; x <= 4; ++x) TEST_ASSERT_EQUAL_HEX16(kBlack, dst[x]);
  for (int x = 7; x < 12; ++x) TEST_ASSERT_EQUAL_HEX16(kWhite, dst[x]);
  TEST_ASSERT_UINT_WITHIN(1, 10, red(dst[5]));    // a third of 31
  TEST_ASSERT_UINT_WITHIN(1, 21, green(dst[5]));  // a third of 63
  TEST_ASSERT_UINT_WITHIN(1, 10, blue(dst[5]));
  TEST_ASSERT_UINT_WITHIN(1, 21, red(dst[6]));    // two thirds
  TEST_ASSERT_UINT_WITHIN(1, 42, green(dst[6]));
  TEST_ASSERT_UINT_WITHIN(1, 21, blue(dst[6]));
  for (int x = 1; x < 12; ++x) TEST_ASSERT_TRUE(green(dst[x]) >= green(dst[x - 1]));
}

// The same down the rows, and the channels kept apart: red over blue mixes
// to half of each, no green.
void test_rows_mix_as_columns_do_and_the_channels_stay_apart() {
  const uint16_t src[2] = {stored(30, 0, 0), stored(0, 0, 30)};
  uint16_t dst[4];
  pixelzoom::bilinear(src, 1, 2, 1, dst, 1, 4, 1);
  TEST_ASSERT_EQUAL_HEX16(src[0], dst[0]);  // (above the first row's middle: held at it)
  TEST_ASSERT_EQUAL_HEX16(src[1], dst[3]);
  TEST_ASSERT_UINT_WITHIN(1, 22, red(dst[1]));  // three quarters of the first, a quarter of the second
  TEST_ASSERT_UINT_WITHIN(1, 8, blue(dst[1]));
  TEST_ASSERT_UINT_WITHIN(1, 8, red(dst[2]));
  TEST_ASSERT_UINT_WITHIN(1, 22, blue(dst[2]));
  for (int y = 0; y < 4; ++y) TEST_ASSERT_EQUAL_UINT(0, green(dst[y]));
}

// A box inside a wider picture, into another box of it: only the box is read
// (its neighbours in the row stay out of the mix) and only the result's box
// is written.
void test_boxes_of_one_picture_keep_to_themselves() {
  constexpr int kStride = 16;
  std::vector<uint16_t> pic(kStride * 8, kWhite);
  // The source box at (1, 1), 2 x 2, black; white all round it.
  for (int y = 1; y < 3; ++y) {
    for (int x = 1; x < 3; ++x) pic[static_cast<size_t>(y) * kStride + x] = kBlack;
  }
  // Its result at (6, 1), 6 x 6.
  pixelzoom::bilinear(pic.data() + kStride + 1, 2, 2, kStride, pic.data() + kStride + 6, 6, 6, kStride);
  for (int y = 0; y < 8; ++y) {
    for (int x = 0; x < kStride; ++x) {
      const bool source = x >= 1 && x < 3 && y >= 1 && y < 3;
      const bool result = x >= 6 && x < 12 && y >= 1 && y < 7;
      TEST_ASSERT_EQUAL_HEX16(source || result ? kBlack : kWhite, pic[static_cast<size_t>(y) * kStride + x]);
    }
  }
}

// The result against the rule worked out pixel by pixel, each place by its
// own division (bilinear() steps from one to the next): the same picture,
// larger and smaller, at sizes that don't divide.
void test_every_place_is_the_division_s() {
  const auto place = [](int i, int dn, int sn) {
    const int64_t at = (static_cast<int64_t>(2 * i + 1) * sn * 256) / (2 * static_cast<int64_t>(dn)) - 128;
    return static_cast<int32_t>(std::max<int64_t>(0, std::min<int64_t>(at, static_cast<int64_t>(sn - 1) * 256)));
  };
  const int sizes[][4] = {{26, 26, 78, 78}, {7, 5, 23, 31}, {13, 9, 5, 4}, {3, 11, 100, 17}, {40, 1, 97, 3}, {2, 2, 255, 255}};
  for (const auto& z : sizes) {
    const int sw = z[0], sh = z[1], dw = z[2], dh = z[3];
    std::vector<uint16_t> src;
    for (int i = 0; i < sw * sh; ++i) {
      src.push_back(stored(static_cast<unsigned>(i * 5 + 3) % 32, static_cast<unsigned>(i * 11 + 7) % 64,
                           static_cast<unsigned>(i * 3 + 1) % 32));
    }
    std::vector<uint16_t> dst(static_cast<size_t>(dw) * dh, kBlack);
    pixelzoom::bilinear(src.data(), sw, sh, sw, dst.data(), dw, dh, dw);
    for (int y = 0; y < dh; ++y) {
      const int32_t v = place(y, dh, sh);
      const int y0 = v >> 8, y1 = std::min(y0 + 1, sh - 1);
      const uint32_t fy = static_cast<uint32_t>(v & 255);
      for (int x = 0; x < dw; ++x) {
        const int32_t u = place(x, dw, sw);
        const int x0 = u >> 8, x1 = std::min(x0 + 1, sw - 1);
        const uint32_t fx = static_cast<uint32_t>(u & 255);
        const uint16_t a = src[y0 * sw + x0], b = src[y0 * sw + x1], c = src[y1 * sw + x0], d = src[y1 * sw + x1];
        const uint32_t wa = (256 - fx) * (256 - fy), wb = fx * (256 - fy), wc = (256 - fx) * fy, wd = fx * fy;
        const unsigned r = (red(a) * wa + red(b) * wb + red(c) * wc + red(d) * wd + 32768) >> 16;
        const unsigned g = (green(a) * wa + green(b) * wb + green(c) * wc + green(d) * wd + 32768) >> 16;
        const unsigned bl = (blue(a) * wa + blue(b) * wb + blue(c) * wc + blue(d) * wd + 32768) >> 16;
        TEST_ASSERT_EQUAL_HEX16(stored(r, g, bl), dst[static_cast<size_t>(y) * dw + x]);
      }
    }
  }
}

// A glyph's coverage laid in larger, in two colours: no coverage is the
// ground, all of it the ink, each level between them its own mix; and the
// whole is the picture bilinear() gives of the glyph drawn in those two
// colours, to within a level of each channel.
void test_a_glyph_in_two_colours() {
  const uint16_t ground = kAccent, ink = stored(2, 5, 3);
  const auto cov = [](unsigned c) { return stored(c >> 1, c, c >> 1); };  // white at coverage c (0..63)
  // Flat: nothing covered, everything covered.
  for (const unsigned c : {0u, 63u}) {
    std::vector<uint16_t> src(6 * 5, cov(c));
    std::vector<uint16_t> dst(18 * 15, kBlack);
    pixelzoom::tinted(src.data(), 6, 5, 6, dst.data(), 18, 15, 18, ground, ink);
    for (const uint16_t p : dst) TEST_ASSERT_EQUAL_HEX16(c ? ink : ground, p);
  }
  // The same size: each pixel its coverage's mix, from the ground to the ink.
  std::vector<uint16_t> levels;
  for (unsigned c = 0; c < 64; ++c) levels.push_back(cov(c));
  std::vector<uint16_t> shades(64, kBlack);
  pixelzoom::tinted(levels.data(), 64, 1, 64, shades.data(), 64, 1, 64, ground, ink);
  TEST_ASSERT_EQUAL_HEX16(ground, shades[0]);
  TEST_ASSERT_EQUAL_HEX16(ink, shades[63]);
  for (unsigned c = 1; c < 64; ++c) {
    TEST_ASSERT_TRUE(red(shades[c]) <= red(shades[c - 1]));  // (the ink is the darker in every channel)
    TEST_ASSERT_TRUE(green(shades[c]) <= green(shades[c - 1]));
    TEST_ASSERT_TRUE(blue(shades[c]) <= blue(shades[c - 1]));
  }
  // A glyph-like picture (a ring with soft edges), three times as large and
  // at sizes that don't divide: against bilinear() of the same picture
  // drawn in the two colours.
  const int sw = 13, sh = 11;
  std::vector<uint16_t> glyph, drawn;
  for (int y = 0; y < sh; ++y) {
    for (int x = 0; x < sw; ++x) {
      const int d2 = (2 * x - 12) * (2 * x - 12) + (2 * y - 10) * (2 * y - 10);
      const unsigned c = d2 > 110 || d2 < 16 ? 0 : d2 > 80 ? 21 : d2 < 30 ? 42 : 63;
      glyph.push_back(cov(c));
    }
  }
  drawn.resize(glyph.size());
  pixelzoom::tinted(glyph.data(), sw, sh, sw, drawn.data(), sw, sh, sw, ground, ink);
  const int sizes[][2] = {{39, 33}, {31, 40}, {13, 11}, {7, 5}};
  for (const auto& z : sizes) {
    const int dw = z[0], dh = z[1];
    std::vector<uint16_t> a(static_cast<size_t>(dw) * dh, kBlack), b(a.size(), kBlack);
    pixelzoom::tinted(glyph.data(), sw, sh, sw, a.data(), dw, dh, dw, ground, ink);
    pixelzoom::bilinear(drawn.data(), sw, sh, sw, b.data(), dw, dh, dw);
    for (size_t i = 0; i < a.size(); ++i) {
      TEST_ASSERT_INT_WITHIN(1, static_cast<int>(red(b[i])), static_cast<int>(red(a[i])));
      TEST_ASSERT_INT_WITHIN(1, static_cast<int>(green(b[i])), static_cast<int>(green(a[i])));
      TEST_ASSERT_INT_WITHIN(1, static_cast<int>(blue(b[i])), static_cast<int>(blue(a[i])));
    }
  }
  // Nothing with no size, or with no picture.
  std::vector<uint16_t> untouched(4, kWhite);
  pixelzoom::tinted(glyph.data(), 0, sh, sw, untouched.data(), 2, 2, 2, ground, ink);
  pixelzoom::tinted(nullptr, sw, sh, sw, untouched.data(), 2, 2, 2, ground, ink);
  pixelzoom::tinted(glyph.data(), sw, sh, sw, untouched.data(), pixelzoom::kMaxSide + 1, 2, 2, ground, ink);
  for (const uint16_t p : untouched) TEST_ASSERT_EQUAL_HEX16(kWhite, p);
}

void test_nothing_is_done_with_no_size() {
  uint16_t dst[4] = {kAccent, kAccent, kAccent, kAccent};
  const uint16_t src[1] = {kBlack};
  pixelzoom::bilinear(src, 0, 1, 1, dst, 2, 2, 2);
  pixelzoom::bilinear(src, 1, 1, 1, dst, 0, 2, 2);
  pixelzoom::bilinear(nullptr, 1, 1, 1, dst, 2, 2, 2);
  for (const uint16_t p : dst) TEST_ASSERT_EQUAL_HEX16(kAccent, p);
}

void test_where_the_ink_is() {
  constexpr int kStride = 12;
  std::vector<uint16_t> pic(kStride * 9, kAccent);
  pixelzoom::Box box;
  TEST_ASSERT_FALSE(pixelzoom::inked(pic.data(), 10, 9, kStride, kAccent, &box));
  pic[3 * kStride + 4] = kBlack;
  TEST_ASSERT_TRUE(pixelzoom::inked(pic.data(), 10, 9, kStride, kAccent, &box));
  TEST_ASSERT_EQUAL_INT(4, box.x0);
  TEST_ASSERT_EQUAL_INT(5, box.x1);
  TEST_ASSERT_EQUAL_INT(3, box.y0);
  TEST_ASSERT_EQUAL_INT(4, box.y1);
  pic[6 * kStride + 2] = stored(19, 34, 31);  // a blended edge pixel: ink too
  pic[1 * kStride + 8] = kBlack;
  TEST_ASSERT_TRUE(pixelzoom::inked(pic.data(), 10, 9, kStride, kAccent, &box));
  TEST_ASSERT_EQUAL_INT(2, box.x0);
  TEST_ASSERT_EQUAL_INT(9, box.x1);
  TEST_ASSERT_EQUAL_INT(1, box.y0);
  TEST_ASSERT_EQUAL_INT(7, box.y1);
  // Beyond the box asked for, nothing counts.
  pic[2 * kStride + 11] = kBlack;
  TEST_ASSERT_TRUE(pixelzoom::inked(pic.data(), 10, 9, kStride, kAccent, &box));
  TEST_ASSERT_EQUAL_INT(9, box.x1);
  TEST_ASSERT_FALSE(pixelzoom::inked(pic.data(), 0, 9, kStride, kAccent, &box));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_a_flat_box_stays_flat);
  RUN_TEST(test_the_same_size_is_a_copy);
  RUN_TEST(test_one_pixel_fills_the_result);
  RUN_TEST(test_an_edge_is_a_ramp_at_three_times);
  RUN_TEST(test_rows_mix_as_columns_do_and_the_channels_stay_apart);
  RUN_TEST(test_boxes_of_one_picture_keep_to_themselves);
  RUN_TEST(test_every_place_is_the_division_s);
  RUN_TEST(test_a_glyph_in_two_colours);
  RUN_TEST(test_nothing_is_done_with_no_size);
  RUN_TEST(test_where_the_ink_is);
  return UNITY_END();
}
