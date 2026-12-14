#pragma once

#include "PreampControl.h"

#include <array>
#include <memory>

namespace gigrig
{

/** The Focusrite Scarlett 16i16, 18i16 and 18i20 4th gen's preamps, set from the rig on Linux (11 Dec 2026; Tom bought
    the 18i16; docs/mixer.md, "Gain", and docs/linux-setup.md, "The Scarlett's controls").

    HOW LINUX REACHES THEM. The kernel (6.14 and later) has Focusrite's FCP driver, but the driver alone only carries
    messages: the unit's settings appear as ALSA mixer controls only while Focusrite's helper program fcp-server runs
    (github.com/geoffreybennett/fcp-support; started by udev for each Focusrite card once installed, which
    linux/scarlett-controls.sh does). Without it ALSA shows next to nothing, and this backend says so in a sentence
    (status()) instead of pretending. The names it looks for are fcp-server's own (its data file fcp-alsa-map-821c.json):

        Line In N Gain Capture Volume            integer 0 to 70 steps, read as 0 to 69 dB through the control's dB range
        Line In N Phantom Power Capture Switch   48 V on or off
        Line In N Level Capture Enum             "Line" or "Inst"
        Line In N Air Capture Enum               "Off", "Presence", "Presence + Drive" (12 Dec 2026)
        Line In N Safe Capture Switch            Clip Safe on or off (12 Dec 2026)
        Line In N Autogain Capture Switch        Auto Gain: write 1 to start, 0 to stop; reads 1 while it runs (12 Dec 2026)
        Line In N Autogain Status Capture Enum   how the last Auto Gain ended: "Success", "DRover", "MinGainLimit",
                                                 "DRunder", "MaxGainLimit", "Clipped", "Cancelled"

    N counts the unit's analogue inputs from 1, and the socket this backend is asked about (0-based) is the UNIT's socket:
    Line In s + 1. PreampControl turns a channel's rig socket into the unit's with inputs::unitOf (src/InputPatch.h, 12 Dec
    2026), so with the Scarlett layout the Electric's socket 8 reaches Line In 1. That holds while the unit's capture
    routing is its own default (PCM 1 to 8 = Analogue 1 to 8). Which inputs have which control is the
    unit's own business (fcp-server makes only those it has), so nothing here lists them: a control that is not there is
    a switch the rig does not offer.

    The ALSA calls are behind CardControls, so the self-test stands a pretend card with the same names in its place
    (part `gain`): that is the only test this file gets until it meets the real unit. Message thread only; nothing
    here forks or starts a program, and nothing here is on the audio thread. */
struct CardControls
{
    struct Info
    {
        bool exists = false;
        enum class Kind { other, boolean, integer, enumerated } kind = Kind::other;
        long min = 0, max = 0;              // an integer's range of steps
        bool hasDb = false;
        float minDb = 0.0f, maxDb = 0.0f;   // what those steps mean, when the control says
        juce::StringArray items;            // an enumerated control's words
    };

    virtual ~CardControls() = default;

    /** Finds the card and lists its controls again. False: there is no such card (now). */
    virtual bool open() = 0;
    /** Which card it found, for the report. */
    virtual juce::String cardName() const = 0;
    virtual Info info (const juce::String& control) const = 0;
    virtual bool read (const juce::String& control, long& value) = 0;
    virtual bool write (const juce::String& control, long value) = 0;
};

/** The card behind an ALSA device of that name ("<card name>, <device name>"), or nullptr where the build has no ALSA. */
std::unique_ptr<CardControls> makeAlsaCardControls (const juce::String& deviceName);

class ScarlettPreamps final : public PreampBackend
{
public:
    ScarlettPreamps (juce::String unitName, std::unique_ptr<CardControls>);

    static juce::String gainControl (int socket)    { return "Line In " + juce::String (socket + 1) + " Gain Capture Volume"; }
    static juce::String phantomControl (int socket) { return "Line In " + juce::String (socket + 1) + " Phantom Power Capture Switch"; }
    static juce::String instControl (int socket)    { return "Line In " + juce::String (socket + 1) + " Level Capture Enum"; }
    static juce::String airControl (int socket)     { return "Line In " + juce::String (socket + 1) + " Air Capture Enum"; }
    static juce::String safeControl (int socket)    { return "Line In " + juce::String (socket + 1) + " Safe Capture Switch"; }
    static juce::String autoControl (int socket)    { return "Line In " + juce::String (socket + 1) + " Autogain Capture Switch"; }
    static juce::String autoStatusControl (int socket) { return "Line In " + juce::String (socket + 1) + " Autogain Status Capture Enum"; }
    /** The unit's routing of analogue output n (0-based): which source plays out of it (fcp-server's control). */
    static juce::String outputRoute (int output)    { return "Analogue " + juce::String (output + 1) + " Playback Enum"; }

