// The test board's 18 footswitches and 6 knobs (encoders), read by the controller (Teensy 4.1) and
// sent to the app as MIDI. Built only in the "board" build (GIGRIG_BOARD); the bench build has none
// of it. Guide: docs/bench-test.md, "The plywood test board".
//
// Wiring (the build steps page, parts J to L, has the three boards hole by hole):
//   Footswitches 1 to 12: an MCP23017 board (Adafruit 5346, powered from the Teensy's 3.3 V) on the Teensy's
//       I2C pins (SDA 18, SCL 19), address 0x20 (address pins left as they come). Each switch is wired between
//       its pin and GND; the chip's own pull-ups hold the pin high. Which chip pin each switch is on follows
//       the switch board's plugs (BoardPins.h, switchChipBits). GPA7 and GPB7 are made outputs and never read
//       as inputs (the maker's warning: a read can be corrupted).
//   Footswitches 13 to 18: Teensy pins 40, 41, 35, 34, 33 and 39 (PAGE), each with GND.
//   ENC 1 to ENC 6 (FOH, MON 1, MON 2, SONG, VENUE, ADJUST): A, B and push on 2-1-0, 4-5-6, 24-25-26,
//       30-31-32, 3-29-37, 14-15-16 (VENUE on plug P6 and ADJUST on P5 since 28 Dec 2026). The middle leg of the two-leg side and one push leg go to GND.
//
// With no app, every press and turn shows on a screen with the plug and pin its wire is on ("SW 7",
// "P19 pin 1"), and the serial line says the same, so a dead or crossed wire points at its plug.
//
// The pin numbers themselves are in firmware/shared/BoardPins.h (one place, checked for clashes
// on every build); the lines above are a reading of it. Switches on the chip are what
// leave the kick pad a pin of its own (main.cpp).
//
// What the switches and knobs mean is all in firmware/shared/BoardControls.h, which the app is
// built from too, and which the app's self-test checks.
//
// Rules agreed with the rest of this program: nothing here waits, reads an analogue pin or
// switches interrupts off. The knobs are watched by their own timer (a fast turn moves their
// contacts every millisecond or two); the switches are read once a millisecond from loop().
//
// NOT YET RUN ON HARDWARE. GitHub proves it compiles, the app's self-test checks the shared
// logic, and nothing more until Tom's test board says otherwise.
#include "Board.h"

#ifdef GIGRIG_BOARD

#include "BoardControls.h"
#include "BoardPins.h"
#include "PowerSense.h"
#include "Screens.h"

#include <Arduino.h>
#include <Wire.h>

