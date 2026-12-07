#pragma once

#include "Mixer.h"

#include <array>
#include <memory>

namespace gigrig
{

/** The interface's own preamp Gain, set from the rig (Tom, 7 Dec 2026; docs/mixer.md, "Gain").

    Trim is the rig's own sum on sound that is already inside it. Gain is the knob on the interface's
    microphone preamp, before the sound is turned into numbers: too low and the sound is noisy, too
    high and it clips, and no Trim mends either. Tom wants it beside Trim on each channel's Input page
    and saved with the act, so a gig's gains come back with its mix.

    Whether the rig can turn that knob depends on the interface, and none is bought or proven yet.
    So this is in two parts:

    - **A backend** (PreampBackend) is everything that knows one make of interface: which sockets have
      a preamp the rig can set, over what range, and how to tell the unit. TODAY THERE IS NONE: every
      rig has "no control", the Gain knob is drawn dimmed and says so, the order is refused, and
      nothing here opens, sends or changes anything (checks). The first real one is one new file and
      one line in makePreampBackend (PreampControl.cpp).
    - **PreampControl** is the rest, and knows no interface: which channel speaks for which socket,
      what was last sent, the words for the screens and the report.

    The gain is the channel's (MixChannelSetup::gainDb, act key `gain=`, on Tom's disk: never rename).
    A channel that has never had its Gain set holds gainNotSet and its preamp is LEFT ALONE: an act
    saved before this (or on a rig with no control) moves no preamp, ever (a check). A preamp belongs
    to a socket, and two channels can share one (a voice and its in-ear channel): the lowest-numbered
    ordinary channel that is switched on speaks for the socket (channelFor).

    Nothing here is on the audio thread, and nothing here changes a sample: Gain is the interface's
    knob, the rig's sums are the same whatever it says (a check). Message thread only.

    48 V (phantom power) is in the backend's list of jobs but has no switch on any screen yet. Tom's
    rule for it (7 Dec 2026): THE APP ASKS BEFORE 48 V SWITCHES ON, every time, and so an act load must
    never switch it on by itself. Build that with the first real backend.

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
    };

    /** The interface's name, for the screens and the report. */
    virtual juce::String name() const = 0;
    /** `socket` is 0-based, counted as the mixer counts input sockets. */
    virtual Socket socket (int socket) const = 0;
    /** Sets one preamp's Gain in dB. False = the unit did not take it. */
    virtual bool setGain (int socket, float db) = 0;
    /** Switches one socket's 48 V. Only ever called after Tom has said yes (see above). */
    virtual bool setPhantom (int socket, bool on) = 0;
};

/** The backend for the interface the engine has open, or nullptr: no control. Today always nullptr. */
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

    /** What mixer channel `c` can do about Gain: `gain` false when there is no control, the channel has no socket,
        its socket has no preamp the rig can set, or another channel speaks for the socket. */
    PreampBackend::Socket forChannel (const MixerSetup&, int c) const;

    /** The channel (0-based) that speaks for input socket `socket`, or -1: the lowest-numbered ordinary channel on it that is switched on. */
    static int channelFor (const MixerSetup&, int socket) noexcept;

    /** Empty when channel `c`'s Gain can be set; else the sentence the screens show. */
    juce::String refusal (const MixerSetup&, int c) const;

    /** Sends every preamp whose channel's Gain differs from what was last sent. Called a few times a second and after
        every change; with no backend, the mixer off or nothing changed it does nothing at all. */
    void follow (const MixerSetup&, bool mixerOn);

    /** The report's part. */
    juce::String reportText (const MixerSetup&) const;

    int sentCount() const noexcept                          { return sends; }
    int failedCount() const noexcept                        { return failures; }

private:
    std::unique_ptr<PreampBackend> backend;
    std::array<float, numMixSockets> sent = notSent();
    int sends = 0, failures = 0;

    static std::array<float, numMixSockets> notSent()       { std::array<float, numMixSockets> a {}; a.fill (-1000.0f); return a; }
};

} // namespace gigrig
