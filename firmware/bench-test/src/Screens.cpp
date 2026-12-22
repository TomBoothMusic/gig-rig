// The footswitch screens on the controller (Teensy 4.1). Guide: docs/switch-screens.md.
//
// What it does:
//   - With no computer talking to it, it turns through sample pages by itself: every look from
//     the mock-up, three tiles to a page. That is the bench test and the sun test, and it needs
//     only power (a USB battery will do).
//   - When the app sends tiles (its Switch screens tab), each screen shows what its footswitch
//     is doing right now: loop track colours, effect on and off, and so on. The app decides
//     every colour, word and picture, so a look can be changed without loading this program again.
//   - Gear pictures (17 Dec 2026): the app sends its pictures of the gear (firmware/shared/SwitchTile.h,
//     SentPictures) whenever this program says it holds fewer than the app has, so a new effect's picture
//     needs no new program. A sent picture is drawn in place of the built-in copy of the same number.
//   - If the app goes quiet for six seconds the sample pages come back, so a stale picture is
//     never left looking live.
//   - Dimming for night gigs (5 Dec 2026, firmware/shared/ScreenDimmer.h): the app can ask for a darker
//     picture on the small screens (no wire needed), and in the board build for less backlight through
//     the two dimmer wires (pins 36 and 28 since 21 Dec 2026). Full until told otherwise; kept until the power goes.
//   - The fault finder (22 Dec 2026, for the test board's first power-up): for 20 seconds after a start, and
//     a minute after the word "numbers" on the serial line, every screen shows its own number on its CS plug's
//     colour, with the plug and pin its CS wire is on ("P10 pin 2"), and "no MCP" while the switch chip does
//     not answer. A screen showing another number has its CS wire in that screen's place.
//   - The screens' own supply (board build, 22 Dec 2026): the sense wire (pin 38) shows when it comes on. If it
//     comes on after this program started (the charger plugged in after the USB lead), every screen is woken
//     again: a screen that gets its power after the start-up commands stays lit and blank for ever.
//   - Typed orders on the USB serial line (115200), for Claude on the rig computer while Tom looks: numbers,
//     wake, speed N (MHz), drive N (1 to 7, how hard the clock and data wires are driven), status. Kept until
//     the power goes, so a wrong guess never sticks.
//
// How a tile reaches a screen: it is drawn into memory by the code shared with the app
// (firmware/shared/SwitchTile.cpp), then sent to the screen eight rows at a time, one slice per
// pass of loop(). A whole screen takes about 80 ms at 12 MHz; nothing here waits longer than about 3 ms
// (but the start-up, and a wake after the screens' supply comes on, take about half a second).
//
// THE CHIPS HEAR EVERY CLOCK (board build). The three 74HC595s share the screens' clock and data wires, so
// choosing a screen sends 24 bits down those wires. Any screen still chosen hears them too. So a screen is
// always let go with letGo(): a NOP command first (it ends a picture write), then the chips' 24 bits arrive as
// words for a command that takes none, which a screen ignores. Until 22 Dec 2026 the bits went straight after
// the picture's last dot, as three more bytes of picture.
//
// Rules agreed with the kick pad's part of this program: nothing here reads an analogue pin,
// switches interrupts off, or holds loop() up.
//
// NOT YET RUN ON HARDWARE. GitHub proves this compiles; the shared drawing code is also checked
// by the app's self-test. The wiring, the screen speed and the select-chip option are unproven
// until Tom's bench test says otherwise.
#include "Screens.h"

#include "../../shared/SwitchTile.h"
#include "../../shared/BoardPins.h"
#include "../../shared/ScreenDimmer.h"

#include <Arduino.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include "SlowWake.h"
#include "Board.h"

