#pragma once

#include "Mixer.h"

#include <array>
#include <vector>
#include <memory>

namespace gigrig
{

/** The interface's own preamp Gain, set from the rig (Tom, 7 Dec 2026; docs/mixer.md, "Gain").

    Trim is the rig's own sum on sound that is already inside it. Gain is the knob on the interface's
    microphone preamp, before the sound is turned into numbers: too low and the sound is noisy, too
    high and it clips, and no Trim mends either. Tom wants it beside Trim on each channel's Input page
    and saved with the act, so a gig's gains come back with its mix.

    Whether the rig can turn that knob depends on the interface. So this is in two parts:

    - **A backend** (PreampBackend) is everything that knows one make of interface: which sockets have
      a preamp the rig can set, over what range, and how to tell the unit. The first real one (11 Dec 2026)
      is the Scarlett 4th gen's on Linux (src/ScarlettPreamps.h, through the ALSA controls of Focusrite's
      helper fcp-server). Every other device has "no control": the Gain knob is drawn dimmed and says so,
      the order is refused, and nothing here opens, sends or changes anything (checks). Another make is
      one new file and one line in makePreampBackend (PreampControl.cpp).
    - **PreampControl** is the rest, and knows no interface: which channel speaks for which socket,
      what was last sent, the words for the screens and the report.

    The gain is the channel's (MixChannelSetup::gainDb, act key `gain=`, on Tom's disk: never rename).
    A channel that has never had its Gain set holds gainNotSet and its preamp is LEFT ALONE: an act
    saved before this (or on a rig with no control) moves no preamp, ever (a check). A preamp belongs
    to a socket, and two channels can share one (a voice and its in-ear channel): the lowest-numbered
    ordinary channel that is switched on speaks for the socket (channelFor).

    Nothing here is on the audio thread, and nothing here changes a sample: Gain is the interface's
    knob, the rig's sums are the same whatever it says (a check). Message thread only.

    48 V (phantom power) and Inst (11 Dec 2026, with the first real backend, the Scarlett's: src/ScarlettPreamps.h).
    Both are saved with the act (MixChannelSetup::inst and ::phantom, act keys `inst=` and `phantom=`, written only once
    set; never set = the socket is left as it is). 48 V since 12 Dec 2026, Tom's change: "I'd prefer 48v be saved with the
    act and have a popup that says 48v will be active on input 1. Continue". So 48 V is NEVER switched on by itself:
    an act (or the rig's memory at a start) that wants it on where the unit has it off puts the socket on a list
    (pendingPhantom), every screen shows ONE question ("48V will be active on In 1", Continue / Not now), and only
    Continue (answerPhantom) switches it on. Not now leaves it off until that channel's 48V is pressed or the app
    starts again. An act that wants it OFF switches it off at once. A press of the 48V button on a channel still asks
    before switching on (the page), and the order is refused unless it says it asked (setPhantom's `sure`) (checks).

    The unit's own knobs: the rig reads the preamps back a few times a second (PreampBackend::read). A Gain or Inst turned
    on the unit itself, on a channel whose Gain or Inst the rig has set, is taken into the act, the way a digital desk's
    scene holds what its preamp knob says; a channel never set only shows the unit's figure. Nothing is ever sent back to
    "correct" the unit: the rig sends only when the act changes.

    IF THE CHOSEN INTERFACE CANNOT BE CONTROLLED FROM LINUX (Tom: then he just uses Trim), nothing has
    to be taken out for the rig to be right: with no backend the knob does nothing. To hide the dimmed
    knob as well, set showWithoutControl to false below: the screens then draw no Gain at all. */
struct PreampBackend
{
    virtual ~PreampBackend() = default;

    /** What one input socket's preamp lets the rig do. */
    struct Socket
    {
        bool gain = false;                  // the rig can set this socket's Gain
        float minDb = 0.0f, maxDb = 0.0f;   // over this range
        bool phantom = false;               // the rig can switch this socket's 48 V
        bool inst = false;                  // the rig can switch this socket between Line and Inst
        int air = 0;                        // how many Air modes the rig can pick (12 Dec 2026): 0 none, else Off, Presence(, Presence + Drive)
        bool safe = false;                  // the rig can switch this socket's Safe (Clip Safe)
        bool autoGain = false;              // the rig can start the unit's own Auto Gain on this socket (12 Dec 2026)
    };

