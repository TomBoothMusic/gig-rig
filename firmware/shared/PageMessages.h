// What the page turner (a thumb-sized Bluetooth board on a USB lead) and the app say to each
// other, and the page turner's own logic for Bluetooth MIDI and its keyboard keys.
//
// Like PadMessages.h, this one file is built into BOTH programs: the page turner's
// (firmware/page-turner) and the app (src/PageTurner.cpp). The app's self-test runs the logic
// below, which is the only test it gets until Tom's board arrives. Plain C++ only: nothing from
// Arduino or JUCE. Guide: docs/page-turner.md.
//
// To the computer the board is an ordinary USB MIDI device called "GigRig Pages". To the tablet
// it is a Bluetooth MIDI device, a Bluetooth keyboard, or both (its "mode").
//
//   Anything the app sends that is not one of the board's own messages below goes out to the
//   tablet over Bluetooth MIDI unchanged, and anything the tablet sends over Bluetooth MIDI
//   (Songbook Pro's program changes) comes in to the app unchanged. So WHICH message turns a
//   page is the app's choice, never the board's: a change of mind needs no new board program.
//
//   The board's own messages, all control changes on channel 16:
//     App to board:
//       CC 110 = be this mode: 1 Bluetooth MIDI, 2 Bluetooth keyboard, 3 both (it remembers)
//       CC 111 = "tell me how you stand"
//       CC 112 = 127: forget the tablet you were paired with (then pair afresh)
//       CC 113 = press a key: 1 page down, 2 page up, 3 next song, 4 previous song
//     Board to app (when asked, after a change, and every two seconds):
//       CC 114 = how it stands, as the status bits below
//       CC 115 = its program number
//
// A board already loaded with this program keeps these numbers: add new ones, never give an old
// one a new meaning.

#pragma once

#include <stdint.h>

namespace gigrig
{
namespace pagemsg
{
constexpr int channel = 16;

constexpr int ccMode = 110;
constexpr int ccAsk = 111;
constexpr int ccForget = 112;
constexpr int ccKey = 113;
constexpr int ccStatus = 114;
constexpr int ccProgram = 115;
constexpr int firstOwnCC = 110, lastOwnCC = 119;    // 116 to 119 kept free for later

constexpr int program = 1;

constexpr int statusEveryMillis = 2000;     // how often the board says how it stands
constexpr int silentMillis = 5000;          // the app calls a board silent this long "not answering"

/** The four jobs. The numbers travel in CC 113 and are the order of every list of four. */
enum Action { pageDown = 1, pageUp = 2, nextSong = 3, previousSong = 4 };
constexpr int numActions = 4;

enum Mode { modeMidi = 1, modeKeyboard = 2, modeBoth = 3 };
inline bool isMode (int value) noexcept                 { return value >= modeMidi && value <= modeBoth; }
inline bool modeHasMidi (int mode) noexcept             { return (mode & modeMidi) != 0; }
inline bool modeHasKeyboard (int mode) noexcept         { return (mode & modeKeyboard) != 0; }

/** The status bits of CC 114. */
constexpr int statusLinked = 1;         // a tablet is connected over Bluetooth
constexpr int statusKeyboard = 2;       // the board is a Bluetooth keyboard just now
constexpr int statusMidi = 4;           // the board is a Bluetooth MIDI device just now
constexpr int statusMidiOpen = 8;       // an app on the tablet (Songbook Pro) is listening for its MIDI
constexpr int statusKeysOpen = 16;      // the tablet is listening for its keys

inline int statusFor (int mode, bool linked, bool midiOpen, bool keysOpen) noexcept
{
    return (linked ? statusLinked : 0)
         | (modeHasKeyboard (mode) ? statusKeyboard : 0)
         | (modeHasMidi (mode) ? statusMidi : 0)
         | (linked && midiOpen && modeHasMidi (mode) ? statusMidiOpen : 0)
         | (linked && keysOpen && modeHasKeyboard (mode) ? statusKeysOpen : 0);
}

inline int modeOfStatus (int status) noexcept
{
    return ((status & statusMidi) != 0 ? modeMidi : 0) | ((status & statusKeyboard) != 0 ? modeKeyboard : 0);
}

/** True for the board's own messages: they are never passed on to the tablet. */
inline bool isOwnMessage (uint8_t status, uint8_t data1) noexcept
{
    return status == (0xB0 | (channel - 1)) && data1 >= firstOwnCC && data1 <= lastOwnCC;
}

//==============================================================================
// The keyboard: the four arrow keys, which is what most page-turner pedals send.
// (USB keyboard usage numbers: right 0x4F, left 0x50, down 0x51, up 0x52.)

inline uint8_t keyFor (int action) noexcept
{
    switch (action)
    {
        case pageDown:      return 0x51;    // arrow down
        case pageUp:        return 0x52;    // arrow up
        case nextSong:      return 0x4F;    // arrow right
        case previousSong:  return 0x50;    // arrow left
        default:            return 0;
    }
}

inline const char* keyName (int action) noexcept
{
    switch (action)
    {
        case pageDown:      return "arrow down";
        case pageUp:        return "arrow up";
        case nextSong:      return "arrow right";
        case previousSong:  return "arrow left";
        default:            return "";
    }
}

constexpr int keyDownMillis = 30;       // how long the board holds a key
constexpr int keyGapMillis = 30;        // and waits before the next one

/** The keys still to be pressed, in order, with their timing: press, hold keyDownMillis, let go,
    wait keyGapMillis. The board asks it every turn of its loop what to do. */
class KeyQueue
{
public:
    enum Do { nothing, press, release };

