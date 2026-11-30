// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once
#include <cstddef>
#include <cstdint>

// The SD card's CRC16 in SPI mode (the SD Physical Layer spec, 4.5): the CRC
// over each 512-byte data block, both ways. CRC-16/XMODEM: polynomial
// 0x1021, init 0, not reflected, no final xor (512 bytes of 0xFF give 0x7FA1,
// "123456789" 0x31C3).
//
// The driver (lib/SD's sd_diskio.cpp) works it out with the chip's ROM
// routine, esp_rom_crc16_be(): a byte a step from a table in the ROM, so
// nothing of ours in RAM or flash, and a block from PSRAM in 53.6 us where
// the framework's CRC16(), the driver's before, took 62.8 (docs/SWAP-MODE.md
// section 7.2.1; two bytes a step from 1 KB of tables in RAM took 51.4, and
// was the driver's from 2026-10-20 until the owner took the ROM's for its
// RAM, 2026-11-30). The ROM's routine takes its CRC inverted and gives it
// back inverted (esp_rom_crc.h: XMODEM's is ~rom(~crc, ...)).
//
// Here, apart from the chip: that wrapping, with the routine handed in (the
// ROM's on the device, a copy of its published loop in test_sd_crc16), and
// the check the driver makes of the routine at a card's first block, before
// it trusts the blocks to it: the spec's two figures. A routine that fails
// it isn't used: the driver keeps CRC16().
namespace sdcrc {

// esp_rom_crc16_be()'s shape.
using Rom = uint16_t (*)(uint16_t crc, const uint8_t* buf, uint32_t len);

// `crc` carries a CRC on across calls (0 for the first).
inline uint16_t crc16(Rom rom, const uint8_t* data, size_t n, uint16_t crc = 0) {
  return static_cast<uint16_t>(~rom(static_cast<uint16_t>(~crc), data, static_cast<uint32_t>(n)));
}

// `rom` gives the spec's figures through crc16(): 0x7FA1 for a block of 512
// bytes of 0xFF, taken in eight calls of 64 (the carry with it), and 0x31C3
// for "123456789".
inline bool agrees(Rom rom) {
  uint8_t ones[64];
  for (uint8_t& b : ones) b = 0xFF;
  uint16_t crc = 0;
  for (int k = 0; k < 8; ++k) crc = crc16(rom, ones, sizeof(ones), crc);
  static const uint8_t kCheck[9] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
  return crc == 0x7FA1 && crc16(rom, kCheck, sizeof(kCheck)) == 0x31C3;
}

}  // namespace sdcrc