    /** The words for an Air mode (0 Off, 1 Presence, 2 Presence + Drive), for the report. */
    static const char* airWord (int mode) noexcept          { return mode == 1 ? "Presence" : mode == 2 ? "Presence + Drive" : "Off"; }

    /** What the unit says one socket's preamp is set to now. */
    struct Reading
    {
        bool known = false;                 // false: nothing could be read (no such preamp, or the unit is not answering)
        float gainDb = 0.0f;
        bool phantom = false, inst = false;
        int air = 0;                        // 0 Off, 1 Presence, 2 Presence + Drive
        bool safe = false;
        /** True once, at the read that first sees the unit's own Gain (or Inst) differ from what the rig last wrote there:
            someone turned the knob on the unit, or its Auto Gain moved it. Never true for a socket the rig has not written. */
        bool gainMoved = false, instMoved = false, phantomMoved = false, airMoved = false, safeMoved = false;
        /** The unit's Auto Gain (12 Dec 2026): running now, and the unit's own word for how its last run ended
            ("Success", "DRunder", "MaxGainLimit" ...; empty = not known). */
        bool autoRunning = false;
        juce::String autoResult;
    };

    /** The interface's name, for the screens and the report. */
    virtual juce::String name() const = 0;
    /** `socket` is 0-based, counted as the mixer counts input sockets. */
    virtual Socket socket (int socket) const = 0;
    /** Sets one preamp's Gain in dB. False = the unit did not take it. */
    virtual bool setGain (int socket, float db) = 0;
    /** Switches one socket's 48 V. Only ever called after Tom has said yes (see above). */
    virtual bool setPhantom (int socket, bool on) = 0;
    /** Switches one socket between Line (false) and Inst (true). */
    virtual bool setInst (int socket, bool on)              { juce::ignoreUnused (socket, on); return false; }
    /** Sets one socket's Air: 0 Off, 1 Presence, 2 Presence + Drive (12 Dec 2026). */
    virtual bool setAir (int socket, int mode)              { juce::ignoreUnused (socket, mode); return false; }
    /** Switches one socket's Safe (Clip Safe) (12 Dec 2026). */
    virtual bool setSafe (int socket, bool on)              { juce::ignoreUnused (socket, on); return false; }
    /** Starts (true) or stops (false) the unit's own Auto Gain on one socket (12 Dec 2026). The unit listens for a while and
        sets the Gain itself; read() says when it is done and how it ended. */
    virtual bool setAutoGain (int socket, bool run)         { juce::ignoreUnused (socket, run); return false; }
    /** What the unit has now. Cheap: the backend keeps what it read at its last poll(). */
    virtual Reading read (int socket) const                 { juce::ignoreUnused (socket); return {}; }
    /** Called a few times a second on the message thread: the backend looks again (for a helper that started late, a unit
        that came back) and reads the preamps. */
    virtual void poll() {}
    /** Empty when the backend can do its job; else a sentence saying why it cannot (yet), for the screens and the report. */
    virtual juce::String status() const                     { return {}; }
    /** Lines for the report about how the backend reaches the unit (which card, which helper). */
    virtual juce::String detail() const                     { return {}; }
    /** Empty, or a sentence the screens show for a while: something on the unit was changed and the rig put it back. */
    virtual juce::String warning() const                    { return {}; }
};

/** The backend for the interface the engine has open, or nullptr: no control. Today: the Scarlett 16i16, 18i16 and 18i20
    4th gen on Linux (src/ScarlettPreamps.h); every other device has none. */
std::unique_ptr<PreampBackend> makePreampBackend (const juce::String& deviceName);

class PreampControl final
{
public:
    /** With no backend the screens still draw the Gain knob, dimmed, with "No control" under it. False = no Gain is drawn at all. */
    static constexpr bool showWithoutControl = true;

    /** The widest a Gain can be saved; a backend's own range is narrower and is what is sent. */
    static constexpr float minGainDb = 0.0f, maxGainDb = 80.0f;

