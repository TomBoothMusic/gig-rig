// Host stand-in for the Teensy's Arduino core: just enough for Screens.cpp and Board.cpp, with every pin,
// SPI byte and I2C transfer handed to the simulation (sim.cpp).
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdarg>
#include <cmath>
#include <cstdlib>
typedef uint8_t byte;
#define HIGH 1
#define LOW 0
#define OUTPUT 1
#define INPUT 0
#define INPUT_PULLUP 2
#define INPUT_PULLDOWN 3
#define DMAMEM
extern uint64_t simNanos;
inline uint32_t millis() { return (uint32_t) (simNanos / 1000000u); }
inline uint32_t micros() { return (uint32_t) (simNanos / 1000u); }
inline void delay (uint32_t ms) { simNanos += (uint64_t) ms * 1000000u; }
inline void delayMicroseconds (uint32_t us) { simNanos += (uint64_t) us * 1000u; }
inline void delayNanoseconds (uint32_t ns) { simNanos += ns; }
void simPinMode (int pin, int mode);
void simWrite (int pin, int value);
int simRead (int pin);
inline void pinMode (int pin, int mode) { simPinMode (pin, mode); }
inline void digitalWriteFast (int pin, int v) { simWrite (pin, v ? 1 : 0); }
inline void digitalWrite (int pin, int v) { simWrite (pin, v ? 1 : 0); }
inline int digitalReadFast (int pin) { return simRead (pin); }
inline void analogWrite (int, int) {}
inline void analogWriteFrequency (int, float) {}
inline void analogWriteResolution (int) {}
inline int analogRead (int) { return 0; }
class elapsedMillis
{
public:
    elapsedMillis() : start (millis()) {}
    elapsedMillis (uint32_t v) : start (millis() - v) {}
    operator uint32_t() const { return millis() - start; }
    elapsedMillis& operator= (uint32_t v) { start = millis() - v; return *this; }
private:
    uint32_t start;
};
struct SimSerial
{
    bool quiet = false;
    void begin (int) {}
    int printf (const char* f, ...) { if (quiet) return 0; va_list a; va_start (a, f); std::printf ("    [teensy] "); int n = std::vprintf (f, a); va_end (a); return n; }
    void println (const char* s = "") { if (! quiet) std::printf ("    [teensy] %s\n", s); }
    void print (const char* s) { if (! quiet) std::printf ("    [teensy] %s", s); }
    int available() { return 0; }
    int read() { return -1; }
};
extern SimSerial Serial;
struct SimMidi
{
    void sendControlChange (int, int, int) {}
    void sendSysEx (uint32_t, const uint8_t*, bool) {}
    void send_now() {}
    void setHandleSystemExclusive (void (*) (const uint8_t*, uint16_t, bool)) {}
};
extern SimMidi usbMIDI;
class IntervalTimer
{
public:
    bool begin (void (*f)(), int) { fn = f; return true; }
    void (*fn)() = nullptr;
};
