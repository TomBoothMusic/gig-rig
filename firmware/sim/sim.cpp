// The board build's screens and chips, simulated on a computer (22 Dec 2026; run by CI's controller job through
// firmware/sim/run.sh). Three 74HC595s in a chain and 18 ST7789 screens share one clock, data, DC and reset wire,
// each screen's CS on the chip output BoardPins.h gives it, plus the MCP23017. Screens.cpp and Board.cpp run as
// they are, on stand-ins for the Arduino core, SPI, Wire and Adafruit's ST7789 library (mock/), and the checks
// look at what every screen ends up holding.
//
// What the pretend screen does, and why: it hears a byte only while its CS is low; DC low is a command; after
// the reset command (01) it is deaf until its CS has been lifted (found on Tom's bench, 17 Dec 2026, see
// SlowWake.h); a picture write (2C) fills the window row by row and goes round to its start again when more
// dots come than the window holds (the ST7789's own way); any command ends a picture write; words for a
// command that takes none are ignored. Run on the program of build 640 it finds the 24 bits the chips hear
// landing in the last screen as picture, and every screen left asleep when their supply comes on late.
//
// Usage: firmware/sim/run.sh (all three cases), or the built program with powered, late or nochip.
#include "Arduino.h"
#include "SPI.h"
#include "Wire.h"
#include "BoardPins.h"
#include "SwitchTile.h"
#include "Screens.h"
#include "Board.h"
#include <vector>
#include <string>

uint64_t simNanos = 0;
SimSerial Serial;
SimMidi usbMIDI;
SPIClass SPI;
TwoWire Wire;
namespace pins = gigrig::pins;

int dcLevel = 1, cpol = 0;
bool q[24], out[24];
int latchLevel = 0;
uint32_t rng = 12345;
bool switchDown[18];

struct Screen
{
    bool powered = true, deaf = false, asleep = true, on = false, writing = false, wrapped = false;
    uint8_t colmod = 0x66, madctl = 0, cmd = 0xFF, params[4] = {};
    int paramIndex = 0, xs = 0, xe = 239, ys = 0, ye = 319, px = 0, py = 0, half = 0;
    uint8_t hi = 0;
    std::vector<uint16_t> ram = std::vector<uint16_t> (240 * 320, 0x1234);
    std::vector<uint8_t> written = std::vector<uint8_t> (240 * 320, 0);
    int strays = 0, unknown = 0, extraParams = 0, orphanData = 0, swresets = 0;
    void reset() { deaf = false; asleep = true; on = false; writing = false; cmd = 0xFF; colmod = 0x66; madctl = 0; xs = 0; xe = 239; ys = 0; ye = 319; half = 0; }
};
Screen screen[18];
int multiChosenWrites = 0;

bool chosen (int i) { return ! out[pins::screenChipBit (i)]; }

void handle (Screen& s, uint8_t b, int dc)
{
    if (dc == 0)
    {
        s.writing = false;
        s.cmd = b; s.paramIndex = 0;
        switch (b)
        {
            case 0x01: s.reset(); s.deaf = true; ++s.swresets; break;      // deaf until CS is lifted (Tom's bench, 17 Dec 2026)
            case 0x11: s.asleep = false; break;
            case 0x29: s.on = true; break;
            case 0x2C: s.writing = true; s.px = s.xs; s.py = s.ys; s.half = 0; s.wrapped = false; break;
            case 0x00: case 0x13: case 0x21: case 0x2A: case 0x2B: case 0x36: case 0x3A: break;
            default: ++s.unknown; break;
        }
        return;
    }

    if (s.writing)
    {
        if (s.half == 0) { s.hi = b; s.half = 1; return; }
        s.half = 0;
        if (s.wrapped) ++s.strays;
        if (s.px < 240 && s.py < 320) { s.ram[s.py * 240 + s.px] = (uint16_t) (s.hi << 8 | b); s.written[s.py * 240 + s.px] = 1; }
        if (++s.px > s.xe) { s.px = s.xs; if (++s.py > s.ye) { s.py = s.ys; s.wrapped = true; } }
        return;
    }

    switch (s.cmd)
    {
        case 0x2A: case 0x2B:
            if (s.paramIndex < 4) s.params[s.paramIndex++] = b; else ++s.extraParams;
            if (s.paramIndex == 4)
            {
                const int a = s.params[0] << 8 | s.params[1], e = s.params[2] << 8 | s.params[3];
                if (s.cmd == 0x2A) { s.xs = a; s.xe = e; } else { s.ys = a; s.ye = e; }
            }
            break;
        case 0x36: if (s.paramIndex++ == 0) s.madctl = b; else ++s.extraParams; break;
        case 0x3A: if (s.paramIndex++ == 0) s.colmod = b; else ++s.extraParams; break;
        default: ++s.orphanData; break;
    }
}

