// Wakes an ST7789 screen again at our own speed (16 Dec 2026).
//
// The Adafruit library's init() always sends the screen's start-up commands at 32 MHz, whatever
// setSPISpeed says afterwards (SPI_DEFAULT_FREQ in Adafruit_ST77xx.cpp). Over breadboard jumpers
// or the screens' 120 mm leads that is too fast: on Tom's first bench test the screen lit but
// drew nothing, every wire proven by continuity, which is what a screen that never heard "wake up"
// looks like. So after init() and setSPISpeed() the same start-up commands go out again, at the
// slower speed. On a screen that did hear them the first time this changes nothing.
//
// Call it with the screen (or screens) chosen, as for init().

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

inline void wake (Adafruit_ST7789& tft)
{
    uint8_t colour = 0x55;          // 16 bits a dot
    uint8_t access = 0x08;

    command (tft, ST77XX_SWRESET, nullptr, 0, 150);
    command (tft, ST77XX_SLPOUT, nullptr, 0, 120);
    command (tft, ST77XX_COLMOD, &colour, 1, 10);
    command (tft, ST77XX_MADCTL, &access, 1, 0);
    command (tft, ST77XX_INVON, nullptr, 0, 10);
    command (tft, ST77XX_NORON, nullptr, 0, 10);
    command (tft, ST77XX_DISPON, nullptr, 0, 10);
    tft.setRotation (0);
}
} // namespace slowwake
