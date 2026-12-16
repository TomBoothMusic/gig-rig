// The screen finder (16 Dec 2026): a stand-alone program for the Teensy, built only by the
// [env:finder] part of platformio.ini into GigRig-Controller-ScreenFinder.hex. Not part of the
// bench or board programs.
//
// Why: on Tom's first bench test the screen lit but drew nothing, with every wire proven by
// continuity. The bench program talks to the screen one way only (SPI mode 3 at 16 MHz, chosen
// before the screens were in hand, and the library sent the start-up at 32 MHz: SlowWake.h). This program tries the usual ways in turn, each for six
// seconds, and the way that works fills the screen with a colour and its own big number. Tom
// reports the number; the bench and board programs then use that way.
//
// Wiring: exactly the bench test's one screen (BoardPins.h): SCL 13, SDA 11, RST 8, DC 9, CS 10,
// VCC and BL to 3.3V. The Teensy's serial port also prints which way is being tried.

#include <Arduino.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>

#include "BoardPins.h"
#include "SlowWake.h"

namespace
{
constexpr int csPin = gigrig::pins::benchScreenSelect[0];      // 10
constexpr int dcPin = gigrig::pins::screenDC;                  // 9
constexpr int rstPin = gigrig::pins::screenReset;              // 8
constexpr int mosiPin = gigrig::pins::screenData;              // 11
constexpr int clockPin = gigrig::pins::screenClock;            // 13

struct Way
{
    const char* name;
    bool software;          // the Teensy wiggles the wires itself (slow, but no SPI hardware involved)
    uint8_t mode;           // SPI mode
    uint32_t speed;         // clock, Hz
    bool csHeldLow;         // CS low the whole time (some modules want that)
    uint16_t colour;
};

const Way ways[] = {
    { "mode 3, 16 MHz (the bench program's way)", false, SPI_MODE3, 16000000, false, ST77XX_RED },
    { "mode 0, 16 MHz",                           false, SPI_MODE0, 16000000, false, ST77XX_GREEN },
    { "mode 3, 4 MHz",                            false, SPI_MODE3, 4000000,  false, ST77XX_BLUE },
    { "mode 0, 4 MHz",                            false, SPI_MODE0, 4000000,  false, ST77XX_YELLOW },
    { "mode 2, 4 MHz",                            false, SPI_MODE2, 4000000,  false, ST77XX_MAGENTA },
    { "mode 3, 4 MHz, CS held low",               false, SPI_MODE3, 4000000,  true,  ST77XX_CYAN },
    { "mode 0, 4 MHz, CS held low",               false, SPI_MODE0, 4000000,  true,  ST77XX_ORANGE },
    { "software, the library's own CS and reset", true,  SPI_MODE0, 0,        false, ST77XX_WHITE },
};
constexpr int numWays = (int) (sizeof ways / sizeof ways[0]);

// One screen object per kind: hardware SPI with the CS and reset handled here, or the library's
// own slow software SPI with its own CS and reset.
Adafruit_ST7789 hardware (-1, dcPin, -1);
Adafruit_ST7789 software (csPin, dcPin, mosiPin, clockPin, rstPin);

void resetScreen()
{
    pinMode (rstPin, OUTPUT);
    digitalWrite (rstPin, HIGH);
    delay (20);
    digitalWrite (rstPin, LOW);
    delay (20);
    digitalWrite (rstPin, HIGH);
    delay (150);
}

void show (Adafruit_ST7789& tft, int number, const Way& way)
{
    tft.setRotation (0);
    tft.fillScreen (way.colour);
    tft.setTextColor (way.colour == ST77XX_WHITE || way.colour == ST77XX_YELLOW || way.colour == ST77XX_CYAN
                          ? ST77XX_BLACK : ST77XX_WHITE);
    tft.setTextSize (14);
    tft.setCursor (number >= 10 ? 36 : 78, 70);
    tft.print (number);
    tft.setTextSize (2);
    tft.setCursor (10, 210);
    tft.print ("way ");
    tft.print (number);
    tft.print (" of ");
    tft.print (numWays);
}

void tryWay (int i)
{
    const Way& way = ways[i];
    const int number = i + 1;
    Serial.printf ("screen finder: way %d of %d: %s\n", number, numWays, way.name);

    if (way.software)
    {
        SPI.end();
        software.init (240, 240, way.mode);   // software SPI is slow already
        show (software, number, way);
        return;
    }

    pinMode (csPin, OUTPUT);
    digitalWrite (csPin, HIGH);
    SPI.begin();
    resetScreen();

    digitalWrite (csPin, LOW);
    hardware.init (240, 240, way.mode);
    hardware.setSPISpeed (way.speed);
    // init() spoke at 32 MHz whatever the way, and held CS through the reset command: say it again at
    // the way's speed, letting go of the screen after each reset (SlowWake.h).
    slowwake::wake (hardware, [] { digitalWrite (csPin, HIGH); delayMicroseconds (50); digitalWrite (csPin, LOW); delayMicroseconds (50); });
    show (hardware, number, way);

    if (! way.csHeldLow)
        digitalWrite (csPin, HIGH);
}
} // namespace

void setup()
{
    Serial.begin (115200);
    delay (500);
}

void loop()
{
    for (int i = 0; i < numWays; ++i)
    {
        tryWay (i);
        delay (6000);
    }
}