void shiftChain (int bit) { for (int i = 23; i > 0; --i) q[i] = q[i - 1]; q[0] = bit != 0; }

void simSpiMode (int mode)
{
    const int newPol = mode >= 2;
    if (newPol && ! cpol) shiftChain (0);       // the clock wire going up to rest is a rising edge for the chips
    cpol = newPol;
}

void simSpiByte (uint8_t b)
{
    simNanos += 8000000000ull / SPI.clock;
    for (int bit = 7; bit >= 0; --bit) shiftChain ((b >> bit) & 1);

    int chosenCount = 0;
    for (int i = 0; i < 18; ++i) chosenCount += chosen (i) && screen[i].powered;

    for (int i = 0; i < 18; ++i)
    {
        Screen& s = screen[i];
        if (! s.powered || ! chosen (i) || s.deaf) continue;
        if (s.writing && dcLevel == 1 && chosenCount > 1) ++multiChosenWrites;
        handle (s, b, dcLevel);
    }
}

void simPinMode (int, int) {}

void simWrite (int pin, int v)
{
    if (pin == pins::screenDC) dcLevel = v;
    if (pin == pins::screenReset && v == 0) for (auto& s : screen) if (s.powered) s.reset();
    if (pin == pins::chipLatch)
    {
        if (v && ! latchLevel)
        {
            bool was[18]; for (int i = 0; i < 18; ++i) was[i] = chosen (i);
            for (int i = 0; i < 24; ++i) out[i] = q[i];
            for (int i = 0; i < 18; ++i) if (was[i] && ! chosen (i)) { screen[i].deaf = false; screen[i].half = 0; }    // CS lifted
        }
        latchLevel = v;
    }
}

int simRead (int pin)
{
    for (int sw = 0; sw < 18; ++sw) if (pins::switchTeensyPin (sw) == pin) return switchDown[sw] ? 0 : 1;
    return pin == pins::powerSense ? 0 : 1;
}

bool mcpPresent = true;
uint8_t mcpReg[0x16], mcpPointer = 0;
int simI2cEnd (uint8_t address, const uint8_t* bytes, int n)
{
    if (address != 0x20 || ! mcpPresent) return 2;
    if (n >= 1) mcpPointer = bytes[0];
    if (n >= 2) mcpReg[bytes[0]] = bytes[1];
    return 0;
}
int simI2cRead (uint8_t address, uint8_t* bytes, int n)
{
    if (address != 0x20 || ! mcpPresent) return 0;
    uint16_t pinsNow = 0xFFFF;
    for (int sw = 0; sw < 18; ++sw) if (pins::switchChipBit (sw) >= 0 && switchDown[sw]) pinsNow &= (uint16_t) ~(1u << pins::switchChipBit (sw));
    for (int i = 0; i < n; ++i) bytes[i] = (uint8_t) (mcpPointer == 0x12 ? (i == 0 ? pinsNow : pinsNow >> 8) : 0);
    return n;
}

void run (int ms)
{
    const uint64_t end = simNanos + (uint64_t) ms * 1000000u;
    while (simNanos < end) { screens::service(); board::service(); simNanos += 20000; }
}

int fails = 0;
void expect (bool ok, const std::string& what) { std::printf ("  %s %s\n", ok ? "ok  " : "FAIL", what.c_str()); fails += ! ok; }

uint16_t expectedBackground (int i)     // the fault finder's colour for the screen's CS plug (Screens.cpp, numbersTile)
{
    using namespace gigrig::tile;
    static const Colour plugColours[6] = { colours::red, colours::bass, colours::yellow, colours::green, colours::electric, colours::purple };
    return plugColours[(pins::screenPlugs[i].plug - pins::firstScreenCsPlug) % 6];
}

