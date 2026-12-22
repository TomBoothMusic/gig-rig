// Host stand-in for Adafruit's ST7789 library (1.12.0 with GFX 2.0.1): the same bytes on the wire as the real one
// for what Screens.cpp calls (init, setSPISpeed, sendCommand, startWrite, endWrite, setAddrWindow, setRotation).
#pragma once
#include "SPI.h"
#define ST77XX_NOP 0x00
#define ST77XX_SWRESET 0x01
#define ST77XX_SLPOUT 0x11
#define ST77XX_NORON 0x13
#define ST77XX_INVON 0x21
#define ST77XX_DISPON 0x29
#define ST77XX_CASET 0x2A
#define ST77XX_RASET 0x2B
#define ST77XX_RAMWR 0x2C
#define ST77XX_MADCTL 0x36
#define ST77XX_COLMOD 0x3A
#define ST77XX_MADCTL_MY 0x80
#define ST77XX_MADCTL_MX 0x40
#define ST77XX_MADCTL_RGB 0x00
class Adafruit_ST7789
{
public:
    Adafruit_ST7789 (int8_t, int8_t dc, int8_t) : dcPin (dc) {}
    void init (uint16_t w, uint16_t h, uint8_t mode)
    {
        spiMode = mode; freq = 32000000;
        SPI.begin(); pinMode (dcPin, OUTPUT); digitalWrite (dcPin, HIGH);
        rowstart = 320 - h; rowstart2 = 0; colstart = colstart2 = 240 - w;
        static const uint8_t list[] = { ST77XX_SWRESET, 0, ST77XX_SLPOUT, 0, ST77XX_COLMOD, 1, 0x55, ST77XX_MADCTL, 1, 0x08,
                                        ST77XX_CASET, 4, 0, 0, 0, 240, ST77XX_RASET, 4, 0, 0, 320 >> 8, 320 & 0xFF,
                                        ST77XX_INVON, 0, ST77XX_NORON, 0, ST77XX_DISPON, 0 };
        static const int waits[] = { 150, 10, 10, 0, 0, 0, 10, 10, 10 };
        for (int i = 0, c = 0; i < (int) sizeof list; ++c) { uint8_t cmd = list[i], n = list[i + 1]; sendCommand (cmd, list + i + 2, n); i += 2 + n; delay (waits[c]); }
        setRotation (0);
    }
    void setSPISpeed (uint32_t f) { freq = f; }
    void startWrite() { SPI.beginTransaction (SPISettings (freq, MSBFIRST, spiMode)); }
    void endWrite() { SPI.endTransaction(); }
    void writeCommand (uint8_t c) { digitalWriteFast (dcPin, LOW); SPI.transfer (c); digitalWriteFast (dcPin, HIGH); }
    void sendCommand (uint8_t c, const uint8_t* data = nullptr, uint8_t n = 0)
    {
        startWrite(); writeCommand (c);
        for (int i = 0; i < n; ++i) SPI.transfer (data[i]);
        endWrite();
    }
    void sendCommand (uint8_t c, uint8_t* data, uint8_t n) { sendCommand (c, (const uint8_t*) data, n); }
    void setAddrWindow (uint16_t x, uint16_t y, uint16_t w, uint16_t h)
    {
        x += xstart; y += ystart;
        const uint16_t xe = x + w - 1, ye = y + h - 1;
        writeCommand (ST77XX_CASET); SPI.transfer (x >> 8); SPI.transfer (x); SPI.transfer (xe >> 8); SPI.transfer (xe);
        writeCommand (ST77XX_RASET); SPI.transfer (y >> 8); SPI.transfer (y); SPI.transfer (ye >> 8); SPI.transfer (ye);
        writeCommand (ST77XX_RAMWR);
    }
    void setRotation (uint8_t m)
    {
        uint8_t madctl = 0;
        switch (m & 3)
        {
            case 0: madctl = ST77XX_MADCTL_MX | ST77XX_MADCTL_MY; xstart = colstart; ystart = rowstart; break;
            case 2: madctl = ST77XX_MADCTL_RGB; xstart = colstart2; ystart = rowstart2; break;
            default: break;
        }
        sendCommand (ST77XX_MADCTL, &madctl, 1);
    }
private:
    int dcPin; uint8_t spiMode = 0; uint32_t freq = 32000000;
    int rowstart = 0, rowstart2 = 0, colstart = 0, colstart2 = 0, xstart = 0, ystart = 0;
};
