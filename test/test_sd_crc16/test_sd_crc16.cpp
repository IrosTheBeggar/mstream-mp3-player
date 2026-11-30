// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// Host tests for lib/core SdCrc16.h: the CRC16 the patched SD driver
// (lib/SD/src/sd_diskio.cpp) puts on and checks over every data block, by
// the chip's ROM routine. The ROM isn't here, so its routine is its
// published loop (ESP-IDF's esp_rom_crc.c: the CRC inverted on the way in
// and on the way out, a byte a step through the polynomial's table): what
// is held to the references is the wrapping the driver puts around it. The
// SD spec's example and CRC-16/XMODEM's check value, a bit-at-a-time
// reference, and the driver's first function (the framework's
// sd_diskio_crc.c, compiled in here as it is) over random blocks of every
// length up to two sectors, whole and in pieces; and the check the driver
// makes before it trusts a routine, against routines that mustn't pass it.
// Run: pio test -e native -f test_sd_crc16
#include <unity.h>

#include <cstdint>
#include <cstring>
#include <vector>

#include "SdCrc16.h"

// The framework's file, unchanged (lib/SD/README.md): CRC7() and CRC16().
#include "../../lib/SD/src/sd_diskio_crc.c"

void setUp() {}
void tearDown() {}

namespace {

// CRC-16/XMODEM a bit at a time: the definition.
uint16_t bitwise(const uint8_t* p, size_t n, uint16_t crc = 0) {
  for (size_t i = 0; i < n; ++i) {
    crc = static_cast<uint16_t>(crc ^ (p[i] << 8));
    for (int b = 0; b < 8; ++b) crc = static_cast<uint16_t>((crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1);
  }
  return crc;
}

// The ROM's routine as ESP-IDF publishes it (components/esp_rom/patches/
// esp_rom_crc.c, crc16_be): `crc = ~crc`, a byte a step through the table
// of the polynomial `poly`, `return ~crc`.
uint16_t tableStep(uint16_t poly, uint16_t crc, uint8_t byte) {
  uint16_t t = static_cast<uint16_t>((static_cast<uint16_t>(crc >> 8) ^ byte) << 8);
  for (int b = 0; b < 8; ++b) t = static_cast<uint16_t>((t & 0x8000) ? (t << 1) ^ poly : t << 1);
  return static_cast<uint16_t>(t ^ (crc << 8));
}
uint16_t romLoop(uint16_t poly, uint16_t crc, const uint8_t* buf, uint32_t len) {
  crc = static_cast<uint16_t>(~crc);
  for (uint32_t i = 0; i < len; ++i) crc = tableStep(poly, crc, buf[i]);
  return static_cast<uint16_t>(~crc);
}
uint16_t rom(uint16_t crc, const uint8_t* buf, uint32_t len) { return romLoop(0x1021, crc, buf, len); }

// Routines the driver must not take.
// ... XMODEM's own, with no inversion (what a plain CRC16 routine is).
uint16_t plain(uint16_t crc, const uint8_t* buf, uint32_t len) { return bitwise(buf, len, crc); }
// ... the ROM's loop over another polynomial (CRC-16/IBM's).
uint16_t otherPoly(uint16_t crc, const uint8_t* buf, uint32_t len) { return romLoop(0x8005, crc, buf, len); }
// ... one that drops the CRC handed in (right for one call, wrong for a
// block taken in pieces).
uint16_t forgetful(uint16_t, const uint8_t* buf, uint32_t len) { return romLoop(0x1021, 0xFFFF, buf, len); }
// ... one that answers the same whatever it is given.
uint16_t stuck(uint16_t, const uint8_t*, uint32_t) { return static_cast<uint16_t>(~0x7FA1); }
// ... the ROM's little-endian one (reflected: CRC-16/KERMIT's bits).
uint16_t reflected(uint16_t crc, const uint8_t* buf, uint32_t len) {
  crc = static_cast<uint16_t>(~crc);
  for (uint32_t i = 0; i < len; ++i) {
    crc = static_cast<uint16_t>(crc ^ buf[i]);
    for (int b = 0; b < 8; ++b) crc = static_cast<uint16_t>((crc & 1) ? (crc >> 1) ^ 0x8408 : crc >> 1);
  }
  return static_cast<uint16_t>(~crc);
}

uint32_t s_rng = 0x2545F491u;
uint8_t nextByte() {
  s_rng ^= s_rng << 13;
  s_rng ^= s_rng >> 17;
  s_rng ^= s_rng << 5;
  return static_cast<uint8_t>(s_rng >> 24);
}

}  // namespace

// The SD Physical Layer spec's example (4.5): a block of 512 bytes of 0xFF
// has the CRC16 0x7FA1. And the catalogue's check value for CRC-16/XMODEM.
void test_known_values() {
  uint8_t block[512];
  memset(block, 0xFF, sizeof(block));
  TEST_ASSERT_EQUAL_HEX16(0x7FA1, sdcrc::crc16(rom, block, sizeof(block)));
  const char* check = "123456789";
  TEST_ASSERT_EQUAL_HEX16(0x31C3, sdcrc::crc16(rom, reinterpret_cast<const uint8_t*>(check), 9));
  TEST_ASSERT_EQUAL_HEX16(0x0000, sdcrc::crc16(rom, block, 0));
  TEST_ASSERT_EQUAL_HEX16(0x1234, sdcrc::crc16(rom, block, 0, 0x1234));  // nothing to add: the CRC as it was
  memset(block, 0, sizeof(block));
  TEST_ASSERT_EQUAL_HEX16(0x0000, sdcrc::crc16(rom, block, sizeof(block)));
  // (The stand-in is the ROM's convention: by itself it is not XMODEM.)
  memset(block, 0xFF, sizeof(block));
  TEST_ASSERT_TRUE(rom(0, block, sizeof(block)) != 0x7FA1);
  TEST_ASSERT_EQUAL_HEX16(0x7FA1, static_cast<uint16_t>(~rom(0xFFFF, block, sizeof(block))));
}

// Random data, every length from 0 to 1,024 bytes and at every offset in a
// word: the bit-at-a-time definition, and the driver's first function, agree.
void test_against_the_references() {
  std::vector<uint8_t> buf(1024 + 4);
  for (auto& b : buf) b = nextByte();
  for (size_t off = 0; off < 4; ++off) {
    for (size_t n = 0; n <= 1024; ++n) {
      const uint8_t* p = buf.data() + off;
      const uint16_t got = sdcrc::crc16(rom, p, n);
      TEST_ASSERT_EQUAL_HEX16(bitwise(p, n), got);
      TEST_ASSERT_EQUAL_HEX16(CRC16(reinterpret_cast<const char*>(p), static_cast<int>(n)), got);
    }
  }
}

// A CRC carried on across pieces of any split equals the whole's.
void test_in_pieces() {
  std::vector<uint8_t> buf(512);
  for (int round = 0; round < 200; ++round) {
    for (auto& b : buf) b = nextByte();
    const uint16_t whole = sdcrc::crc16(rom, buf.data(), buf.size());
    const size_t cut = nextByte() * 2u + (nextByte() & 1u);  // 0-511, odd ones too
    const uint16_t first = sdcrc::crc16(rom, buf.data(), cut);
    TEST_ASSERT_EQUAL_HEX16(whole, sdcrc::crc16(rom, buf.data() + cut, buf.size() - cut, first));
  }
}

// Many random blocks, as the driver sees them: the first function and the
// ROM's agree on each, so a card's CRC check can't tell them apart.
void test_random_blocks() {
  uint8_t block[512];
  for (int round = 0; round < 5000; ++round) {
    for (auto& b : block) b = nextByte();
    TEST_ASSERT_EQUAL_HEX16(CRC16(reinterpret_cast<const char*>(block), 512), sdcrc::crc16(rom, block, 512));
  }
}

// The driver's check of a routine before it trusts a card's blocks to it:
// the ROM's passes; a routine with another convention, another polynomial,
// another bit order, no memory of the CRC handed in, or one answer for
// everything doesn't (the driver then keeps CRC16()).
void test_the_drivers_check() {
  TEST_ASSERT_TRUE(sdcrc::agrees(rom));
  TEST_ASSERT_FALSE(sdcrc::agrees(plain));
  TEST_ASSERT_FALSE(sdcrc::agrees(otherPoly));
  TEST_ASSERT_FALSE(sdcrc::agrees(reflected));
  TEST_ASSERT_FALSE(sdcrc::agrees(forgetful));
  TEST_ASSERT_FALSE(sdcrc::agrees(stuck));
  // (Each of them is wrong where the check looks: a whole block, or its
  // pieces.)
  uint8_t block[512];
  memset(block, 0xFF, sizeof(block));
  TEST_ASSERT_TRUE(sdcrc::crc16(plain, block, sizeof(block)) != 0x7FA1);
  TEST_ASSERT_TRUE(sdcrc::crc16(otherPoly, block, sizeof(block)) != 0x7FA1);
  TEST_ASSERT_TRUE(sdcrc::crc16(reflected, block, sizeof(block)) != 0x7FA1);
  TEST_ASSERT_EQUAL_HEX16(0x7FA1, sdcrc::crc16(forgetful, block, sizeof(block)));  // right in one call ...
  uint16_t crc = 0;
  for (int k = 0; k < 8; ++k) crc = sdcrc::crc16(forgetful, block, 64, crc);
  TEST_ASSERT_TRUE(crc != 0x7FA1);  // ... and not in eight
  TEST_ASSERT_EQUAL_HEX16(0x7FA1, sdcrc::crc16(stuck, block, sizeof(block)));  // right for the block alone ...
  TEST_ASSERT_TRUE(sdcrc::crc16(stuck, reinterpret_cast<const uint8_t*>("123456789"), 9) != 0x31C3);  // ... not the text
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_known_values);
  RUN_TEST(test_against_the_references);
  RUN_TEST(test_in_pieces);
  RUN_TEST(test_random_blocks);
  RUN_TEST(test_the_drivers_check);
  return UNITY_END();
}