    /** Hands over the backend (nullptr = none). Everything sent before is forgotten, so the next follow() sends afresh. */
    void setBackend (std::unique_ptr<PreampBackend> b);
    /** The engine has opened (or closed) a device: picks the backend for it. */
    void deviceChanged (const juce::String& deviceName)     { setBackend (makePreampBackend (deviceName)); }

    bool hasControl() const noexcept                        { return backend != nullptr; }
    /** "No control", or the interface's name. */
    juce::String name() const                               { return backend != nullptr ? backend->name() : juce::String ("No control"); }
    /** Empty, or the sentence saying why the interface's controls cannot be reached yet (a helper not running). */
    juce::String status() const                             { return backend != nullptr ? backend->status() : juce::String(); }
    /** Empty, or the backend's warning (a routing changed on the unit and put back). */
    juce::String warning() const                            { return backend != nullptr ? backend->warning() : juce::String(); }

    /** What mixer channel `c` can do about Gain: `gain` false when there is no control, the channel has no socket,
        its socket has no preamp the rig can set, or another channel speaks for the socket. */
    PreampBackend::Socket forChannel (const MixerSetup&, int c) const;

    /** The channel (0-based) that speaks for input socket `socket`, or -1: the lowest-numbered ordinary channel on it that is switched on. */
    static int channelFor (const MixerSetup&, int socket) noexcept;

    /** Empty when channel `c`'s Gain can be set; else the sentence the screens show. */
    juce::String refusal (const MixerSetup&, int c) const;

    /** Empty when channel `c`'s 48 V can be switched; else the sentence the screens show. */
    juce::String phantomRefusal (const MixerSetup&, int c) const;
    /** Empty when channel `c`'s Inst can be switched; else the sentence the screens show. */
    juce::String instRefusal (const MixerSetup&, int c) const;
    /** Empty when channel `c`'s Air can be set; else the sentence the screens show (12 Dec 2026). */
    juce::String airRefusal (const MixerSetup&, int c) const;
    /** Empty when channel `c`'s Safe can be switched; else the sentence the screens show (12 Dec 2026). */
    juce::String safeRefusal (const MixerSetup&, int c) const;

    /** Empty when channel `c`'s Auto Gain can be started; else the sentence the screens show (12 Dec 2026). */
    juce::String autoRefusal (const MixerSetup&, int c) const;

    /** AUTO GAIN (Tom, 12 Dec 2026: "I typically set gain manually, but auto gain is a nice feature to have anyway"). One
        press runs the unit's own Auto Gain on channel `c`'s socket: the unit listens while the player plays (about ten
        seconds) and sets the Gain itself. Nothing about it is saved, and nothing starts it but a press. While it runs the
        rig sends that socket no Gain (a send would stop it). When it ends, the Gain the unit chose is taken into the act
        as if it had been set on the page (Gain set, under the layout in use), whatever the result word, and the screens
        show how it ended (autoWord). run false stops a run. Returns empty when done, else the sentence to show. */
    juce::String autoGain (Mixer&, int c, bool run);
    /** Whether Auto Gain is running on channel `c`'s socket (as the rig saw it start, or the unit says). */
    bool autoRunning (const MixerSetup&, int c) const;
    /** The short word for how the last Auto Gain on channel `c`'s socket ended, for under the button: "Set", "Too quiet",
        "Too loud", "At max", "At min", "Stopped", "No answer"; empty = none since the app started. */
    juce::String autoWord (const MixerSetup&, int c) const;
    /** The short word for one of the unit's result words. */
    static juce::String autoWordFor (const juce::String& unitWord);
    /** The 48V mute (Tom, 13 Dec 2026: "have it mute the channel for a few seconds while 48 turns on"). Every 48 V switch the
        rig makes, on or off, first silences the channels on that socket (Mixer::setSocketsHushed), waits phantomWaitMs for the
        fade to finish, then switches, and lets the channels back in phantomHushMs later. 0 wait switches at once (some checks). */
    juce::uint32 phantomWaitMs = 60;
    juce::uint32 phantomHushMs = 3000;
    /** True while a 48 V switch is waiting for its channels to fade, or they are still silent after one. */
    bool phantomHushing() const noexcept                    { return ! toSwitch.empty() || hushBits != 0; }
    /** How long a run may take before the rig stops it and says "No answer" (ms). */
    juce::uint32 autoLimitMs = 30000;
    /** How long the rig waits to see the unit say it is running before it counts the run as over (ms). */
    juce::uint32 autoStartMs = 3000;
    int autoRuns() const noexcept                           { return autos; }

