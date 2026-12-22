#pragma once
#include "Arduino.h"
int simI2cEnd (uint8_t address, const uint8_t* bytes, int n);
int simI2cRead (uint8_t address, uint8_t* bytes, int n);
struct TwoWire
{
    uint8_t addr = 0, buf[8]; int n = 0; uint8_t in[8]; int inN = 0, inAt = 0;
    void begin() {}
    void setClock (uint32_t) {}
    void beginTransmission (int a) { addr = (uint8_t) a; n = 0; }
    void write (uint8_t b) { if (n < 8) buf[n++] = b; }
    int endTransmission (bool = true) { return simI2cEnd (addr, buf, n); }
    int requestFrom (int a, int count) { inN = simI2cRead ((uint8_t) a, in, count); inAt = 0; return inN; }
    int read() { return inAt < inN ? in[inAt++] : -1; }
};
extern TwoWire Wire;