    /** False if the queue is full (a foot cannot fill it; a fault could). */
    bool add (uint8_t key) noexcept
    {
        if (key == 0 || count == size)
            return false;

        keys[(first + count++) % size] = key;
        return true;
    }

    /** What to do now, and with which key. */
    Do step (uint32_t nowMillis, uint8_t& key) noexcept
    {
        if (isDown)
        {
            if ((uint32_t) (nowMillis - changedAt) < (uint32_t) keyDownMillis)
                return nothing;

            isDown = false;
            changedAt = nowMillis;
            key = down;
            return release;
        }

        if (count == 0 || (everPressed && (uint32_t) (nowMillis - changedAt) < (uint32_t) keyGapMillis))
            return nothing;

        down = key = keys[first];
        first = (first + 1) % size;
        --count;
        isDown = everPressed = true;
        changedAt = nowMillis;
        return press;
    }

    void clear() noexcept                   { count = 0; isDown = false; }
    int waiting() const noexcept            { return count; }

private:
    static constexpr int size = 16;
    uint8_t keys[size] {};
    int first = 0, count = 0;
    bool isDown = false, everPressed = false;
    uint8_t down = 0;
    uint32_t changedAt = 0;
};

//==============================================================================
// MIDI messages, and how they travel over USB and over Bluetooth.

/** One channel message (note, control change, program change...): the only kind passed along. */
struct Message
{
    uint8_t status = 0, data1 = 0, data2 = 0;
    int length = 0;     // 2 or 3 bytes; 0 = no message
};

/** How many bytes a message with this status has, or 0 for one that is not passed along. */
inline int lengthFor (uint8_t status) noexcept
{
    if (status < 0x80 || status >= 0xF0)
        return 0;

    const uint8_t kind = status & 0xF0;
    return kind == 0xC0 || kind == 0xD0 ? 2 : 3;
}

inline Message makeMessage (uint8_t status, uint8_t data1, uint8_t data2 = 0) noexcept
{
    Message m;
    m.length = lengthFor (status);

    if (m.length > 0)
    {
        m.status = status;
        m.data1 = data1 & 0x7F;
        m.data2 = m.length == 3 ? (data2 & 0x7F) : 0;
    }

    return m;
}

/** USB MIDI carries each message in four bytes; the first says what kind it is. */
inline uint8_t usbHeaderFor (uint8_t status) noexcept       { return (uint8_t) (status >> 4); }

/** Back from a USB packet's four bytes. No message for anything but a channel message. */
inline Message fromUsb (uint8_t header, uint8_t b1, uint8_t b2, uint8_t b3) noexcept
{
    const uint8_t kind = header & 0x0F;

    if (kind < 0x08 || kind > 0x0E || (b1 >> 4) != kind)
        return {};

    return makeMessage (b1, b2, b3);
}

/** One message as a Bluetooth MIDI packet (5 bytes at most). Returns its length, 0 for no message. */
inline int toBluetooth (const Message& m, uint32_t nowMillis, uint8_t* out) noexcept
{
    if (m.length == 0)
        return 0;

    out[0] = (uint8_t) (0x80 | ((nowMillis >> 7) & 0x3F));      // the time's upper part
    out[1] = (uint8_t) (0x80 | (nowMillis & 0x7F));             // its lower part
    out[2] = m.status;
    out[3] = m.data1;

    if (m.length == 3)
        out[4] = m.data2;

    return 2 + m.length;
}

/** Reads a Bluetooth MIDI packet: `got (message)` is called for each channel message in it, in
    order. A packet may hold several, with or without a time before each, and may leave the
    status byte out when it is the same as the one before ("running status"). Clock ticks are
    skipped; a long system message ends the reading (the rig has no use for one). */
template <typename Callback>
inline void fromBluetooth (const uint8_t* data, int length, Callback&& got)
{
    if (data == nullptr || length < 3 || (data[0] & 0x80) == 0)
        return;

    uint8_t status = 0;
    int i = 1;

    while (i < length)
    {
        if ((data[i] & 0x80) != 0)          // a time, and after it perhaps a new status
        {
            if (++i >= length)
                return;

            if ((data[i] & 0x80) != 0)
            {
                const uint8_t s = data[i++];

                if (s >= 0xF8)
                    continue;               // a clock tick or the like: one byte, and the old status stands

                if (s >= 0xF0)
                    return;

                status = s;
            }
        }

        const int n = lengthFor (status) - 1;

        if (n <= 0 || i + n > length)
            return;

        for (int k = 0; k < n; ++k)
            if ((data[i + k] & 0x80) != 0)
                return;

        got (makeMessage (status, data[i], n == 2 ? data[i + 1] : 0));
        i += n;
    }
}

} // namespace pagemsg
} // namespace gigrig
