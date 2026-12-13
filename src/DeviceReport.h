#pragma once

#include <juce_audio_devices/juce_audio_devices.h>

namespace gigrig
{

/** One audio device as one driver type (ASIO, Windows Audio, ALSA...) sees it. */
struct AudioDeviceEntry
{
    juce::String typeName;
    juce::String name;
    juce::StringArray inputChannels;
    juce::StringArray outputChannels;
    juce::Array<double> sampleRates;
    juce::Array<int> bufferSizes;
    juce::String problem;   // empty when the device answered normally
    juce::String note;      // set when the device was listed but deliberately not opened
};

/** The answer to one of the stage 0 questions, in plain words. */
struct Verdict
{
    enum class State { found, partial, missing };

    State state = State::missing;
    juce::String headline;
    juce::String detail;
    bool hidden = false;        // left off the screen and the report (the RC-600 when none is plugged in, 14 Dec 2026)
};

/** Everything the device check found on this computer. */
struct DeviceReport
{
    juce::StringArray audioTypeNames;
    juce::Array<AudioDeviceEntry> audioDevices;
    juce::Array<juce::MidiDeviceInfo> midiInputs;
    juce::Array<juce::MidiDeviceInfo> midiOutputs;

    Verdict mixer;      // the interface: Allen & Heath CQ, or since 14 Dec 2026 a Focusrite Scarlett, over USB audio
    Verdict looper;     // Boss RC-600 over USB MIDI: hidden unless one is plugged in (Tom, 14 Dec 2026: never gigged
                        // with the new rig; kept until the rig has done a few gigs, docs/handover.md "The RC-600 is hidden")

    /** The whole report as text, ready to paste into a message. */
    juce::String toText() const;
};

/** Scans every audio driver type and MIDI port. Call on the message thread:
    ASIO drivers on Windows expect to be loaded from the main thread. */
DeviceReport scanDevices();

/** True if a device name looks like an Allen & Heath CQ mixer. */
bool looksLikeCQ (const juce::String& deviceName);

/** True if a device name looks like a Focusrite Scarlett (Tom's 18i16 4th gen, 11 Dec 2026). */
bool looksLikeScarlett (const juce::String& deviceName);

/** True if a device is the rig's interface (a CQ or a Scarlett): on the rig computer it wins over the computer's own sound. */
bool looksLikeInterface (const juce::String& deviceName);

/** What a device opens at when the app starts: the rate and buffer remembered for THIS device; for a Scarlett with nothing
    remembered for it, the standard setting Tom settled on (12 Dec 2026: 96 kHz, 64 samples, measured clean on the W1);
    otherwise what the caller gives (the remembered buffer or 128, and the driver's own rate). 0 = the driver's own. */
struct StartSetting { double rate = 0.0; int buffer = 0; };
StartSetting startSettingFor (const juce::String& deviceName, const juce::String& rememberedDevice,
                              double rememberedRate, int fallbackBuffer);

constexpr double scarlettStandardRate = 96000.0;
constexpr int scarlettStandardBuffer = 64;

/** True if a device name looks like the Boss RC-600. */
bool looksLikeRC600 (const juce::String& deviceName);

/** Works out the two verdicts from what was scanned. Split out from
    scanDevices() so it can be checked without the real hardware. */
void judge (DeviceReport& report);

} // namespace gigrig
