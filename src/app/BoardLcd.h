// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 IrosTheBeggar

#pragma once

// The LCD's setup, checked after M5.begin() and sent again if the panel lost
// it. A restart with the screen on can lose it (a card found, a new CPU
// speed, the reset button): the panel, reset while it is showing, reloads its
// registers and wipes the setup M5GFX 0.2.30 sent it meanwhile. The backlight
// comes on and the UI runs, with nothing on the glass.
// docs/ARCHITECTURE.md, "The LCD's setup check".
namespace board {

// setup(), after requireCore2() and before the card (they share the bus):
// asks the panel whether its display is on. It is: nothing more, no line.
// It isn't: the whole setup again (121 ms, the backlight off meanwhile), and
// an [lcd] line that says how it went.
void checkLcd();

}  // namespace board