    /** THE OUTPUT ROUTING (12 Dec 2026, found on the W1 by reading the unit's routing). On the 18i16 analogue outputs 1 to 4
        are the rear line outs (OUT 1 to OUT 4 on the rig) and 5 to 8 the two headphone sockets (IEM 1 and IEM 2). As it comes
        (and after Focusrite's own "Direct" preset) outputs 1, 2 and 5 to 8 play Mix A and Mix B, the unit's own mixer: the
        computer's channels 1 and 2, plus whatever the unit's Direct monitor adds of the inputs, dry. So:
          - the headphone sockets played the main mix, not the in-ears (the rig sends In-ears 1 on returns 5 + 6, In-ears 2
            on 7 + 8: docs/mixer.md, "The output sockets");
          - Direct monitor switched on at the unit would add the dry inputs to OUT 1 and OUT 2 under the rig's own mix.
        Analogue output n (1 to 8) must play "PCM n", the rig's return n, straight, with the unit's mixer out of the road.
        Each time the backend finds the unit's controls it reads those eight and writes any that differ, and then it looks again
        every routeCheckMs: a change made on the unit or in Focusrite's own program is PUT BACK, and the screens warn for
        warnFor milliseconds (warning()). Only on the 18i16 (the 16i16 and 18i20 number their outputs otherwise: untried),
        only where the control and its "PCM n" word are there, and nothing else of the unit's routing is ever touched (a check). */
    static constexpr int numPinnedOutputs = 8;

    /** THE PHONE FEED (Tom, 14 Dec 2026; docs/recording.md, "The phone feed"). On the 18i16 the coaxial S/PDIF output is free:
        its left and right are pinned the same way to "PCM 9" and "PCM 10", the computer's outputs 9 and 10 (past the rig's eight
        returns), which carry the phone feed (Mixer::setPhone). A small S/PDIF-to-USB path inside the box takes it to the USB OUT socket. Pinned, read again and
        put back exactly like the eight analogue outputs. The coaxial output is always S/PDIF (the unit's Digital I/O Mode only
        chooses what the OPTICAL port does), and it keeps running at 96 kHz. */
    static juce::String spdifRoute (int side)       { return "S/PDIF " + juce::String (side + 1) + " Playback Enum"; }
    static constexpr int phoneFirstPcm = 9;
    /** The first output channel (0-based) the phone feed goes to on this interface, or -1 for none: only an 18i16 that opened
        with outputs 9 and 10. */
    static int phoneOutputFor (const juce::String& deviceName, int outputsOpen)
    {
        return deviceName.containsIgnoreCase ("18i16") && outputsOpen >= phoneFirstPcm + 1 ? phoneFirstPcm - 1 : -1;
    }
    /** What the routing step found and did, for the report ("" = not looked yet). */
    juce::String routeNote() const                  { return routeText; }
    int routeWrites() const noexcept                { return routesWritten; }
    /** How many times a routing changed on the unit was put back since the app started. */
    int routePutBacks() const noexcept              { return putBacks; }
    int routeCheckMs = 2000;
    /** OUT 1 and 2 turned down this far or more on the unit (monitor knob or firmware 3.0's Master) = a warning on the screens. */
    long quietWarnDb = -20;
    juce::uint32 warnFor = 120000;

    /** How often a backend that found nothing looks again (fcp-server starting after the app, a unit plugged in late). */
    int lookAgainMs = 2000;

    juce::String name() const override              { return unitName; }
    Socket socket (int s) const override;
    bool setGain (int s, float db) override;
    bool setPhantom (int s, bool on) override;
    bool setInst (int s, bool on) override;
    bool setAir (int s, int mode) override;
    bool setSafe (int s, bool on) override;
    bool setAutoGain (int s, bool run) override;
    Reading read (int s) const override;
    void poll() override;
    juce::String status() const override;
    juce::String detail() const override;
    juce::String warning() const override;

private:
    struct Sock
    {
        Socket can;
        long min = 0, max = 0;          // the Gain control's steps
        int instItem = -1;              // which word of the Level control is "Inst"
        int lineItem = -1;
        Reading now;
        long gainWritten = -1;          // the step the rig last wrote (-1 = never), to tell the unit's own knob from the rig
        int instWritten = -1;
        int phantomWritten = -1;
        std::array<int, 3> airItem { -1, -1, -1 };     // which word of the Air control is Off, Presence, Presence + Drive
        int airWritten = -1;
        int safeWritten = -1;
        juce::StringArray autoWords;    // the Autogain Status control's words (empty: the unit has none)
    };

    juce::String unitName;
    std::unique_ptr<CardControls> card;
    std::array<Sock, numMixSockets> socks {};
    bool cardFound = false, ready = false;
    juce::uint32 lastLook = 0;
    bool looked = false;
    int lookCount = 0, readFailures = 0;

    juce::String routeText, putBackText, knobText, firstSetText;
    long quietDb = 0;
    int routesWritten = 0, putBacks = 0;
    bool routed = false;                // the routing has been right once: a difference after that was made on the unit
    juce::uint32 lastRouteCheck = 0, putBackAt = 0;

    void look();
    void routeOutputs();
    void readAll();
    float dbOf (const Sock&, long step) const noexcept;
    long stepOf (const Sock&, float db) const noexcept;
};

/** The Scarlett backend when `deviceName` is one of the 4th gen Scarletts fcp-server knows (16i16, 18i16, 18i20) and the
    build has ALSA; else nullptr. */
std::unique_ptr<PreampBackend> makeScarlettPreamps (const juce::String& deviceName);

} // namespace gigrig