    /** Switches the 48 V of channel `c`'s socket and saves it in the channel (the act). Switching ON is refused unless `sure`
        says Tom answered the question. Returns empty when done, else the sentence to show. */
    juce::String setPhantom (Mixer&, int c, bool on, bool sure);

    /** The sockets (0-based) whose channel's act wants 48 V on while the unit has it off, waiting for Tom's Continue. */
    const std::vector<int>& pendingPhantom() const noexcept { return pending; }
    /** Goes up by one each time a new question is to be asked (the screens ask once per number). */
    int phantomAskNumber() const noexcept                   { return askNumber; }
    /** Tom's answer to the question: true switches every waiting socket's 48 V on, false leaves them off (Not now). */
    juce::String answerPhantom (Mixer&, bool go);

    /** What the unit says channel `c`'s socket is set to (not known while there is no control). */
    PreampBackend::Reading readingFor (const MixerSetup&, int c) const;

    /** Sends every preamp whose channel's Gain or Inst differs from what was last sent, and takes into the act a Gain or
        Inst turned on the unit itself. Called a few times a second and after every change; with no backend or the mixer
        off it does nothing at all. */
    void follow (Mixer&);

    /** The report's part. */
    juce::String reportText (const MixerSetup&) const;

    /** Whether channel `ch`'s saved Gain, Inst and 48 V were set under the input layout in use (MixChannelSetup::preampLayout,
        12 Dec 2026). When not, nothing is sent to its preamp and nothing is taken from it. */
    static bool belongsHere (const MixChannelSetup& ch) noexcept;

    int sentCount() const noexcept                          { return sends; }
    int failedCount() const noexcept                        { return failures; }
    int phantomCount() const noexcept                       { return phantoms; }
    int takenFromUnitCount() const noexcept                 { return fromUnit; }

private:
    std::unique_ptr<PreampBackend> backend;
    std::array<float, numMixSockets> sent = notSent();
    std::array<int, numMixSockets> instSent = instNotSent();
    std::array<int, numMixSockets> airSent = instNotSent(), safeSent = instNotSent();     // Air and Safe (12 Dec 2026), like Inst

    /** The one sentence for a switch the rig cannot set on channel `c` (Inst, Air, Safe): empty when it can. */
    juce::String switchRefusal (const MixerSetup&, int c, bool socketHasIt, const juce::String& what, const juce::String& onUnit) const;
    std::array<bool, numMixSockets> declined {};
    /** Auto Gain per socket (12 Dec 2026): running as far as the rig knows, seen running by the unit, when it started, how the last ended. */
    std::array<bool, numMixSockets> autoOn {}, autoSeen {};
    std::array<juce::uint32, numMixSockets> autoAt {};
    std::array<juce::String, numMixSockets> autoLast, autoUnitWord;
    int autos = 0;
    void watchAuto (Mixer&);
    std::vector<int> pending;
    int askNumber = 0;
    /** The 48V mute: switches waiting for their channels to fade, and when each socket's channels come back. */
    struct PhantomSwitch { int socket; bool on; juce::uint32 at; };
    std::vector<PhantomSwitch> toSwitch;
    std::array<juce::uint32, numMixSockets> hushUntil {};
    juce::uint32 hushBits = 0;
    /** Every 48 V switch the rig makes goes through here: silence the socket's channels, then switch. False: the unit refused
        (only known at once when phantomWaitMs is 0). */
    bool switchPhantom (Mixer&, int socket, bool on);
    void runPhantomSwitches (Mixer&);
    bool switchWaiting (int socket) const;
    std::array<bool, numMixSockets> autoByHand {};
    int sends = 0, failures = 0, phantoms = 0, fromUnit = 0;

    static std::array<int, numMixSockets> instNotSent()     { std::array<int, numMixSockets> a {}; a.fill (-1); return a; }

    static std::array<float, numMixSockets> notSent()       { std::array<float, numMixSockets> a {}; a.fill (-1000.0f); return a; }
};

} // namespace gigrig
