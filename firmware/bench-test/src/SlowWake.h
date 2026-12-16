// Wakes an ST7789 screen again at our own speed (16 Dec 2026), and lets go of it after the reset
// command (17 Dec 2026).
//
// Two things were found on Tom's bench, on a screen that lit but drew nothing with every wire right:
//
// 1. The Adafruit library's init() always sends the screen's start-up commands at 32 MHz, whatever
//    setSPISpeed says afterwards (SPI_DEFAULT_FREQ in Adafruit_ST77xx.cpp). So after init() and
//    setSPISpeed() the same start-up commands go out again, at the slower speed.
//
// 2. THE ONE THAT MATTERED. After the software reset command (01) has gone down the Teensy's own
//    fast wires, these screens hear nothing more until their CS wire has been lifted and dropped
//    again. Our programs hold CS down themselves through the whole start-up (the library is given
//    no CS pin), so the screen heard the reset and then nothing: lit, awake to no command, blank.
//    Measured by asking the screen what it had heard (it answers on SDA): reset then the rest with
//    CS held = deaf, at 1 MHz and at 16 MHz, however long the wait; CS lifted once after the reset
//    = every command heard. So wake() is handed "let go and choose again", and calls it after the
//    library's reset and after its own. NEVER send the reset command and carry on with CS held.
//
// Call it with the screen (or screens) chosen, as for init(), straight after init() and setSPISpeed().
// reselect: lifts CS of every screen being woken, then drops it again.

#pragma once

#include <Adafruit_ST7789.h>

namespace slowwake
{
inline void command (Adafruit_ST7789& tft, uint8_t cmd, uint8_t* data, uint8_t n, int waitMs)
{
    tft.sendCommand (cmd, data, n);
    if (waitMs > 0)
        delay (waitMs);
}

template <typename Reselect>
inline void wake (Adafruit_ST7789& tft, Reselect&& reselect)
{
    uint8_t colour = 0x55;          // 16 bits a dot
    uint8_t access = 0x08;

    reselect();                     // init() sent the reset command with CS held: the screen is deaf until this
    command (tft, ST77XX_SWRESET, nullptr, 0, 150);
    reselect();                     // and again after our own
    command (tft, ST77XX_SLPOUT, nullptr, 0, 120);
    command (tft, ST77XX_COLMOD, &colour, 1, 10);
    command (tft, ST77XX_MADCTL, &access, 1, 0);
    command (tft, ST77XX_INVON, nullptr, 0, 10);
    command (tft, ST77XX_NORON, nullptr, 0, 10);
    command (tft, ST77XX_DISPON, nullptr, 0, 10);
    tft.setRotation (0);
}
} // namespace slowwake
