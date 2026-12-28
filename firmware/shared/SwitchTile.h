// The footswitch screens: what one small screen shows (a "tile"), how it is drawn, and how the
// computer tells the board's controller what to show.
//
// This file and SwitchTile.cpp are used twice, unchanged:
//   - by the controller's program (firmware/bench-test), which draws tiles on the real screens;
//   - by the app (src/SwitchScreens.*), which builds the tiles from what the rig is doing, shows
//     the same drawing on its Switch screens tab, and checks it in the self-test.
// So what the app shows is, dot for dot, what the Teensy draws. Plain C++ with no Arduino and no
// JUCE in it, and nothing newer than C++14, so both compilers take it.
//
// Guide: docs/switch-screens.md.
//
// The numbers of the item kinds, text sizes, pictures, pedal kinds and message commands go down
// the USB lead between two programs that are updated separately: never renumber them, only add.
#pragma once

#include <stdint.h>

namespace gigrig { namespace tile
{

constexpr int side = 240;               // the screens are 240 x 240 dots
constexpr int maxItems = 4;             // things stacked on one tile, top to bottom
constexpr int maxText = 15;             // letters in one item
constexpr int maxLanePictures = 3;
constexpr int maxScreens = 18;          // the board has 18 footswitches (PAGE added 2 Dec 2026), each with its own screen

/** A colour as the screens take it: 5 bits red, 6 green, 5 blue. */
typedef uint16_t Colour;
constexpr Colour rgb (int r, int g, int b)      { return (Colour) (((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)); }

/** The mock-up's colours (the "Footswitch screen mock-up" page in the project). */
namespace colours
{
    constexpr Colour black   = rgb (0, 0, 0);
    constexpr Colour blue    = rgb (0x1d, 0x5f, 0xd6);     // an empty loop track
    constexpr Colour red     = rgb (0xd4, 0x22, 0x22);     // stopped (steady) or recording (flashing)
    constexpr Colour redDark = rgb (0x3a, 0x0a, 0x0a);     // the other half of the recording flash
    constexpr Colour green   = rgb (0x17, 0xa3, 0x4a);     // playing
    constexpr Colour yellow  = rgb (0xf2, 0xc2, 0x00);     // overdubbing
    constexpr Colour white   = rgb (0xf4, 0xf4, 0xf1);     // off, unused
    constexpr Colour purple  = rgb (0x7a, 0x35, 0xd8);     // on
    constexpr Colour dim     = rgb (0x3a, 0x3d, 0x41);     // nothing to do here just now
    constexpr Colour dimInk  = rgb (0xae, 0xb4, 0xba);     // words on a dim tile
    constexpr Colour ink     = rgb (0xff, 0xff, 0xff);
    constexpr Colour backing = rgb (0x08, 0x09, 0x0a);     // the dark patch behind words

    // The chain colours (Tom, 28 Nov 2026): the border of an effect switch's tile.
    constexpr Colour vocal    = red;
    constexpr Colour acoustic = yellow;
    constexpr Colour electric = rgb (0x2f, 0x7b, 0xff);
    constexpr Colour bass     = rgb (0xf0, 0x7a, 0x1a);
    constexpr Colour stomp    = rgb (0xc0, 0x8c, 0xff);    // purple (Tom, 28 Nov 2026)
    constexpr Colour duo      = rgb (0x34, 0xd2, 0x7b);    // green (Tom, 28 Nov 2026)
}

enum ItemKind  { itemNone = 0, itemWords = 1, itemLanes = 2, itemPedal = 3 };
enum TextSize  { textBig = 0, textWords = 1, textSmall = 2, textTiny = 3 };          // 82, 48, 36 and 28 dots tall
enum Picture   { picMic = 0, picAcoustic = 1, picElectric = 2, picBass = 3, picKick = 4, numPictures = 5 };
enum PedalKind { pedalStomp = 0, pedalRocker = 1, pedalRack = 2, pedalAmp = 3, pedalSliders = 4, numPedalKinds = 5 };

/** The gear pictures (17 Dec 2026, Tom: every switch job drawn like its gear, as the app's effect faces are):
    pedal kinds from firstGearKind on are pictures of the gear itself, one per effect id (and a few jobs that are
    not effects: "@tuner", "@tap", "@take", "@ab", "@expression"). They are lists of shapes made by
    tools/make_gear_art.py into GearArt.h; their colours are their own, so an item's body and knob colours only
    matter to an older program, which draws a plain stomp box in those colours for a kind it does not know.
    A picture's number never changes: new ones are only added at the end. */
constexpr int firstGearKind = 16;
/** The pedal kind for a picture's id, or -1 if there is none. */
int gearKind (const char* id);
int numGearPictures();
const char* gearPictureId (int index);
/** How many shapes a built-in picture has. */
int gearPictureShapes (int index);
/** True if every shape of the picture lies inside its own size (the self-test asks this of each). */
bool gearPictureFits (int index);

/** One shape of a gear picture, as GearArt.h holds it and as the app sends it (17 Dec 2026).
    op: 0 rect (x, y, w, h, corner), 1 circle (centre x, centre y, radius), 2 line (x0, y0, x1, y1, width).
    when: 0 always, 1 only lit, 2 only unlit. a: 0 to 255. rgb: 0xRRGGBB. In dots at the picture's full size. */
struct GearShape { uint8_t op = 0, when = 0, a = 255; uint32_t rgb = 0; float v[5] = {}; };

/** Gear pictures sent by the app (Tom, 17 Dec 2026: "send the pictures from the app"), so a new effect's
    picture never needs the controller's program loaded again. The controller keeps what the app sends here,
    and a sent picture is drawn in place of its own built-in copy of the same number, or where it has none.
    Lost at power-off: the app sends the whole set again whenever the controller says it holds fewer than it
    was sent. The app itself never uses one: its own GearArt.h is the same data. */
class SentPictures
{
public:
    static constexpr int maxPictures = 128 - firstGearKind;    // every pedal kind a MIDI byte can name
    static constexpr int maxShapes = 3072;                      // every controller program that keeps sent pictures has this room: never shrink it.
                                                                // The whole set must fit with a tenth to spare (a check); 62 pictures took 1648 on 28 Dec 2026

    void clear();
    /** Takes one piece of a picture (a "picture" message). True when it finished a picture. A piece out of
        its turn, or one that will not fit, is thrown away and its picture stays unfinished. */
    bool take (int kind, bool startOver, int total, int first, float w, float h, const GearShape* shapes, int count);
    /** How many pictures are whole. */
    int complete() const;
    /** Which pictures are whole, one bit a picture, seven to a byte (heldBytes bytes), so the app sends only what is missing. */
    void held (uint8_t* bytes) const;
    /** Pieces thrown away since the last clear (out of turn, damaged, no room): a lossy lead shows here. */
    int refused() const noexcept { return refusedPieces; }
    bool has (int kind) const;
    /** The picture of a kind, if whole: its size and shapes. */
    bool get (int kind, float& w, float& h, const GearShape*& shapes, int& count) const;

private:
    struct Entry { float w = 0, h = 0; uint16_t start = 0, total = 0, got = 0, room = 0; bool used = false; };
    Entry entries[maxPictures];
    GearShape pool[maxShapes];
    int poolUsed = 0, refusedPieces = 0;
};

/** The controller hands its store to the drawing here; null (the app, and every controller until it is
    sent a picture) draws only the built-in pictures. */
void drawWithSentPictures (const SentPictures*);

/** One thing on a tile. Which fields count depends on the kind. */
struct Item
{
    uint8_t kind = itemNone;

    // words
    uint8_t size = textWords;       // the size asked for; words that do not fit go onto two lines, then a size down
    uint8_t backing = 1;            // 1 = on a dark patch
    Colour ink = colours::ink;
    char text[maxText + 1] = {};

    // lanes: up to three pictures, and "+2" when the track has more
    uint8_t numPictures = 0;
    uint8_t pictures[maxLanePictures] = {};
    uint8_t more = 0;

    // pedal: a plain drawing of the kind of gear, in its colours
    uint8_t pedalKind = pedalStomp;
    uint8_t lit = 0;                // its lamp
    Colour body = 0, knob = 0;
};

/** Everything one screen shows. */
struct Tile
{
    Colour background = colours::black;
    Colour flashTo = colours::black;    // with flashCentis above 0 the background goes to and fro between the two
    uint8_t flashCentis = 0;            // how long each half of the flash lasts, in hundredths of a second (0 = steady, 127 at most)
    Colour border = colours::black;
    uint8_t borderWidth = 0;            // dots; 0 = no border
    uint8_t numItems = 0;
    Item items[maxItems];
};

bool sameTile (const Tile&, const Tile&);

//==============================================================================
// Drawing

/** Draws a tile into side x side colours (row after row from the top left). flashOn chooses
    the flash's second half. Returns false if something had to be squeezed past its limits or
    cut off to fit, which the app's self-test treats as a mistake in the tile. */
bool draw (const Tile&, bool flashOn, Colour* dots);

/** How wide some words are at a size, in dots (for anyone composing a tile). */
int textWidth (const char* text, int size);

/** A black band over the bottom of a tile with a big line and a small one: the bench test's
    "pad hit" read-out. */
void drawNote (Colour* dots, const char* big, const char* small);
constexpr int noteTop = 150;            // the band's first row

//==============================================================================
// Ready-made tiles: the looks from the mock-up, in one place so the app and the demo agree.

/** How an effect switch that is off looks. All three are there to be compared on the bench. */
enum OffLook { lookChainBorder = 0, lookWhiteOutline = 1, lookFullWhite = 2, numOffLooks = 3 };

enum TrackLook { trackEmpty = 0, trackRecording = 1, trackPlaying = 2, trackOverdubbing = 3, trackStopped = 4 };

/** A loop track's switch: its number, and its lanes as pictures. */
Tile trackTile (int number, int trackLook, const uint8_t* pictures, int numPictures, int more);

/** Words on a coloured tile ("All stop", "Bank 2"); second is a smaller line under them or null.
    A white tile follows the off look (white all over, or a white outline on black). */
Tile wordsTile (Colour background, const char* words, const char* second, int offLook);

/** Dark grey with paler words: readable but clearly less bright. */
Tile dimTile (const char* words);

/** An effect switch. chain is the chain's colour. pedalKind below 0 = words only (a hold effect). */
Tile effectTile (const char* name, const char* second, bool on, int offLook, Colour chain,
                 int pedalKind, Colour body, Colour knob);

/** The sample tiles: every look in the mock-up, for the bench and the sun test with no computer. */
int numDemoPages();
constexpr int demoTilesPerPage = 3;
Tile demoTile (int page, int position);
/** What a sample page is showing, in a few words (for the serial log and the app). */
const char* demoPageName (int page);

//==============================================================================
// Messages between the computer and the controller. They travel as MIDI system exclusive:
// F0, then these bytes, then F7. Every byte is below 128, as MIDI demands.
//
//   7D 47 52 <version 1> <command> ... <check>
//
// 7D is the number MIDI sets aside for private use, 47 52 is "GR". The check byte is the sum of
// every byte before it, kept to 7 bits, so a damaged message is thrown away, never drawn.

constexpr int maxMessage = 160;         // bytes, without the F0 and F7

enum Command
{
    commandTile   = 1,      // computer -> controller: screen number, then the tile
    commandShow   = 2,      // computer -> controller: what to show (ShowMode), sample page
    commandHello  = 3,      // computer -> controller: "are you there?" (also keeps the tiles on screen)
    commandStatus = 4,      // controller -> computer: the answer to hello
    commandPicture = 5      // computer -> controller: a piece of a gear picture (17 Dec 2026; a program before that ignores it)
};

enum ShowMode
{
    showRig = 0,            // what the computer sends
    showDemo = 1,           // the sample pages, turning by themselves
    showDemoPage = 2        // one sample page, held
};

struct Status
{
    int program = 0;        // the controller program's own version number
    int screens = 0;        // how many screens it drives
    int tilesHeard = 0;     // tiles taken in since it was switched on (0 to 16383, then round again)
    int mode = 0, page = 0; // what it is showing
    // Added 17 Dec 2026, at the end of the answer, so each program reads what it knows of the other's:
    bool takesPictures = false; // it keeps gear pictures sent by the app (a program before that leaves this out)
    int pictures = 0;       // how many whole pictures it holds
    // Added later on 17 Dec 2026 (the first bench try kept 24 of 45 sent at once): which ones, and how many pieces it threw away.
    bool hasHeld = false;   // false: a program that sends only the count
    uint8_t held[16] = {};  // one bit a picture (kind - firstGearKind), seven to a byte
    int refused = 0;        // pieces thrown away since the set began (0 to 16383)
};
constexpr int heldBytes = 16;   // (128 - firstGearKind + 6) / 7
inline bool heldBit (const uint8_t* held, int index) { return index >= 0 && index < heldBytes * 7 && ((held[index / 7] >> (index % 7)) & 1) != 0; }

/** A piece of a gear picture: up to maxPieceShapes of its shapes, in order. */
constexpr int maxPieceShapes = 8;
struct PicturePiece
{
    int kind = 0;
    bool startOver = false;     // the first piece of a whole set: the controller forgets every picture it was sent before
    int total = 0, first = 0, count = 0;
    float w = 0, h = 0;
    GearShape shapes[maxPieceShapes];
};

struct Message
{
    int command = 0;
    int screen = 0;         // commandTile
    Tile tile;
    int mode = 0, page = 0; // commandShow
    Status status;          // commandStatus
    PicturePiece piece;     // commandPicture
};

int encodeTile (int screen, const Tile&, uint8_t* out);
int encodeShow (int mode, int page, uint8_t* out);
int encodeHello (uint8_t* out);
int encodeStatus (const Status&, uint8_t* out);
/** One piece of built-in gear picture number index (pedal kind firstGearKind + index), from shape firstShape on:
    as many shapes as fit one message. shapesTaken says how many went in. 0 when there is nothing to send. */
int encodeGearPicture (int index, int firstShape, bool startOver, uint8_t* out, int& shapesTaken);
/** The same for any picture (the self-test sends made-up ones). */
int encodePicture (int kind, float w, float h, const GearShape* shapes, int total, int firstShape, bool startOver,
                   uint8_t* out, int& shapesTaken);

/** Reads one message, with or without its F0 and F7. False for anything that is not a whole,
    undamaged message of this kind. */
bool decode (const uint8_t* bytes, int length, Message&);

} } // namespace gigrig::tile
