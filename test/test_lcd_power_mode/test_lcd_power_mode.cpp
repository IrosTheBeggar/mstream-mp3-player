// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

// Host unit tests for lcdpower (the LCD's power mode, 0Ah: did the panel keep
// the setup M5.begin() sent it?). The modes are the ones an ILI9342E gave on a
// Core2 (2026-12-30).
// Run: pio test -e native
#include <unity.h>

#include "LcdPowerMode.h"

void setUp() {}
void tearDown() {}

// What M5GFX's readCommand() gives for a register the panel puts on the bus
// D7 first: `dummyBits` clocks skipped, then eight taken, the last ones past
// the register (whatever the line has: `after`).
static uint32_t asRead(uint8_t reg, unsigned dummyBits, uint8_t after) {
  const uint32_t bus = static_cast<uint32_t>(reg) << 8 | after;  // in the order it comes
  return (bus >> (8 - dummyBits)) & 0xFF;
}

void test_a_panel_that_kept_its_setup_is_showing() {
  TEST_ASSERT_TRUE(lcdpower::showing(0x9C));  // booster, sleep out, normal mode, display on
  // Without the booster's bit, which M5GFX's read loses.
  TEST_ASSERT_TRUE(lcdpower::showing(0x1C));
  // In the vertical scrolling mode (a list was moved): no "normal mode" bit.
  TEST_ASSERT_TRUE(lcdpower::showing(0x94));
}

void test_a_panel_that_lost_it_is_not() {
  TEST_ASSERT_FALSE(lcdpower::showing(0x08));  // right after the restart: asleep, the display off
  TEST_ASSERT_FALSE(lcdpower::showing(0x98));  // woken since (the screen off and on): the display still off
  TEST_ASSERT_FALSE(lcdpower::showing(0x90));  // ... and a list moved
}

void test_both_bits_are_needed() {
  TEST_ASSERT_FALSE(lcdpower::showing(0x0C));  // asleep with the display on: nothing on the glass
  TEST_ASSERT_FALSE(lcdpower::showing(lcdpower::kSleepOut));
  TEST_ASSERT_FALSE(lcdpower::showing(lcdpower::kDisplayOn));
  TEST_ASSERT_TRUE(lcdpower::showing(lcdpower::kSleepOut | lcdpower::kDisplayOn));
}

void test_a_line_that_answers_nothing() {
  TEST_ASSERT_FALSE(lcdpower::showing(lcdpower::fromRead(0x00, 1)));  // held low: the setup goes again
  TEST_ASSERT_TRUE(lcdpower::showing(lcdpower::fromRead(0xFF, 1)));   // held high: left alone
}

void test_a_read_with_no_dummy_bit_is_the_register() {
  for (unsigned reg = 0; reg < 256; ++reg) {
    TEST_ASSERT_EQUAL_HEX8(reg, lcdpower::fromRead(asRead(static_cast<uint8_t>(reg), 0, 0xFF), 0));
  }
}

void test_a_dummy_bit_loses_only_the_top_bit() {
  for (unsigned reg = 0; reg < 256; ++reg) {
    // Whatever follows the register on the line.
    TEST_ASSERT_EQUAL_HEX8(reg & 0x7F, lcdpower::fromRead(asRead(static_cast<uint8_t>(reg), 1, 0x00), 1));
    TEST_ASSERT_EQUAL_HEX8(reg & 0x7F, lcdpower::fromRead(asRead(static_cast<uint8_t>(reg), 1, 0xFF), 1));
  }
}

void test_only_the_low_byte_of_a_read_counts() {
  TEST_ASSERT_EQUAL_HEX8(0x1C, lcdpower::fromRead(0xABCDEF38, 1));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_a_panel_that_kept_its_setup_is_showing);
  RUN_TEST(test_a_panel_that_lost_it_is_not);
  RUN_TEST(test_both_bits_are_needed);
  RUN_TEST(test_a_line_that_answers_nothing);
  RUN_TEST(test_a_read_with_no_dummy_bit_is_the_register);
  RUN_TEST(test_a_dummy_bit_loses_only_the_top_bit);
  RUN_TEST(test_only_the_low_byte_of_a_read_counts);
  return UNITY_END();
}