void checkScreens (const char* when, bool checkPicture)
{
    std::printf ("%s\n", when);
    int asleep = 0, off = 0, strays = 0, unknown = 0, extra = 0, wrongMad = 0, wrongCol = 0, unwritten = 0, wrongPicture = 0;
    for (int i = 0; i < 18; ++i)
    {
        const Screen& s = screen[i];
        asleep += s.asleep; off += ! s.on; strays += s.strays; unknown += s.unknown; extra += s.extraParams;
        wrongMad += s.madctl != 0x00; wrongCol += s.colmod != 0x55;
        int missing = 0;
        for (int y = 0; y < 240; ++y) for (int x = 0; x < 240; ++x) missing += ! s.written[y * 240 + x];
        unwritten += missing > 0;
        if (checkPicture && s.ram[2 * 240 + 2] != expectedBackground (i)) { ++wrongPicture; std::printf ("    screen %d corner %04x, its plug's colour %04x\n", i + 1, s.ram[2 * 240 + 2], expectedBackground (i)); }
        if (s.strays) std::printf ("    screen %d: %d stray dots written past its window\n", i + 1, s.strays);
    }
    expect (asleep == 0 && off == 0, "every screen awake with its picture on (" + std::to_string (asleep) + " asleep, " + std::to_string (off) + " off)");
    expect (wrongMad == 0 && wrongCol == 0, "every screen set to 16-bit colour, half a turn (" + std::to_string (wrongMad + wrongCol) + " wrong)");
    expect (unwritten == 0, "every dot of every screen drawn (" + std::to_string (unwritten) + " screens with dots missing)");
    expect (strays == 0, "no stray dots (" + std::to_string (strays) + ")");
    expect (multiChosenWrites == 0, "never two screens chosen while a picture is sent (" + std::to_string (multiChosenWrites) + " bytes)");
    expect (extra == 0, "no command given more words than it takes (" + std::to_string (extra) + ")");
    expect (unknown == 0, "no unknown commands (" + std::to_string (unknown) + ")");
    if (checkPicture) expect (wrongPicture == 0, "each screen shows its own number tile, on its CS plug's colour (" + std::to_string (wrongPicture) + " wrong)");
}

int main (int argc, char** argv)
{
    const std::string scenario = argc > 1 ? argv[1] : "powered";
    for (int i = 0; i < 24; ++i) { rng = rng * 1103515245u + 12345u; out[i] = (rng >> 16) & 1; q[i] = (rng >> 17) & 1; }   // the chips' outputs as they come up
    Serial.quiet = argc > 2;

    if (scenario == "powered")
    {
        screens::begin(); board::begin();
        board::screenSense = 2048;
        run (4000);
        checkScreens ("All powered at the start, 4 s later:", true);
        expect (mcpReg[0x00] == 0x7F && mcpReg[0x01] == 0x7F && mcpReg[0x0C] == 0x7F && mcpReg[0x0D] == 0x7F, "MCP23017: GPA0-6 and GPB0-6 inputs with pull-ups, GPA7 and GPB7 outputs");
        for (int sw : { 6, 12, 17 })
        {
            const auto before = screen[sw].ram, besideBefore = screen[(sw + 1) % 18].ram;
            switchDown[sw] = true; run (150); switchDown[sw] = false;
            int changed = 0, besideChanged = 0;
            for (int i = 150 * 240; i < 240 * 240; ++i) { changed += screen[sw].ram[i] != before[i]; besideChanged += screen[(sw + 1) % 18].ram[i] != besideBefore[i]; }
            expect (changed > 1000 && besideChanged == 0, "SW " + std::to_string (sw + 1) + " pressed: its read-out on its own screen only (" + std::to_string (changed) + " dots changed there, "
                    + std::to_string (besideChanged) + " beside it)");
            run (3000);
        }
        checkScreens ("After three presses:", false);
    }
    else if (scenario == "late")
    {
        for (auto& s : screen) s.powered = false;
        screens::begin(); board::begin();
        board::screenSense = 0;
        run (2000);
        for (auto& s : screen) { s.powered = true; s.reset(); }
        board::screenSense = 2048;
        run (5000);
        checkScreens ("Screens' supply on 2 s after the Teensy started, 5 s later:", true);
    }
    else if (scenario == "nochip")
    {
        mcpPresent = false;
        screens::begin(); board::begin();
        board::screenSense = 2048;
        run (3000);
        checkScreens ("No switch chip answering:", true);
    }
    std::printf ("%s\n", fails ? "SOME CHECKS FAILED" : "all passed");
    return fails ? 1 : 0;
}
