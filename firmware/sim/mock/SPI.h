#pragma once
#include "Arduino.h"
#define MSBFIRST 1
#define SPI_MODE0 0
#define SPI_MODE3 3
struct SPISettings
{
    SPISettings (uint32_t c = 4000000, int = MSBFIRST, int m = SPI_MODE0) : clock (c), mode (m) {}
    uint32_t clock; int mode;
};
void simSpiByte (uint8_t b);
void simSpiMode (int mode);
struct SPIClass
{
    uint32_t clock = 4000000;
    void begin() {}
    void beginTransaction (SPISettings s) { clock = s.clock; simSpiMode (s.mode); }
    void endTransaction() {}
    uint8_t transfer (uint8_t b) { simSpiByte (b); return 0; }
    void transfer (const void* buf, void*, size_t n) { for (size_t i = 0; i < n; ++i) simSpiByte (((const uint8_t*) buf)[i]); }
};
extern SPIClass SPI;