namespace screens
{

namespace
{
using namespace gigrig::tile;

// 1 was the first bench test (three fixed pages), 2 the bench build of this one, 3 its test board build. The app's report shows it.
#ifdef GIGRIG_BOARD
constexpr int programVersion = 3;
#else
constexpr int programVersion = 2;
#endif

//==============================================================================
// Wiring. The same as the first bench test, so nothing on the breadboard moves.
//
// Every screen shares the clock (13), data (11), DC (9) and reset (8) wires. What differs is
// how each screen is told "this is for you" (its CS pin):
//
//   selectByChips = false (the bench): one Teensy pin per screen, listed in selectPins.
//       Add a screen by adding its pin to the list.
//   selectByChips = true (the "board" build, for the plywood test board and the finished board; untried): the CS pins of all 18
//       screens come from three 74HC595 chips in a chain, which listen to the same clock and
//       data wires as the screens and need ONE Teensy pin (chipLatchPin) between them. That is
//       how 18 screens fit the Teensy's pin budget. Which output is which screen is the table
//       pins::screenChipBits (21 Dec 2026: each CS plug sits in three leg strips of a chip, QB to QD or QF to QH,
//       QA and QE left empty; until then screen 1 was QA in order). The first chip is the one
//       whose SER (pin 14) is wired to the Teensy's pin 11; its QH' (pin 9) feeds the next chip's SER.
#ifdef GIGRIG_BOARD
constexpr bool selectByChips = true;
uint32_t screenSpeed = 12000000;                // 18 screens on long wires: a little gentler ("speed N" changes it)
#else
constexpr bool selectByChips = false;
uint32_t screenSpeed = 16000000;                // gentle enough for breadboard jumper wires
#endif
int wireDrive = 0;                              // 0 = as the SPI library sets the clock and data wires (its strongest, 7)
// The numbers are in firmware/shared/BoardPins.h, with every other pin of the controller.
constexpr const int* selectPins = gigrig::pins::benchScreenSelect;
constexpr int chipLatchPin = gigrig::pins::chipLatch;
constexpr int dcPin = gigrig::pins::screenDC;
constexpr int resetPin = gigrig::pins::screenReset;

constexpr int numScreens = selectByChips ? maxScreens : gigrig::pins::numBenchScreens;

constexpr int rowsPerSlice = 8;                 // 8 rows = 3,840 bytes = 1.9 ms at 16 MHz
constexpr uint32_t pageMillis = 6000;           // how long each sample page stays
constexpr uint32_t quietMillis = 6000;          // no word from the computer for this long: back to the sample pages
constexpr uint32_t noteMillis = 2500;
constexpr uint32_t numbersMillis = 20000;       // the fault finder's screen numbers after a start or a wake

// The screens' own supply, as the sense wire sees it (half of it, 0 to 4095 for 0 to 3.3 V at the pin).
constexpr int supplyOffBelow = 620;             // under about 1 V: off
constexpr int supplyOnAbove = 1800;             // over about 2.9 V: on
constexpr uint32_t supplySettleMillis = 300;    // on for this long before the screens are woken
constexpr uint32_t wakeGapMillis = 5000;        // never woken again sooner than this

// One screen object does the talking; which screen hears it is chosen by hand (select below).
Adafruit_ST7789 tft (-1, dcPin, -1);

DMAMEM Colour frame[side * side];               // the tile being sent, as colours
DMAMEM SentPictures sentPictures;               // the gear pictures the app sent (about 90 kB; cleared in begin(), lost at power-off)
bool picturesNew = false;                       // a picture was finished: draw the screens again once the pictures stop coming
elapsedMillis sincePicture;
uint8_t slice[rowsPerSlice * side * 2];         // one slice of it, as the bytes the screen wants

struct Screen
{
    Tile fromRig;               // the last tile the computer sent for this screen
    bool hasRigTile = false;
    Tile showing;               // what it should be showing now
    bool flashOn = false;
    bool stale = true;          // needs sending again
};

Screen all[numScreens];

int mode = showDemo, heldPage = 0;      // what the computer last asked for
bool computerHeard = false;
elapsedMillis sinceComputer;
int tilesHeard = 0;

int demoPage = 0;
elapsedMillis sincePage;
bool wasDemo = true;

// The tile being sent right now, slice by slice.
int sending = -1, sendRow = 0, sendEnd = 0;
int lookNext = 0;

// The fault finder's screen numbers (shown over the sample pages only).
elapsedMillis sinceNumbers;
uint32_t numbersFor = numbersMillis;

// The screens' supply watch (board build).
bool supplyWasOff = false;
elapsedMillis sinceSupplyOn, sinceWoken;

char noteBig[16] = "", noteSmall[28] = "";
int noteScreen = 0;                     // the screen the read-out is on
bool noteIsPad = false;                 // the kick pad's numbers, which a switch's read-out does not cover
bool noteShowing = false, noteStale = false;
elapsedMillis sinceNote;

// Dimming (firmware/shared/ScreenDimmer.h): full until the app says otherwise, and kept until the power goes.
gigrig::dimmer::Levels dimLevels;

void setBacklights()
{
#ifdef GIGRIG_BOARD
    namespace pins = gigrig::pins;
    analogWrite (pins::switchBacklight, gigrig::dimmer::pinValue (dimLevels.switchBacklight, pins::switchBacklightLowIsBright));
    if (pins::mainScreenDimsBySpeed)
    {
        // The Newhaven 10.1 inch dims by how fast the wire switches: half on, half off, at a speed for the level.
        analogWriteFrequency (pins::mainScreenDim, (float) gigrig::dimmer::dimSpeed (dimLevels.mainScreen, pins::mainScreenSlowHz, pins::mainScreenFastHz));
        analogWrite (pins::mainScreenDim, gigrig::dimmer::pwmTop / 2 + 1);
    }
    else
    {
        analogWrite (pins::mainScreenDim, gigrig::dimmer::pinValue (dimLevels.mainScreen, pins::mainScreenLowIsBright));
    }
#endif
}

uint8_t incoming[maxMessage + 2];
int incomingLength = 0;
bool incomingTooLong = false;

//==============================================================================
void chipsWrite (uint32_t pattern)      // one bit per chip output, 0 = chosen (BoardPins.h, screenChipBits).
{
    // Mode 3, the same as the screens, so the clock wire never moves while a screen is listening.
    SPI.beginTransaction (SPISettings (4000000, MSBFIRST, SPI_MODE3));
    SPI.transfer ((uint8_t) (pattern >> 16));       // the third chip's byte goes in first and is pushed along the chain
    SPI.transfer ((uint8_t) (pattern >> 8));
    SPI.transfer ((uint8_t) pattern);
    SPI.endTransaction();
    digitalWriteFast (chipLatchPin, HIGH);
    delayNanoseconds (100);             // the chips need the latch high for a moment; the Teensy is faster than that
    digitalWriteFast (chipLatchPin, LOW);
}

void chooseOnly (uint32_t chosenBits)   // bit i set = screen i + 1 listens
{
    if (selectByChips)
    {
        // Sent highest bit first, so each byte's bit 0 is the last in and lands on its chip's QA:
        // bit 0 = screen 1 = the first chip's QA, as the wiring says. (Until 2 Dec 2026 each byte was
        // turned back to front here, which would have put screen 1 on QH: caught before any was wired.)
        // Since 21 Dec 2026 the screens are not on the outputs in order: each CS plug sits in three of a
        // chip's leg strips, so the screen's number is turned into its output here (BoardPins.h).
        chipsWrite (~(uint32_t) gigrig::pins::chipBitsForScreens (chosenBits));
        return;
    }

    for (int i = 0; i < numScreens; ++i)
        digitalWriteFast (selectPins[i], (chosenBits & (1u << i)) ? LOW : HIGH);
}

void chooseNone()                       { chooseOnly (0); }

/** Lets go of the screens being spoken to. With the chips, choosing again sends 24 bits down the clock and data
    wires while the chosen screens still listen: the NOP ends any picture write first, so those bits arrive as
    words for a command that takes none and are ignored, never as dots. */
void letGo()
{
    if (selectByChips)
        tft.sendCommand (ST77XX_NOP);

    chooseNone();
}

/** How hard the clock and data wires are driven (1 gentlest to 7 strongest): a gentler wire rings less on a long lead. */
void setWireDrive (int drive)
{
    wireDrive = drive;
#if defined (__IMXRT1062__)
    // The SPI library sets these two to IOMUXC_PAD_DSE (7) | IOMUXC_PAD_SPEED (2) in SPI.begin(); only the strength changes here.
    if (drive >= 1 && drive <= 7)
    {
        *(portControlRegister (gigrig::pins::screenClock)) = IOMUXC_PAD_DSE (drive) | IOMUXC_PAD_SPEED (2);
        *(portControlRegister (gigrig::pins::screenData)) = IOMUXC_PAD_DSE (drive) | IOMUXC_PAD_SPEED (2);
    }
#endif
}

//==============================================================================
bool showingDemo()
{
    return ! computerHeard || sinceComputer > quietMillis || mode != showRig;
}

int pageNow()
{
    return (computerHeard && sinceComputer <= quietMillis && mode == showDemoPage) ? heldPage : demoPage;
}

bool showingNumbers()
{
    return showingDemo() && sinceNumbers < numbersFor;
}

/** The fault finder's tile: the screen's number, big, on its CS plug's colour, and the plug and pin under it. */
Tile numbersTile (int screen)
{
    static const Colour plugColours[6] = { colours::red, colours::bass, colours::yellow, colours::green, colours::electric, colours::purple };
    Tile t;
    auto words = [&t] (const char* text, int size, Colour ink)
    {
        Item& item = t.items[t.numItems++];
        item.kind = itemWords;
        item.size = (uint8_t) size;
        item.ink = ink;
        snprintf (item.text, sizeof item.text, "%s", text);
    };

    char number[8], plug[16];
    snprintf (number, sizeof number, "%d", screen + 1);

    if (selectByChips)
    {
        const gigrig::pins::PlugPin p = gigrig::pins::screenPlugs[screen];
        t.background = plugColours[(p.plug - gigrig::pins::firstScreenCsPlug) % 6];
        snprintf (plug, sizeof plug, "P%d pin %d", p.plug, p.pin);
    }
    else
    {
        t.background = colours::blue;
        snprintf (plug, sizeof plug, "CS pin %d", selectPins[screen]);
    }

    words (number, textBig, colours::ink);
    words (plug, textSmall, colours::ink);

    if (selectByChips && ! board::switchChipAnswering() && gigrig::pins::switchChipBit (screen) >= 0)
        words ("no MCP", textTiny, colours::yellow);

    return t;
}

Tile wantedFor (int screen)
{
    if (showingNumbers())
        return numbersTile (screen);

    if (showingDemo())
        return demoTile (pageNow() % numDemoPages(), screen % demoTilesPerPage);

    if (all[screen].hasRigTile)
        return all[screen].fromRig;

    char words[16];
    snprintf (words, sizeof words, "Screen %d", screen + 1);
    return dimTile (words);
}

/** Works out what every screen should show, and marks the ones that have changed. */
void decide()
{
    const bool demo = showingDemo();

    if (demo && ! (computerHeard && sinceComputer <= quietMillis && mode == showDemoPage) && sincePage > pageMillis)
    {
        demoPage = (demoPage + 1) % numDemoPages();
        sincePage = 0;
        Serial.printf ("sample page %d of %d: %s\n", demoPage + 1, numDemoPages(), demoPageName (demoPage));
    }

    if (demo != wasDemo)
    {
        wasDemo = demo;
        Serial.println (demo ? "showing the sample pages" : "showing what the computer sends");
    }

    for (int i = 0; i < numScreens; ++i)
    {
        Screen& s = all[i];
        const Tile wanted = wantedFor (i);
        const bool flash = wanted.flashCentis > 0 && ((millis() / ((uint32_t) wanted.flashCentis * 10u)) & 1u) != 0;

        if (! sameTile (wanted, s.showing) || flash != s.flashOn)
        {
            s.showing = wanted;
            s.flashOn = flash;
            s.stale = true;
        }
    }

    if (noteShowing && sinceNote > noteMillis)
    {
        noteShowing = false;
        all[noteScreen].stale = true;
    }
}

void sendSlice()
{
    const int rows = sendEnd - sendRow < rowsPerSlice ? sendEnd - sendRow : rowsPerSlice;
    const Colour* from = frame + sendRow * side;

    const int picture = dimLevels.switchPicture;

    for (int i = 0; i < rows * side; ++i)       // the screens want the high byte first
    {
        const Colour dot = gigrig::dimmer::darkened (from[i], picture);
        slice[2 * i] = (uint8_t) (dot >> 8);
        slice[2 * i + 1] = (uint8_t) dot;
    }

    chooseOnly (1u << sending);
    tft.startWrite();
    tft.setAddrWindow (0, (uint16_t) sendRow, side, (uint16_t) rows);
    SPI.transfer (slice, nullptr, (size_t) (rows * side * 2));
    tft.endWrite();
    letGo();        // never chooseNone() straight after the dots: the chips' bits would be three more bytes of picture

    sendRow += rows;

    if (sendRow >= sendEnd)
        sending = -1;
}

void startSending (int screen, int firstRow)
{
    draw (all[screen].showing, all[screen].flashOn, frame);

    if (screen == noteScreen && noteShowing)
        drawNote (frame, noteBig, noteSmall);

    sending = screen;
    sendRow = firstRow;
    sendEnd = side;
}

//==============================================================================
void handle (const Message& m)
{
    computerHeard = true;
    sinceComputer = 0;

    if (m.command == commandTile)
    {
        tilesHeard = (tilesHeard + 1) & 0x3FFF;

        if (m.screen < numScreens)
        {
            all[m.screen].fromRig = m.tile;
            all[m.screen].hasRigTile = true;
        }
    }
    else if (m.command == commandPicture)
    {
        const PicturePiece& p = m.piece;

        sincePicture = 0;

        if (sentPictures.take (p.kind, p.startOver, p.total, p.first, p.w, p.h, p.shapes, p.count))
            picturesNew = true;                 // not drawn now: redrawing all 18 between pieces would keep the lead waiting
    }
    else if (m.command == commandShow)
    {
        mode = m.mode;
        heldPage = m.page;
    }
    else if (m.command == commandHello)
    {
        Status s;
        s.program = programVersion;
        s.screens = numScreens;
        s.tilesHeard = tilesHeard;
        s.mode = mode;
        s.page = pageNow();
        s.takesPictures = true;
        s.pictures = sentPictures.complete();
        s.hasHeld = true;
        sentPictures.held (s.held);
        s.refused = sentPictures.refused() > 16383 ? 16383 : sentPictures.refused();
        uint8_t reply[maxMessage];
        const int n = encodeStatus (s, reply);
        usbMIDI.sendSysEx ((uint32_t) n, reply, false);
        usbMIDI.send_now();
    }
}

/** MIDI system exclusive from the computer, a piece at a time (usbMIDI.read() in loop() feeds this). */
void onSysEx (const uint8_t* data, uint16_t length, bool last)
{
    for (uint16_t i = 0; i < length; ++i)
    {
        if (incomingLength < (int) sizeof incoming)
            incoming[incomingLength++] = data[i];
        else
            incomingTooLong = true;
    }

    if (! last)
        return;

    Message m;

    if (! incomingTooLong && decode (incoming, incomingLength, m))
        handle (m);

    incomingLength = 0;
    incomingTooLong = false;
}
/** Wakes every screen: the reset wire, then the start-up commands to all of them at once (SlowWake.h). The first
    time the library's own start-up goes first. Every screen is drawn again afterwards. */
void wakeAll (bool first)
{
    const uint32_t every = 0xFFFFFFFFu >> (32 - numScreens);
    chooseNone();           // nothing is chosen between slices, so this sends no screen anything

    // One reset wire wakes every screen.
    pinMode (resetPin, OUTPUT);
    digitalWriteFast (resetPin, HIGH);
    delay (10);
    digitalWriteFast (resetPin, LOW);
    delay (10);
    digitalWriteFast (resetPin, HIGH);
    delay (150);

    // Every screen listens while the start-up commands go out once: 18 screens start as fast as one.
    chooseOnly (every);

    if (first)
    {
        tft.init (side, side, SPI_MODE3);
        tft.setSPISpeed (screenSpeed);
    }

    // init() spoke at 32 MHz and held CS through the reset command, after which a screen hears nothing
    // until CS has been lifted: say it all again at screenSpeed, letting go after each reset (SlowWake.h).
    slowwake::wake (tft, [every] { letGo(); delayMicroseconds (50); chooseOnly (every); delayMicroseconds (50); });
    // Which way up: Tom's screens sit with their row of pins at the TOP (the test board's layout), and the
    // library's "0" draws upside down that way round (seen on his bench, 17 Dec 2026). 2 is half a turn.
    tft.setRotation (2);
    letGo();

    sending = -1;
    sinceWoken = 0;
    sinceNumbers = 0;
    numbersFor = numbersMillis;

    for (int i = 0; i < numScreens; ++i)
        all[i].stale = true;
}

/** The screens' own supply (board build): wakes every screen again once it comes on after being off. Before the
    first reading, and on a board whose sense wire reads nothing, it does nothing at all. */
void watchSupply()
{
#ifdef GIGRIG_BOARD
    const int sense = board::screenSense;

    if (sense < 0)
        return;

    if (sense < supplyOffBelow)
    {
        if (! supplyWasOff)
            Serial.println ("the screens' own 3.3 V is off (the sense wire): they are woken again when it comes back");

        supplyWasOff = true;
    }

    if (sense <= supplyOnAbove)
    {
        sinceSupplyOn = 0;
        return;
    }

    if (supplyWasOff && sinceSupplyOn >= supplySettleMillis && sinceWoken >= wakeGapMillis)
    {
        supplyWasOff = false;
        Serial.println ("the screens' own 3.3 V came on: waking every screen again");
        wakeAll (false);
    }
#endif
}
} // namespace

//==============================================================================
void begin()
{
    sentPictures.clear();       // DMAMEM is not cleared at start-up
    drawWithSentPictures (&sentPictures);

    if (selectByChips)
    {
        pinMode (chipLatchPin, OUTPUT);
        digitalWriteFast (chipLatchPin, LOW);
    }
    else
    {
        for (int i = 0; i < numScreens; ++i)
        {
            pinMode (selectPins[i], OUTPUT);
            digitalWriteFast (selectPins[i], HIGH);
        }
    }

    SPI.begin();
    wakeAll (true);

#ifdef GIGRIG_BOARD
    // The dimmer wires: 4096 steps, each pin at its own speed, both at full until the app says otherwise.
    analogWriteResolution (gigrig::dimmer::pwmBits);
    analogWriteFrequency (gigrig::pins::switchBacklight, gigrig::pins::switchBacklightHz);
    analogWriteFrequency (gigrig::pins::mainScreenDim, gigrig::pins::mainScreenDimHz);
    setBacklights();
#endif

    usbMIDI.setHandleSystemExclusive (onSysEx);
    Serial.printf ("footswitch screens: program %d, %d screens, sample page 1 of %d: %s\n",
                   programVersion, numScreens, numDemoPages(), demoPageName (0));
}

void fromComputer (int midiChannel, int number, int value)
{
    const int changed = dimLevels.take (midiChannel, number, value);

    if (changed == 0)
        return;

    if (changed == gigrig::dimmer::ccSwitchPicture)
    {
        for (int i = 0; i < numScreens; ++i)
            all[i].stale = true;        // every screen is sent again, darker or lighter

        Serial.printf ("small screens' picture: level %d of 127\n", dimLevels.switchPicture);
    }
    else
    {
        setBacklights();
        Serial.printf ("dimmer wires: small screens' backlight %d of 127, main screen %d of 127\n", dimLevels.switchBacklight, dimLevels.mainScreen);
    }
}

void service()
{
    watchSupply();

    if (sending >= 0)
    {
        sendSlice();
        return;
    }

    decide();

    if (picturesNew && sincePicture > 300)
    {
        picturesNew = false;

        for (int i = 0; i < numScreens; ++i)
            all[i].stale = true;                // drawn again with the new pictures (about a second for all 18)
    }

    // The pad's read-out goes first, and only its band of rows is sent, so it appears at once.
    if (noteStale && noteShowing)
    {
        noteStale = false;
        const bool wholeTile = all[noteScreen].stale;
        all[noteScreen].stale = false;
        startSending (noteScreen, wholeTile ? 0 : noteTop);
        return;
    }

    for (int k = 0; k < numScreens; ++k)
    {
        const int i = (lookNext + k) % numScreens;

        if (all[i].stale)
        {
            all[i].stale = false;
            lookNext = (i + 1) % numScreens;
            startSending (i, 0);
            return;
        }
    }
}

void note (const char* big, const char* small)
{
    if (noteShowing && noteScreen != 0)
        all[noteScreen].stale = true;   // the read-out leaves the screen it was on

    noteScreen = 0;
    noteIsPad = true;
    snprintf (noteBig, sizeof noteBig, "%s", big);
    snprintf (noteSmall, sizeof noteSmall, "%s", small);
    noteShowing = true;
    noteStale = true;
    sinceNote = 0;
}

void noteOn (int screen, const char* big, const char* small)
{
    // Only over the sample pages: once the app sends tiles, a switch's screen is the app's.
    if (screen < 0 || screen >= numScreens || ! showingDemo())
        return;

    // The pad's read-out on screen 1 is left alone while it is up.
    if (noteShowing && noteIsPad && sinceNote < noteMillis)
        return;

    if (noteShowing && noteScreen != screen)
        all[noteScreen].stale = true;

    noteScreen = screen;
    noteIsPad = false;
    snprintf (noteBig, sizeof noteBig, "%s", big);
    snprintf (noteSmall, sizeof noteSmall, "%s", small);
    noteShowing = true;
    noteStale = true;
    sinceNote = 0;
}

bool command (const char* line)
{
    int value = 0;

    if (strcmp (line, "numbers") == 0)
    {
        sinceNumbers = 0;
        numbersFor = 60000;
        Serial.println ("screen numbers for a minute: each screen shows its number and its CS plug and pin (only while no app sends tiles)");
        return true;
    }

    if (strcmp (line, "wake") == 0)
    {
        Serial.println ("waking every screen again");
        wakeAll (false);
        return true;
    }

    if (sscanf (line, "speed %d", &value) == 1)
    {
        if (value < 1 || value > 24)
        {
            Serial.println ("speed: 1 to 24 (MHz)");
            return true;
        }

        screenSpeed = (uint32_t) value * 1000000u;
        tft.setSPISpeed (screenSpeed);

        for (int i = 0; i < numScreens; ++i)
            all[i].stale = true;

        Serial.printf ("screens' speed %d MHz until the power goes (every screen drawn again)\n", value);
        return true;
    }

    if (sscanf (line, "drive %d", &value) == 1)
    {
        if (value < 1 || value > 7)
        {
            Serial.println ("drive: 1 (gentlest) to 7 (as built)");
            return true;
        }

        setWireDrive (value);

        for (int i = 0; i < numScreens; ++i)
            all[i].stale = true;

        Serial.printf ("clock and data wires driven at %d of 7 until the power goes (every screen drawn again)\n", value);
        return true;
    }

    if (strcmp (line, "status") == 0)
    {
        Serial.printf ("screens: program %d, %d screens, %lu MHz, drive %d of 7, %s, %d tiles heard\n", programVersion, numScreens,
                       (unsigned long) (screenSpeed / 1000000u), wireDrive == 0 ? 7 : wireDrive,
                       showingNumbers() ? "showing their numbers" : showingDemo() ? "showing the sample pages" : "showing what the app sends", tilesHeard);
        return true;        // the board's part (Board.cpp) says its own as well
    }

    return false;
}

} // namespace screens