namespace board
{

namespace
{
using namespace gigrig::board;

namespace pins = gigrig::pins;

constexpr int expanderAddress = pins::switchChipAddress;
constexpr uint8_t regIoDirA = 0x00, regIoDirB = 0x01, regPullUpA = 0x0C, regPullUpB = 0x0D, regGpioA = 0x12;
constexpr const pins::Knob* encoderPins = pins::knobs;
const char* const encoderNames[numEncoders] = { "FOH", "MON 1", "MON 2", "SONG", "VENUE", "ADJUST" };

Debouncer switches[numSwitches];
Debouncer pushes[numEncoders];

// The knobs' timer only ever adds to its running count; loop() sends the difference from what it
// sent last. One writer, one reader, whole 32-bit numbers: nothing needs interrupts switched off.
IntervalTimer knobTimer;
Quadrature knobs[numEncoders];                  // used by the timer only
volatile int32_t clicksCounted[numEncoders];    // the timer moves these
int32_t clicksSent[numEncoders];                // loop() moves these
int32_t clicksShown[numEncoders];

bool expanderFound = false, expanderDropped = false, somethingSent = false, i2cSlow = false;
bool checkAsked = false;
gigrig::power::MainsWatcher mainsWatcher;      // the power sense wire (PowerSense.h): mains or bank
gigrig::power::BatteryWatcher batteryWatcher;  // the battery wire (PowerSense.h): the pack's voltage, or none
int batteryLooksSeen = 0;
elapsedMillis sinceRead, sinceLookedForExpander = 60000;
uint16_t lastPins = 0xFFFF;

void readKnobs()
{
    for (int i = 0; i < numEncoders; ++i)
        clicksCounted[i] += knobs[i].read (digitalReadFast (encoderPins[i].a), digitalReadFast (encoderPins[i].b));
}

void send (const Message& m)
{
    usbMIDI.sendControlChange (m.number, m.value, channel);
    somethingSent = true;
}

bool writeExpander (uint8_t reg, uint8_t value)
{
    Wire.beginTransmission (expanderAddress);
    Wire.write (reg);
    Wire.write (value);
    return Wire.endTransmission() == 0;
}

/** Sets up the MCP23017: GPA0-6 and GPB0-6 inputs with their pull-ups, GPA7 and GPB7 outputs (never inputs:
    the maker's warning), so reading both ports is safe. Returns false if it did not answer. */
bool startExpander()
{
    return writeExpander (regIoDirA, 0x7F) && writeExpander (regIoDirB, 0x7F)
        && writeExpander (regPullUpA, 0x7F) && writeExpander (regPullUpB, 0x7F);
}

/** All 16 pins in one go: bit 0 = switch 1. A pin reads low while its switch is down. */
bool readExpander (uint16_t& pins)
{
    Wire.beginTransmission (expanderAddress);
    Wire.write (regGpioA);

    if (Wire.endTransmission (false) != 0 || Wire.requestFrom (expanderAddress, 2) != 2)
        return false;

    const uint8_t a = (uint8_t) Wire.read();
    const uint8_t b = (uint8_t) Wire.read();
    pins = (uint16_t) (a | (b << 8));
    return true;
}

void showSwitch (int sw, bool down)
{
    const pins::PlugPin p = pins::switchPlugs[sw];
    const int bit = pins::switchChipBit (sw);

    if (bit >= 0)
        Serial.printf ("footswitch %d %s (plug P%d pin %d, the MCP23017's %c%d)\n", sw + 1, down ? "down" : "up", p.plug, p.pin, bit < 8 ? 'A' : 'B', bit % 8);
    else
        Serial.printf ("footswitch %d %s (plug P%d pin %d, Teensy pin %d)\n", sw + 1, down ? "down" : "up", p.plug, p.pin, pins::switchTeensyPin (sw));

    if (down)
    {
        char big[16], small[16];
        snprintf (big, sizeof big, "SW %d", sw + 1);
        snprintf (small, sizeof small, "P%d pin %d", p.plug, p.pin);
        screens::noteOn (sw, big, small);
    }
}

void readSwitches()
{
    const uint32_t now = millis();

    if (! expanderFound && sinceLookedForExpander > 1000)
    {
        sinceLookedForExpander = 0;
        expanderFound = startExpander();

        // Every other look is at 100 kHz (22 Dec 2026): the Adafruit board's level shifter and its 10 k pull-ups make slow
        // edges, and a long or loaded pair of wires may not keep up with 400 kHz. A chip found slowly is read slowly.
        if (! expanderFound)
        {
            i2cSlow = ! i2cSlow;
            Wire.setClock (i2cSlow ? 100000 : 400000);
        }
        else
        {
            Serial.printf ("footswitch chip read at %d kHz\n", i2cSlow ? 100 : 400);
        }

        // Said once, not every second, on a board whose chip is not wired yet (the check's Switches stage says so too).
        static bool saidMissing = false;

        if (expanderFound || ! saidMissing)
            Serial.println (expanderFound ? "footswitch chip (MCP23017) found" : "no footswitch chip (MCP23017) answering at 0x20: switches 1 to 12 are not read (looked for again every second). "
                                                                                 "Its four wires: VIN to 3.3 V, GND, SDA to Teensy pin 18 (W8), SCL to pin 19 (W9)");

        saidMissing = ! expanderFound;
    }

    if (expanderFound && ! readExpander (lastPins))
    {
        expanderFound = false;
        expanderDropped = true;
        lastPins = 0xFFFF;
        Serial.println ("the footswitch chip stopped answering: looking for it again");
    }

    for (int sw = 0; sw < numSwitches; ++sw)
    {
        const int bit = pins::switchChipBit (sw);
        const bool closed = bit >= 0 ? (lastPins & (1u << bit)) == 0 : digitalReadFast (pins::switchTeensyPin (sw)) == LOW;
        const auto change = switches[sw].read (closed, now);

        if (change != Debouncer::nothing)
        {
            send (switchMessage (sw, change == Debouncer::wentDown));
            showSwitch (sw, change == Debouncer::wentDown);
        }
    }

    for (int enc = 0; enc < numEncoders; ++enc)
    {
        const auto change = pushes[enc].read (digitalReadFast (encoderPins[enc].push) == LOW, now);

        if (change != Debouncer::nothing)
        {
            send (pushMessage (enc, change == Debouncer::wentDown));
            Serial.printf ("ENC %d (%s) push %s (plug P%d pin 3, Teensy pin %d)\n", enc + 1, encoderNames[enc], change == Debouncer::wentDown ? "down" : "up",
                           pins::knobPlug (enc), encoderPins[enc].push);

            if (change == Debouncer::wentDown)
            {
                char big[16], small[16];
                snprintf (big, sizeof big, "ENC %d", enc + 1);
                snprintf (small, sizeof small, "P%d push", pins::knobPlug (enc));
                screens::noteOn (0, big, small);
            }
        }
    }
}

void sendTurns()
{
    for (int enc = 0; enc < numEncoders; ++enc)
    {
        const int32_t counted = clicksCounted[enc];
        const int clicks = clicksInOneMessage ((int) (counted - clicksSent[enc]));

        if (clicks == 0)
            continue;

        send (turnMessage (enc, clicks));
        clicksSent[enc] += clicks;

        Serial.printf ("ENC %d (%s) turned %+d (plug P%d, A pin %d, B pin %d)\n", enc + 1, encoderNames[enc], clicks, pins::knobPlug (enc),
                       encoderPins[enc].a, encoderPins[enc].b);
        clicksShown[enc] += clicks;
        char big[16], small[28];
        snprintf (big, sizeof big, "ENC %d", enc + 1);
        snprintf (small, sizeof small, "P%d %s %+ld", pins::knobPlug (enc), encoderNames[enc], (long) clicksShown[enc]);
        screens::noteOn (0, big, small);
    }
}
/** The board check (the app's Rig screen, Board check): how every contact, the footswitch chip and the
    pad's pin stand right now. Only ever sent when the app asks, so a gig carries none of it. */
void answerCheck()
{
    Checkup c;

    for (int sw = 0; sw < numSwitches; ++sw)
        if (switches[sw].isDown())
            c.closed |= 1u << sw;

    for (int enc = 0; enc < numEncoders; ++enc)
        if (pushes[enc].isDown())
            c.closed |= 1u << (numSwitches + enc);

    c.chipAnswering = expanderFound;
    c.chipDropped = expanderDropped;
    expanderDropped = false;

    const int low = padLowest, high = padHighest;
    padLowest = 4095;
    padHighest = 0;
    c.padLowest = low > high ? 0 : low;     // no reading in between (it cannot happen): say nothing alarming
    c.padHighest = high;

    const int sense = screenSense;          // read ten times a second all the time since 22 Dec 2026 (the screens watch it)
    c.sense = sense < 0 ? 0 : sense;

    Message out[numCheckMessages];
    const int n = c.messages (out);

    for (int i = 0; i < n; ++i)
        send (out[i]);
}
} // namespace

volatile int padLowest = 4095, padHighest = 0;
volatile int screenSense = -1;
volatile int batteryFree = 0, batteryPulled = 0, batteryLooks = 0;

bool switchChipAnswering()
{
    return expanderFound;
}

bool command (const char* line)
{
    if (strcmp (line, "status") != 0)
        return false;

    Serial.printf ("switch chip (MCP23017 at 0x20): %s, %d kHz\n", expanderFound ? "answering" : "NOT answering (VIN, GND, SDA pin 18, SCL pin 19)", i2cSlow ? 100 : 400);
    const int sense = screenSense;

    if (sense < 0)
        Serial.println ("screens' own 3.3 V (sense wire, pin 38): no reading yet");
    else
        Serial.printf ("screens' own 3.3 V (sense wire, pin 38): about %d mV\n", (int) (sense * 6600L / 4095));

    if (batteryLooks == 0)
        Serial.println ("battery (pin 23, P23 pin 2): no reading yet");
    else if (! gigrig::power::batteryWired (batteryFree, batteryPulled))
        Serial.println ("battery (pin 23, P23 pin 2): none (nothing on the pin)");
    else
        Serial.printf ("battery (pin 23, P23 pin 2): about %d mV\n", gigrig::power::packMillivoltsFromReading (batteryFree));

    Serial.print ("down now:");
    bool any = false;

    for (int sw = 0; sw < numSwitches; ++sw)
        if (switches[sw].isDown())
        {
            Serial.printf (" SW %d (P%d pin %d)", sw + 1, pins::switchPlugs[sw].plug, pins::switchPlugs[sw].pin);
            any = true;
        }

    for (int enc = 0; enc < numEncoders; ++enc)
        if (pushes[enc].isDown())
        {
            Serial.printf (" ENC %d push (P%d pin 3)", enc + 1, pins::knobPlug (enc));
            any = true;
        }

    Serial.println (any ? "" : " nothing");
    return true;
}

void fromComputer (int midiChannel, int number, int)
{
    if (midiChannel == channel && number == ccCheckAsk)
        checkAsked = true;
}

void begin()
{
    for (int sw = 0; sw < numSwitches; ++sw)
        if (pins::switchTeensyPin (sw) >= 0)
            pinMode (pins::switchTeensyPin (sw), INPUT_PULLUP);

    for (int i = 0; i < numEncoders; ++i)
    {
        pinMode (encoderPins[i].a, INPUT_PULLUP);
        pinMode (encoderPins[i].b, INPUT_PULLUP);
        pinMode (encoderPins[i].push, INPUT_PULLUP);
    }

    // The power sense wire: a weak pull to ground too, so a board without the wire reads a steady "off".
    pinMode (pins::powerSense, INPUT_PULLDOWN);
    // The battery wire: measured, so no pull (main.cpp's pad timer switches a weak pull-down on for a moment once a second).
    pinMode (pins::batterySense, INPUT);

    Wire.begin();
    Wire.setClock (400000);

    knobTimer.begin (readKnobs, 200);       // 5,000 times a second
    Serial.println ("test board: 18 footswitches, 6 knobs");
}

void service()
{
    if (sinceRead >= 1)
    {
        sinceRead = 0;
        readSwitches();
    }

    sendTurns();

    // Mains or bank: said when it changes and every two seconds (PowerSense.h). The app decides what to do about it.
    if (const int source = mainsWatcher.read (digitalReadFast (pins::powerSense) == HIGH, millis()))
    {
        usbMIDI.sendControlChange (gigrig::power::ccSource, source, gigrig::power::channel);
        somethingSent = true;
    }

    // The battery: a fresh pair of readings once a second from the pad timer (main.cpp). Sent once steady, on a move
    // of 0.2 V and every five seconds (PowerSense.h). 0 = no battery.
    const int looks = batteryLooks;

    if (looks != batteryLooksSeen)
    {
        batteryLooksSeen = looks;
        const int value = batteryWatcher.read (batteryFree, batteryPulled, millis());

        if (value >= 0)
        {
            usbMIDI.sendControlChange (gigrig::power::ccBattery, value, gigrig::power::channel);
            somethingSent = true;
        }
    }

    if (checkAsked)
    {
        checkAsked = false;
        answerCheck();
    }

    if (somethingSent)
    {
        usbMIDI.send_now();
        somethingSent = false;
    }
}

} // namespace board

#else

namespace board
{
volatile int padLowest = 4095, padHighest = 0;
volatile int screenSense = -1;
volatile int batteryFree = 0, batteryPulled = 0, batteryLooks = 0;

void begin()    {}
void service()  {}
void fromComputer (int, int, int) {}
bool switchChipAnswering()          { return false; }
bool command (const char*)          { return false; }
}

#endif
